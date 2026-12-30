// Built and run by test_loose_items.py. Claude LOOSE: the client's own CM2LooseItem (a weapon or a shield that left a
// dead hand) without the client. It must land, lie on the ground (not over it, not in it), stay near its unit, on its
// side of a wall and off the drop beside a ledge, come along when the server throws the unit, take a shove and settle
// again, and never produce a broken matrix, whatever the frame rate and wherever on the map.
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include <string>
#include <vector>
#define private public      // the test reads the points
#include "Engine/Source/Model2/M2LooseItem.h"
#undef private
#include "Engine/Source/Model2/M2Shared.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int failures = 0;
static char run[128] = "";
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAILED [%s]: %s\n", run, #condition); } } while (0)

// The one thing the linked files need from M2Data.cpp, which drags the engine in.
uint8_t ubyte4::operator[](uint32_t index) const { return this->b[index]; }

static const C3Vector kNear(100.0f, 200.0f, 50.0f);
static const C3Vector kFar(-13235.0f, 5201.5f, 31.0f);      // where a float holds a millimetre at best

enum Ground { FLAT, SLOPE, STAIRS, LEDGE, RAIL, BUMPS, FLOOR, SLANT };
static Ground ground = FLAT;
static C3Vector start = kNear;
static float wallAt = 0.0f;             // a wall this far from the unit on +y (0: none)
static int rays = 0;

// Every height there is at this spot, highest first.
static float sunken = 0.0f;
static std::vector<float> Heights(float x, float y) {
    const float dx = x - start.x, dy = y - start.y;
    switch (ground) {
        case SLOPE: return {start.z + 0.6f * dy};
        case STAIRS: return {start.z + 0.25f * std::floor(dy / 0.4f)};
        case LEDGE: return {dy > 0.7f ? start.z - 9.0f : start.z};
        case BUMPS: return {start.z + 0.08f * std::sin(dx * 4.0f) + 0.08f * std::cos(dy * 5.0f) - 0.08f};
        case RAIL:      // a rail 1 yd up and a beam 0.6 over it, 0.9 yd from the unit
            if (dy > 0.9f && dy < 1.05f) return {start.z + 1.6f, start.z + 1.0f, start.z};
            return {start.z};
        case FLOOR: return {start.z + sunken, start.z - 0.05f + 0.1f * dy};     // a building's floor over the hillside it stands on; the unit is in it
        case SLANT:     // a tower's wall from 5 yd on, which leans back at 76 degrees; from inside it there is nothing below
            return {dx > 5.0f ? start.z + std::min(4.0f * (dx - 5.0f), 6.0f) : start.z};
        default: return {start.z};
    }
}
static bool GroundRay(const C3Vector& pos, float up, float down, float* height) {
    rays++;
    for (float z : Heights(pos.x, pos.y)) {
        if (z <= pos.z + up) {
            if (z < pos.z - down) return false;
            *height = z;
            return true;
        }
    }
    return false;
}
static bool WallRay(const C3Vector& from, const C3Vector& to) {
    rays++;
    if (ground == SLANT) return (from.z < Heights(from.x, from.y)[0] - 0.001f) != (to.z < Heights(to.x, to.y)[0] - 0.001f);
    const float a = from.y - start.y - wallAt, b = to.y - start.y - wallAt;
    return wallAt > 0.0f && (a < 0.0f) != (b < 0.0f);
}

struct Shape { const char* name; std::vector<C3Vector> mesh; std::vector<C3Vector> probe; };

// Its corners for the model; for the measuring, points all along it as well.
static void Box(Shape& shape, C3Vector low, C3Vector high) {
    for (int i = 0; i < 8; i++) shape.mesh.push_back(C3Vector(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z));
    for (int k = 0; k <= 16; k++)
        for (int i = 0; i < 4; i++) shape.probe.push_back(C3Vector(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, low.z + (high.z - low.z) * k / 16.0f));
}

