// Claude SOFT: the body shape sliders (M2SoftRig, CM2Soft) without the client. test_body_shape.py builds and runs this.
//   test_body_shape models <a.M2> <a00.skin> <name in the game> ...    the parts of real character models: found where they
//                       should be, nothing changed at 0, sound mesh, and the motion's own checks
//   test_body_shape hair <model> <skin> <name> [poses]     what hangs in front of a chest (hair, horns, a cape's clasp): how
//                       much of it the grown chest swallows that the stock one does not, still and running, loose and not
//   test_body_shape picture <model> <skin> <name> <out> <width> <height> <geosets>    at 0, half and full, two views
#define main cloth_main
#include "test_cloth.cpp"
#undef main
#include <array>
#include <map>

struct Soft { Body body; Mesh before; uint32_t changed = 0, squeezed = 0; float strayed = -1.0f; };     // strayed: how far anything but hair was moved, or hair too far

// The poses the client goes by, from the model's file as the client lays it out: every array found from where it is itself.
static std::vector<std::vector<C44Matrix>> PosesOf(const char* model) {
    std::vector<uint8_t> file = ReadFile(model);
    M2Data& data = *reinterpret_cast<M2Data*>(file.data());
    const uint8_t* base = file.data();
    data.m_sequences.Relocate(base);
    data.m_bones.Relocate(base);
    auto lists = [&](auto& array, uint16_t loop) {
        array.Relocate(base);
        for (uint32_t i = 0; i < array.m_count; i++) if (loop != 0xFFFF || (data.m_sequences[i].m_flags & 0x20)) array[i].Relocate(base);
    };
    auto track = [&](auto& one) { lists(one.m_sequenceTimes, one.m_loopIndex); lists(one.m_sequenceKeys, one.m_loopIndex); };
    for (uint32_t b = 0; b < data.m_bones.m_count; b++) {
        M2CompBone& bone = data.m_bones[b];
        track(bone.m_translationTrack); track(bone.m_rotationTrack); track(bone.m_scaleTrack);
    }
    return M2SoftRig::Poses(data);
}

static double drapeMs = 0.0;       // the slowest

