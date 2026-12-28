// Claude CLOTH: the swinging cape, robe, tabard and hair (M2ClothRig, CM2Cloth) without the client. test_cloth.py builds
// and runs this.
//   test_cloth                                  a made-up character: rest, run, turns, teleports, bad frame rates, wind
//   test_cloth models <a.M2> <a00.skin> ...     the rig of real character models: sound, small enough, quick to build
//   test_cloth preview <model> <skin> <poses> <out> <width> <height> <look> <camera degrees> <strength>...
//                                               a character through a run, a turn and a jump, as raw RGB frames
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include <atomic>
#include <vector>
#define private public      // the test reads the nodes
#include "Engine/Source/Model2/M2Cloth.h"
#undef private
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>

static int failures = 0;
static std::string run;
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAILED [%s] line %d: %s\n", run.c_str(), __LINE__, #condition); } } while (0)

// What M2Cloth.cpp needs from the files that drag the engine in.
uint8_t ubyte4::operator[](uint32_t index) const { return this->b[index]; }
static int optimized = 0;
void CM2Model::UnoptimizeVisibleGeometry() { optimized = 0; this->m_optGeo = nullptr; }
void CM2Model::OptimizeVisibleGeometry() { optimized = 1; }

static C44Matrix Translation(float x, float y, float z) {
    C44Matrix m;
    m.Identity();
    m.d0 = x; m.d1 = y; m.d2 = z;
    return m;
}

static C44Matrix Yaw(float angle) {
    C44Matrix m;
    m.Identity();
    m.a0 = cosf(angle); m.a1 = sinf(angle);
    m.b0 = -sinf(angle); m.b1 = cosf(angle);
    return m;
}

static C3Vector Sub(const C3Vector& a, const C3Vector& b) { return C3Vector(a.x - b.x, a.y - b.y, a.z - b.z); }
static float Dot(const C3Vector& a, const C3Vector& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float Length(const C3Vector& a) { return sqrtf(Dot(a, a)); }
static C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static C3Vector Through(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0 + m.d0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1 + m.d1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2 + m.d2);
}
static bool Fine(float v) { return std::isfinite(v); }

// A model's arrays, the rig's behind them, as CM2Shared::AddCloth leaves them. Every array lives in the one block: an
// M2Array is an offset from itself.
struct Body {
    std::vector<uint8_t> block;
    M2Data* data;
    M2SkinProfile* skin;
    M2ClothRig* rig;
    uint32_t vertices, sections, indices;
    double buildMs;
};

struct Mesh {
    std::vector<M2CompBone> bones;
    std::vector<uint16_t> boneById;
    std::vector<M2Vertex> vertices;
    std::vector<uint16_t> combos, skinVertices, skinIndices;
    std::vector<ubyte4> skinBones;
    std::vector<M2SkinSection> sections;
    std::vector<M2Batch> batches;
};

template <class T>
static void Place(Body& body, size_t& at, M2Array<T>& array, const std::vector<T>& from) {
    at = (at + 15) & ~size_t(15);
    T* to = reinterpret_cast<T*>(body.block.data() + at);
    if (!from.empty()) std::memcpy(static_cast<void*>(to), from.data(), sizeof(T) * from.size());
    array.m_count = static_cast<uint32_t>(from.size());
    array.Set(to);
    at += sizeof(T) * from.size();
}

static void Lay(Body& body, const Mesh& mesh) {
    size_t size = 4096 + sizeof(M2Data) + sizeof(M2SkinProfile) + mesh.bones.size() * sizeof(M2CompBone) + mesh.vertices.size() * sizeof(M2Vertex)
        + 2 * (mesh.boneById.size() + mesh.combos.size() + mesh.skinVertices.size() + mesh.skinIndices.size()) + 4 * mesh.skinBones.size()
        + mesh.sections.size() * sizeof(M2SkinSection) + mesh.batches.size() * sizeof(M2Batch);
    body.block.assign(size, 0);
    body.data = reinterpret_cast<M2Data*>(body.block.data());
    body.skin = reinterpret_cast<M2SkinProfile*>(body.block.data() + ((sizeof(M2Data) + 15) & ~size_t(15)));
    size_t at = reinterpret_cast<uint8_t*>(body.skin + 1) - body.block.data();
    Place(body, at, body.data->m_bones, mesh.bones);
    Place(body, at, body.data->m_boneIndicesById, mesh.boneById);
    Place(body, at, body.data->m_vertices, mesh.vertices);
    Place(body, at, body.data->m_boneCombos, mesh.combos);
    Place(body, at, body.skin->m_vertices, mesh.skinVertices);
    Place(body, at, body.skin->m_indices, mesh.skinIndices);
    Place(body, at, body.skin->m_bones, mesh.skinBones);
    Place(body, at, body.skin->m_skinSections, mesh.sections);
    Place(body, at, body.skin->m_batches, mesh.batches);
}

template <class T>
static void Append(std::vector<T>& to, const std::vector<T>& from) { to.insert(to.end(), from.begin(), from.end()); }

static Body MakeBody(Mesh mesh) {
    Body body{};
    Lay(body, mesh);
    body.vertices = static_cast<uint32_t>(mesh.vertices.size());
    body.sections = static_cast<uint32_t>(mesh.sections.size());
    body.indices = static_cast<uint32_t>(mesh.skinIndices.size());
    M2ClothMesh more;
    const auto begin = std::chrono::steady_clock::now();
    M2ClothRig* rig = M2ClothRig::Build(*body.data, *body.skin, more);
    body.buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    if (rig) {
        Append(mesh.vertices, more.vertices);
        Append(mesh.combos, more.boneCombos);
        Append(mesh.skinVertices, more.skinVertices);
        Append(mesh.skinIndices, more.skinIndices);
        Append(mesh.skinBones, more.skinBones);
        Append(mesh.sections, more.sections);
        Append(mesh.batches, more.batches);
        Lay(body, mesh);
    }
    body.rig = rig;
    return body;
}

static const char* kKinds[] = {"cape", "skirt", "tabard", "hair"};