// Grip at the origin, blade along +z: about what the game's weapons look like.
static std::vector<Shape> Shapes() {
    std::vector<Shape> shapes;
    Shape greatsword{"greatsword", {}, {}};
    Box(greatsword, C3Vector(-0.02f, -0.09f, 0.2f), C3Vector(0.02f, 0.09f, 1.7f));
    Box(greatsword, C3Vector(-0.04f, -0.25f, 0.15f), C3Vector(0.04f, 0.25f, 0.2f));
    Box(greatsword, C3Vector(-0.03f, -0.03f, -0.3f), C3Vector(0.03f, 0.03f, 0.15f));
    shapes.push_back(greatsword);
    Shape axe{"axe", {}, {}};
    Box(axe, C3Vector(-0.02f, -0.02f, -0.3f), C3Vector(0.02f, 0.02f, 0.7f));
    Box(axe, C3Vector(-0.03f, 0.0f, 0.45f), C3Vector(0.03f, 0.35f, 0.75f));
    shapes.push_back(axe);
    Shape staff{"staff", {}, {}};       // vertices at its ends only
    Box(staff, C3Vector(-0.025f, -0.025f, -1.0f), C3Vector(0.025f, 0.025f, 1.1f));
    shapes.push_back(staff);
    Shape dagger{"dagger", {}, {}};
    Box(dagger, C3Vector(-0.01f, -0.04f, -0.12f), C3Vector(0.01f, 0.04f, 0.35f));
    shapes.push_back(dagger);
    Shape shield{"shield", {}, {}};     // a shallow bowl, its hollow side to the arm
    for (int ring = 0; ring <= 3; ring++)
        for (int i = 0; i < 16; i++) {
            const float r = 0.17f * ring, a = i * 0.3927f;
            shield.mesh.push_back(C3Vector(0.12f - r * r * 0.6f, r * std::cos(a), 1.2f * r * std::sin(a)));
            shield.mesh.push_back(C3Vector(0.08f - r * r * 0.6f, r * std::cos(a), 1.2f * r * std::sin(a)));
        }
    shield.probe = shield.mesh;
    shapes.push_back(shield);
    Shape longsword{"longsword", {}, {}};       // flat, with a guard so wide and thick that it can stand on the end of it
    Box(longsword, C3Vector(-0.02f, -0.05f, 0.1f), C3Vector(0.02f, 0.05f, 0.95f));
    Box(longsword, C3Vector(-0.05f, -0.32f, 0.05f), C3Vector(0.05f, 0.32f, 0.12f));
    Box(longsword, C3Vector(-0.04f, -0.04f, -0.2f), C3Vector(0.04f, 0.04f, 0.05f));
    shapes.push_back(longsword);
    Shape kite{"kite shield", {}, {}};          // straight sides, a hand thick
    Box(kite, C3Vector(-0.06f, -0.35f, -0.55f), C3Vector(0.06f, 0.35f, 0.55f));
    shapes.push_back(kite);
    Shape deep{"deep shield", {}, {}};          // bent around the arm: half as deep as it is wide and more, which is no flat box
    for (int i = 0; i <= 8; i++)
        for (float z : { -0.5f, 0.0f, 0.45f }) {
            const float y = 0.35f * (i - 4) / 4.0f, x = -3.2f * y * y;
            deep.mesh.push_back(C3Vector(x, y * (z < -0.4f ? 0.3f : 1.0f), z));
            deep.mesh.push_back(C3Vector(x - 0.04f, y * (z < -0.4f ? 0.3f : 1.0f), z));
        }
    deep.probe = deep.mesh;
    shapes.push_back(deep);
    return shapes;
}

struct Fake { CM2Model* model; CM2Shared* shared; M2Data* data; };

static Fake MakeFake(const std::vector<C3Vector>& mesh) {
    Fake fake{};
    fake.data = static_cast<M2Data*>(std::calloc(1, sizeof(M2Data) + sizeof(M2Vertex) * mesh.size() + 64));
    M2Vertex* vertices = reinterpret_cast<M2Vertex*>(fake.data + 1);
    fake.data->m_vertices.m_count = static_cast<uint32_t>(mesh.size());
    fake.data->m_vertices.Set(vertices);
    for (size_t i = 0; i < mesh.size(); i++) vertices[i].m_position = mesh[i];
    fake.shared = static_cast<CM2Shared*>(std::calloc(1, sizeof(CM2Shared)));
    fake.shared->m_data = fake.data;
    fake.model = static_cast<CM2Model*>(std::calloc(1, sizeof(CM2Model)));
    fake.model->m_fFlags = 1;
    fake.model->m_shared = fake.shared;
    fake.model->m_worldTransform.Identity();
    return fake;
}
static void FreeFake(Fake& fake) { std::free(fake.data); std::free(fake.shared); std::free(fake.model); }