static Soft MakeSoft(const Mesh& source, const char* name, const char* model, bool drape = true) {
    Soft soft;
    soft.before = source;
    Mesh mesh = source;
    Body& body = soft.body;
    Lay(body, mesh);
    body.vertices = uint32_t(mesh.vertices.size());
    body.sections = uint32_t(mesh.sections.size());
    body.indices = uint32_t(mesh.skinIndices.size());
    M2ClothMesh more;
    M2SoftRig rig;
    if (rig.Find(M2SoftRig::KindOf(name), *body.data, *body.skin)) {
        const auto poses = PosesOf(model);
        const auto begin = std::chrono::steady_clock::now();
        if (drape) {
            rig.Settle(*body.data, *body.skin, poses);
            // Only hair is laid on the chest; from here on that is the model as it is.
            std::vector<uint8_t> hair(mesh.vertices.size(), 0);
            for (const M2SkinSection& section : mesh.sections) if (section.m_skinSectionId > 0 && section.m_skinSectionId < 100)
                for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) hair[mesh.skinVertices[j]] = 1;
            for (size_t v = 0; v < mesh.vertices.size(); v++) {
                const C3Vector& now = body.data->m_vertices[uint32_t(v)].m_position;
                const float moved = Length(Sub(now, source.vertices[v].m_position));
                soft.strayed = std::max(soft.strayed, hair[v] ? moved - 0.15f * rig.m_size : moved);
                mesh.vertices[v].m_position = soft.before.vertices[v].m_position = now;
            }
            rig.Drape(*body.data, *body.skin, poses);
        }
        drapeMs = std::max(drapeMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    body.rig = M2ClothRig::Build(*body.data, *body.skin, more, &rig);
    if (!body.rig) return soft;
    M2SoftEdits edits;
    body.rig->m_soft.Skin(*body.data, *body.skin, uint32_t(mesh.combos.size() + more.boneCombos.size()), edits);
    Append(mesh.vertices, more.vertices);
    Append(mesh.combos, more.boneCombos);
    Append(mesh.combos, edits.boneCombos);
    Append(mesh.skinVertices, more.skinVertices);
    Append(mesh.skinIndices, more.skinIndices);
    Append(mesh.skinBones, more.skinBones);
    Append(mesh.sections, more.sections);
    Append(mesh.batches, more.batches);
    for (const auto& e : edits.vertices) {
        soft.squeezed += source.vertices[e.index].m_weights.b[3] != 0;
        mesh.vertices[e.index].m_weights = e.weights;
        mesh.vertices[e.index].m_indices = e.bones;
    }
    soft.changed = uint32_t(edits.vertices.size());
    for (const auto& e : edits.corners) mesh.skinBones[e.index] = e.bones;
    for (const auto& e : edits.sections) {
        mesh.sections[e.index].m_boneComboIndex = e.comboIndex;
        mesh.sections[e.index].m_boneCount = e.boneCount;
        mesh.sections[e.index].m_boneInfluences = e.influences;
    }
    Lay(body, mesh);
    return soft;
}

// As the shaders do it: a plain sum over the influences. Also with the bones the vertices name themselves (clicks).
static C3Vector Place(const Body& body, const std::vector<C44Matrix>& m, uint32_t section, uint32_t j, bool named, C3Vector* normal = nullptr) {
    const M2Vertex& v = body.data->m_vertices[body.skin->m_vertices[j]];
    const M2SkinSection& s = body.skin->m_skinSections[section];
    C3Vector p, n;
    for (uint32_t k = 0; k < 4 && v.m_weights.b[k]; k++) {
        const C44Matrix& b = m[named ? v.m_indices.b[k] : body.data->m_boneCombos[s.m_boneComboIndex + body.skin->m_bones[j].b[k]]];
        const float w = v.m_weights.b[k] / 255.0f;
        const C3Vector q = Through(v.m_position, b);
        p = C3Vector(p.x + q.x * w, p.y + q.y * w, p.z + q.z * w);
        const C3Vector& a = v.m_normal;
        n = C3Vector(n.x + w * (a.x * b.a0 + a.y * b.b0 + a.z * b.c0), n.y + w * (a.x * b.a1 + a.y * b.b1 + a.z * b.c1), n.z + w * (a.x * b.a2 + a.y * b.b2 + a.z * b.c2));
    }
    if (normal) *normal = n;
    return p;
}

struct Doll : Puppet {
    CM2Soft soft;
    explicit Doll(Body& of, float size = 0.0f, float jiggle = 0.0f) : Puppet(of) {
        Set(size, jiggle);
        for (uint32_t i = 0; i < of.sections; i++) visible[i] = 0;
        for (C44Matrix& m : matrices) m = Yaw(0.0f);
    }
    void Set(float size, float jiggle) {
        model->m_bodyShape = size;
        M2SoftSettings::s_jiggle = jiggle;
    }
    void Step(const std::vector<C44Matrix>& pose, const C3Vector& at, float facing, uint32_t ms) {
        scene->m_time = ms;
        model->m_worldTransform = Yaw(facing) * Translation(at.x, at.y, at.z);
        model->m_matrixF4 = model->m_worldTransform * scene->m_view;
        for (size_t b = 0; b < pose.size(); b++) matrices[b] = pose[b] * model->m_matrixF4;
        soft.Apply(model, body->rig->m_soft, matrices.data(), model->m_matrixF4, scene->m_view, scene->m_viewInv);
    }
};


// Runs for 3 s and stops, at a frame rate: the farthest the part gets from its place while running on, when stopping, and
// what is left 3 s later. The place follows the clock, which counts whole milliseconds, as the game's does.
static void Shake(Body& body, float fps, float speed, float& smooth, float& most, float& rest, bool strides, float size = 1.0f) {
    Doll doll(body, size, 1.0f);
    doll.Look(C3Vector(-8919.0f, 614.0f, 99.0f), 0.4f, 0.2f);
    std::vector<C44Matrix> pose(body.data->m_bones.m_count);
    most = smooth = 0.0f;
    for (int f = 0; f < int(6 * fps); f++) {
        const uint32_t ms = uint32_t(1000.0 * f / fps);
        const float t = ms / 1000.0f, way = std::min(t, 3.0f);
        for (C44Matrix& m : pose) m = Translation(0.0f, 0.0f, strides ? 0.03f * fabsf(sinf(9.0f * way)) : 0.0f);
        doll.Step(pose, C3Vector(-8913.0f + speed * way, 612.0f, 96.0f), 0.0f, 1000 + ms);
        const float away = doll.soft.Away(0);
        CHECK(Fine(away));
        if (t < 2.9f) smooth = std::max(smooth, away); else most = std::max(most, away);
        rest = away;
    }
}

// How pointed the body is at its most pointed corner on the part: what is missing of a full turn around it, in degrees (0 = flat,
// a cube's corner = 90). Corners that share a place count as one, and only those that stick out count.
static float Pointed(const Body& body, const std::vector<C44Matrix>& m) {
    const M2SoftRig& rig = body.rig->m_soft;
    struct Corner { float angle = 0.0f; C3Vector rest, others, normal; };
    std::map<std::array<int, 3>, Corner> around;
    for (uint32_t s = 0; s < body.sections; s++) {
        const M2SkinSection& section = body.skin->m_skinSections[s];
        if (section.m_skinSectionId) continue;
        for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
            C3Vector rest[3], p[3];
            for (int k = 0; k < 3; k++) {
                const uint32_t j = body.skin->m_indices[section.IndexStart() + i + k];
                rest[k] = body.data->m_vertices[body.skin->m_vertices[j]].m_position;
                p[k] = Place(body, m, s, j, false);
            }
            for (int k = 0; k < 3; k++) {
                const C3Vector a = Sub(p[(k + 1) % 3], p[k]), b = Sub(p[(k + 2) % 3], p[k]);
                const float lengths = Length(a) * Length(b);
                if (lengths < 1e-12f) continue;
                auto& corner = around[{int(lroundf(rest[k].x * 5000)), int(lroundf(rest[k].y * 5000)), int(lroundf(rest[k].z * 5000))}];
                corner.angle += acosf(std::max(-1.0f, std::min(1.0f, Dot(a, b) / lengths)));
                corner.rest = rest[k];
                corner.others = C3Vector(corner.others.x + a.x + b.x, corner.others.y + a.y + b.y, corner.others.z + a.z + b.z);
                corner.normal = C3Vector(corner.normal.x + a.y * b.z - a.z * b.y, corner.normal.y + a.z * b.x - a.x * b.z, corner.normal.z + a.x * b.y - a.y * b.x);
            }
        }
    }
    float outward = 0.0f, most = 0.0f;      // which way the triangles are wound: the front of the body faces +x
    for (const auto& one : around) if (one.second.rest.x > rig.m_parts[0].middle.x) outward += one.second.normal.x;
    const float wound = outward < 0.0f ? -1.0f : 1.0f;
    for (const auto& one : around) {
        const C3Vector& p = one.second.rest;
        const M2SoftRig::Part& part = rig.m_parts[rig.m_count > 1 && p.y < 0.0f ? 1 : 0];
        const float x = (p.x - part.tip.x) / part.reach.x, y = (p.y - part.tip.y) / part.reach.y, z = (p.z - part.tip.z) / part.reach.z;
        const float missing = (6.2831853f - one.second.angle) * 57.29578f;
        if (x * x + y * y + z * z < 0.5f && Dot(one.second.others, one.second.normal) * wound < 0.0f && missing > most) most = missing;
    }
    return most;
}

// The body's front on its middle line, by height, at a size: how far forward it is without and with the part.
static std::vector<std::array<float, 3>> Profile(Body& body, const std::vector<C44Matrix>& pose) {
    const M2SoftRig& rig = body.rig->m_soft;
    const M2SoftRig::Part& part = rig.m_parts[0];
    std::vector<std::array<float, 3>> rows;
    for (int i = -24; i <= 24; i++) rows.push_back({part.tip.z + 0.01f * i, -9.0f, -9.0f});
    for (int size = 0; size < 2; size++) {
        Doll doll(body, float(size));
        doll.Look(C3Vector(), 0.0f, 0.0f);
        doll.Step(pose, C3Vector(), 0.0f, 1000);
        for (uint32_t s = 0; s < body.sections; s++) {
            const M2SkinSection& section = body.skin->m_skinSections[s];
            if (section.m_skinSectionId != 0 && section.m_skinSectionId != 1301 && section.m_skinSectionId != 1101) continue;
            for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                C3Vector p[3];
                float x[2], z[2];
                int found = 0;
                for (int k = 0; k < 3; k++) p[k] = Place(body, doll.matrices, s, body.skin->m_indices[section.IndexStart() + i + k], false);
                for (int k = 0; k < 3 && found < 2; k++) {
                    const C3Vector &a = p[k], &b = p[(k + 1) % 3];
                    if ((a.y >= 0.0f) == (b.y >= 0.0f)) continue;
                    const float at = a.y / (a.y - b.y);
                    x[found] = a.x + (b.x - a.x) * at; z[found++] = a.z + (b.z - a.z) * at;
                }
                if (found < 2) continue;
                for (auto& row : rows) if (row[0] >= std::min(z[0], z[1]) && row[0] <= std::max(z[0], z[1]) && z[0] != z[1])
                    row[1 + size] = std::max(row[1 + size], x[0] + (x[1] - x[0]) * (row[0] - z[0]) / (z[1] - z[0]));
            }
        }
    }
    return rows;
}

