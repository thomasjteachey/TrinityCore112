// From an x64 MSVC shell, with R = the Mados source root:
//   cl /nologo /EHsc /std:c++17 /O2 /I"%R%" test_ragdoll.cpp "%R%\Engine\Source\Model2\M2Ragdoll.cpp"
//      "%R%\Engine\Source\Tempest\C3Vector.cpp" "%R%\Engine\Source\Tempest\C44Matrix.cpp" (and what those two need)
// then run test_ragdoll.exe. test_ragdoll.py does both.
// Claude RAGDOLL: the limp body (CM2Ragdoll) on a made-up biped, without the client. A body must fall over,
// keep its bones the length they were, stay on the ground and within its leash of the unit, follow a unit the
// server throws, come to rest, and never produce a broken matrix, whatever the frame rate.
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include <vector>
#define private public      // the test reads the particles
#include "Engine/Source/Model2/M2Ragdoll.h"
#undef private
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int failures = 0;
static const char* run = "";
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAILED [%s]: %s\n", run, #condition); } } while (0)

// The one thing M2Ragdoll.cpp needs from M2Data.cpp, which drags the engine in.
uint8_t ubyte4::operator[](uint32_t index) const {
    return this->b[index];
}

struct Bone { int parent; float x, y, z; int vertices; };

// z up, facing +x, feet on z = 0.
static const Bone kBones[] = {
    {-1, 0.0f, 0.0f, 0.0f, 0},          // 0 root (carries nothing)
    {0, 0.0f, 0.0f, 1.0f, 300},         // 1 hips
    {1, 0.0f, 0.0f, 1.25f, 250},        // 2 spine
    {2, 0.0f, 0.0f, 1.5f, 400},         // 3 chest
    {3, 0.0f, 0.0f, 1.7f, 50},          // 4 neck
    {4, 0.0f, 0.0f, 1.8f, 250},         // 5 head
    {3, 0.0f, 0.25f, 1.55f, 120},       // 6 left upper arm
    {6, 0.0f, 0.3f, 1.25f, 100},        // 7 left forearm
    {7, 0.0f, 0.3f, 0.95f, 40},         // 8 left hand
    {8, 0.0f, 0.3f, 0.88f, 5},          // 9 left finger
    {3, 0.0f, -0.25f, 1.55f, 120},      // 10 right upper arm
    {10, 0.0f, -0.3f, 1.25f, 100},      // 11 right forearm
    {11, 0.0f, -0.3f, 0.95f, 40},       // 12 right hand
    {12, 0.0f, -0.3f, 0.88f, 5},        // 13 right finger
    {1, 0.0f, 0.12f, 0.95f, 200},       // 14 left thigh
    {14, 0.0f, 0.12f, 0.5f, 150},       // 15 left calf
    {15, 0.0f, 0.12f, 0.08f, 60},       // 16 left foot
    {16, 0.15f, 0.12f, 0.02f, 10},      // 17 left toe
    {1, 0.0f, -0.12f, 0.95f, 200},      // 18 right thigh
    {18, 0.0f, -0.12f, 0.5f, 150},      // 19 right calf
    {19, 0.0f, -0.12f, 0.08f, 60},      // 20 right foot
    {20, 0.15f, -0.12f, 0.02f, 10},     // 21 right toe
    {0, 0.0f, 0.0f, 2.2f, 0},           // 22 the bone the name hangs on, outside the body
};
static const int kBoneCount = sizeof(kBones) / sizeof(kBones[0]);
// Bones long enough to be simulated, as (bone, the bone its stick goes to).
static const int kSticks[][2] = {{2, 1}, {3, 2}, {4, 3}, {6, 3}, {7, 6}, {8, 7}, {10, 3}, {11, 10}, {12, 11},
    {14, 1}, {15, 14}, {16, 15}, {18, 1}, {19, 18}, {20, 19}};

static float groundSlope = 0.0f;
static const C3Vector kStart(100.0f, 200.0f, 50.0f);

// A rail 1 yard high this far from the unit on both sides (0: none), with a beam on the wall behind it 0.6 above it, and
// another 0.6 above that. A body part beside them must not be lifted onto one, and from there onto the next.
static float railAt = 0.0f;
static int rays = 0;           // looks at the ground so far

static float GroundAt(float x) {
    return kStart.z + groundSlope * (x - kStart.x);
}

static bool Ground(const C3Vector& pos, float up, float down, float* height) {
    rays++;
    float z = GroundAt(pos.x);
    if (railAt > 0.0f) {
        float off = fabsf(pos.x - kStart.x) - railAt;
        for (int i = 2; i >= 0; i--) {
            float top = kStart.z + 1.0f + 0.6f * i;
            if (off > 0.12f * i && off < 0.12f * i + 0.24f && top <= pos.z + up) { z = top; break; }
        }
    }
    if (z > pos.z + up || z < pos.z - down) return false;
    *height = z;
    return true;
}

struct Fake {
    CM2Model* model;
    CM2Scene* scene;
    CM2Shared* shared;
    M2Data* data;
    std::vector<C44Matrix> bones;
    void* block;
};