// Every copy draws the triangles of its original, with bones that exist and weights that add up.
static void CheckRig(const Body& body) {
    const M2ClothRig& rig = *body.rig;
    const uint32_t slots = body.data->m_bones.m_count + rig.SlotCount();
    CHECK(body.skin->m_vertices.m_count <= 0xFFFF && body.data->m_vertices.m_count <= 0xFFFF);
    for (const M2ClothRig::Piece& piece : rig.m_pieces) {
        CHECK(piece.sections.size() == piece.copies.size());
        CHECK(piece.nodes.size() <= rig.m_slots[piece.kind]);
        for (const M2ClothRig::Node& node : piece.nodes) {
            float sum = node.weight[0] + node.weight[1] + node.weight[2] + node.weight[3];
            CHECK(fabsf(sum - 1.0f) < 0.01f);
            CHECK(node.anchor < piece.nodes.size() && node.up < piece.nodes.size() && piece.nodes[node.anchor].reach == 0.0f);
        }
        for (size_t i = 0; i < piece.copies.size(); i++) {
            const M2SkinSection& original = body.skin->m_skinSections[piece.sections[i]];
            const M2SkinSection& copy = body.skin->m_skinSections[piece.copies[i]];
            CHECK(rig.Partner(piece.copies[i]) == piece.sections[i] && rig.Partner(piece.sections[i]) == piece.copies[i]);
            CHECK(copy.m_skinSectionId & kM2ClothSection);
            CHECK(copy.m_vertexCount == original.m_vertexCount && copy.m_indexCount == original.m_indexCount && copy.m_boneCount <= 75);
            CHECK(copy.IndexStart() + copy.m_indexCount <= body.skin->m_indices.m_count);
            bool same = true, weights = true, bones = true;
            for (uint32_t k = 0; k < copy.m_indexCount; k++) {
                const uint32_t a = body.skin->m_indices[original.IndexStart() + k], b = body.skin->m_indices[copy.IndexStart() + k];
                same = same && a - original.m_vertexStart == b - copy.m_vertexStart;
                const C3Vector d = Sub(body.data->m_vertices[body.skin->m_vertices[a]].m_position, body.data->m_vertices[body.skin->m_vertices[b]].m_position);
                same = same && Dot(d, d) == 0.0f;
            }
            for (uint32_t j = copy.m_vertexStart; j < uint32_t(copy.m_vertexStart) + copy.m_vertexCount; j++) {
                const M2Vertex& vertex = body.data->m_vertices[body.skin->m_vertices[j]];
                uint32_t sum = 0;
                for (uint32_t k = 0; k < 4; k++) {
                    // Claude SOFT: what gives way to a chest is on top of the weights that add up.
                    const uint32_t named = vertex.m_weights.b[k] ? body.data->m_boneCombos[copy.m_boneComboIndex + body.skin->m_bones[j].b[k]] : 0;
                    sum += named >= body.data->m_bones.m_count && named < rig.m_firstSlot ? 0 : vertex.m_weights.b[k];
                    if (vertex.m_weights.b[k]) {
                        bones = bones && k < copy.m_boneInfluences && body.skin->m_bones[j].b[k] < copy.m_boneCount
                            && body.data->m_boneCombos[copy.m_boneComboIndex + body.skin->m_bones[j].b[k]] < slots;
                    }
                }
                weights = weights && sum >= 250 && sum <= 260;
            }
            CHECK(same);
            CHECK(weights);
            CHECK(bones);
        }
    }
}

// One character in the world, seen by a camera that is somewhere else entirely.
struct Puppet {
    Body* body;
    CM2Model* model;
    CM2Scene* scene;
    CM2Shared* shared;
    CM2Cloth* cloth = nullptr;
    std::vector<uint32_t> visible;
    std::vector<C44Matrix> matrices;

    explicit Puppet(Body& of) : body(&of) {
        model = static_cast<CM2Model*>(std::calloc(1, sizeof(CM2Model)));
        scene = static_cast<CM2Scene*>(std::calloc(1, sizeof(CM2Scene)));
        shared = static_cast<CM2Shared*>(std::calloc(1, sizeof(CM2Shared)));
        shared->m_data = of.data;
        shared->m_skinData = of.skin;
        shared->m_clothRig = of.rig;
        visible.assign(of.skin->m_skinSections.m_count, 0);
        matrices.assign(of.data->m_bones.m_count + of.rig->SlotCount(), Yaw(0.0f));
        model->m_shared = shared;
        model->m_scene = scene;
        model->m_fFlags = 1;
        model->m_skinSections = visible.data();
        model->m_boneMatrices = matrices.data();
    }
    ~Puppet() { delete cloth; std::free(model); std::free(scene); std::free(shared); }

    void Look(const C3Vector& eye, float turn, float pitch) {
        C44Matrix tip;
        tip.Identity();
        tip.a0 = cosf(pitch); tip.a2 = sinf(pitch);
        tip.c0 = -sinf(pitch); tip.c2 = cosf(pitch);
        scene->m_view = Translation(-eye.x, -eye.y, -eye.z) * Yaw(turn) * tip;
        scene->m_viewInv = scene->m_view.Inverse(scene->m_view.Determinant());
    }

    // pose: bind pose -> model space, one matrix a bone.
    void Frame(const std::vector<C44Matrix>& pose, const C3Vector& at, float facing, const M2ClothParams& params) {
        const C44Matrix world = Yaw(facing) * Translation(at.x, at.y, at.z);
        model->m_worldTransform = world;
        model->m_matrixF4 = world * scene->m_view;
        for (size_t b = 0; b < pose.size(); b++) matrices[b] = pose[b] * model->m_matrixF4;
        if (cloth) {
            cloth->Prepare(params);
            cloth->Apply(matrices.data(), model->m_matrixF4, scene->m_view, scene->m_viewInv);
        }
    }

    // A section as the graphics card would draw it, seen from the model's root along the world's axes.
    void Skin(uint32_t index, std::vector<C3Vector>& out) const {
        const M2SkinSection& section = body->skin->m_skinSections[index];
        const C44Matrix& root = model->m_matrixF4;
        out.resize(section.m_vertexCount);
        for (uint32_t i = 0; i < section.m_vertexCount; i++) {
            const uint32_t j = section.m_vertexStart + i;
            const M2Vertex& vertex = body->data->m_vertices[body->skin->m_vertices[j]];
            C3Vector sum;
            float total = 0.0f;
            for (uint32_t k = 0; k < 4; k++) {
                if (!vertex.m_weights.b[k]) continue;
                const float w = vertex.m_weights.b[k] / 255.0f;
                const C3Vector p = Through(vertex.m_position, matrices[body->data->m_boneCombos[section.m_boneComboIndex + body->skin->m_bones[j].b[k]]]);
                sum = C3Vector(sum.x + p.x * w, sum.y + p.y * w, sum.z + p.z * w);
                total += w;
            }
            const C3Vector d(sum.x / total - root.d0, sum.y / total - root.d1, sum.z / total - root.d2);
            const C44Matrix& inv = scene->m_viewInv;
            out[i] = C3Vector(d.x * inv.a0 + d.y * inv.b0 + d.z * inv.c0, d.x * inv.a1 + d.y * inv.b1 + d.z * inv.c1, d.x * inv.a2 + d.y * inv.b2 + d.z * inv.c2);
        }
    }
};