// What hangs in front of the chest, at 0 and at the full size through the same movement. Seen from the front of the chest,
// wherever the pose has taken it: a place on the hair that was before the body and is behind it now is swallowed.
struct Swallowed { float before = 0.0f, lost = 0.0f, deepest = 0.0f, worst = 0.0f;      // cm^2 a frame, cm^2, yd, cm^2 in the worst frame
    float shown[2] = {0.0f, 0.0f}, hidden[2] = {0.0f, 0.0f}; };      // seen from the front, at both sizes: hair before the chest and behind it, cm^2 a frame

struct Wearer : Doll {
    explicit Wearer(Body& of, float size, float jiggle, bool loose) : Doll(of, size, jiggle), size(size), jiggle(jiggle) {
        if (loose) cloth = new CM2Cloth(model);
    }
    void Move(const std::vector<C44Matrix>& pose, const C3Vector& at, float facing, uint32_t ms, float dt) {
        Look(C3Vector(at.x - 6.0f, at.y, at.z + 2.0f), 0.3f, 0.1f);
        Set(size, jiggle);
        Step(pose, at, facing, ms);
        if (!cloth) return;
        M2ClothParams params;
        params.strength = 0.5f;
        params.dt = dt;
        params.wind = C3Vector(1.2f, 1.2f, 0.0f);
        params.grounded = true;
        cloth->Prepare(params);
        cloth->Apply(matrices.data(), model->m_matrixF4, scene->m_view, scene->m_viewInv);
    }
    // View space -> the chest's bind pose.
    C44Matrix Chest() const {
        C44Matrix sum;
        for (int n = 0; n < 16; n++) {
            (&sum.a0)[n] = 0.0f;
            for (int i = 0; i < 2; i++) for (int k = 0; k < 4; k++) {
                const M2SoftRig::Part& part = body->rig->m_soft.m_parts[i];
                (&sum.a0)[n] += 0.5f * (&matrices[part.bone[k]].a0)[n] * part.weight[k];
            }
        }
        return sum.Inverse(sum.Determinant());
    }
    float size, jiggle;
};

struct Front {      // the foremost place of the chest, by y and z
    enum { Wide = 160, High = 160 };
    float low[2], x[Wide * High];
    static constexpr float kCell = 0.004f;
    Front(float y, float z) { low[0] = y - Wide * kCell / 2; low[1] = z - High * kCell / 2; std::fill(x, x + Wide * High, -9.0f); }
    void Add(const C3Vector* p) {
        const float area = (p[1].y - p[0].y) * (p[2].z - p[0].z) - (p[2].y - p[0].y) * (p[1].z - p[0].z);
        if (fabsf(area) < 1e-10f) return;
        const int y0 = int(floorf((std::min({p[0].y, p[1].y, p[2].y}) - low[0]) / kCell)), y1 = int((std::max({p[0].y, p[1].y, p[2].y}) - low[0]) / kCell);
        const int z0 = int(floorf((std::min({p[0].z, p[1].z, p[2].z}) - low[1]) / kCell)), z1 = int((std::max({p[0].z, p[1].z, p[2].z}) - low[1]) / kCell);
        for (int i = std::max(0, z0); i <= std::min(High - 1, z1); i++) for (int k = std::max(0, y0); k <= std::min(Wide - 1, y1); k++) {
            const float y = low[0] + (k + 0.5f) * kCell, z = low[1] + (i + 0.5f) * kCell;
            const float a = ((p[1].y - y) * (p[2].z - z) - (p[2].y - y) * (p[1].z - z)) / area, b = ((p[2].y - y) * (p[0].z - z) - (p[0].y - y) * (p[2].z - z)) / area;
            if (a < -0.001f || b < -0.001f || a + b > 1.001f) continue;
            x[i * Wide + k] = std::max(x[i * Wide + k], a * p[0].x + b * p[1].x + (1 - a - b) * p[2].x);
        }
    }
    float At(const C3Vector& p) const {
        const int k = int(floorf((p.y - low[0]) / kCell)), i = int(floorf((p.z - low[1]) / kCell));
        return k < 0 || i < 0 || k >= Wide || i >= High ? -9.0f : x[i * Wide + k];
    }
};

static bool Hangs(uint32_t geoset) { return (geoset > 0 && geoset < 400) || (geoset > 1501 && geoset < 1600); }

