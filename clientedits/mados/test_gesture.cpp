// Claude GESTURE: /fart's pose (CM2Gesture) without the client. test_gesture.py builds and runs this.
//   test_gesture check <a.M2> <a.poses> ...      every model: its joints are found, it begins and ends in the animation, the
//                                                feet stay, no bone is stretched, nothing jumps, the hands get where they should
//   test_gesture sheet <model.M2> <skin> <poses> <out> <width> <height> <camera degrees> <ms, comma separated>     pictures
#include "Engine/Source/Model2/M2Gesture.h"
#include "Engine/Source/Model2/M2Data.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

static int failures = 0;
static std::string run;
#define CHECK(what) do { if (!(what)) { failures++; std::printf("FAILED %s: %s (line %d)\n", run.c_str(), #what, __LINE__); } } while (0)

static float Dot(const C3Vector& a, const C3Vector& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float Length(const C3Vector& a) { return sqrtf(Dot(a, a)); }
static C3Vector Through(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0 + m.d0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1 + m.d1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2 + m.d2);
}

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

struct Model {
    std::vector<uint8_t> file, skinFile;
    M2Data* data = nullptr;
    M2SkinProfile* skin = nullptr;
    std::vector<std::vector<C44Matrix>> stand;      // 60 a second

    bool Read(const char* model, const char* poses, const char* skinName = nullptr) {
        file = ReadFile(model);
        if (file.size() < sizeof(M2Data)) return false;
        data = reinterpret_cast<M2Data*>(file.data());
        data->m_bones.Relocate(file.data());
        data->m_boneIndicesById.Relocate(file.data());
        data->m_vertices.Relocate(file.data());
        data->m_boneCombos.Relocate(file.data());
        data->m_attachments.Relocate(file.data());
        data->m_attachmentIndicesById.Relocate(file.data());
        if (skinName) {
            skinFile = ReadFile(skinName);
            if (skinFile.size() < sizeof(M2SkinProfile)) return false;
            skin = reinterpret_cast<M2SkinProfile*>(skinFile.data());
            skin->m_vertices.Relocate(skinFile.data());
            skin->m_indices.Relocate(skinFile.data());
            skin->m_bones.Relocate(skinFile.data());
            skin->m_skinSections.Relocate(skinFile.data());
        }
        const std::vector<uint8_t> p = ReadFile(poses);
        const uint32_t* head = reinterpret_cast<const uint32_t*>(p.data());
        if (p.size() < 16 || head[1] != data->m_bones.m_count) return false;
        const uint32_t frames = head[3];
        const uint8_t* at = p.data() + 8 + 8 * head[0];
        for (uint32_t f = 0; f < frames; f++) {
            std::vector<C44Matrix> pose(head[1]);
            std::memcpy(static_cast<void*>(pose.data()), at + size_t(f) * head[1] * 64, head[1] * 64);
            stand.push_back(pose);
        }
        return frames > 0;
    }
};

static const char* kJoints[] = {"trunk", "spine", "neck", "head", "tail", "thighL", "shinL", "footL", "thighR", "shinR", "footR", "armL", "foreL", "handL", "armR", "foreR", "handR"};