// ---------------------------------------------------------------------------------------------------- the made-up one

static void AddSection(Mesh& mesh, uint32_t geoset, const std::vector<M2Vertex>& vertices, const std::vector<uint16_t>& indices) {
    M2SkinSection section{};
    section.m_skinSectionId = geoset;
    section.m_vertexStart = static_cast<uint16_t>(mesh.skinVertices.size());
    section.m_vertexCount = static_cast<uint16_t>(vertices.size());
    section.m_indexStart = static_cast<uint16_t>(mesh.skinIndices.size());
    section.m_indexCount = static_cast<uint16_t>(indices.size());
    section.m_boneComboIndex = 0;
    section.m_boneCount = static_cast<uint16_t>(mesh.bones.size());
    section.m_boneInfluences = 4;
    for (const M2Vertex& vertex : vertices) {
        mesh.skinVertices.push_back(static_cast<uint16_t>(mesh.vertices.size()));
        mesh.skinBones.push_back(vertex.m_indices);
        mesh.vertices.push_back(vertex);
    }
    for (uint16_t index : indices) mesh.skinIndices.push_back(static_cast<uint16_t>(index + section.m_vertexStart));
    M2Batch batch{};
    batch.m_skinSectionIndex = static_cast<uint16_t>(mesh.sections.size());
    mesh.sections.push_back(section);
    mesh.batches.push_back(batch);
}

static M2Vertex Vertex(float x, float y, float z, uint8_t boneA, float shareA = 1.0f, uint8_t boneB = 0) {
    M2Vertex vertex{};
    vertex.m_position = C3Vector(x, y, z);
    vertex.m_weights.b[0] = static_cast<uint8_t>(shareA * 255.0f + 0.5f);
    vertex.m_weights.b[1] = static_cast<uint8_t>(255 - vertex.m_weights.b[0]);
    vertex.m_indices.b[0] = boneA;
    vertex.m_indices.b[1] = boneB;
    return vertex;
}

// Rows of a ring or an arc, from top to bottom.
template <class F>
static void AddGrid(Mesh& mesh, uint32_t geoset, int rows, int columns, bool closed, F place) {
    std::vector<M2Vertex> vertices;
    std::vector<uint16_t> indices;
    for (int r = 0; r < rows; r++) for (int c = 0; c < columns; c++) vertices.push_back(place(r / float(rows - 1), c / float(closed ? columns : columns - 1)));
    for (int r = 0; r + 1 < rows; r++) for (int c = 0; c < (closed ? columns : columns - 1); c++) {
        const uint16_t a = uint16_t(r * columns + c), b = uint16_t(r * columns + (c + 1) % columns), d = uint16_t(a + columns), e = uint16_t(b + columns);
        for (uint16_t i : {a, b, d, b, e, d}) indices.push_back(i);
    }
    AddSection(mesh, geoset, vertices, indices);
}

enum { Root, Hips, Chest, Head, LeftThigh, LeftShin, RightThigh, RightShin, BoneCount };

static Mesh MadeUp() {
    Mesh mesh;
    const C3Vector pivots[BoneCount] = {C3Vector(0, 0, 0), C3Vector(0, 0, 1.05f), C3Vector(0, 0, 1.4f), C3Vector(0, 0, 1.84f),
        C3Vector(0, 0.12f, 1.0f), C3Vector(0, 0.12f, 0.55f), C3Vector(0, -0.12f, 1.0f), C3Vector(0, -0.12f, 0.55f)};
    const int parents[BoneCount] = {-1, Root, Hips, Chest, Hips, LeftThigh, Hips, RightThigh};
    for (int b = 0; b < BoneCount; b++) {
        M2CompBone bone{};
        bone.m_parentIndex = parents[b] < 0 ? 0xFFFF : uint16_t(parents[b]);
        bone.m_pivot = pivots[b];
        mesh.bones.push_back(bone);
        mesh.combos.push_back(uint16_t(b));
    }
    mesh.boneById.assign(27, 0xFFFF);
    mesh.boneById[6] = Head;
    const float pi = 3.14159265f;
    AddGrid(mesh, 0, 8, 12, true, [&](float v, float u) {       // the skull
        return Vertex(0.11f * sinf(pi * v) * cosf(2 * pi * u), 0.09f * sinf(pi * v) * sinf(2 * pi * u), 2.0f + 0.14f * cosf(pi * v), Head); });
    AddGrid(mesh, 0, 8, 12, true, [&](float v, float u) {       // the trunk
        return Vertex(0.13f * cosf(2 * pi * u), 0.2f * sinf(2 * pi * u), 1.8f - 0.8f * v, v < 0.5f ? Chest : Hips); });
    for (int side = 0; side < 2; side++) AddGrid(mesh, 1301, 10, 10, true, [&](float v, float u) {
        const float z = 1.0f - 0.97f * v;
        return Vertex(0.08f * cosf(2 * pi * u), (side ? -0.12f : 0.12f) + 0.08f * sinf(2 * pi * u), z, uint8_t(z > 0.55f ? (side ? RightThigh : LeftThigh) : (side ? RightShin : LeftShin))); });
    AddGrid(mesh, 1502, 9, 7, false, [&](float v, float u) {    // the cape
        return Vertex(-0.17f - 0.08f * v, 0.27f - 0.54f * u, 1.7f - 1.35f * v, Chest, 1.0f - 0.6f * v, Hips); });
    AddGrid(mesh, 1302, 8, 14, true, [&](float v, float u) {    // the robe
        const float y = (0.2f + 0.12f * v) * sinf(2 * pi * u);
        return Vertex((0.15f + 0.1f * v) * cosf(2 * pi * u), y, 1.05f - 0.95f * v, Hips, 1.0f - 0.5f * v * fabsf(sinf(2 * pi * u)), y > 0 ? LeftThigh : RightThigh); });
    AddGrid(mesh, 1202, 8, 5, false, [&](float v, float u) {    // the tabard's front
        return Vertex(0.18f + 0.03f * v, 0.13f - 0.26f * u, 1.1f - 0.7f * v, Hips); });
    AddGrid(mesh, 2, 9, 7, false, [&](float v, float u) {       // hair, from the crown down the back
        return Vertex(v < 0.3f ? -0.14f * v / 0.3f : -0.14f - 0.03f * v, 0.12f - 0.24f * u, 2.16f - 0.85f * v * v - 0.1f * v, Head, 1.0f - 0.3f * v, Chest); });
    AddGrid(mesh, 3, 5, 7, false, [&](float v, float u) {       // and short hair, which stays
        return Vertex(-0.14f * v, 0.1f - 0.2f * u, 2.16f - 0.15f * v, Head); });
    return mesh;
}