static C44Matrix Translation(const C3Vector& t) {
    C44Matrix m;
    m.Identity();
    m.d0 = t.x; m.d1 = t.y; m.d2 = t.z;
    return m;
}

static Fake MakeFake(float facing) {
    Fake fake{};
    int vertexCount = 0;
    for (const Bone& bone : kBones) vertexCount += bone.vertices;

    // M2Array holds an offset from itself, so the arrays live in the block the header lives in.
    size_t size = sizeof(M2Data) + sizeof(M2CompBone) * kBoneCount + sizeof(M2Vertex) * vertexCount + 64;
    fake.block = std::calloc(1, size);
    fake.data = static_cast<M2Data*>(fake.block);
    M2CompBone* bones = reinterpret_cast<M2CompBone*>(fake.data + 1);
    M2Vertex* vertices = reinterpret_cast<M2Vertex*>(bones + kBoneCount);
    fake.data->m_bones.m_count = kBoneCount;
    fake.data->m_bones.Set(bones);
    fake.data->m_vertices.m_count = vertexCount;
    fake.data->m_vertices.Set(vertices);

    int v = 0;
    for (int b = 0; b < kBoneCount; b++) {
        bones[b].m_parentIndex = kBones[b].parent < 0 ? 0xFFFF : static_cast<uint16_t>(kBones[b].parent);
        bones[b].m_pivot = C3Vector(kBones[b].x, kBones[b].y, kBones[b].z);
        for (int i = 0; i < kBones[b].vertices; i++, v++) {
            vertices[v].m_weights.b[0] = 255;
            vertices[v].m_indices.b[0] = static_cast<uint8_t>(b);
        }
    }

    fake.model = static_cast<CM2Model*>(std::calloc(1, sizeof(CM2Model)));
    fake.scene = static_cast<CM2Scene*>(std::calloc(1, sizeof(CM2Scene)));
    fake.shared = static_cast<CM2Shared*>(std::calloc(1, sizeof(CM2Shared)));
    fake.shared->m_data = fake.data;
    fake.model->m_fFlags = 1;
    fake.model->m_shared = fake.shared;
    fake.model->m_scene = fake.scene;

    // The unit stands at kStart, turned by `facing`; the camera looks from somewhere else entirely.
    C44Matrix world;
    world.Identity();
    world.a0 = cosf(facing); world.a1 = sinf(facing);
    world.b0 = -sinf(facing); world.b1 = cosf(facing);
    world.d0 = kStart.x; world.d1 = kStart.y; world.d2 = kStart.z;
    fake.model->m_worldTransform = world;

    C44Matrix view;
    view.Identity();
    view.a0 = cosf(0.7f); view.a2 = sinf(0.7f);
    view.c0 = -sinf(0.7f); view.c2 = cosf(0.7f);
    view = Translation(C3Vector(-93.0f, -188.0f, -57.0f)) * view;
    fake.scene->m_view = view;
    fake.scene->m_viewInv = view.Inverse(view.Determinant());
    fake.scene->m_time = 1234;

    fake.bones.assign(kBoneCount, world * view);
    fake.model->m_boneMatrices = fake.bones.data();
    return fake;
}

static void FreeFake(Fake& fake) {
    std::free(fake.block);
    std::free(fake.model);
    std::free(fake.scene);
    std::free(fake.shared);
}

static C3Vector Pivot(const Fake& fake, const CM2Ragdoll* rag, int bone) {
    return C3Vector(kBones[bone].x, kBones[bone].y, kBones[bone].z) * rag->World()[bone];
}