static void Check(const char* name, const char* poses) {
    run = name;
    run = run.substr(run.find_last_of("/\\") + 1);
    Model model;
    if (!model.Read(name, poses)) { CHECK(!"readable"); return; }
    CM2Gesture* gesture = CM2Gesture::Create(*model.data);
    CHECK(gesture != nullptr);
    if (!gesture) return;
    using G = CM2Gesture;
    const uint32_t count = model.data->m_bones.m_count;
    std::printf("%-30s leg %.2f", run.c_str(), gesture->Leg());
    for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) std::printf(" %s %u", kJoints[j], gesture->Bone(j));

    // Seen from somewhere, at a size: what comes out has to be the same as at the origin.
    C44Matrix root = C44Matrix::RotationAroundZ(2.1f) * C44Matrix::RotationAroundX(-1.2f) * 1.35f;
    root.d0 = 3.0f; root.d1 = -7.0f; root.d2 = -12.0f; root.d3 = 1.0f; root.a3 = root.b3 = root.c3 = 0.0f;
    const C44Matrix back = root.AffineInverse(1.35f);
    const uint32_t begin = 100000;
    gesture->Start(begin);
    CHECK(!gesture->Busy(begin + G::kLength) && gesture->Busy(begin + G::kLength - 1) && gesture->Busy(begin));
    std::vector<C3Vector> before;
    float step = 0.0f, feet = 0.0f, stretch = 0.0f, same = 0.0f, ends = 0.0f, crouch = 1e9f, knees[2] = {9.0f, 9.0f}, fan = 0.0f, reach = 0.0f;
    uint32_t stepAt = 0;
    const float leg = gesture->Leg();
    for (uint32_t t = 0; t <= G::kLength; t += 10) {
        const std::vector<C44Matrix>& stand = model.stand[(t * 60 / 1000) % model.stand.size()];
        std::vector<C44Matrix> here = stand, there(count);
        for (uint32_t b = 0; b < count; b++) there[b] = stand[b] * root;
        gesture->Apply(here.data(), C44Matrix(1.0f), begin + t);
        gesture->Apply(there.data(), root, begin + t);
        C3Vector now[G::Joints], was[G::Joints];
        for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) {
            const C3Vector p = model.data->m_bones[gesture->Bone(j)].m_pivot;
            now[j] = Through(p, here[gesture->Bone(j)]);
            was[j] = Through(p, stand[gesture->Bone(j)]);
            CHECK(std::isfinite(now[j].x + now[j].y + now[j].z));
            same = std::max(same, Length(Through(Through(p, there[gesture->Bone(j)]), back) - now[j]));
        }
        for (uint32_t b = 0; b < count; b++) {      // every bone is only moved and turned
            const C44Matrix &a = stand[b], &c = here[b];
            for (int r = 0; r < 3; r++) {
                const float *x = &a.a0 + 4 * r, *y = &c.a0 + 4 * r;
                stretch = std::max(stretch, fabsf(sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) - sqrtf(y[0] * y[0] + y[1] * y[1] + y[2] * y[2])));
            }
        }
        for (uint32_t j : {G::ShinL, G::FootL, G::ShinR, G::FootR, G::ForeL, G::HandL, G::ForeR, G::HandR})
            stretch = std::max(stretch, fabsf(Length(now[j] - now[j - 1]) - Length(was[j] - was[j - 1])));
        feet = std::max({feet, Length(now[G::FootL] - was[G::FootL]), Length(now[G::FootR] - was[G::FootR])});
        if (t == 0 || t == G::kLength) for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) ends = std::max(ends, Length(now[j] - was[j]));
        if (!before.empty()) for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) {
            const float moved = Length((now[j] - was[j]) - before[j]) / leg;
            if (moved > step) { step = moved; stepAt = t; }
        }
        before.assign(G::Joints, C3Vector(0.0f, 0.0f, 0.0f));
        for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) before[j] = now[j] - was[j];
        crouch = std::min(crouch, (now[G::Trunk].z - was[G::Trunk].z) / leg);
        if (t == 900) { knees[0] = Length(now[G::HandL] - now[G::ShinL]) / leg; knees[1] = Length(now[G::HandR] - now[G::ShinR]) / leg; }
        if (t == 2400) fan = (now[G::HandR].x - now[G::Trunk].x) / leg;
    }
    std::printf("\n   ends %.4f same %.4f feet %.3f stretch %.4f step %.3f at %u crouch %.2f knees %.2f %.2f fan %.2f\n", ends, same, feet, stretch, step, stepAt, crouch, knees[0], knees[1], fan);
    CHECK(ends < 0.002f);           // no jump into it or out of it
    CHECK(same < 0.002f);
    CHECK(feet < 0.03f * leg);
    CHECK(stretch < 0.002f);
    CHECK(step < 0.12f);            // in 10 ms, of a leg's length
    CHECK(crouch < -0.25f);
    CHECK(knees[0] < 0.55f && knees[1] < 0.55f);
    CHECK(fan < -0.15f);

    // Cut short, it goes back without a jump and is over soon.
    gesture->Start(begin);
    float worst = 0.0f;
    std::vector<C3Vector> last;
    for (uint32_t t = 1000; t <= 1400; t += 10) {
        if (t == 1100) gesture->Stop(begin + t);
        std::vector<C44Matrix> here = model.stand[0];
        gesture->Apply(here.data(), C44Matrix(1.0f), begin + t);
        std::vector<C3Vector> now;
        for (uint32_t j = 0; j < G::Joints; j++) if (gesture->Bone(j) != 0xFFFF) now.push_back(Through(model.data->m_bones[gesture->Bone(j)].m_pivot, here[gesture->Bone(j)]));
        if (!last.empty()) for (size_t j = 0; j < now.size(); j++) worst = std::max(worst, Length(now[j] - last[j]) / leg);
        last = now;
    }
    CHECK(worst < 0.2f);
    CHECK(!gesture->Busy(begin + 1300));
    delete gesture;
}