// With a rate: that many frames a second, standing for the first half second, at the speed from there on, still again after a
// whole second. What counts is all from the first step.
static std::map<uint32_t, Swallowed> HairThrough(Body& body, const std::vector<std::vector<C44Matrix>>& poses, float speed, bool loose, float jiggle, int every, int rate = 0) {
    std::map<uint32_t, Swallowed> found;
    std::set<uint32_t> looks;
    for (uint32_t s = 0; s < body.sections; s++) if (Hangs(body.skin->m_skinSections[s].m_skinSectionId)) looks.insert(body.skin->m_skinSections[s].m_skinSectionId);
    const M2SoftRig& rig = body.rig->m_soft;
    // The skin that grows, and what it grows out of.
    std::vector<std::array<uint32_t, 4>> chest;
    for (uint32_t s = 0; s < body.sections; s++) {
        const M2SkinSection& section = body.skin->m_skinSections[s];
        if (section.m_skinSectionId) continue;
        for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
            std::array<uint32_t, 4> face{s, body.skin->m_indices[section.IndexStart() + i], body.skin->m_indices[section.IndexStart() + i + 1], body.skin->m_indices[section.IndexStart() + i + 2]};
            bool grows = false;
            for (int k = 1; k < 4; k++) for (int n = 0; n < 4; n++) {
                const M2Vertex& v = body.data->m_vertices[body.skin->m_vertices[face[k]]];
                grows = grows || (v.m_weights.b[n] && v.m_indices.b[n] >= body.data->m_bones.m_count);
            }
            if (grows) chest.push_back(face);
        }
    }
    for (uint32_t look : looks) {
        Wearer stock(body, 0.0f, jiggle, loose), full(body, 1.0f, jiggle, loose);
        Wearer* both[2] = {&stock, &full};
        std::vector<uint32_t> sections;
        for (uint32_t s = 0; s < body.sections; s++) if (body.skin->m_skinSections[s].m_skinSectionId == look) sections.push_back(s);
        for (Wearer* one : both) for (uint32_t s : sections) one->visible[s] = 1;
        Swallowed& sum = found[look];
        int frames = 0;
        for (size_t f = 0; f < poses.size(); f++) {
            const float t = f / (rate ? float(rate) : 60.0f), gone = rate ? std::min(std::max(t - 0.5f, 0.0f), 1.0f) : t;
            for (Wearer* one : both) one->Move(poses[f], C3Vector(100.0f + speed * gone, 200.0f, 30.0f), 0.0f, 1000 + uint32_t(1000 * t), 1.0f / (rate ? rate : 60));
            if (f % every || (rate ? gone <= 0.0f : poses.size() > 1 && f < 20)) continue;
            frames++;
            const float sofar = sum.lost;
            Front fronts[2] = {{0.0f, rig.m_parts[0].tip.z}, {0.0f, rig.m_parts[0].tip.z}};
            C44Matrix home[2];
            for (int w = 0; w < 2; w++) {
                home[w] = both[w]->Chest();
                for (const auto& face : chest) {
                    C3Vector p[3];
                    for (int k = 0; k < 3; k++) p[k] = Through(Place(body, both[w]->matrices, face[0], face[1 + k], false), home[w]);
                    fronts[w].Add(p);
                }
            }
            Front hair[2] = {{0.0f, rig.m_parts[0].tip.z}, {0.0f, rig.m_parts[0].tip.z}};
            for (uint32_t s : sections) {
                const uint16_t copy = body.rig->Partner(s);
                const uint32_t drawn = copy != 0xFFFF && stock.visible[copy] ? copy : s;
                const M2SkinSection& section = body.skin->m_skinSections[drawn];
                for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                    C3Vector p[2][3];
                    for (int w = 0; w < 2; w++) for (int k = 0; k < 3; k++)
                        p[w][k] = Through(Place(body, both[w]->matrices, drawn, body.skin->m_indices[section.IndexStart() + i + k], false), home[w]);
                    for (int w = 0; w < 2; w++) hair[w].Add(p[w]);
                    if (std::max({p[0][0].x, p[0][1].x, p[0][2].x}) < rig.m_parts[0].middle.x - 0.05f) continue;
                    const float area = 0.5f * Length(Cross(Sub(p[0][1], p[0][0]), Sub(p[0][2], p[0][0]))) * 8361.27f;        // cm^2
                    const int parts = 4;
                    int before = 0, lost = 0, all = 0;
                    for (int a = 0; a <= parts; a++) for (int b = 0; a + b <= parts; b++, all++) {
                        const float wa = a / float(parts), wb = b / float(parts), wc = 1 - wa - wb;
                        C3Vector q[2];
                        for (int w = 0; w < 2; w++) q[w] = C3Vector(wa * p[w][0].x + wb * p[w][1].x + wc * p[w][2].x, wa * p[w][0].y + wb * p[w][1].y + wc * p[w][2].y, wa * p[w][0].z + wb * p[w][1].z + wc * p[w][2].z);
                        const float was = fronts[0].At(q[0]), now = fronts[1].At(q[1]);
                        if (was < -8.0f || q[0].x < was) continue;
                        before++;
                        if (now < -8.0f || q[1].x >= now) continue;
                        lost++;
                        sum.deepest = std::max(sum.deepest, now - q[1].x);
                    }
                    sum.before += area * before / all;
                    sum.lost += area * lost / all;
                }
            }
            sum.worst = std::max(sum.worst, sum.lost - sofar);
            for (int w = 0; w < 2; w++) for (int c = 0; c < Front::Wide * Front::High; c++)
                if (hair[w].x[c] > rig.m_parts[0].middle.x - 0.05f && fronts[w].x[c] > -8.0f) (hair[w].x[c] > fronts[w].x[c] ? sum.shown : sum.hidden)[w] += Front::kCell * Front::kCell * 8361.27f;
        }
        sum.before /= std::max(1, frames);
        sum.lost /= std::max(1, frames);
        for (int w = 0; w < 2; w++) { sum.shown[w] /= std::max(1, frames); sum.hidden[w] /= std::max(1, frames); }
    }
    return found;
}