static float Random(uint32_t& seed) {       // -1..1
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
}
static bool Finite(const C44Matrix& m) {
    for (int i = 0; i < 16; i++) if (!std::isfinite((&m.a0)[i])) return false;
    return true;
}

struct Worst { float gap = 0, sunk = 0, away = 0, slept = 0, tilt = 0, wall = 0, low = 0, sleep = 0, rise = 0, went = 0, spin = 0, up = 0; int rays = 0; } worst;

// Where the drawn mesh really is, against the ground under each of its vertices: by the matrix alone, so a fault in the
// simulation's own book-keeping shows.
static void Measure(const Shape& shape, const CM2LooseItem* item, float& lowest, float& deepest, float& highest) {
    lowest = 1e9f; deepest = 0.0f; highest = -1e9f;
    for (const C3Vector& probe : shape.probe) {
        const C3Vector p = probe * item->Hand();
        float floor = -1e9f;
        for (float z : Heights(p.x, p.y)) if (z <= p.z + 0.3f) { floor = z; break; }
        lowest = std::min(lowest, p.z - floor);
        deepest = std::max(deepest, floor - p.z);
        highest = std::max(highest, p.z - floor);
    }
}

struct Case {
    const char* name;
    Ground ground;
    float frame;                // s
    float thrown = 0.0f;        // yd along +x, in the air as the server throws a body
    float slope = 0.0f;
    float wall = 0.0f;
    bool hitches = false;
    bool far = false;
    float skew = 0.0f;          // how far the hand's axes are from square, as they are between two poses
    float shove = 0.0f;         // yd/s, three seconds in
    float toward = 0.0f;        // speed towards +y as it leaves the hand
    float sunken = 0.0f;        // FLOOR: how far the unit is below the floor
    bool uneven = false;        // every fourth frame takes 80 ms, and a frame is told the length of the one before it
    bool slips = false;         // leaves the hand as in the client, not thrown about to try the physics
};