static int Sheet(int count, char** arg) {
    Model model;
    if (count < 8 || !model.Read(arg[0], arg[2], arg[1])) return 2;
    CM2Gesture* gesture = CM2Gesture::Create(*model.data);
    if (!gesture) return 3;
    const int width = std::atoi(arg[4]), height = std::atoi(arg[5]);
    const float camera = float(std::atof(arg[6])) * 0.01745329f;
    std::vector<uint32_t> times;
    for (char* part = std::strtok(arg[7], ","); part; part = std::strtok(nullptr, ",")) times.push_back(std::atoi(part));
    const int cells = int(times.size());
    std::vector<uint8_t> image(size_t(width) * cells * height * 3, 50);
    float top = 0.0f;
    std::set<uint32_t> hair;
    for (uint32_t s = 0; s < model.skin->m_skinSections.m_count; s++) {
        const M2SkinSection& section = model.skin->m_skinSections[s];
        for (uint32_t i = 0; !section.m_skinSectionId && i < section.m_indexCount; i++)
            top = std::max(top, model.data->m_vertices[model.skin->m_vertices[model.skin->m_indices[section.m_indexStart + i]]].m_position.z);
    }
    const float zoom = height / (1.15f * top);
    const C3Vector right(-sinf(camera), cosf(camera), 0.0f), to(cosf(camera), sinf(camera), 0.0f);
    gesture->Start(1000);
    // The bare body: the first of each group of parts (hands, feet, legs, ears) and one hairdo.
    std::set<uint32_t> look = {0, 401, 501, 702, 701, 1301, 1101, 902, 802, 2, 1501, 2001, 2201};
    for (int cell = 0; cell < cells; cell++) {
        std::vector<C44Matrix> bones = model.stand[(times[cell] * 60 / 1000) % model.stand.size()];
        gesture->Apply(bones.data(), C44Matrix(1.0f), 1000 + times[cell]);
        std::vector<float> depth(size_t(width) * height, -1e9f);
        for (uint32_t s = 0; s < model.skin->m_skinSections.m_count; s++) {
            const M2SkinSection& section = model.skin->m_skinSections[s];
            if (!look.count(section.m_skinSectionId)) continue;
            for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                float sx[3], sy[3], sz[3], light[3];
                for (int k = 0; k < 3; k++) {
                    const uint32_t j = model.skin->m_indices[section.m_indexStart + i + k];
                    const M2Vertex& v = model.data->m_vertices[model.skin->m_vertices[j]];
                    C3Vector p(0, 0, 0), n(0, 0, 0);
                    for (int w = 0; w < 4 && v.m_weights.b[w]; w++) {
                        const C44Matrix& b = bones[v.m_indices.b[w]];
                        const float share = v.m_weights.b[w] / 255.0f;
                        p = p + Through(v.m_position, b) * share;
                        const C3Vector& a = v.m_normal;
                        n = n + C3Vector(a.x * b.a0 + a.y * b.b0 + a.z * b.c0, a.x * b.a1 + a.y * b.b1 + a.z * b.c1, a.x * b.a2 + a.y * b.b2 + a.z * b.c2) * share;
                    }
                    sx[k] = width * 0.5f + Dot(p, right) * zoom; sy[k] = height * 0.96f - p.z * zoom; sz[k] = Dot(p, to);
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
                    uint8_t* pixel = &image[(size_t(y) * width * cells + cell * width + x) * 3];
                    const bool face = section.m_skinSectionId && section.m_skinSectionId < 100;
                    pixel[0] = uint8_t((face ? 170 : 130) * l); pixel[1] = uint8_t((face ? 120 : 160) * l); pixel[2] = uint8_t((face ? 70 : 200) * l);
                }
            }
        }
    }
    FILE* out = std::fopen(arg[3], "wb");
    std::fwrite(image.data(), 1, image.size(), out);
    std::fclose(out);
    delete gesture;
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "sheet")) return Sheet(argc - 2, argv + 2);
    for (int i = 2; i + 1 < argc; i += 2) Check(argv[i], argv[i + 1]);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