// How far hair hangs before the chest as she stands, by size: the middle of what is seen from the front (yd), over the hairdos.
static std::array<float, 5> HairGaps(Body& body, const std::vector<C44Matrix>& pose) {
    const M2SoftRig& rig = body.rig->m_soft;
    std::array<float, 5> mean{};
    std::set<uint32_t> looks;
    int counted = 0;
    for (uint32_t s = 0; s < body.sections; s++) if (body.skin->m_skinSections[s].m_skinSectionId > 0 && body.skin->m_skinSections[s].m_skinSectionId < 100) looks.insert(body.skin->m_skinSections[s].m_skinSectionId);
    for (uint32_t look : looks) {
        std::array<float, 5> middle{};
        bool hangs = true;
        for (int step = 0; step < 5 && hangs; step++) {
            Wearer one(body, step / 4.0f, 0.0f, false);
            for (uint32_t s = 0; s < body.sections; s++) if (body.skin->m_skinSections[s].m_skinSectionId == look) one.visible[s] = 1;
            one.Move(pose, C3Vector(100.0f, 200.0f, 30.0f), 0.0f, 1000, 1 / 60.0f);
            const C44Matrix home = one.Chest();
            Front chest(0.0f, rig.m_parts[0].tip.z), back(0.0f, rig.m_parts[0].tip.z);
            for (uint32_t s = 0; s < body.sections; s++) {
                const M2SkinSection& section = body.skin->m_skinSections[s];
                if (section.m_skinSectionId && section.m_skinSectionId != look) continue;
                for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                    C3Vector p[3];
                    bool grows = false;
                    for (int k = 0; k < 3; k++) {
                        const uint32_t j = body.skin->m_indices[section.IndexStart() + i + k];
                        const M2Vertex& v = body.data->m_vertices[body.skin->m_vertices[j]];
                        for (int n = 0; n < 4; n++) grows = grows || (v.m_weights.b[n] && v.m_indices.b[n] >= body.data->m_bones.m_count);
                        p[k] = Through(Place(body, one.matrices, s, j, false), home);
                    }
                    if (!section.m_skinSectionId) { if (grows) chest.Add(p); continue; }
                    if (std::max({p[0].x, p[1].x, p[2].x}) <= rig.m_parts[0].middle.x) continue;
                    for (C3Vector& q : p) q.x = -q.x;
                    back.Add(p);
                }
            }
            std::vector<float> gap;
            for (int c = 0; c < Front::Wide * Front::High; c++) if (chest.x[c] > -8 && back.x[c] > -8) gap.push_back(-back.x[c] - chest.x[c]);
            hangs = gap.size() >= 60;
            if (!hangs) break;
            std::nth_element(gap.begin(), gap.begin() + gap.size() / 2, gap.end());
            middle[step] = gap[gap.size() / 2];
        }
        for (int step = 0; step < 5 && hangs; step++) mean[step] += middle[step];
        counted += hangs;
    }
    for (float& one : mean) one /= std::max(counted, 1);
    return mean;
}

// What hangs in front of the chest gives way to it: in the poses the client goes by next to nothing of it is in the grown
// chest that was in front of the stock one. It lies on the
// chest at every size: no farther off a small one than the models had it, and as far off a big one as off a small one.
static void HairChecks(const Mesh& mesh, Soft& soft, const char* name, const char* model) {
    float before = 0.0f, lost = 0.0f, deepest = 0.0f;
    const auto poses = PosesOf(model);
    CHECK(poses.size() == 5);
    for (const auto& pose : poses) for (const auto& look : HairThrough(soft.body, {pose}, 0.0f, false, 0.0f, 1)) {
        before += look.second.before; lost += look.second.lost;
        CHECK(look.second.lost <= 0.02f * look.second.before + 1.0f || look.second.deepest < 0.0015f);       // each hairdo by itself; a yard, so 1.4 mm
        if (look.second.lost > 0.2f) deepest = std::max(deepest, look.second.deepest);
    }
    CHECK(lost <= 0.01f * before + 1.0f);
    Soft bare = MakeSoft(mesh, name, model, false);
    CHECK(bare.body.rig && bare.body.rig->m_soft.m_push.empty());
    // Loose hair when she sets off: neither the stock chest nor the grown one hides a larger part of it than the stock one did.
    float shown[3] = {}, hidden[3] = {};
    const std::vector<std::vector<C44Matrix>> standing(60, poses[0]);
    for (const auto& look : HairThrough(soft.body, standing, 7.0f, true, 1.0f, 2, 60))
        for (int w = 0; w < 2; w++) { shown[w] += look.second.shown[w]; hidden[w] += look.second.hidden[w]; }
    for (const auto& look : HairThrough(bare.body, standing, 7.0f, true, 1.0f, 2, 60)) { shown[2] += look.second.shown[0]; hidden[2] += look.second.hidden[0]; }
    float part[3];
    for (int w = 0; w < 3; w++) part[w] = hidden[w] / std::max(shown[w] + hidden[w], 1.0f);
    for (int w = 0; w < 2; w++) CHECK(hidden[w] <= 5.0f || part[w] <= part[2] + 0.01f);
    CHECK(soft.strayed < 1.0e-6f);
    const std::array<float, 5> was = HairGaps(bare.body, poses[0]), gap = HairGaps(soft.body, poses[0]);
    CHECK(gap[0] <= was[0] + 0.0005f);
    for (int step = 1; step < 5; step++) CHECK(fabsf(gap[step] - gap[0]) < 0.012f);
    size_t copies = 0;
    for (const M2ClothRig::Piece& piece : bare.body.rig->m_pieces) if (piece.kind == M2ClothRig::Hair) {
        copies++;               // what swung still does
        CHECK(std::any_of(soft.body.rig->m_pieces.begin(), soft.body.rig->m_pieces.end(), [&](const M2ClothRig::Piece& one) { return one.kind == piece.kind && one.geoset == piece.geoset; }));
    }
    std::printf("%-30s hair before the chest %5.0f cm2, in it %.2f%%, deepest %.1f cm; %zu swinging; off the chest %.1f cm, now %.1f %.1f %.1f %.1f %.1f; hidden setting off %.1f%%, now %.1f%% %.1f%%\n", "", before / 5,
        before > 0 ? 100 * lost / before : 0.0f, deepest * 91.44f, copies, was[0] * 91.44f, gap[0] * 91.44f, gap[1] * 91.44f, gap[2] * 91.44f, gap[3] * 91.44f, gap[4] * 91.44f, 100 * part[2], 100 * part[0], 100 * part[1]);
    delete bare.body.rig;
}