static C44Matrix About(const C3Vector& pivot, float pitch) {
    C44Matrix m;
    m.Identity();
    m.a0 = cosf(pitch); m.a2 = -sinf(pitch);
    m.c0 = sinf(pitch); m.c2 = cosf(pitch);
    return Translation(-pivot.x, -pivot.y, -pivot.z) * m * Translation(pivot.x, pivot.y, pivot.z);
}

// Legs that stride with the phase, a trunk that leans.
static std::vector<C44Matrix> Stride(const Body& body, float phase, float swing, float lean) {
    std::vector<C44Matrix> pose(BoneCount);
    auto pivot = [&](int b) { return body.data->m_bones[b].m_pivot; };
    pose[Root].Identity();
    pose[Hips].Identity();
    pose[Chest] = About(pivot(Chest), lean);
    pose[Head] = About(pivot(Head), -0.5f * lean) * pose[Chest];
    const float s = swing * sinf(phase);
    pose[LeftThigh] = About(pivot(LeftThigh), s);
    pose[RightThigh] = About(pivot(RightThigh), -s);
    pose[LeftShin] = About(pivot(LeftShin), 0.6f * swing) * pose[LeftThigh];
    pose[RightShin] = About(pivot(RightShin), 0.6f * swing) * pose[RightThigh];
    return pose;
}

static void Wear(Puppet& puppet, bool robe) {
    for (uint32_t i = 0; i < puppet.body->sections; i++) {
        const uint32_t id = puppet.body->skin->m_skinSections[i].m_skinSectionId;
        puppet.visible[i] = id == 0 || id == 1502 || id == 2 || (robe ? id == 1302 : id == 1301 || id == 1202);
    }
}

struct Outcome { float most[4], average[4], worstStretch, deepest, trail[4], fold; };

// How much sharper than the animated one the strands bend (degrees), wherever two more spots lie on the way to the root.
static void Folds(const CM2Cloth& cloth, uint32_t kind, std::vector<float>& folds) {
    const CM2Cloth::Moving& moving = cloth.m_moving[kind];
    if (!moving.piece) return;
    for (size_t n = 0; n < moving.shown.size(); n++) {
        const uint32_t up = moving.piece->nodes[n].up, root = moving.piece->nodes[up].up;
        if (up == n || root == up) continue;
        auto angle = [&](const std::vector<C3Vector>& at) {
            const C3Vector a = Sub(at[n], at[up]), b = Sub(at[up], at[root]);
            return acosf(std::min(1.0f, std::max(-1.0f, Dot(a, b) / std::max(1e-9f, Length(a) * Length(b))))) * 57.29578f;
        };
        folds.push_back(std::max(0.0f, angle(moving.shown) - angle(moving.target)));
    }
}

static float Percentile(std::vector<float>& values, float part) {
    if (values.empty()) return 0.0f;
    const size_t at = std::min(values.size() - 1, size_t(part * values.size()));
    std::nth_element(values.begin(), values.begin() + at, values.end());
    return values[at];
}

struct Ride {
    const char* name;
    float seconds, frame, speed, turn, strength;
    C3Vector wind;
    float teleportAt, hitchAt, jumpAt;
    bool robe;
    int cameraSpin;
};

static Outcome Go(Body& body, const Ride& ride) {
    run = ride.name;
    Puppet puppet(body);
    Wear(puppet, ride.robe);
    puppet.cloth = new CM2Cloth(puppet.model);
    C3Vector at(-8913.0f, 612.0f, 96.0f);          // far out, where a float has a millimetre left
    float facing = 0.3f, phase = 0.0f, time = 0.0f, jump = -1.0f;
    Outcome out{};
    uint32_t frames = 0;
    std::vector<C3Vector> shown, animated;
    std::vector<std::vector<C3Vector>> last(4);
    std::vector<float> folds;
    while (time < ride.seconds) {
        float dt = ride.frame;
        if (ride.hitchAt > 0.0f && time < ride.hitchAt && time + dt >= ride.hitchAt) dt = 0.2f;
        if (ride.teleportAt > 0.0f && time < ride.teleportAt && time + dt >= ride.teleportAt) at = C3Vector(at.x + 500.0f, at.y - 300.0f, at.z + 40.0f);
        time += dt;
        facing += ride.turn * dt;
        at.x += cosf(facing) * ride.speed * dt;
        at.y += sinf(facing) * ride.speed * dt;
        phase += dt * 9.0f;
        float up = 0.0f;
        if (ride.jumpAt > 0.0f && time >= ride.jumpAt) {
            jump = time - ride.jumpAt;
            up = std::max(0.0f, 7.955f * jump - 0.5f * 19.29f * jump * jump);
        }
        puppet.Look(C3Vector(at.x - 6.0f, at.y + 2.0f, at.z + 3.0f), 0.4f + ride.cameraSpin * time, 0.2f);
        M2ClothParams params;
        params.strength = ride.strength;
        params.dt = dt;
        params.wind = ride.wind;
        params.grounded = up == 0.0f;
        puppet.Frame(Stride(body, phase, ride.speed > 0.0f ? 0.7f : 0.0f, ride.speed > 0.0f ? 0.15f : 0.0f), C3Vector(at.x, at.y, at.z + up), facing, params);
        frames++;
        for (uint32_t kind = 0; kind < 4; kind++) {
            const CM2Cloth::Moving& cloth = puppet.cloth->m_moving[kind];
            if (!cloth.piece) continue;
            uint32_t nodes;
            float most, average;
            puppet.cloth->Describe(kind, nodes, most, average);
            out.most[kind] = std::max(out.most[kind], most);
            out.average[kind] += average;
            for (const M2ClothRig::Link& link : cloth.piece->links) {
                if (link.bend) continue;
                const float rest = Length(Sub(cloth.target[link.a], cloth.target[link.b])), now = Length(Sub(cloth.shown[link.a], cloth.shown[link.b]));
                if (rest > 0.05f) out.worstStretch = std::max(out.worstStretch, now / rest);
            }
            for (size_t n = 0; n < cloth.shown.size(); n++) {
                CHECK(Fine(cloth.shown[n].x) && Fine(cloth.shown[n].y) && Fine(cloth.shown[n].z));
                out.deepest = std::max(out.deepest, -Dot(Sub(cloth.shown[n], cloth.target[n]), cloth.normal[n]));
                // Behind its place, seen from where the character looks.
                out.trail[kind] += -(cosf(facing) * (cloth.shown[n].x - cloth.target[n].x) + sinf(facing) * (cloth.shown[n].y - cloth.target[n].y)) / cloth.shown.size();
            }
        }
        Folds(*puppet.cloth, M2ClothRig::Hair, folds);
        for (const C44Matrix& m : puppet.matrices) if (!Fine(m.a0) || !Fine(m.b1) || !Fine(m.c2) || !Fine(m.d0) || !Fine(m.d1) || !Fine(m.d2)) { CHECK(!"a broken matrix"); break; }
    }
    for (uint32_t kind = 0; kind < 4; kind++) { out.average[kind] /= frames; out.trail[kind] /= frames; }
    out.fold = Percentile(folds, 0.99f);
    std::printf("%-34s cape %.3f/%.3f skirt %.3f/%.3f tabard %.3f/%.3f hair %.3f/%.3f  stretch %.2f  into the body %.3f  hair folds %.0f\n", ride.name, out.average[0], out.most[0],
        out.average[1], out.most[1], out.average[2], out.most[2], out.average[3], out.most[3], out.worstStretch, out.deepest, out.fold);
    return out;
}