static float Dist(const C3Vector& a, const C3Vector& b) {
    return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// Every matrix a rotation and a move, nothing else.
static bool Rigid(const CM2Ragdoll* rag) {
    for (uint32_t b = 0; b < rag->BoneCount(); b++) {
        const C44Matrix& m = rag->World()[b];
        const float rows[3][3] = {{m.a0, m.a1, m.a2}, {m.b0, m.b1, m.b2}, {m.c0, m.c1, m.c2}};
        for (int i = 0; i < 3; i++) {
            for (int j = i; j < 3; j++) {
                float dot = rows[i][0] * rows[j][0] + rows[i][1] * rows[j][1] + rows[i][2] * rows[j][2];
                if (!std::isfinite(dot) || fabsf(dot - (i == j ? 1.0f : 0.0f)) > 0.01f) return false;
            }
        }
        if (!std::isfinite(m.d0) || !std::isfinite(m.d1) || !std::isfinite(m.d2)) return false;
    }
    return true;
}

struct Result { float hop, hopTime; float labelTurn, boneTurn, labelOver; float worstAt, headHeight, away, hipsFromUnit, lowest, worstStick, sleptAt, travel; bool asleep; uint32_t bodies, particles; float size; };

// The push a body starts with (UnitRagdoll::PreAnimate): 1.2 and 0.2 for a blow that only just killed, 5.9 and 1.5 for
// a throw of 20 yards, 9.3 and 2.5 for 60, the furthest a server can ask for.
static float pushLevel = 2.0f, pushUp = 0.4f;

// frameTime: seconds a frame; throwYards: how far the server throws the unit (0: it dies where it stands).
static Result SimulateOne(const char* name, float frameTime, float throwYards, float slope, const M2RagdollParams& tune, bool hitch, uint32_t seed) {
    run = name;
    groundSlope = slope;
    Fake fake = MakeFake(0.4f);
    M2RagdollParams params = tune;
    params.ground = &Ground;
    params.seed = seed;
    // Backwards, or the way it is thrown: both are away from the killer.
    params.push = throwYards > 0.0f ? C3Vector(pushLevel, 0.0f, pushUp) : C3Vector(-cosf(0.4f) * pushLevel, -sinf(0.4f) * pushLevel, pushUp);
    CM2Ragdoll* rag = CM2Ragdoll::Create(fake.model, params);
    Result result{};
    CHECK(rag != nullptr);
    if (!rag) { FreeFake(fake); return result; }
    CHECK(CM2Ragdoll::ActiveCount() == 1);
    CHECK(rag->BoneCount() == static_cast<uint32_t>(kBoneCount));

    // The name over the body: how sharply it turns on its way, seen from the unit (yd/s of speed gained or lost in a
    // frame), and how sharply the bone it used to hang on does.
    rag->SetLabel(Pivot(fake, rag, 22));
    C3Vector labelWas = rag->Label() - kStart, boneWas = labelWas;
    C3Vector labelSpeed(0.0f, 0.0f, 0.0f), boneSpeed(0.0f, 0.0f, 0.0f);

    float rest[32];
    int sticks = sizeof(kSticks) / sizeof(kSticks[0]);
    for (int i = 0; i < sticks; i++) rest[i] = Dist(Pivot(fake, rag, kSticks[i][0]), Pivot(fake, rag, kSticks[i][1]));
    // Before the first step nothing has moved.
    CHECK(Dist(Pivot(fake, rag, 5), C3Vector(kStart.x, kStart.y, kStart.z + 1.8f)) < 0.01f);

    // The server's arc (DeathThrow::OnUnitKilled): 20 yd in 1.07 s, 2.75 yd high.
    const float throwTime = throwYards > 0.0f ? throwYards / sqrtf(throwYards * 19.29f / 1.1f) : 0.0f;
    const float throwUp = 19.29f * 0.5f * throwTime * throwTime;
    C3Vector anchor = kStart;
    bool rigid = true;
    float time = 0.0f;
    int frame = 0;

    while (time < 14.0f) {
        float dt = hitch && frame % 37 == 5 ? 0.25f : frameTime;
        time += dt;
        frame++;
        if (throwYards > 0.0f) {
            float t = std::fmin(time / throwTime, 1.0f);
            anchor.x = kStart.x + throwYards * t;
            anchor.z = GroundAt(anchor.x) + throwUp * t * (1.0f - t);
        }
        C3Vector was[32];
        for (int b = 0; b < kBoneCount; b++) was[b] = Pivot(fake, rag, b);
        rag->Step(dt, anchor);
        rag->MoveLabel(dt);
        rigid = rigid && Rigid(rag);
        const C3Vector label = rag->Label() - anchor, bone = Pivot(fake, rag, 22) - anchor;
        const C3Vector labelNow = (label - labelWas) * (1.0f / dt), boneNow = (bone - boneWas) * (1.0f / dt);
        result.labelTurn = std::fmax(result.labelTurn, Dist(labelNow, labelSpeed));
        result.boneTurn = std::fmax(result.boneTurn, Dist(boneNow, boneSpeed));
        labelWas = label; boneWas = bone; labelSpeed = labelNow; boneSpeed = boneNow;
        // RAGDOLL_TEST_TRACE=<part of a case's name> prints that case's first body four times a second.
        if (std::getenv("RAGDOLL_TEST_TRACE") && std::strstr(name, std::getenv("RAGDOLL_TEST_TRACE")) && seed == 7919 && time < 9.0f
            && static_cast<int>(time * 4.0f) != static_cast<int>((time - dt) * 4.0f)) {
            float fastest = 0.0f, highest = 0.0f;
            int grounded = 0;
            for (const auto& p : rag->m_particles) {
                fastest = std::fmax(fastest, Dist(p.pos, p.prev) / rag->m_time);
                highest = std::fmax(highest, p.pos.z - GroundAt(p.pos.x));
                if (p.pos.z - GroundAt(p.pos.x) < p.radius + 0.01f) grounded++;
            }
            const auto& hips = rag->m_particles[0];
            std::printf("    %5.2f s fastest %.3f yd/s, highest %.3f, %d/%d on the ground, hips %.3f %.3f %.3f from the unit, calm %u, still %u\n",
                time, fastest, highest, grounded, static_cast<int>(rag->m_particles.size()), hips.pos.x - anchor.x, hips.pos.y - anchor.y,
                hips.pos.z - anchor.z, rag->m_calm, rag->m_still);
        }
        // When the body last moved at all.
        for (int b = 0; b < kBoneCount; b++) {
            if (Dist(was[b], Pivot(fake, rag, b)) / dt > 0.25f) result.travel = time;
        }
        if (rag->Asleep() && result.sleptAt == 0.0f) result.sleptAt = time;
        for (int i = 0; i < sticks; i++) {
            float now = Dist(Pivot(fake, rag, kSticks[i][0]), Pivot(fake, rag, kSticks[i][1]));
            float off = fabsf(now - rest[i]) / rest[i];
            if (off > result.worstStick) { result.worstStick = off; result.worstAt = time; }
        }
    }

    float age;
    rag->Describe(result.bodies, result.particles, result.size, age, result.away);
    result.asleep = rag->Asleep();
    C3Vector head = Pivot(fake, rag, 5);
    C3Vector hips = Pivot(fake, rag, 1);
    result.headHeight = head.z - GroundAt(head.x);
    result.hipsFromUnit = sqrtf((hips.x - anchor.x) * (hips.x - anchor.x) + (hips.y - anchor.y) * (hips.y - anchor.y));
    result.lowest = 1000.0f;
    for (int i = 0; i < sticks; i++) {
        C3Vector p = Pivot(fake, rag, kSticks[i][0]);
        result.lowest = std::fmin(result.lowest, p.z - GroundAt(p.x));
    }

    if (std::getenv("RAGDOLL_TEST_VERBOSE")) {
        std::printf("  %-24s seed %2u | head %.2f up, hips %.2f yd from the unit (leash %.2f), lowest %.2f, worst stick %.1f%%, "
            "asleep at %.1f s, last moved at %.1f s\n", name, seed, result.headHeight, result.hipsFromUnit,
            params.leash * result.size, result.lowest, result.worstStick * 100.0f, result.sleptAt, result.travel);
    }

    float top = -1000.0f;
    for (const auto& p : rag->m_particles) top = std::fmax(top, p.pos.z);
    result.labelOver = rag->Label().z - top;
    CHECK(fabsf(result.labelOver - rag->m_labelGap) < 0.02f);       // at rest the name is over the body, as far as it was in life
    CHECK(Dist(C3Vector(rag->Label().x, rag->Label().y, 0.0f), C3Vector(rag->m_particles[0].pos.x, rag->m_particles[0].pos.y, 0.0f)) < 0.02f);
    CHECK(result.labelTurn < 1.5f);                         // and it glides there, whatever the body does
    CHECK(rigid);
    CHECK(result.bodies >= 14 && result.bodies <= 18);      // every long bone, not the fingers, toes or the plate bone
    CHECK(result.asleep);
    CHECK(CM2Ragdoll::ActiveCount() == 0);
    CHECK(result.headHeight < 0.75f);                       // it fell over (the head started 1.8 up)
    CHECK(result.lowest > -0.05f - fabsf(slope) * 0.25f);   // no joint under the ground (on a slope the ground is sampled)
    CHECK(result.sleptAt > 0.0f && result.sleptAt < 7.0f);  // at rest long before the 12 s limit: it does not lie there twitching
    CHECK(result.worstStick < 0.15f);                       // bones keep their length, even for a frame
    CHECK(result.hipsFromUnit < params.leash * result.size + 0.35f);     // the body lies where the unit is

    // Claude LOOSE: an explosion a yard from it. It hops, turns over and lies down again, still where its unit is.
    for (float speed : {3.25f, 6.5f}) {
        const float hipsWere = rag->m_particles[0].pos.z;
        float highest = hipsWere, last = 0.0f;
        rag->Shove(C3Vector(anchor.x - 1.0f, anchor.y + 0.3f, anchor.z), speed);
        CHECK(!rag->Asleep() && CM2Ragdoll::ActiveCount() == 1);
        for (float t = 0.0f; t < 8.0f && !rag->Asleep(); t += frameTime) {
            rag->Step(frameTime, anchor);
            rigid = rigid && Rigid(rag);
            highest = std::fmax(highest, rag->m_particles[0].pos.z);
            last = t;
        }
        hips = Pivot(fake, rag, 1);
        const float off = sqrtf((hips.x - anchor.x) * (hips.x - anchor.x) + (hips.y - anchor.y) * (hips.y - anchor.y));
        result.hop = std::fmax(result.hop, highest - hipsWere);
        result.hopTime = std::fmax(result.hopTime, last);
        CHECK(rigid);
        CHECK(rag->Asleep() && CM2Ragdoll::ActiveCount() == 0);
        CHECK(highest - hipsWere > (speed > 5.0f ? 0.3f : 0.05f) && highest - hipsWere < 1.8f);
        CHECK(off < params.leash * result.size + 0.35f);
        for (int i = 0; i < sticks; i++) {
            C3Vector p = Pivot(fake, rag, kSticks[i][0]);
            CHECK(p.z - GroundAt(p.x) > -0.05f - fabsf(slope) * 0.25f);
            CHECK(fabsf(Dist(p, Pivot(fake, rag, kSticks[i][1])) - rest[i]) < 0.15f * rest[i]);
        }
    }

    // Shoved when it has been awake for almost its whole time: it still gets the seconds to come down (it used to be put
    // to rest in the air).
    {
        const float hipsWere = rag->m_particles[0].pos.z;
        const C3Vector from(anchor.x - 1.0f, anchor.y + 0.3f, anchor.z);
        float awake = 0.0f;
        rag->Shove(from, 3.25f);
        rag->m_age = 11.9f;
        rag->Shove(from, 6.5f);
        for (; awake < 8.0f && !rag->Asleep(); awake += frameTime) rag->Step(frameTime, anchor);
        CHECK(rag->Asleep() && CM2Ragdoll::ActiveCount() == 0);
        CHECK(awake > 0.5f);
        CHECK(fabsf(rag->m_particles[0].pos.z - hipsWere) < 0.35f + fabsf(slope));
    }

    // Its unit goes out of sight while it lies still: nothing to it. While it moves: it leaves its place to others.
    rag->Suspend();
    CHECK(!rag->Suspended());
    if (seed == 7919) {
        CM2Ragdoll* gone = CM2Ragdoll::Create(fake.model, params);
        CHECK(CM2Ragdoll::ActiveCount() == 1);
        gone->Suspend();
        CHECK(gone->Suspended() && gone->Asleep() && CM2Ragdoll::ActiveCount() == 0);
        delete gone;
        CHECK(CM2Ragdoll::ActiveCount() == 0);
    }

    // A body at rest still goes where the unit goes.
    C3Vector before = Pivot(fake, rag, 3);
    anchor.x += 3.0f;
    rag->Step(0.016f, anchor);
    CHECK(fabsf(Pivot(fake, rag, 3).x - before.x - 3.0f) < 0.001f);

    delete rag;
    CHECK(CM2Ragdoll::ActiveCount() == 0);
    FreeFake(fake);
    return result;
}

// Each case with a dozen different starts; the line printed is the worst of them.
static void Simulate(const char* name, float frameTime, float throwYards, float slope, const M2RagdollParams& tune, bool hitch) {
    Result worst{};
    int before = failures;
    for (uint32_t seed = 1; seed <= 12; seed++) {
        Result r = SimulateOne(name, frameTime, throwYards, slope, tune, hitch, seed * 7919u);
        if (seed == 1) worst = r;
        worst.headHeight = std::fmax(worst.headHeight, r.headHeight);
        worst.hipsFromUnit = std::fmax(worst.hipsFromUnit, r.hipsFromUnit);
        worst.lowest = std::fmin(worst.lowest, r.lowest);
        worst.labelTurn = std::fmax(worst.labelTurn, r.labelTurn);
        worst.boneTurn = std::fmax(worst.boneTurn, r.boneTurn);
        worst.hop = std::fmax(worst.hop, r.hop);
        worst.hopTime = std::fmax(worst.hopTime, r.hopTime);
        if (r.worstStick > worst.worstStick) { worst.worstStick = r.worstStick; worst.worstAt = r.worstAt; }
        worst.sleptAt = r.sleptAt == 0.0f || worst.sleptAt == 0.0f ? 0.0f : std::fmax(worst.sleptAt, r.sleptAt);
    }
    std::printf("%-24s %s | %u bodies, %u particles | head at most %.2f up, hips at most %.2f yd from the unit, lowest joint %.2f, "
        "worst stick %.1f%% (at %.2f s), all asleep by %.1f s, sharpest turn of the name %.2f yd/s (its bone %.2f), shoved: %.2f up, still in %.1f s\n", name, failures == before ? "ok    " : "FAILED", worst.bodies, worst.particles,
        worst.headHeight, worst.hipsFromUnit, worst.lowest, worst.worstStick * 100.0f, worst.worstAt, worst.sleptAt, worst.labelTurn, worst.boneTurn, worst.hop, worst.hopTime);
}

// The Death Physics slider (UnitRagdoll::Share): `level` of 10 bodies and of 60 looks at the ground a frame. They all die in
// the same frame, thrown or not. Making them costs no look at all, a frame no more than their share, and every body comes to
// lie where the server has its unit, whatever the level.
static void Crowd(const char* name, float level, float frameTime, float throwYards, float slope) {
    run = name;
    const int before = failures;
    groundSlope = slope;
    auto share = [&](uint32_t most) { return std::max(static_cast<uint32_t>(ceilf(most * level - 0.001f)), 1u); };
    const uint32_t count = share(10), budget = share(CM2Ragdoll::kFrameRays);
    CM2Ragdoll::SetFrameRays(budget);
    std::vector<Fake> fakes;
    std::vector<CM2Ragdoll*> bodies;
    for (uint32_t i = 0; i < count; i++) fakes.push_back(MakeFake(0.6f * i));
    rays = 0;
    for (uint32_t i = 0; i < count; i++) {
        M2RagdollParams params;
        params.ground = &Ground;
        params.seed = (i + 1) * 7919u;
        params.push = throwYards > 0.0f ? C3Vector(5.9f, 0.0f, 1.5f) : C3Vector(-cosf(0.6f * i) * 2.0f, -sinf(0.6f * i) * 2.0f, 0.4f);
        bodies.push_back(CM2Ragdoll::Create(fakes[i].model, params));
        CHECK(bodies.back() != nullptr);
    }
    const int created = rays;
    CHECK(created == 0);
    CHECK(CM2Ragdoll::ActiveCount() == count);

    const float throwTime = throwYards > 0.0f ? throwYards / sqrtf(throwYards * 19.29f / 1.1f) : 0.0f;
    const float throwUp = 19.29f * 0.5f * throwTime * throwTime;
    C3Vector anchor = kStart;
    int most = 0;
    float time = 0.0f, longest = 0.0f, slept = 0.0f, off = 0.0f, lowest = 1000.0f, head = 0.0f;
    double total = 0.0;
    uint32_t frames = 0;
    while (time < 9.0f && CM2Ragdoll::ActiveCount()) {
        time += frameTime;
        if (throwYards > 0.0f) {
            const float t = std::fmin(time / throwTime, 1.0f);
            anchor.x = kStart.x + throwYards * t;
            anchor.z = GroundAt(anchor.x) + throwUp * t * (1.0f - t);
        }
        rays = 0;
        const auto begin = std::chrono::steady_clock::now();
        for (CM2Ragdoll* rag : bodies) rag->Step(frameTime, anchor);
        const float took = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - begin).count();
        total += took;
        longest = std::fmax(longest, took);
        frames++;
        most = std::max(most, rays);
        slept = time;
        for (CM2Ragdoll* rag : bodies) CHECK(Rigid(rag));
    }
    for (uint32_t i = 0; i < count; i++) {
        const C3Vector hips = Pivot(fakes[i], bodies[i], 1), top = Pivot(fakes[i], bodies[i], 5);
        CHECK(bodies[i]->Asleep());
        off = std::fmax(off, sqrtf((hips.x - anchor.x) * (hips.x - anchor.x) + (hips.y - anchor.y) * (hips.y - anchor.y)));
        head = std::fmax(head, top.z - GroundAt(top.x));
        for (const auto& stick : kSticks) {
            const C3Vector p = Pivot(fakes[i], bodies[i], stick[0]);
            lowest = std::fmin(lowest, p.z - GroundAt(p.x));
        }
    }
    CHECK(most <= static_cast<int>(std::max(budget, 6 * count)));
    CHECK(slept < 7.0f);
    CHECK(off < 0.55f);                     // the leash: half the body's size
    CHECK(head < 0.75f);
    CHECK(lowest > -0.05f - fabsf(slope) * 0.25f);
    CHECK(CM2Ragdoll::ActiveCount() == 0);
    std::printf("%-24s %s | %u bodies at once: %d looks at the ground to make them, at most %d in a frame (allowed %u), %.0f us a frame (%.0f at most) | hips at most %.2f yd from the unit, "
        "head at most %.2f up, lowest joint %.2f, all asleep by %.1f s\n", name, failures == before ? "ok    " : "FAILED", count, created, most, budget, total / std::max(frames, 1u), longest, off, head, lowest, slept);
    for (uint32_t i = 0; i < count; i++) { delete bodies[i]; FreeFake(fakes[i]); }
    CM2Ragdoll::SetFrameRays(CM2Ragdoll::kFrameRays);
}