static void SoftModels(int count, char** arg) {
    for (const char* no : {"Character\\Gnome\\Female\\GnomeFemale.M2", "Creature\\HumanMaleKid\\HumanMaleKid.m2", "Creature\\HumanFemaleKid\\HumanFemaleKid.m2",
            "Character\\Goblin\\Female\\GoblinFemale.M2", "Item\\ObjectComponents\\Head\\x.m2", ""}) { run = no; CHECK(M2SoftRig::KindOf(no) == M2SoftRig::None); }
    for (int i = 0; i + 2 < count; i += 3) {
        run = arg[i];
        const std::string name = run.substr(run.find_last_of("/\\") + 1);
        Mesh mesh;
        if (!ReadModel(arg[i], arg[i + 1], mesh)) { failures++; std::printf("%s: not readable\n", name.c_str()); continue; }
        const M2SoftRig::Kind kind = M2SoftRig::KindOf(arg[i + 2]);
        CHECK(kind != M2SoftRig::None);
        Soft soft = MakeSoft(mesh, arg[i + 2], arg[i]);
        Body& body = soft.body;
        CHECK(body.rig != nullptr);
        if (!body.rig) continue;
        const M2SoftRig& rig = body.rig->m_soft;
        CHECK(rig.m_count == (kind == M2SoftRig::Chest ? 2u : 1u));
        CHECK(soft.changed >= (kind == M2SoftRig::Chest ? 8u : 2u));
        CheckRig(body);
        bool palettes = true;
        for (uint32_t s = 0; s < body.sections; s++) palettes = palettes && body.skin->m_skinSections[s].m_boneCount <= 75;
        CHECK(palettes);
        // Bones bent this way and that: at 0 every vertex is where the untouched model has it.
        Doll doll(body);
        doll.Look(C3Vector(-6.0f, 2.0f, 2.0f), 0.4f, 0.2f);
        std::vector<C44Matrix> pose(body.data->m_bones.m_count);
        for (size_t b = 0; b < pose.size(); b++) pose[b] = About(body.data->m_bones[b].m_pivot, 0.12f * sinf(float(b)));
        Body plain{};
        Lay(plain, soft.before);
        float squeezed = 0.0f, others = 0.0f, grown[3] = {}, pushed = 0.0f, clicks = 0.0f;
        for (int step = 0; step < 3; step++) {
            doll.Set(0.5f * step, 0.0f);
            doll.Step(pose, C3Vector(), 0.0f, 1000 + 16 * step);
            for (uint32_t s = 0; s < body.sections; s++) {
                const M2SkinSection& section = body.skin->m_skinSections[s];
                for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
                    const uint32_t v = body.skin->m_vertices[j];
                    const C3Vector now = Place(body, doll.matrices, s, j, false), was = Place(plain, doll.matrices, s, j, false);
                    const float off = Length(Sub(now, was));
                    const bool full = soft.before.vertices[v].m_weights.b[3] != 0;
                    if (!step) (full ? squeezed : others) = std::max(full ? squeezed : others, off);
                    else if (kind == M2SoftRig::Chest && section.m_skinSectionId) pushed = std::max(pushed, off);
                    else grown[step] = std::max(grown[step], off);
                    clicks = std::max(clicks, Length(Sub(now, Place(body, doll.matrices, s, j, true))));
                }
            }
        }
        // A bulge leaves the thighs where they are.
        if (kind == M2SoftRig::Bulge) {
            float thighs = 0.0f;
            int left = 0, right = 0;
            Doll grown(body, 1.0f), same(body, 0.0f);
            const std::vector<C44Matrix> straight(body.data->m_bones.m_count, Yaw(0.0f));
            for (Doll* one : {&grown, &same}) { one->Look(C3Vector(), 0.0f, 0.0f); one->Step(straight, C3Vector(), 0.0f, 1000); }
            for (uint32_t s = 0; s < body.sections; s++) {
                const M2SkinSection& section = body.skin->m_skinSections[s];
                for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
                    const M2Vertex& v = soft.before.vertices[body.skin->m_vertices[j]];
                    float legs = 0.0f;
                    for (int k = 0; k < 4; k++) if (v.m_weights.b[k]) legs += rig.m_legs[v.m_indices.b[k]] * (v.m_weights.b[k] / 255.0f);
                    if (fabsf(legs) < 0.6f) continue;
                    (legs > 0.0f ? left : right)++;
                    thighs = std::max(thighs, Length(Sub(Place(body, grown.matrices, s, j, false), Place(body, same.matrices, s, j, false))));
                }
            }
            CHECK(left > 20 && right > 20 && thighs < 0.002f);
        }
        // A squat body's sticks out instead of hanging: at the full size its front, 0.05 and more above the lowest full row,
        // is no farther back than that row (a dwarf's was a low edge with the waist left behind).
        if (kind == M2SoftRig::Bulge && rig.m_bulk > rig.m_size) {
            float row = -9.0f, above = -9.0f;
            for (const auto& at : Profile(body, std::vector<C44Matrix>(body.data->m_bones.m_count, Yaw(0.0f)))) {
                const float up = at[0] - rig.m_parts[0].tip.z;
                if (fabsf(up) < 0.015f) row = std::max(row, at[2]);
                if (up > 0.05f && up < 0.085f) above = std::max(above, at[2]);
            }
            CHECK(row > 0.0f && above > row - 0.005f);
        }
        CHECK(others < 1.0e-5f);            // exactly the model as it is
        CHECK(squeezed < 0.012f);
        CHECK(clicks < 1.0e-4f);            // what is clicked is what is drawn
        CHECK(grown[1] > 0.005f && grown[2] > grown[1] && grown[2] < (kind == M2SoftRig::Chest ? 0.09f : 0.2f));
        CHECK(pushed < 1.05f * M2SoftRig::kPush * rig.m_size + squeezed);
        // It grows round, not to a point.
        float pointed[2];
        const std::vector<C44Matrix> straight(body.data->m_bones.m_count, Yaw(0.0f));
        for (int step = 0; step < 2; step++) {
            Doll one(body, float(step));
            one.Look(C3Vector(), 0.0f, 0.0f);
            one.Step(straight, C3Vector(), 0.0f, 1000);
            pointed[step] = Pointed(body, one.matrices);
        }
        CHECK(kind != M2SoftRig::Chest || pointed[1] - pointed[0] < 18.0f);
        float smooth[3], most[3], rest[3], strides, unused;
        const float rates[3] = {30.0f, 60.0f, 144.0f};
        for (int r = 0; r < 3; r++) {
            Shake(body, rates[r], 7.0f, smooth[r], most[r], rest[r], false);
            CHECK(smooth[r] < 0.012f);      // moving on evenly it stays in its place, from the first frame
            CHECK(rest[r] < 0.004f && most[r] > 0.005f);
        }
        Shake(body, 60.0f, 7.0f, strides, unused, unused, true);
        CHECK(strides > 0.004f);
        float still[3];
        Shake(body, 60.0f, 7.0f, still[0], still[1], still[2], true, 0.0f);
        CHECK(still[0] == 0.0f && still[1] == 0.0f);        // made without: it does not move by itself either
        std::printf("%-30s tip %.2f %.2f %.2f  %3u vertices (%u had no free influence)  at 0 off by %.4f/%.4f  grows %.3f, %.3f  even %.3f  strides %.3f  stop %.3f %.3f %.3f  pointed %.0f -> %.0f\n", name.c_str(),
            rig.m_parts[0].tip.x / rig.m_size, rig.m_parts[0].tip.y / rig.m_size, rig.m_parts[0].tip.z / rig.m_size, soft.changed, soft.squeezed, others, squeezed, grown[1], grown[2], smooth[1], strides, most[0], most[1], most[2], pointed[0], pointed[1]);
        if (kind == M2SoftRig::Chest) HairChecks(mesh, soft, arg[i + 2], arg[i]);
        delete body.rig;
    }
}