static void SelfTest() {
    run = "rig";
    Body body = MakeBody(MadeUp());
    CHECK(body.rig != nullptr);
    if (!body.rig) return;
    CheckRig(body);
    std::map<uint32_t, size_t> nodes;
    for (const M2ClothRig::Piece& piece : body.rig->m_pieces) nodes[piece.geoset] = piece.nodes.size();
    CHECK(nodes.count(1502) && nodes.count(1302) && nodes.count(1202) && nodes.count(2));
    CHECK(!nodes.count(3));             // short hair does not swing
    CHECK(!nodes.count(1301) && !nodes.count(0));
    CHECK(body.rig->m_limbs.size() >= 2);
    std::printf("made-up character: %zu pieces, %u slots, %zu legs, built in %.2f ms\n", body.rig->m_pieces.size(), body.rig->SlotCount(), body.rig->m_limbs.size(), body.buildMs);

    {
        // At rest the copy is the original: same vertices, same place.
        run = "rest is the animation";
        Puppet puppet(body);
        Wear(puppet, true);
        puppet.Look(C3Vector(-10.0f, 3.0f, 2.0f), 0.5f, 0.3f);
        puppet.cloth = new CM2Cloth(puppet.model);
        M2ClothParams params;
        params.dt = 0.016f;
        puppet.Frame(Stride(body, 1.0f, 0.7f, 0.2f), C3Vector(5.0f, 6.0f, 7.0f), 1.0f, params);
        float worst = 0.0f;
        std::vector<C3Vector> a, b;
        for (const M2ClothRig::Piece& piece : body.rig->m_pieces) {
            for (size_t i = 0; i < piece.sections.size(); i++) {
                const bool worn = piece.geoset == 1502 || piece.geoset == 1302 || piece.geoset == 2;
                CHECK(puppet.visible[piece.sections[i]] == 0 && puppet.visible[piece.copies[i]] == (worn ? 1u : 0u));
                if (!worn) continue;
                puppet.Skin(piece.sections[i], a);
                puppet.Skin(piece.copies[i], b);
                for (size_t v = 0; v < a.size(); v++) worst = std::max(worst, Length(Sub(a[v], b[v])));
            }
        }
        std::printf("at rest the swinging copies are within %.4f yd of the animated originals\n", worst);
        CHECK(worst < 0.03f);
        // And off is off: the originals are back, exactly as they were.
        puppet.cloth->Restore();
        for (uint32_t i = 0; i < puppet.visible.size(); i++) {
            const uint32_t id = body.skin->m_skinSections[i].m_skinSectionId;
            CHECK(puppet.visible[i] == (id == 0 || id == 1502 || id == 2 || id == 1302 ? 1u : 0u));
        }
    }

    const C3Vector calm;
    Outcome still = Go(body, {"standing", 6.0f, 1 / 60.0f, 0.0f, 0.0f, 1.0f, calm, 0, 0, 0, true, 0});
    for (int k = 0; k < 4; k++) CHECK(still.most[k] < 0.05f);
    Outcome running = Go(body, {"running, full", 6.0f, 1 / 60.0f, 7.0f, 0.0f, 1.0f, calm, 0, 0, 0, true, 0});
    Outcome half = Go(body, {"running, medium", 6.0f, 1 / 60.0f, 7.0f, 0.0f, 0.5f, calm, 0, 0, 0, true, 0});
    Outcome slight = Go(body, {"running, slight", 6.0f, 1 / 60.0f, 7.0f, 0.0f, 0.1f, calm, 0, 0, 0, true, 0});
    CHECK(running.trail[0] > 0.1f && running.trail[3] > 0.02f);
    CHECK(running.average[0] > half.average[0] && half.average[0] > slight.average[0]);
    Outcome tabard = Go(body, {"running, tabard", 6.0f, 1 / 60.0f, 7.0f, 0.0f, 1.0f, calm, 0, 0, 0, false, 0});
    CHECK(tabard.average[2] > 0.0f);
    std::vector<Outcome> hard;
    hard.push_back(Go(body, {"turning on the spot", 4.0f, 1 / 60.0f, 0.0f, 3.14f, 1.0f, calm, 0, 0, 0, true, 0}));
    CHECK(hard.back().average[0] > 0.02f);
    hard.push_back(Go(body, {"running in circles", 4.0f, 1 / 60.0f, 7.0f, 3.14f, 1.0f, calm, 0, 0, 0, true, 0}));
    hard.push_back(Go(body, {"jumping", 3.0f, 1 / 60.0f, 7.0f, 0.0f, 1.0f, calm, 0, 0, 1.0f, true, 0}));
    hard.push_back(Go(body, {"galloping at 28 yd/s", 4.0f, 1 / 60.0f, 28.0f, 0.5f, 1.0f, calm, 0, 0, 0, true, 0}));
    hard.push_back(Go(body, {"10 frames a second", 6.0f, 0.1f, 7.0f, 1.5f, 1.0f, calm, 0, 0, 2.0f, true, 0}));
    hard.push_back(Go(body, {"300 frames a second", 4.0f, 1 / 300.0f, 7.0f, 1.5f, 1.0f, calm, 0, 0, 2.0f, true, 0}));
    hard.push_back(Go(body, {"a hitch", 4.0f, 1 / 60.0f, 7.0f, 1.5f, 1.0f, calm, 0, 2.0f, 0, true, 0}));
    hard.push_back(Go(body, {"a teleport", 4.0f, 1 / 60.0f, 7.0f, 0.0f, 1.0f, calm, 2.0f, 0, 0, true, 0}));
    hard.push_back(Go(body, {"a storm", 6.0f, 1 / 60.0f, 0.0f, 0.0f, 1.0f, C3Vector(-6.0f, -6.0f, 0.0f), 0, 0, 0, true, 0}));
    CHECK(hard.back().average[0] > 0.02f);
    hard.push_back(running);
    for (const Outcome& outcome : hard) {
        CHECK(outcome.worstStretch < 1.5f);
        CHECK(outcome.deepest < 0.06f);
        CHECK(outcome.fold < 25.0f);          // hair curves, it has no creases
        for (float most : outcome.most) CHECK(most < 1.6f);
    }

    // The camera is no part of it: whirling it around changes nothing.
    Outcome a = Go(body, {"a still camera", 3.0f, 1 / 60.0f, 7.0f, 1.0f, 1.0f, calm, 0, 0, 0, true, 0});
    Outcome b = Go(body, {"a whirling camera", 3.0f, 1 / 60.0f, 7.0f, 1.0f, 1.0f, calm, 0, 0, 0, true, 9});
    for (int k = 0; k < 4; k++) CHECK(fabsf(a.average[k] - b.average[k]) < 0.01f);

    // The same second at 40 and at 160 frames looks much the same.
    Outcome slow = Go(body, {"40 frames a second", 5.0f, 1 / 40.0f, 7.0f, 0.0f, 1.0f, calm, 0, 0, 0, true, 0});
    Outcome fast = Go(body, {"160 frames a second", 5.0f, 1 / 160.0f, 7.0f, 0.0f, 1.0f, calm, 0, 0, 0, true, 0});
    for (int k = 0; k < 4; k++) CHECK(fabsf(slow.average[k] - fast.average[k]) < 0.25f * std::max(0.08f, slow.average[k]));

    CM2Cloth::s_measure = true;
    CM2Cloth::s_nanoseconds = 0;
    CM2Cloth::s_runs = 0;
    Go(body, {"cost at 60 frames a second", 20.0f, 1 / 60.0f, 7.0f, 1.0f, 1.0f, calm, 0, 0, 0, true, 0});
    std::printf("cost: %.1f us a character and frame (cape, robe and hair, %u nodes)\n", CM2Cloth::s_nanoseconds / 1000.0 / CM2Cloth::s_runs, body.rig->SlotCount() - body.rig->m_slots[2]);
    CM2Cloth::s_measure = false;
}