static void RunCase(const Case& c) {
    worst = Worst{};
    const int before = failures;
    const std::vector<Shape> shapes = Shapes();
    int count = 0;
    double microseconds = 0.0;
    int frames = 0;
    int standing = 0;           // deep shields left on their end
    for (size_t s = 0; s < shapes.size(); s++) {
        const bool deep = shapes[s].name == std::string("deep shield");
        if (deep && (c.ground == LEDGE || c.wall > 0.0f)) continue;     // open ground is what it is here for
        for (uint32_t trial = 0; trial < 12; trial++) {
            std::snprintf(run, sizeof(run), "%s, %s, trial %u", c.name, shapes[s].name, trial);
            uint32_t seed = 7919u * (trial + 1) + 104729u * static_cast<uint32_t>(s);
            for (int i = 0; i < 4; i++) Random(seed);
            ground = c.ground;
            start = c.far ? kFar : kNear;
            sunken = c.sunken;
            wallAt = c.wall;
            Fake fake = MakeFake(shapes[s].mesh);

            // The hand: 0.35 yd out from the unit, about a yard up, turned any way, on a unit scaled a little.
            C44Matrix hand = C44Matrix::Rotation(Random(seed) * 3.1f, C3Vector(Random(seed), Random(seed), Random(seed) + 0.01f), false);
            const float scale = 1.0f + 0.3f * Random(seed);
            hand = C44Matrix(scale) * hand;
            hand.a0 += c.skew * scale; hand.b1 -= c.skew * scale; hand.c2 += c.skew * scale; hand.a2 += c.skew * scale;
            hand.d0 = start.x; hand.d1 = start.y + (trial & 1 ? 0.35f : -0.35f); hand.d2 = start.z + 0.95f + 0.3f * Random(seed);

            M2LooseItemParams params;
            params.ground = &GroundRay;
            params.wall = &WallRay;
            params.velocity = C3Vector(Random(seed), Random(seed) + c.toward, 1.0f + 0.8f * Random(seed));
            params.spin = C3Vector(Random(seed) * 6.0f, Random(seed) * 6.0f, Random(seed) * 6.0f);
            if (c.slips) {          // as UnitLoose::Drop lets it go: next to no force of its own, the rest is its unit's throw
                const float side = trial & 1 ? 1.0f : -1.0f;
                params.velocity = C3Vector(0.5f, side * 0.3f, 0.0f);
                params.spin = C3Vector(Random(seed), Random(seed), Random(seed) * 0.6f);
                params.scatter = C3Vector(0.0f, side * 0.09f, 0.09f);
                params.tumble = C3Vector(Random(seed), Random(seed), Random(seed) * 0.6f) * 0.7f;
            }
            CM2LooseItem* item = CM2LooseItem::Create(fake.model, hand, start, params);
            CHECK(item != nullptr);
            if (!item) { FreeFake(fake); continue; }
            const C3Vector held = item->Center();
            C3Vector lower(1e9f, 1e9f, 1e9f), upper(-1e9f, -1e9f, -1e9f);
            for (const C3Vector& probe : shapes[s].probe) {
                lower = C3Vector(std::min(lower.x, probe.x), std::min(lower.y, probe.y), std::min(lower.z, probe.z));
                upper = C3Vector(std::max(upper.x, probe.x), std::max(upper.y, probe.y), std::max(upper.z, probe.z));
            }
            const C3Vector astray = (lower + upper) * 0.5f * hand - held;     // it turns about its own middle, not a place yards away
            CHECK(std::sqrt(astray.x * astray.x + astray.y * astray.y + astray.z * astray.z) < 0.05f);
            float highestSpin = 0.0f;
            CHECK(CM2LooseItem::ActiveCount() == 1);
            CHECK(std::fabs(item->Hand().d0 - hand.d0) < 0.01f);

            C3Vector anchor = start;
            float time = 0.0f, slept = 0.0f;
            bool shoved = false;
            const float flight = std::max(sqrtf(c.thrown * 1.1f / 19.29f), 0.05f), delay = 0.12f;
            float told = c.frame;
            uint32_t frame = trial;
            const float limit = c.shove > 0.0f ? 14.0f : 9.0f;
            float drawn = 0.0f;     // the biggest step from one frame to the next
            C3Vector last = item->Center();
            while (time < limit) {
                float dt = c.frame;
                if (c.hitches && Random(seed) > 0.8f) dt = 0.35f;
                if (c.uneven && ++frame % 4 == 0) dt = 0.08f;
                time += dt;
                if (c.uneven) std::swap(dt, told);
                if (c.thrown > 0.0f) {
                    const float t = std::clamp((time - delay) / flight, 0.0f, 1.0f);
                    const float lands = Heights(start.x + c.thrown, start.y)[0];
                    anchor = C3Vector(start.x + c.thrown * t, start.y, start.z + (lands - start.z) * t + 0.5f * 19.29f * flight * flight * t * (1.0f - t));
                }
                rays = 0;
                const auto begin = std::chrono::steady_clock::now();
                item->Step(dt, anchor);
                microseconds += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count();
                frames++;
                worst.rays = std::max(worst.rays, rays);
                CHECK(Finite(item->Hand()));
                const C3Vector at = item->Center();
                if (c.thrown == 0.0f && !c.hitches) drawn = std::max(drawn, std::fabs(at.z - last.z) / dt);
                last = at;
                worst.rise = std::max(worst.rise, at.z - anchor.z);
                float age, away, gap;
                item->Describe(age, away, gap);
                worst.away = std::max(worst.away, away);
                if (c.ground == LEDGE) worst.low = std::max(worst.low, start.z - at.z);
                if (time < delay + flight) highestSpin = std::max(highestSpin, std::sqrt(item->m_spin.x * item->m_spin.x + item->m_spin.y * item->m_spin.y + item->m_spin.z * item->m_spin.z));
                if (c.slips && c.thrown == 0.0f) worst.up = std::max(worst.up, at.z - held.z);
                if (item->Asleep()) {
                    if (slept == 0.0f) slept = time;
                    if (c.shove > 0.0f && !shoved) {
                        shoved = true;
                        CHECK(slept < 6.5f);        // its longest time awake and its flight; only what slides down a wall needs it
                        slept = 0.0f;
                        time = 3.0f;
                        CHECK(CM2LooseItem::ActiveCount() == 0);
                        item->Shove(C3Vector(c.shove * Random(seed), c.shove * Random(seed), c.shove * 0.6f), C3Vector(4.0f, 3.0f, 1.0f));
                        CHECK(!item->Asleep() && CM2LooseItem::ActiveCount() == 1);
                        continue;
                    }
                    break;
                }
            }
            CHECK(item->Asleep());
            CHECK(CM2LooseItem::ActiveCount() == 0);
            CHECK(drawn < 14.0f);
            if (c.slips && c.thrown == 0.0f) {
                // What it covers on the ground from where it was held: a step at most, the long ones as they fall over.
                worst.went = std::max(worst.went, std::hypot(item->Center().x - held.x, item->Center().y - held.y));
            }
            worst.spin = std::max(worst.spin, highestSpin);
            CHECK(worst.rise < (c.shove > 0.0f ? 5.0f : 3.2f));             // beside its unit in flight as well
            float lowest, deepest, highest, age, away, gap;
            Measure(shapes[s], item, lowest, deepest, highest);
            item->Describe(age, away, gap);
            worst.gap = std::max(worst.gap, lowest);
            worst.sunk = std::max(worst.sunk, deepest);
            worst.slept = std::max(worst.slept, slept - (shoved ? 3.0f : 0.0f));
            worst.sleep += slept - (shoved ? 3.0f : 0.0f);
            if (c.wall > 0.0f) worst.wall = std::max(worst.wall, item->Center().y - start.y - c.wall);
            if (c.ground == FLOOR) deepest = std::max(deepest, start.z + sunken - item->Center().z);      // under the floor altogether
            CHECK(lowest < (deep && c.ground == STAIRS ? 0.1f : 0.03f));    // on the ground (a deep shield's rim may just miss the edge of a step)
            CHECK(deepest < (c.ground == FLAT || c.ground == SLOPE || c.ground == FLOOR ? (deep ? 0.06f : 0.03f) : c.ground == BUMPS ? 0.15f : c.ground == SLANT ? 9.0f : 0.31f));  // not in it (the edge of a step, a rail may cut into its side)
            if (c.ground == SLANT) {        // down on the floor, not held up by the wall; where its unit hangs on the wall, beside it
                float bottom = 1e9f;
                for (const C3Vector& probe : shapes[s].probe) bottom = std::min(bottom, (probe * item->Hand()).z - start.z);
                worst.low = std::max(worst.low, bottom);
                CHECK(bottom < anchor.z - start.z + (anchor.z - start.z > 0.3f ? 0.5f : 0.1f));
            }
            if (c.ground == RAIL) CHECK(item->Center().z - start.z < 1.5f);  // on the rail at most, not carried up to the beam
            CHECK(away < params.reach + 0.05f);
            if (c.ground == FLAT) {
                // Lying down, not standing on an end: nothing of it higher than its own two smaller sides allow.
                worst.tilt = std::max(worst.tilt, highest);
                if (deep && highest > 0.75f * scale) standing++;
                CHECK(highest < (shapes[s].name[0] == 's' || shapes[s].name[0] == 'a' ? 0.75f : deep ? 9.0f : 0.35f) * scale);
            }
            CHECK(std::hypot(item->Center().x - anchor.x, item->Center().y - anchor.y) < params.reach + 0.05f);

            // Its unit goes out of sight and comes back: no longer one on the move, and known as it if it was.
            CHECK(!item->Suspended());
            item->Suspend();
            CHECK(!item->Suspended() && CM2LooseItem::ActiveCount() == 0);

            // Once asleep it goes where its unit goes, and a real move wakes it to settle again.
            const C3Vector lies = item->Center();
            anchor.x += 0.1f;
            item->Step(0.016f, anchor);
            CHECK(item->Asleep() && std::fabs(item->Center().x - lies.x - 0.1f) < 0.01f);
            anchor.x += 0.4f;
            item->Step(0.016f, anchor);
            CHECK(!item->Asleep() && CM2LooseItem::ActiveCount() == 1);
            item->Suspend();
            CHECK(item->Suspended() && item->Asleep() && CM2LooseItem::ActiveCount() == 0);
            delete item;
            CHECK(CM2LooseItem::ActiveCount() == 0);
            FreeFake(fake);
            count++;
        }
    }
    std::printf("%s %-22s %d drops: highest over the ground %.3f, deepest in it %.3f, farthest %.2f (moving), asleep by %.2f s (%.2f), %.2f over the unit, tallest %.2f, past the wall %.2f, down the ledge %.2f, %.0f us and at most %d rays a frame\n",
        failures == before ? "ok    " : "FAILED", c.name, count, worst.gap, worst.sunk, worst.away, worst.slept, worst.sleep / std::max(count, 1), worst.rise, worst.tilt, worst.wall, worst.low, microseconds / std::max(frames, 1), worst.rays);
    CHECK(worst.rays <= 16);
    CHECK(standing <= 1);
    if (c.wall > 0.0f) CHECK(worst.wall < 0.08f);        // no more than the kite shield is thick
    if (c.ground == LEDGE) CHECK(worst.low < 2.5f);
}