static int Profiles(int count, char** arg) {
    Mesh mesh;
    if (count < 3 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    Soft soft = MakeSoft(mesh, arg[2], arg[0]);
    Body& body = soft.body;
    std::vector<C44Matrix> pose(body.data->m_bones.m_count, Yaw(0.0f));
    const M2SoftRig& rig = body.rig->m_soft;
    std::printf("size %.3f bulk %.3f tip %.3f %.3f\n", rig.m_size, rig.m_bulk, rig.m_parts[0].tip.x, rig.m_parts[0].tip.z);
    for (const auto& row : Profile(body, pose)) std::printf("z %+.2f  %6.3f %6.3f\n", row[0] - rig.m_parts[0].tip.z, row[1], row[2]);
    Doll full(body, 1.0f), none(body, 0.0f);
    for (Doll* one : {&full, &none}) { one->Look(C3Vector(), 0.0f, 0.0f); one->Step(pose, C3Vector(), 0.0f, 1000); }
    std::set<uint32_t> seen;
    for (uint32_t s = 0; s < body.sections; s++) {
        const M2SkinSection& section = body.skin->m_skinSections[s];
        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const C3Vector a = Place(body, none.matrices, s, j, false), b = Place(body, full.matrices, s, j, false);
            if (Length(Sub(a, b)) > 0.002f && a.y >= -0.005f && seen.insert(body.skin->m_vertices[j]).second)
                std::printf("v geoset %4u  %6.3f %6.3f %6.3f  ->  %+.3f %+.3f %+.3f\n", section.m_skinSectionId, a.x, a.y, a.z - rig.m_parts[0].tip.z, b.x - a.x, b.y - a.y, b.z - a.z);
        }
    }
    return 0;
}