// ----------------------------------------------------------------------------------------------------- real models

static std::vector<uint8_t> ReadFile(const char* name) {
    std::vector<uint8_t> bytes;
    if (FILE* file = std::fopen(name, "rb")) {
        std::fseek(file, 0, SEEK_END);
        bytes.resize(std::ftell(file));
        std::fseek(file, 0, SEEK_SET);
        bytes.resize(std::fread(bytes.data(), 1, bytes.size(), file));
        std::fclose(file);
    }
    return bytes;
}

template <class T>
static void Take(const std::vector<uint8_t>& file, const M2Array<T>& array, std::vector<T>& out) {
    if (size_t(array.m_offset) + sizeof(T) * array.m_count <= file.size()) {
        const T* from = reinterpret_cast<const T*>(file.data() + array.m_offset);
        out.assign(from, from + array.m_count);
    }
}

static bool ReadModel(const char* model, const char* skin, Mesh& mesh) {
    const std::vector<uint8_t> m = ReadFile(model), s = ReadFile(skin);
    if (m.size() < sizeof(M2Data) || s.size() < sizeof(M2SkinProfile)) return false;
    const M2Data& data = *reinterpret_cast<const M2Data*>(m.data());
    const M2SkinProfile& profile = *reinterpret_cast<const M2SkinProfile*>(s.data());
    Take(m, data.m_bones, mesh.bones);
    Take(m, data.m_boneIndicesById, mesh.boneById);
    Take(m, data.m_vertices, mesh.vertices);
    Take(m, data.m_boneCombos, mesh.combos);
    Take(s, profile.m_vertices, mesh.skinVertices);
    Take(s, profile.m_indices, mesh.skinIndices);
    Take(s, profile.m_bones, mesh.skinBones);
    Take(s, profile.m_skinSections, mesh.sections);
    Take(s, profile.m_batches, mesh.batches);
    return !mesh.vertices.empty() && !mesh.sections.empty();
}

static void Models(int count, char** files) {
    double slowest = 0.0;
    for (int i = 0; i + 1 < count; i += 2) {
        run = files[i];
        Mesh mesh;
        const std::string name = run.substr(run.find_last_of("/\\") + 1);
        if (!ReadModel(files[i], files[i + 1], mesh)) { std::printf("%s: not readable\n", name.c_str()); failures++; continue; }
        Body body = MakeBody(mesh);
        slowest = std::max(slowest, body.buildMs);
        CHECK(body.rig != nullptr);
        if (!body.rig) continue;
        CheckRig(body);
        uint32_t pieces[4] = {}, most[4] = {};
        for (const M2ClothRig::Piece& piece : body.rig->m_pieces) {
            pieces[piece.kind]++;
            most[piece.kind] = std::max(most[piece.kind], uint32_t(piece.nodes.size()));
        }
        CHECK(pieces[0] > 0);
        const size_t added = (body.data->m_vertices.m_count - body.vertices) * (sizeof(M2Vertex) + 6) + 2 * (body.skin->m_indices.m_count - body.indices);
        std::printf("%-32s %5.1f ms  +%4zu KB  legs %zu ", name.c_str(), body.buildMs, added / 1024, body.rig->m_limbs.size());
        for (int k = 0; k < 4; k++) std::printf(" %s %u (%u)", kKinds[k], pieces[k], most[k]);
        std::printf("  hair:");
        for (const M2ClothRig::Piece& piece : body.rig->m_pieces) if (piece.kind == M2ClothRig::Hair) std::printf(" %u", piece.geoset);
        std::printf("\n");
        delete body.rig;
    }
    std::printf("slowest rig: %.1f ms\n", slowest);
}