// An area spell fells a whole crowd: 16 items leave their hands in the same frame. No frame may look up the ground so
// often that it is felt, and all of them must still come to lie on it.
static void Crowd(const char* name, Ground kind, float thrown) {
    std::snprintf(run, sizeof(run), "%s", name);
    const int before = failures;
    const std::vector<Shape> shapes = Shapes();
    std::vector<Fake> fakes;
    std::vector<CM2LooseItem*> items;
    std::vector<C44Matrix> hands;
    std::vector<M2LooseItemParams> all;
    ground = kind; start = kNear; sunken = 0.0f; wallAt = 0.0f;
    uint32_t seed = 4242u;
    for (int i = 0; i < 16; i++) {
        fakes.push_back(MakeFake(shapes[i % 2 ? 4 : i / 2 % 4].mesh));      // every second one a shield, which has the most points
        C44Matrix hand = C44Matrix::Rotation(Random(seed) * 3.1f, C3Vector(Random(seed), Random(seed), Random(seed) + 0.01f), false);
        hand.d0 = start.x; hand.d1 = start.y + (i & 1 ? 0.35f : -0.35f); hand.d2 = start.z + 0.95f + 0.3f * Random(seed);
        M2LooseItemParams params;
        params.ground = &GroundRay;
        params.wall = &WallRay;
        params.velocity = C3Vector(Random(seed), Random(seed), 1.0f + 0.8f * Random(seed));
        params.spin = C3Vector(Random(seed) * 6.0f, Random(seed) * 6.0f, Random(seed) * 6.0f);
        hands.push_back(hand);
        all.push_back(params);
    }
    rays = 0;
    for (int i = 0; i < 16; i++) items.push_back(CM2LooseItem::Create(fakes[i].model, hands[i], start, all[i]));
    const int created = rays;
    size_t points = 0;
    for (CM2LooseItem* item : items) points += item->m_points.size();
    int most = 0;
    long total = 0;
    float time = 0.0f, slept = 0.0f, deepest = 0.0f, gap = 0.0f;
    const float flight = std::max(sqrtf(thrown * 1.1f / 19.29f), 0.05f);
    while (time < 9.0f && CM2LooseItem::ActiveCount()) {
        time += 1.0f / 60.0f;
        const float t = thrown > 0.0f ? std::clamp((time - 0.12f) / flight, 0.0f, 1.0f) : 0.0f;
        const float lands = Heights(start.x + thrown, start.y)[0];
        const C3Vector anchor(start.x + thrown * t, start.y, start.z + (lands - start.z) * t + 0.5f * 19.29f * flight * flight * t * (1.0f - t));
        rays = 0;
        for (CM2LooseItem* item : items) item->Step(1.0f / 60.0f, anchor);
        most = std::max(most, rays);
        total += rays;
        slept = time;
    }
    for (int i = 0; i < 16; i++) {
        float low, deep, high;
        Measure(shapes[i % 2 ? 4 : i / 2 % 4], items[i], low, deep, high);
        gap = std::max(gap, low);
        deepest = std::max(deepest, deep);
        CHECK(items[i]->Asleep());
        delete items[i];
        FreeFake(fakes[i]);
    }
    CHECK(created <= 5 * 16);
    CHECK(most <= 100);
    CHECK(gap < 0.03f);
    CHECK(deepest < (kind == BUMPS ? 0.15f : 0.03f));
    CHECK(CM2LooseItem::ActiveCount() == 0);
    std::printf("%s %-22s 16 items with %zu points at once: %d rays in the frame they leave the hand, at most %d in one after it (%.0f on average), all asleep by %.2f s, highest over the ground %.3f, deepest in it %.3f\n",
        failures == before ? "ok    " : "FAILED", name, points, created, most, total / (slept * 60.0f), slept, gap, deepest);
}

