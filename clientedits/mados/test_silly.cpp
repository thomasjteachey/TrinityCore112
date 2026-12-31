// Claude SILLY: the silly movement (CM2Silly) without the client. test_silly.py builds and runs this.
//   test_silly check <a.M2> <a.poses> ...      every model: nothing asked for changes nothing, it goes back to the animation,
//                                              stays whole at any frame rate and camera, keeps its feet on the ground
//   test_silly film <model.M2> <skin> <poses> <out> <width> <height> <camera degrees> <wobble 0/1><flail 0/1> <style> <biped 0/1>
#include "Engine/Source/Model2/M2Silly.h"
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

enum Clip { Stand, Run, Attack, Jump, Clips };

struct Model {
    std::vector<uint8_t> file, skinFile;
    M2Data* data = nullptr;
    M2SkinProfile* skin = nullptr;
    std::vector<std::vector<C44Matrix>> clips[Clips];       // 60 a second

    bool Read(const char* model, const char* poses, const char* skinName = nullptr) {
        file = ReadFile(model);
        if (file.size() < sizeof(M2Data)) return false;
        data = reinterpret_cast<M2Data*>(file.data());
        data->m_bones.Relocate(file.data());
        data->m_boneIndicesById.Relocate(file.data());
        data->m_vertices.Relocate(file.data());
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
        if (p.size() < 16 || head[0] != Clips || head[1] != data->m_bones.m_count) return false;
        const uint8_t* at = p.data() + 8 + 8 * head[0];
        for (uint32_t c = 0; c < Clips; c++) {
            for (uint32_t f = 0; f < head[3 + 2 * c]; f++, at += head[1] * 64) {
                std::vector<C44Matrix> pose(head[1]);
                std::memcpy(static_cast<void*>(pose.data()), at, head[1] * 64);
                clips[c].push_back(pose);
            }
            if (clips[c].empty()) return false;
        }
        return true;
    }

    const std::vector<C44Matrix>& At(int clip, float seconds) const { return clips[clip][size_t(std::max(seconds, 0.0f) * 60.0f) % clips[clip].size()]; }
};

// What happens to it: stands, runs, turns around and runs back, stops, fights (four swings, blows in between), jumps, stands.
struct Moment {
    C3Vector place{0, 0, 0};
    float facing = 0;
    int clip = Stand;
    float clipTime = 0;
    bool air = false, fight = false;
};

static const float kStory = 9.6f;

static Moment Tell(float t) {
    Moment m;
    m.clipTime = t;
    if (t < 0.8f) return m;
    if (t < 2.6f) { m.clip = Run; m.clipTime = t - 0.8f; m.place.x = 7.0f * (t - 0.8f); return m; }
    if (t < 3.8f) { m.clip = Run; m.clipTime = t - 0.8f; m.place.x = 12.6f; m.place.y = 7.0f * (t - 2.6f); m.facing = 1.5708f; return m; }
    m.place = C3Vector(12.6f, 8.4f, 0); m.facing = 1.5708f;
    if (t < 4.6f) return m;
    if (t < 8.0f) { m.fight = true; const float since = fmodf(t - 4.6f, 0.85f); m.clip = Attack; m.clipTime = since; return m; }
    if (t < 8.75f) { const float u = t - 8.0f; m.clip = Jump; m.clipTime = u; m.air = true; m.place.z = std::max(0.0f, 7.0f * u - 9.6f * u * u); return m; }
    return m;
}

struct Player {
    CM2Silly* silly;
    float last = -1.0f;
    uint32_t swings = 0;