// ------------------------------------------------------------------------------------------------------- the preview

// poses: u32 clips, bones; per clip u32 id, frames (60 a second); then the matrices, 16 floats a bone and frame.
struct Clip { uint32_t id, frames; const float* at; };

struct Leg { uint32_t clip; float seconds, speed, turn; bool jump; };

// How far the copies are from the originals, by kind, while a clip plays and nothing moves the cloth.
static void RestError(Body& body, const Clip& clip, uint32_t bones, const std::set<uint32_t>& look, float out[4][2]) {
    Puppet puppet(body);
    for (uint32_t i = 0; i < body.sections; i++) puppet.visible[i] = look.count(body.skin->m_skinSections[i].m_skinSectionId);
    puppet.cloth = new CM2Cloth(puppet.model);
    puppet.cloth->Fade(0.0f);
    puppet.Look(C3Vector(-6.0f, 0.0f, 2.0f), 0.3f, 0.1f);
    std::vector<C44Matrix> pose(bones);
    std::vector<float> off[4];
    std::vector<C3Vector> a, b;
    for (uint32_t f = 0; f < clip.frames; f += 5) {
        std::memcpy(static_cast<void*>(pose.data()), clip.at + size_t(16) * bones * f, size_t(64) * bones);
        M2ClothParams params;
        params.dt = 1 / 60.0f;
        puppet.Frame(pose, C3Vector(), 0.0f, params);
        for (const M2ClothRig::Piece& piece : body.rig->m_pieces) {
            if (!puppet.visible[piece.copies[0]]) continue;
            for (size_t i = 0; i < piece.sections.size(); i++) {
                puppet.Skin(piece.sections[i], a);
                puppet.Skin(piece.copies[i], b);
                for (size_t v = 0; v < a.size(); v++) off[piece.kind].push_back(Length(Sub(a[v], b[v])));
            }
        }
    }
    for (int k = 0; k < 4; k++) {
        std::sort(off[k].begin(), off[k].end());
        out[k][0] = off[k].empty() ? 0.0f : off[k][off[k].size() * 95 / 100];
        out[k][1] = off[k].empty() ? 0.0f : off[k].back();
    }
}

