// Claude SOFT: the body shape sliders (M2SoftRig, CM2Soft) without the client. test_body_shape.py builds and runs this.
//   test_body_shape models <a.M2> <a00.skin> <name in the game> ...    the parts of real character models: found where they
//                       should be, nothing changed at 0, sound mesh, and the motion's own checks
//   test_body_shape picture <model> <skin> <name> <out> <width> <height> <geosets>    at 0, half and full, two views
#define main cloth_main
#include "test_cloth.cpp"
#undef main
#include <array>
#include <map>

struct Soft { Body body; Mesh before; uint32_t changed = 0, squeezed = 0; };

static Soft MakeSoft(const Mesh& source, const char* name) {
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
    rig.Find(M2SoftRig::KindOf(name), *body.data, *body.skin);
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
        Soft soft = MakeSoft(mesh, arg[i + 2]);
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
        float squeezed = 0.0f, others = 0.0f, grown[3] = {}, clicks = 0.0f;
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
        delete body.rig;
    }
}

static int Profiles(int count, char** arg) {
    Mesh mesh;
    if (count < 3 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    Soft soft = MakeSoft(mesh, arg[2]);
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

static int Picture(int count, char** arg) {
    Mesh mesh;
    if (count < 7 || !ReadModel(arg[0], arg[1], mesh)) return 2;
    Soft soft = MakeSoft(mesh, arg[2]);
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
    if (argc > 1 && !std::strcmp(argv[1], "profile")) return Profiles(argc - 2, argv + 2);
    if (argc > 1 && !std::strcmp(argv[1], "models")) SoftModels(argc - 2, argv + 2);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