static int Hair(int count, char** arg) {
    Mesh mesh;
    if (count < 3 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    run = arg[0];
    const std::string name = run.substr(run.find_last_of("/\\") + 1);
    Soft soft = MakeSoft(mesh, arg[2], arg[0]);
    Body& body = soft.body;
    if (!body.rig || body.rig->m_soft.m_kind != M2SoftRig::Chest) return 3;
    const size_t bones = body.data->m_bones.m_count;
    const auto read = PosesOf(arg[0]);
    CHECK(read.size() == 5);
    for (const auto& pose : read) CHECK(pose.size() == bones);
    const std::vector<std::vector<C44Matrix>> modelled(1, std::vector<C44Matrix>(bones, Yaw(0.0f)));
    struct Case { const char* name; std::vector<std::vector<C44Matrix>> poses; float speed; bool loose; float jiggle; int every, rate = 0; };
    std::vector<Case> cases{{"modelled", modelled, 0.0f, false, 0.0f, 1}};
    std::vector<std::vector<C44Matrix>> stand;
    if (count > 3) {
        const std::vector<uint8_t> file = ReadFile(arg[3]);
        const uint32_t* head = reinterpret_cast<const uint32_t*>(file.data());
        if (file.size() < 8 || head[1] != bones) return 4;
        const float* at = reinterpret_cast<const float*>(head + 2 + 2 * head[0]);
        for (uint32_t i = 0; i < head[0]; i++) {
            const uint32_t id = head[2 + 2 * i], frames = head[3 + 2 * i];
            // The client's own reading of the first frame, against the one of render_m2_anim.py.
            float off = 0.0f;
            for (size_t b = 0; b < bones && id != 38; b++) {
                C44Matrix m;
                std::memcpy(static_cast<void*>(&m), at + 16 * b, 64);
                const C3Vector& p = body.data->m_bones[uint32_t(b)].m_pivot;
                off = std::max(off, Length(Sub(Through(p, m), Through(p, read[id ? 3 : 0][b]))));
            }
            CHECK(off < 0.002f);
            std::vector<std::vector<C44Matrix>> poses;
            for (uint32_t f = 0; f < 90 && id != 38; f++) {
                poses.emplace_back(bones);
                std::memcpy(static_cast<void*>(poses.back().data()), at + size_t(16) * bones * (f % frames), 64 * bones);
            }
            at += size_t(16) * bones * frames;
            if (id == 38) continue;
            if (!id) stand = poses;
            // Off and to a stop again, a fifth of a second from one animation to the other.
            for (int rate : {60, 30, 7}) if (id && !stand.empty()) {
                std::vector<std::vector<C44Matrix>> both;
                for (int f = 0; f < 2 * rate; f++) {
                    const float t = f / float(rate), share = std::min(std::max(std::min(t - 0.5f, 1.7f - t) / 0.2f, 0.0f), 1.0f);
                    const size_t at60 = size_t(t * 60) % 90;
                    both.emplace_back(bones);
                    for (size_t b = 0; b < bones; b++) for (int n = 0; n < 16; n++) (&both.back()[b].a0)[n] = (1 - share) * (&stand[at60][b].a0)[n] + share * (&poses[at60][b].a0)[n];
                }
                cases.push_back({rate == 60 ? "off, 60 fps" : rate == 30 ? "off, 30 fps" : "off, 7 fps", both, 7.0f, true, 1.0f, 1, rate});
            }
            cases.push_back({id ? "running, fixed" : "standing, fixed", poses, id ? 7.0f : 0.0f, false, 0.5f, 10});
            cases.push_back({id ? "running, loose" : "standing, loose", poses, id ? 7.0f : 0.0f, true, 0.5f, 10});
        }
    }
    for (const Case& one : cases) {
        const auto found = HairThrough(body, one.poses, one.speed, one.loose, one.jiggle, one.every, one.rate);
        float before = 0.0f, lost = 0.0f, deepest = 0.0f, shown[2] = {0.0f, 0.0f}, hidden[2] = {0.0f, 0.0f};
        std::string worst;
        for (const auto& look : found) {
            for (int w = 0; w < 2; w++) { shown[w] += look.second.shown[w]; hidden[w] += look.second.hidden[w]; }
            before += look.second.before; lost += look.second.lost; deepest = std::max(deepest, look.second.deepest);
            char text[96];
            std::snprintf(text, sizeof(text), " %u:%.0f/%.0f(%.1fcm, worst frame %.0f)", look.first, look.second.lost, look.second.before, look.second.deepest * 91.44f, look.second.worst);
            if (look.second.lost > 1.0f || look.second.worst > 10.0f) worst += text;
        }
        std::printf("%-28s %-16s before the chest %6.0f cm2, swallowed %5.1f%%, deepest %.1f cm |%s | from the front %.0f before and %.0f behind the stock chest, %.0f and %.0f the grown one\n", name.c_str(), one.name, before, before > 0 ? 100 * lost / before : 0.0f, deepest * 91.44f, worst.c_str(), shown[0], hidden[0], shown[1], hidden[1]);
    }
    int pushed = 0, strong = 0, full = 0;
    for (const auto& push : body.rig->m_soft.m_push) { pushed += push.weight > 0; strong += push.weight > 178; full += push.weight == 255; }
    std::printf("%-28s worked out in %.1f ms, %d failed, %d vertices pushed, %d over 0.063, %d all the way\n", name.c_str(), drapeMs, failures, pushed, strong, full);
    return failures ? 1 : 0;
}

static int Picture(int count, char** arg) {
    Mesh mesh;
    if (count < 7 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    Soft soft = MakeSoft(mesh, arg[2], arg[0]);
    Body& body = soft.body;
    std::vector<C44Matrix> pose(body.data->m_bones.m_count, Yaw(0.0f));      // as it was modelled
    if (count > 7) {                                // or as it stands: the first frame of a file of test_cloth.poses
        FILE* in = std::fopen(arg[7], "rb");
        uint32_t head[2] = {};
        if (!in || std::fread(head, 4, 2, in) != 2 || head[1] != pose.size()) return 3;
        std::fseek(in, long(8 + 8 * head[0]), SEEK_SET);
        if (std::fread(static_cast<void*>(pose.data()), sizeof(C44Matrix), pose.size(), in) != pose.size()) return 3;
        std::fclose(in);
    }
    const int width = std::atoi(arg[4]), height = std::atoi(arg[5]);
    std::set<uint32_t> look;
    for (char* part = std::strtok(arg[6], ","); part; part = std::strtok(nullptr, ",")) look.insert(std::atoi(part));
    std::vector<uint8_t> image(size_t(width) * 6 * height * 3, 50);
    const float size = body.rig->m_soft.m_size, middle = body.rig->m_soft.m_parts[0].tip.z;
    const float zoom = height / (0.95f * size);
    Doll plain(body, 0.0f);
    plain.Look(C3Vector(), 0.0f, 0.0f);
    plain.Step(pose, C3Vector(), 0.0f, 1000);
    for (int cell = 0; cell < 6; cell++) {
        Doll doll(body, 0.5f * (cell % 3));
        doll.Look(C3Vector(), 0.0f, 0.0f);
        doll.Step(pose, C3Vector(), 0.0f, 1000);
        const float camera = cell < 3 ? 0.25f : 1.5f;
        const C3Vector right(-sinf(camera), cosf(camera), 0.0f), to(cosf(camera), sinf(camera), 0.0f);
        std::vector<float> depth(size_t(width) * height, -1e9f);
        for (uint32_t s = 0; s < body.sections; s++) {
            const M2SkinSection& section = body.skin->m_skinSections[s];
            if (!look.count(section.m_skinSectionId)) continue;
            for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                float sx[3], sy[3], sz[3], light[3], moved[3];
                for (int k = 0; k < 3; k++) {
                    C3Vector n;
                    const C3Vector p = Place(body, doll.matrices, s, body.skin->m_indices[section.IndexStart() + i + k], false, &n);
                    sx[k] = width * 0.5f + Dot(p, right) * zoom; sy[k] = height * 0.5f - (p.z - middle) * zoom; sz[k] = Dot(p, to);
                    moved[k] = std::min(1.0f, Length(Sub(p, Place(body, plain.matrices, s, body.skin->m_indices[section.IndexStart() + i + k], false))) / (0.08f * size));
                    light[k] = 0.25f + 0.75f * std::max(0.0f, (Dot(n, to) * 0.6f + Dot(n, right) * 0.3f + n.z * 0.7f) / std::max(1e-6f, Length(n)));
                }
                const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
                if (fabsf(area) < 1e-6f) continue;
                for (int y = std::max(0, int(std::min({sy[0], sy[1], sy[2]}))); y <= std::min(height - 1, int(std::max({sy[0], sy[1], sy[2]})) + 1); y++)
                for (int x = std::max(1, int(std::min({sx[0], sx[1], sx[2]}))); x <= std::min(width - 1, int(std::max({sx[0], sx[1], sx[2]})) + 1); x++) {
                    const float px = x + 0.5f, py = y + 0.5f;
                    const float a = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area, b = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area, c = 1 - a - b;
                    if (a < 0 || b < 0 || c < 0) continue;
                    const float z = a * sz[0] + b * sz[1] + c * sz[2];
                    if (z <= depth[size_t(y) * width + x]) continue;
                    depth[size_t(y) * width + x] = z;
                    const float l = a * light[0] + b * light[1] + c * light[2];
                    uint8_t* pixel = &image[(size_t(y) * width * 6 + cell * width + x) * 3];
                    const float m = a * moved[0] + b * moved[1] + c * moved[2];
                    if (Hangs(section.m_skinSectionId)) { pixel[0] = uint8_t(90 * l); pixel[1] = uint8_t((190 - 60 * m) * l); pixel[2] = uint8_t(80 * l); continue; }      // green, darker where it moved
                    pixel[0] = uint8_t((120 + 120 * m) * l); pixel[1] = uint8_t(150 * l); pixel[2] = uint8_t((190 - 130 * m) * l);     // a plain grey-blue dummy, orange where it grew
                }
            }
        }
    }
    FILE* out = std::fopen(arg[3], "wb");
    std::fwrite(image.data(), 1, image.size(), out);
    std::fclose(out);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "picture")) return Picture(argc - 2, argv + 2);
    if (argc > 1 && !std::strcmp(argv[1], "hair")) return Hair(argc - 2, argv + 2);
    if (argc > 1 && !std::strcmp(argv[1], "profile")) return Profiles(argc - 2, argv + 2);
    if (argc > 1 && !std::strcmp(argv[1], "models")) SoftModels(argc - 2, argv + 2);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