    std::vector<C44Matrix> Frame(const Model& model, float t, bool wobble, bool flail, int style, const C44Matrix& view, const C44Matrix& viewInv, C44Matrix* rootOut = nullptr) {
        const Moment m = Tell(t);
        const uint32_t now = 100000 + uint32_t(lroundf(t * 1000.0f));
        CM2Silly::Params params;
        params.place = m.place;
        params.dt = last < 0.0f ? 0.0f : t - last;
        params.wobble = wobble; params.flail = flail; params.air = m.air; params.fight = m.fight;
        silly->Prepare(params);
        const uint32_t due = t < 4.6f ? 0 : std::min(uint32_t((t - 4.6f) / 0.85f) + 1, 4u);
        if (due > swings) {
            silly->Swing(now); silly->SetBlow(swings); swings = due;
            if (swings > 1) silly->Shove(C3Vector(0.0f, -6.0f, 1.5f));
        }
        if (style >= 0) silly->SetWay(style);
        last = t;
        C44Matrix world = C44Matrix::RotationAroundZ(m.facing);
        world.d0 = m.place.x; world.d1 = m.place.y; world.d2 = m.place.z;
        const C44Matrix root = world * view;
        std::vector<C44Matrix> bones = model.At(m.clip, m.clipTime);
        for (C44Matrix& b : bones) b = b * root;
        silly->Apply(bones.data(), root, view, viewInv, m.place, now);
        if (rootOut) *rootOut = root;
        return bones;
    }
};

static void Check(const char* name, const char* poses) {
    run = name;
    run = run.substr(run.find_last_of("/\\") + 1);
    Model model;
    if (!model.Read(name, poses)) { CHECK(!"readable"); return; }
    const uint32_t count = model.data->m_bones.m_count;
    float height = 0, far = 0;         // how tall it is, and how far it reaches from where it stands
    for (uint32_t b = 0; b < count; b++) { height = std::max(height, model.data->m_bones[b].m_pivot.z); for (const auto& clip : model.clips) for (const auto& pose : clip) far = std::max(far, Length(Through(model.data->m_bones[b].m_pivot, pose[b]))); }
    const C44Matrix one(1.0f);
    const auto Spots = [&](const std::vector<C44Matrix>& bones, const C44Matrix& back) {
        std::vector<C3Vector> at;
        for (uint32_t b = 0; b < count; b++) at.push_back(Through(Through(model.data->m_bones[b].m_pivot, bones[b]), back));
        return at;
    };

    // Asked for nothing: not a bit of it moves.
    {
        Player quiet{CM2Silly::Create(*model.data, 7)};
        CHECK(quiet.silly != nullptr);
        if (!quiet.silly) return;
        float worst = 0;
        for (float t = 0; t < 2.0f; t += 1 / 60.0f) {
            const Moment m = Tell(t);
            C44Matrix root;
            const auto bones = quiet.Frame(model, t, false, false, -1, one, one, &root);
            const auto now = Spots(bones, one), was = Spots(model.At(m.clip, m.clipTime), root);
            for (uint32_t b = 0; b < count; b++) worst = std::max(worst, Length(now[b] - was[b]));
        }
        CHECK(quiet.silly->Rests());
        CHECK(worst < 0.002f);
        delete quiet.silly;
    }

    const bool body = [&] { CM2Silly* s = CM2Silly::Create(*model.data, 1); const bool b = s->Body(); delete s; return b; }();
    std::printf("%-30s %s height %.2f", run.c_str(), body ? "body " : "piece", height);

    // Two cameras and three frame rates, the whole story, all four styles.
    for (int style = 0; style < 4; style++) {
        C44Matrix view = C44Matrix::RotationAroundZ(1.1f) * C44Matrix::RotationAroundX(-1.3f);
        view.d0 = 4; view.d1 = -2; view.d2 = -20;
        const C44Matrix viewInv = view.AffineInverse();
        Player here{CM2Silly::Create(*model.data, 7)}, there{CM2Silly::Create(*model.data, 7)}, slow{CM2Silly::Create(*model.data, 7)};
        float same = 0, farthest = 0, jump = 0, lean = 0, leanSlow = 0, ends = 0;
        std::vector<C3Vector> before;
        C3Vector place(0, 0, 0);
        int frame = 0;
        for (float t = 0; t < kStory; t += 1 / 60.0f, frame++) {
            const Moment m = Tell(t);
            C44Matrix root, other;
            const auto a = Spots(here.Frame(model, t, true, true, style, one, one, &root), one);
            const auto c = Spots(there.Frame(model, t, true, true, style, view, viewInv, &other), viewInv);
            if (frame % 3 == 0) { slow.Frame(model, t, true, true, style, one, one); leanSlow = std::max(leanSlow, slow.silly->Lean()); }
            lean = std::max(lean, here.silly->Lean());
            const auto was = Spots(model.At(m.clip, m.clipTime), root);
            std::vector<C3Vector> apart;
            for (uint32_t b = 0; b < count; b++) {
                CHECK(std::isfinite(a[b].x + a[b].y + a[b].z));
                same = std::max(same, Length(a[b] - c[b]));
                farthest = std::max(farthest, Length(a[b] - was[b]));
                apart.push_back(a[b] - m.place);
            }
            if (!before.empty()) for (uint32_t b = 0; b < count; b++) jump = std::max(jump, Length(apart[b] - before[b]));
            before = apart;
        }
        std::printf(" | %d: same %.3f far %.2f jump %.2f lean %.2f at 20 fps %.2f", style, same, farthest / height, jump / height, lean, leanSlow);
        CHECK(same < 0.02f);
        CHECK(farthest < 2.0f * far + 0.6f);        // a spin takes the tail to the other side
        CHECK(lean > 0.1f && lean < 0.63f);
        CHECK(fabsf(lean - leanSlow) < 0.15f);

        // Switched off, it is back in the animation, and says so.
        for (float t = kStory; t < kStory + 2.5f; t += 1 / 60.0f) {
            C44Matrix root;
            const auto a = Spots(here.Frame(model, t, false, false, style, one, one, &root), one);
            const auto was = Spots(model.At(Stand, t), root);
            ends = 0;
            for (uint32_t b = 0; b < count; b++) ends = std::max(ends, Length(a[b] - was[b]));
        }
        CHECK(here.silly->Rests());
        CHECK(ends < 0.01f);
        delete here.silly; delete there.silly; delete slow.silly;
    }

    // Standing still it wobbles over its feet, and the feet stay.
    {
        Player idle{CM2Silly::Create(*model.data, 3)};
        float feet = 0;
        for (float t = 0; t < 0.79f; t += 1 / 60.0f) {
            C44Matrix root;
            const auto a = Spots(idle.Frame(model, t, true, true, -1, one, one, &root), one), was = Spots(model.At(Stand, t), root);
            for (uint32_t b = 0; b < count; b++) if (was[b].z < 0.06f * height && Length(model.data->m_bones[b].m_pivot) > 0.02f) feet = std::max(feet, Length(a[b] - was[b]));
        }
        std::printf(" | feet %.3f\n", feet);
        CHECK(feet < 0.03f * height);
        delete idle.silly;
    }
}