int main() {
    const float f60 = 1.0f / 60.0f;
    std::vector<Case> cases = {
        {"60 fps", FLAT, f60}, {"15 fps", FLAT, 1.0f / 15.0f}, {"240 fps", FLAT, 1.0f / 240.0f}, {"hitches", FLAT, f60},
        {"far from the middle", FLAT, f60}, {"slope", SLOPE, f60}, {"stairs", STAIRS, f60}, {"bumps", BUMPS, f60},
        {"ledge", LEDGE, f60}, {"rail and beam", RAIL, f60}, {"wall", FLAT, f60}, {"thrown 20 yd", FLAT, f60},
        {"thrown 20 yd, 15 fps", FLAT, 1.0f / 15.0f}, {"shoved", FLAT, f60}, {"shoved on a ledge", LEDGE, f60}, {"shoved by a wall", FLAT, f60},
        {"thrown, uneven frames", FLAT, f60}, {"3 yd, uneven frames", FLAT, 1.0f / 144.0f}, {"6 yd on a slope", SLOPE, f60},
        {"unit 0.3 in the floor", FLOOR, f60}, {"unit 0.5 in the floor", FLOOR, f60}, {"the same, shoved", FLOOR, f60},
        {"thrown at a slant wall", SLANT, f60}, {"thrown onto the wall", SLANT, f60}, {"the same, 20 fps", SLANT, 1.0f / 20.0f}, {"shoved at the wall", SLANT, f60},
    };
    cases[22].thrown = 4.4f; cases[23].thrown = 5.19f; cases[24].thrown = 5.19f;
    cases[25].thrown = 4.4f; cases[25].shove = 7.0f;
    cases[3].hitches = true;
    cases[4].far = true;
    cases[8].toward = 2.0f;
    cases[9].toward = 2.0f;
    cases[10].wall = 0.7f; cases[10].toward = 3.0f;
    cases[11].thrown = 20.0f; cases[12].thrown = 20.0f;
    cases[13].shove = 7.0f; cases[14].shove = 7.0f;
    cases[15].shove = 7.0f; cases[15].wall = 0.7f;
    cases[16].thrown = 20.0f; cases[16].uneven = true;
    cases[17].thrown = 3.0f; cases[17].uneven = true;
    cases[18].thrown = 6.0f; cases[18].uneven = true;
    cases[19].sunken = 0.3f; cases[20].sunken = 0.5f; cases[21].sunken = 0.5f; cases[21].shove = 7.0f;
    for (const Case& c : cases) RunCase(c);
    for (float skew : {0.0005f, 0.004f}) {
        Case c{skew < 0.001f ? "far, hand off square" : "far, hand well off it", FLAT, f60};
        c.far = true;
        c.skew = skew;
        RunCase(c);
    }
    // The weapon flies off as its owner does: a body that drops where it stood leaves it lying there as well.
    float spun = 0.0f;
    for (float thrown : {0.0f, 2.0f, 6.0f, 20.0f}) {
        const std::string name = thrown > 0.0f ? "killed, thrown " + std::to_string(static_cast<int>(thrown)) + " yd" : "killed where it stood";
        Case c{name.c_str(), FLAT, f60};
        c.thrown = thrown;
        c.slips = true;
        RunCase(c);
        std::printf("       %.2f yd from the hand, %.2f yd up from it, turning at most %.1f rad/s in the air\n", worst.went, worst.up, worst.spin);
        CHECK(thrown > 0.0f || (worst.went < 1.0f && worst.up < 0.12f));     // up: a staff held into the ground is lifted out of it
        CHECK(worst.spin > spun);
        spun = thrown > 0.0f ? worst.spin : 0.0f;
    }
    // The least the Death Physics slider ever leaves one item.
    CM2LooseItem::SetFrameRays(1);
    for (const char* name : {"60 fps", "15 fps", "slope", "stairs", "ledge", "rail and beam", "thrown 20 yd", "shoved", "unit 0.5 in the floor"}) {
        for (Case c : cases) {
            if (std::strcmp(c.name, name)) continue;
            const std::string few = std::string("few looks, ") + name;
            c.name = few.c_str();
            RunCase(c);
        }
    }
    CM2LooseItem::SetFrameRays(CM2LooseItem::kFrameRays);
    Crowd("a crowd", FLAT, 0.0f);
    Crowd("a crowd on bumps", BUMPS, 0.0f);
    Crowd("a crowd, thrown 10 yd", FLAT, 10.0f);
    std::printf(failures ? "%d checks FAILED\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