// test_ragdoll.exe --model <file.m2> <out.txt> [throw yards]: the body a real skeleton gets, dropped (or thrown)
// on flat ground; writes its particles and sticks at a few moments for test_ragdoll.py to draw.
static int RunModel(const char* path, const char* outPath, float throwYards) {
    FILE* file = std::fopen(path, "rb");
    if (!file) { std::printf("cannot open %s\n", path); return 2; }
    std::fseek(file, 0, SEEK_END);
    long length = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    std::vector<uint8_t> bytes(length);
    std::fread(bytes.data(), 1, length, file);
    std::fclose(file);
    const uint8_t* m2 = bytes.data();
    if (!std::memcmp(m2, "MD21", 4)) m2 += 8;       // newer files wrap the same header in a chunk
    if (std::memcmp(m2, "MD20", 4)) { std::printf("not an M2\n"); return 2; }
    auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, m2 + at, 4); return v; };
    uint32_t boneCount = u32(0x2C), boneAt = u32(0x30), vertexCount = u32(0x3C), vertexAt = u32(0x40);

    size_t size = sizeof(M2Data) + sizeof(M2CompBone) * boneCount + sizeof(M2Vertex) * vertexCount + 64;
    void* block = std::calloc(1, size);
    M2Data* data = static_cast<M2Data*>(block);
    M2CompBone* bones = reinterpret_cast<M2CompBone*>(data + 1);
    M2Vertex* vertices = reinterpret_cast<M2Vertex*>(bones + boneCount);
    data->m_bones.m_count = boneCount;
    data->m_bones.Set(bones);
    data->m_vertices.m_count = vertexCount;
    data->m_vertices.Set(vertices);
    for (uint32_t b = 0; b < boneCount; b++) {
        const uint8_t* bone = m2 + boneAt + 88 * b;
        int16_t parent; std::memcpy(&parent, bone + 8, 2);
        float pivot[3]; std::memcpy(pivot, bone + 0x4C, 12);
        bones[b].m_parentIndex = static_cast<uint16_t>(parent);
        bones[b].m_pivot = C3Vector(pivot[0], pivot[1], pivot[2]);
    }
    for (uint32_t v = 0; v < vertexCount; v++) {
        std::memcpy(vertices[v].m_weights.b, m2 + vertexAt + 48 * v + 12, 4);
        std::memcpy(vertices[v].m_indices.b, m2 + vertexAt + 48 * v + 16, 4);
    }

    Fake fake = MakeFake(0.0f);
    std::free(fake.block);
    fake.block = block;
    fake.data = data;
    fake.shared->m_data = data;
    fake.bones.assign(boneCount, fake.model->m_worldTransform * fake.scene->m_view);
    fake.model->m_boneMatrices = fake.bones.data();

    groundSlope = 0.0f;
    M2RagdollParams params;
    params.ground = &Ground;
    params.seed = 7919;
    params.push = C3Vector(-2.0f, 0.0f, 0.4f);
    CM2Ragdoll* rag = CM2Ragdoll::Create(fake.model, params);
    if (!rag) { std::printf("%s: no body\n", path); return 1; }

    FILE* out = std::fopen(outPath, "w");
    const float moments[] = {0.0f, 0.2f, 0.4f, 0.7f, 1.0f, 1.5f, 2.5f, 8.0f};
    size_t next = 0;
    C3Vector anchor = kStart;
    float time = 0.0f, sleptAt = 0.0f;
    auto dump = [&]() {
        std::fprintf(out, "T %.2f %.3f %.3f %.3f\n", time, anchor.x, anchor.y, anchor.z);
        for (const auto& p : rag->m_particles) std::fprintf(out, "P %.4f %.4f %.4f %.4f\n", p.pos.x, p.pos.y, p.pos.z, p.radius);
        for (const auto& l : rag->m_links) std::fprintf(out, "L %d %d %d\n", l.a, l.b, l.soft ? 1 : 0);
    };
    while (next < sizeof(moments) / sizeof(moments[0])) {
        if (time >= moments[next] - 1.0e-4f) { dump(); next++; continue; }
        time += 1.0f / 60.0f;
        if (throwYards > 0.0f) {
            float t = std::fmin(time / 0.86f, 1.0f);
            anchor.x = kStart.x + throwYards * t;
            anchor.z = kStart.z + 2.6f * t * (1.0f - t);
        }
        rag->Step(1.0f / 60.0f, anchor);
        if (rag->Asleep() && sleptAt == 0.0f) sleptAt = time;
    }
    std::fclose(out);

    // What a frame of it costs while it moves (the ground rays are the client's, so not counted).
    double microseconds = 0.0;
    {
        CM2Ragdoll* timed = CM2Ragdoll::Create(fake.model, params);
        const auto begin = std::chrono::steady_clock::now();
        for (int i = 0; i < 60; i++) timed->Step(1.0f / 60.0f, kStart);
        microseconds = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count() / 60.0;
        delete timed;
    }

    // How spread out the body lies: the widest it is across the ground, and how high it piles up.
    float widest = 0.0f, highest = 0.0f;
    for (const auto& a : rag->m_particles) {
        highest = std::fmax(highest, a.pos.z - kStart.z);
        for (const auto& b : rag->m_particles)
            widest = std::fmax(widest, sqrtf((a.pos.x - b.pos.x) * (a.pos.x - b.pos.x) + (a.pos.y - b.pos.y) * (a.pos.y - b.pos.y)));
    }
    uint32_t bodies, particles; float bodySize, age, away;
    rag->Describe(bodies, particles, bodySize, age, away);
    std::printf("%s: %u bones, %u bodies, %u particles, %u links, size %.2f | lies %.2f sizes wide, piled %.2f sizes high, asleep at %.1f s, rigid %s, %.0f us a frame\n",
        path, boneCount, bodies, particles, static_cast<unsigned>(rag->m_links.size()), bodySize, widest / bodySize, highest / bodySize, sleptAt, Rigid(rag) ? "yes" : "NO", microseconds);
    delete rag;
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 4 && !std::strcmp(argv[1], "--model")) return RunModel(argv[2], argv[3], argc > 4 ? static_cast<float>(std::atof(argv[4])) : 0.0f);

    M2RagdollParams normal;
    Simulate("60 fps", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    Simulate("30 fps", 1.0f / 30.0f, 0.0f, 0.0f, normal, false);
    Simulate("144 fps", 1.0f / 144.0f, 0.0f, 0.0f, normal, false);
    Simulate("12 fps", 1.0f / 12.0f, 0.0f, 0.0f, normal, false);
    Simulate("60 fps with hitches", 1.0f / 60.0f, 0.0f, 0.0f, normal, true);
    Simulate("slope", 1.0f / 60.0f, 0.0f, 0.35f, normal, false);
    Simulate("thrown 6 yd", 1.0f / 60.0f, 6.0f, 0.0f, normal, false);
    Simulate("thrown 6 yd, 30 fps", 1.0f / 30.0f, 6.0f, 0.0f, normal, false);
    Simulate("thrown 3 yd up a slope", 1.0f / 60.0f, 3.0f, 0.2f, normal, false);

    pushLevel = 1.2f; pushUp = 0.2f;
    Simulate("no overkill", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    pushLevel = 5.9f; pushUp = 1.5f;
    Simulate("thrown 20 yd", 1.0f / 60.0f, 20.0f, 0.0f, normal, false);
    Simulate("thrown 20 yd, 30 fps", 1.0f / 30.0f, 20.0f, 0.0f, normal, false);
    Simulate("thrown 20 yd, hitches", 1.0f / 60.0f, 20.0f, 0.0f, normal, true);
    Simulate("thrown 20 yd up a slope", 1.0f / 60.0f, 20.0f, 0.2f, normal, false);
    Simulate("steep hillside", 1.0f / 60.0f, 0.0f, 0.9f, normal, false);
    Simulate("20 yd push, held", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    railAt = 0.35f;
    Simulate("push against a rail", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    Simulate("rail, 20 fps", 1.0f / 20.0f, 0.0f, 0.0f, normal, false);
    pushLevel = 2.0f; pushUp = 0.4f;
    Simulate("beside a rail", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    railAt = 0.9f;
    Simulate("rail a yard off", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    Simulate("rail a yard, 20 fps", 1.0f / 20.0f, 0.0f, 0.0f, normal, false);
    railAt = 0.05f;
    Simulate("on a rail", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    railAt = 0.0f;
    pushLevel = 9.3f; pushUp = 2.5f;
    Simulate("thrown 60 yd", 1.0f / 60.0f, 60.0f, 0.0f, normal, false);
    Simulate("60 yd push, held", 1.0f / 30.0f, 0.0f, 0.0f, normal, false);
    pushLevel = 2.0f; pushUp = 0.4f;

    M2RagdollParams stiff;
    stiff.bendStiffness = 40.0f;
    Simulate("stiff joints", 1.0f / 60.0f, 0.0f, 0.0f, stiff, false);

    M2RagdollParams loose;
    loose.bendStiffness = 0.0f;
    loose.bendMinCos = cosf(20.0f * 0.017453292f);
    loose.drag = 0.4f;
    Simulate("loose joints", 1.0f / 60.0f, 0.0f, 0.0f, loose, false);

    // The slider: as many as it lets move, on what it leaves them.
    Crowd("slider at 100%", 1.0f, 1.0f / 60.0f, 0.0f, 0.0f);
    Crowd("slider at 100%, thrown", 1.0f, 1.0f / 60.0f, 20.0f, 0.0f);
    Crowd("slider at 100%, slope", 1.0f, 1.0f / 60.0f, 0.0f, 0.35f);
    Crowd("slider at 50%", 0.5f, 1.0f / 60.0f, 0.0f, 0.0f);
    Crowd("slider at 50%, thrown", 0.5f, 1.0f / 60.0f, 20.0f, 0.2f);
    Crowd("slider at 25%, 20 fps", 0.25f, 1.0f / 20.0f, 20.0f, 0.2f);
    Crowd("slider at 5%", 0.05f, 1.0f / 60.0f, 0.0f, 0.0f);
    Crowd("slider at 5%, thrown", 0.05f, 1.0f / 60.0f, 20.0f, 0.2f);
    Crowd("slider at 5%, slope", 0.05f, 1.0f / 20.0f, 0.0f, 0.35f);

    // And the least that is ever left to one body, in the hard cases above.
    CM2Ragdoll::SetFrameRays(1);
    Simulate("few looks", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    Simulate("few looks, 12 fps", 1.0f / 12.0f, 0.0f, 0.0f, normal, false);
    Simulate("few looks, slope", 1.0f / 60.0f, 0.0f, 0.35f, normal, false);
    Simulate("few looks, hillside", 1.0f / 60.0f, 0.0f, 0.9f, normal, false);
    pushLevel = 5.9f; pushUp = 1.5f;
    Simulate("few looks, 20 yd uphill", 1.0f / 60.0f, 20.0f, 0.2f, normal, false);
    Simulate("few looks, 20 yd, 20 fps", 1.0f / 20.0f, 20.0f, 0.0f, normal, false);
    railAt = 0.35f;
    Simulate("few looks, rail", 1.0f / 60.0f, 0.0f, 0.0f, normal, false);
    railAt = 0.0f;
    pushLevel = 2.0f; pushUp = 0.4f;
    CM2Ragdoll::SetFrameRays(CM2Ragdoll::kFrameRays);

    // A model with too little to simulate gives no body, and says so with nullptr.
    run = "no body";
    Fake fake = MakeFake(0.0f);
    fake.data->m_bones.m_count = 3;
    M2RagdollParams params;
    CHECK(CM2Ragdoll::Create(fake.model, params) == nullptr);
    CHECK(CM2Ragdoll::ActiveCount() == 0);
    FreeFake(fake);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