static int Film(int count, char** arg) {
    Model model;
    if (count < 10 || !model.Read(arg[0], arg[2], arg[1])) return 2;
    const int width = std::atoi(arg[4]), height = std::atoi(arg[5]);
    const float camera = float(std::atof(arg[6])) * 0.01745329f;
    const bool wobble = arg[7][0] == '1', flail = arg[7][1] == '1', biped = std::atoi(arg[9]) != 0;
    const int style = std::atoi(arg[8]);
    std::set<uint32_t> look = {0, 401, 501, 702, 701, 1301, 1101, 902, 802, 2, 1501, 2001, 2201};
    float top = 0;
    for (uint32_t v = 0; v < model.data->m_vertices.m_count; v++) top = std::max(top, model.data->m_vertices[v].m_position.z);
    if (biped) {
        top = 0;
        for (uint32_t s = 0; s < model.skin->m_skinSections.m_count; s++) {
            const M2SkinSection& section = model.skin->m_skinSections[s];
            for (uint32_t i = 0; !section.m_skinSectionId && i < section.m_indexCount; i++)
                top = std::max(top, model.data->m_vertices[model.skin->m_vertices[model.skin->m_indices[section.m_indexStart + i]]].m_position.z);
        }
    }
    const float zoom = height / (1.75f * top);
    Player player{CM2Silly::Create(*model.data, 11)};
    FILE* out = std::fopen(arg[3], "wb");
    std::vector<uint8_t> image(size_t(width) * height * 3);
    int frame = 0;
    const C44Matrix one(1.0f);
    for (float t = 0; t < kStory; t += 1 / 60.0f, frame++) {
        const std::vector<C44Matrix> bones = player.Frame(model, t, wobble, flail, style, one, one);
        if (frame % 3) continue;            // 20 pictures a second
        const Moment m = Tell(t);
        const float angle = camera + m.facing;          // the camera turns with it, so its side is always seen
        const C3Vector right(-sinf(angle), cosf(angle), 0.0f), to(cosf(angle), sinf(angle), 0.0f);
        // A floor that moves under it.
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            const float z = (height * 0.9f - y) / zoom, along = (x - width * 0.5f) / zoom + Dot(m.place, right);
            uint8_t shade = z > 0 ? 46 : (int(floorf(along)) & 1 ? 74 : 62);
            uint8_t* pixel = &image[(size_t(y) * width + x) * 3];
            pixel[0] = shade; pixel[1] = shade; pixel[2] = uint8_t(shade + 8);
        }
        std::vector<float> depth(size_t(width) * height, -1e9f);
        for (uint32_t s = 0; s < model.skin->m_skinSections.m_count; s++) {
            const M2SkinSection& section = model.skin->m_skinSections[s];
            if (biped && !look.count(section.m_skinSectionId)) continue;
            for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
                float sx[3], sy[3], sz[3], light[3];
                for (int k = 0; k < 3; k++) {
                    const M2Vertex& v = model.data->m_vertices[model.skin->m_vertices[model.skin->m_indices[section.m_indexStart + i + k]]];
                    C3Vector p(0, 0, 0), n(0, 0, 0);
                    for (int w = 0; w < 4 && v.m_weights.b[w]; w++) {
                        const C44Matrix& b = bones[v.m_indices.b[w]];
                        const float share = v.m_weights.b[w] / 255.0f;
                        p = p + Through(v.m_position, b) * share;
                        const C3Vector& a = v.m_normal;
                        n = n + C3Vector(a.x * b.a0 + a.y * b.b0 + a.z * b.c0, a.x * b.a1 + a.y * b.b1 + a.z * b.c1, a.x * b.a2 + a.y * b.b2 + a.z * b.c2) * share;
                    }
                    p.x -= m.place.x; p.y -= m.place.y;
                    sx[k] = width * 0.5f + Dot(p, right) * zoom; sy[k] = height * 0.9f - p.z * zoom; sz[k] = Dot(p, to);
                    light[k] = 0.25f + 0.75f * std::max(0.0f, (Dot(n, to) * 0.6f + Dot(n, right) * 0.3f + n.z * 0.7f) / std::max(1e-6f, Length(n)));
                }
                const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
                if (fabsf(area) < 1e-6f) continue;
                for (int y = std::max(0, int(std::min({sy[0], sy[1], sy[2]}))); y <= std::min(height - 1, int(std::max({sy[0], sy[1], sy[2]})) + 1); y++)
                for (int x = std::max(0, int(std::min({sx[0], sx[1], sx[2]}))); x <= std::min(width - 1, int(std::max({sx[0], sx[1], sx[2]})) + 1); x++) {
                    const float px = x + 0.5f, py = y + 0.5f;
                    const float a = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area, b = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area, c = 1 - a - b;
                    if (a < 0 || b < 0 || c < 0) continue;
                    const float z = a * sz[0] + b * sz[1] + c * sz[2];
                    if (z <= depth[size_t(y) * width + x]) continue;
                    depth[size_t(y) * width + x] = z;
                    const float l = a * light[0] + b * light[1] + c * light[2];
                    uint8_t* pixel = &image[(size_t(y) * width + x) * 3];
                    const bool hair = biped && section.m_skinSectionId && section.m_skinSectionId < 100;
                    pixel[0] = uint8_t((hair ? 170 : 130) * l); pixel[1] = uint8_t((hair ? 120 : 170) * l); pixel[2] = uint8_t((hair ? 70 : 220) * l);
                }
            }
        }
        std::fwrite(image.data(), 1, image.size(), out);
    }
    std::fclose(out);
    delete player.silly;
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "film")) return Film(argc - 2, argv + 2);
    for (int i = 2; i + 1 < argc; i += 2) Check(argv[i], argv[i + 1]);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