static int Preview(int count, char** arg) {
    Mesh mesh;
    if (count < 9 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    Body body = MakeBody(mesh);
    if (!body.rig) return 3;
    const std::vector<uint8_t> poses = ReadFile(arg[2]);
    FILE* out = std::fopen(arg[3], "wb");
    const int width = std::atoi(arg[4]), height = std::atoi(arg[5]);
    std::set<uint32_t> look;
    for (char* part = std::strtok(arg[6], ","); part; part = std::strtok(nullptr, ",")) look.insert(std::atoi(part));
    const float camera = std::atof(arg[7]) * 0.0174533f;
    std::vector<float> strengths;
    for (int i = 8; i < count; i++) strengths.push_back(float(std::atof(arg[i])));

    const uint32_t* head = reinterpret_cast<const uint32_t*>(poses.data());
    const uint32_t bones = head[1];
    std::map<uint32_t, Clip> clips;
    const float* at = reinterpret_cast<const float*>(head + 2 + 2 * head[0]);
    for (uint32_t i = 0; i < head[0]; i++) {
        clips[head[2 + 2 * i]] = {head[2 + 2 * i], head[3 + 2 * i], at};
        at += size_t(16) * bones * head[3 + 2 * i];
    }
    for (uint32_t id : {5u, 38u}) {
        float off[4][2];
        RestError(body, clips[id], bones, look, off);
        std::printf("animation %u, unmoved copies against the originals, 95th percentile / worst (yd):", id);
        for (int k = 0; k < 4; k++) std::printf(" %s %.3f/%.3f", kKinds[k], off[k][0], off[k][1]);
        std::printf("\n");
    }
    const float pi = 3.14159265f;
    const Leg legs[] = {{0, 0.7f, 0, 0, false}, {5, 1.4f, 7, 0, false}, {5, 1.0f, 7, pi, false}, {5, 0.6f, 7, 0, false}, {38, 0.825f, 7, 0, true},
        {5, 0.6f, 7, 0, false}, {5, 0.5f, 7, -2 * pi, false}, {0, 1.3f, 0, 0, false}};

    std::vector<std::vector<float>> folds(strengths.size() * 4);
    std::vector<Puppet*> puppets;
    for (float strength : strengths) {
        Puppet* puppet = new Puppet(body);
        for (uint32_t i = 0; i < body.sections; i++) puppet->visible[i] = look.count(body.skin->m_skinSections[i].m_skinSectionId);
        if (strength > 0.0f) puppet->cloth = new CM2Cloth(puppet->model);
        puppets.push_back(puppet);
    }
    const float tall = body.data->m_bones[body.data->m_boneIndicesById[6]].m_pivot.z * 1.3f;
    const float zoom = height / (tall * 1.32f);
    std::vector<uint8_t> image(size_t(width) * strengths.size() * height * 3);
    std::vector<float> depth(size_t(width) * height);
    std::vector<C44Matrix> pose(bones), before(bones);
    C3Vector place(100.0f, 200.0f, 30.0f);
    float facing = 0.0f, clipTime = 0.0f, blend = 1.0f, jump = 0.0f;
    uint32_t clip = 0, frame = 0;
    std::vector<C44Matrix> last(bones);
    for (const Leg& leg : legs) {
        if (leg.clip != clip) { before = last; blend = 0.0f; clipTime = 0.0f; clip = leg.clip; }
        jump = 0.0f;
        for (float t = 0.0f; t < leg.seconds; t += 1 / 60.0f, frame++) {
            clipTime += 1 / 60.0f;
            blend = std::min(1.0f, blend + 1 / 9.0f);
            facing += leg.turn / 60.0f;
            place.x += cosf(facing) * leg.speed / 60.0f;
            place.y += sinf(facing) * leg.speed / 60.0f;
            jump = leg.jump ? jump + 1 / 60.0f : 0.0f;
            const float up = leg.jump ? std::max(0.0f, 7.955f * jump - 0.5f * 19.29f * jump * jump) : 0.0f;
            const Clip& now = clips[clip];
            const uint32_t f = clip == 38 ? std::min(uint32_t(clipTime * 60), now.frames - 1) : uint32_t(clipTime * 60) % now.frames;
            for (uint32_t b = 0; b < bones; b++) {
                std::memcpy(&pose[b].a0, now.at + size_t(16) * (size_t(bones) * f + b), 64);
                for (int k = 0; k < 16; k++) (&pose[b].a0)[k] = (&before[b].a0)[k] * (1 - blend) + (&pose[b].a0)[k] * blend;
            }
            last = pose;
            const bool draw = frame % 3 == 0;
            for (size_t p = 0; p < puppets.size(); p++) {
                Puppet& puppet = *puppets[p];
                puppet.Look(C3Vector(place.x - 6.0f, place.y, place.z + 2.0f), 0.1f * frame, 0.1f);
                M2ClothParams params;
                params.strength = strengths[p];
                params.dt = 1 / 60.0f;
                params.wind = C3Vector(1.2f, 1.2f, 0.0f);
                params.grounded = up == 0.0f;
                puppet.Frame(pose, C3Vector(place.x, place.y, place.z + up), facing, params);
                for (uint32_t k = 0; puppet.cloth && k < 4; k++) Folds(*puppet.cloth, k, folds[p * 4 + k]);
                if (!draw) continue;
                std::fill(depth.begin(), depth.end(), -1.0e9f);
                const size_t stride = width * strengths.size() * 3;
                // The camera turns with the character, half a second late, so that a turn is seen.
                const float side = facing + camera;
                const C3Vector right(-sinf(side), cosf(side), 0.0f), to(cosf(side), sinf(side), 0.0f);
                const float floorY = height * 0.93f + up * 0.0f * zoom;
                for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
                    uint8_t* pixel = &image[y * stride + (p * width + x) * 3];
                    pixel[0] = 46; pixel[1] = 52; pixel[2] = 62;
                    if (y > floorY) { pixel[0] = 58; pixel[1] = 66; pixel[2] = 52; }
                    if (x == 0) pixel[0] = pixel[1] = pixel[2] = 20;
                }
                std::vector<C3Vector> skinned;
                for (uint32_t s = 0; s < body.skin->m_skinSections.m_count; s++) {
                    if (!puppet.visible[s]) continue;
                    const M2SkinSection& section = body.skin->m_skinSections[s];
                    puppet.Skin(s, skinned);
                    const uint32_t id = section.m_skinSectionId & 0xFFFF;
                    float colour[3] = {205, 165, 140};
                    if (id >= 1500) { colour[0] = 190; colour[1] = 45; colour[2] = 45; }
                    else if (id >= 1302 && id < 1400) { colour[0] = 70; colour[1] = 90; colour[2] = 190; }
                    else if (id >= 1200 && id < 1300) { colour[0] = 220; colour[1] = 190; colour[2] = 60; }
                    else if (id > 0 && id < 100) { colour[0] = 200; colour[1] = 130; colour[2] = 50; }
                    else if (id >= 400 && id < 600) { colour[0] = 110; colour[1] = 80; colour[2] = 60; }
                    for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                        C3Vector v[3];
                        float sx[3], sy[3], sz[3];
                        for (int k = 0; k < 3; k++) {
                            v[k] = skinned[body.skin->m_indices[section.IndexStart() + i + k] - section.m_vertexStart];
                            sx[k] = width * 0.5f + Dot(v[k], right) * zoom;
                            sy[k] = height * 0.93f - (v[k].z + up * 0.35f) * zoom;
                            sz[k] = Dot(v[k], to);
                        }
                        C3Vector n = Cross(Sub(v[1], v[0]), Sub(v[2], v[0]));
                        const float length = Length(n);
                        if (length < 1e-9f) continue;
                        const float light = 0.35f + 0.65f * fabsf((n.x * (to.x * 0.7f + right.x * 0.4f) + n.y * (to.y * 0.7f + right.y * 0.4f) + n.z * 0.6f) / length);
                        const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
                        if (fabsf(area) < 1e-6f) continue;
                        const int x0 = std::max(1, int(std::min({sx[0], sx[1], sx[2]}))), x1 = std::min(width - 1, int(std::max({sx[0], sx[1], sx[2]})) + 1);
                        const int y0 = std::max(0, int(std::min({sy[0], sy[1], sy[2]}))), y1 = std::min(height - 1, int(std::max({sy[0], sy[1], sy[2]})) + 1);
                        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                            const float px = x + 0.5f, py = y + 0.5f;
                            const float a = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                            const float b = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                            const float c = 1 - a - b;
                            if (a < 0 || b < 0 || c < 0) continue;
                            const float z = a * sz[0] + b * sz[1] + c * sz[2];
                            if (z <= depth[y * width + x]) continue;
                            depth[y * width + x] = z;
                            uint8_t* pixel = &image[y * stride + (p * width + x) * 3];
                            for (int k = 0; k < 3; k++) pixel[k] = uint8_t(std::min(255.0f, colour[k] * light));
                        }
                    }
                }
            }
            if (draw) std::fwrite(image.data(), 1, image.size(), out);
        }
    }
    std::fclose(out);
    for (size_t p = 0; p < strengths.size(); p++) for (int k = 0; k < 4; k++) if (!folds[p * 4 + k].empty())
        std::printf("strength %.2f: %s bends sharper than animated by at most %.0f degrees half the time, %.0f in 95 of 100, %.0f in 99\n", strengths[p], kKinds[k],
            Percentile(folds[p * 4 + k], 0.5f), Percentile(folds[p * 4 + k], 0.95f), Percentile(folds[p * 4 + k], 0.99f));
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "preview")) return Preview(argc - 2, argv + 2);
    if (argc > 1 && !std::strcmp(argv[1], "models")) Models(argc - 2, argv + 2);
    else SelfTest();
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
