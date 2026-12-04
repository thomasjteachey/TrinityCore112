// djsurf_tiled.cpp - tile-by-tile legit-surface generator for big maps (DJS2).
//
// Same rule as djsurf_gen.py (which drives this binary for continents, see its
// --tiled mode), built to fit a continent in a few hundred MB:
//
//   1. Islands. Every navmesh polygon of every mmtile gets a global id. Detour
//      neighbour links join polygons inside a tile; external (tile border)
//      edges are matched against the opposite edges of the next tile the way
//      Detour's connectExtLinks does (same border line, overlapping span,
//      heights within walkableClimb), so an island runs across tiles.
//   2. Flood fill from the seeds' islands. An island is reached when one of its
//      samples is one ordinary move away from a reached sample: a jump up of at
//      most JUMP_UP within JUMP_REACH, or a drop within a running jump's reach
//      (capped MAX_REACH = 16 yd). Moves start only from the EDGE of a reached
//      island (a sample with a neighbour cell its island does not cover): you
//      walk off a floor at its edge, never through it. Tiles are processed with
//      their 8 neighbours loaded, so the 16 yd reach crosses tile borders.
//   3. Output: per DJS2 tile, the legit heights of every cell (override boxes
//      applied, each legit surface grown by one cell - --no-pad turns that off;
//      Recast's navmesh stops short of every rim by the agent radius), encoded as described in DoubleJumpSurface.h, then decoded
//      again with that header and compared (self-check).
//
// Build: g++ -O2 -std=c++17 -I<dir of DoubleJumpSurface.h> djsurf_tiled.cpp -o djsurf_tiled
// Run:   djsurf_tiled --mmaps DIR --map N --out DIR --seeds FILE [--boxes FILE]
//                     [--overview-scale 4] [--crop NAME X0 Y0 X1 Y1]... [--cache 120] [--keep-steep]
// seeds file: "x y z" per line. boxes file: "legit|forbid x1 y1 z1 x2 y2 z2" per line.
// Class maps (<map>_<name>.cls, uint8 per pixel, as seen from above: 0 no
// navmesh, 1 top surface legit, 2 nothing legit, 3 prohibited top over legit
// ground) are turned into PNGs by djsurf_gen.py.

#include "DoubleJumpSurface.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <dirent.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    // Must match djsurf_gen.py.
    const double JUMP_SPEED = 7.95577;
    const double GRAVITY = 19.29110527;
    const double APEX = JUMP_SPEED * JUMP_SPEED / (2 * GRAVITY);
    const double T_UP = JUMP_SPEED / GRAVITY;
    const double RUN_SPEED = 7.0;
    const double SPEED_FACTOR = 1.3;
    const double JUMP_UP = 1.75;
    const double JUMP_REACH = 2.0;
    const double MAX_REACH = 16.0;
    const double DEDUPE_Z = 0.25;
    const int MAX_PER_CELL = 32;

    // DJS2 grid = ADT tiles: 64 x 64 tiles of 533 cells over +-32 * 533.33 yd.
    const int TILES = 64;
    const int TC = 533;
    const float ORIGIN = (float)(-32.0 * (1600.0 / 3.0));
    const float CS = (float)((1600.0 / 3.0) / TC);

    const uint32_t MMAP_MAGIC = 0x4D4D4150;
    const uint32_t DT_MAGIC = ('D' << 24) | ('N' << 16) | ('A' << 8) | 'V';

    double DropReach(double h)
    {
        return std::min(MAX_REACH, RUN_SPEED * SPEED_FACTOR * (T_UP + std::sqrt(2 * (APEX + h) / GRAVITY)));
    }

    double Now()
    {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    int CellOf(double v) { return (int)std::floor((v - (double)ORIGIN) / (double)CS); }
    double CellCenter(int g) { return (double)ORIGIN + (g + 0.5) * (double)CS; }

    bool ReadFile(std::string const& path, std::vector<uint8_t>& out)
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return false;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        out.resize(n > 0 ? size_t(n) : 0);
        bool ok = n > 0 && fread(out.data(), 1, out.size(), f) == out.size();
        fclose(f);
        return ok;
    }

    struct V3 { float x, y, z; };   // WoW coordinates

    struct ParsedPoly
    {
        std::vector<V3> verts;
        std::vector<V3> tris;          // 3 per triangle
        std::vector<int> nb;           // local neighbours
        std::vector<std::pair<int, int>> ext; // (edge index, side) of external edges
        bool offmesh = false;
    };

    struct ParsedTile
    {
        float bmin[3], bmax[3];        // recast
        float climb = 1.0f;
        std::vector<ParsedPoly> polys;
    };

    bool gKeepSteep = false;
    bool gPad = true;          // --no-pad: no one-cell growth of legit surfaces
    double gMaxSlope = 0;      // --max-slope DEG: drop polygons mostly steeper (0 = off)

    inline uint32_t Align4(uint32_t n) { return (n + 3) & ~3u; }

    bool ParseTile(std::vector<uint8_t> const& b, ParsedTile& t, std::string const& path)
    {
        auto u32 = [&](size_t o) { uint32_t v; memcpy(&v, &b[o], 4); return v; };
        auto f32 = [&](size_t o) { float v; memcpy(&v, &b[o], 4); return v; };
        auto u16 = [&](size_t o) { uint16_t v; memcpy(&v, &b[o], 2); return v; };
        if (b.size() < 120 || u32(0) != MMAP_MAGIC)
        {
            fprintf(stderr, "%s: not an mmtile\n", path.c_str());
            return false;
        }
        size_t const o = 20;
        if (u32(o) != DT_MAGIC)
        {
            fprintf(stderr, "%s: bad Detour magic\n", path.c_str());
            return false;
        }
        int32_t h[15];
        memcpy(h, &b[o], sizeof(h));
        uint32_t polyCount = h[6], vertCount = h[7], maxLink = h[8], dmCount = h[9], dvCount = h[10], dtCount = h[11];
        t.climb = f32(o + 60 + 8);
        for (int i = 0; i < 3; ++i)
        {
            t.bmin[i] = f32(o + 72 + 4 * i);
            t.bmax[i] = f32(o + 84 + 4 * i);
        }
        size_t p = o + Align4(100);
        size_t const pVerts = p;
        p += Align4(12 * vertCount);
        size_t const pPolys = p;
        p += Align4(32 * polyCount);
        p += Align4(16 * maxLink);
        size_t const pDm = p;
        p += Align4(12 * dmCount);
        size_t const pDv = p;
        p += Align4(12 * dvCount);
        size_t const pDt = p;
        if (pDt + 4 * (size_t)dtCount > b.size())
        {
            fprintf(stderr, "%s: truncated\n", path.c_str());
            return false;
        }
        auto rv = [&](uint32_t i) { size_t q = pVerts + 12 * (size_t)i; return V3{ f32(q + 8), f32(q), f32(q + 4) }; };
        auto dv = [&](uint32_t i) { size_t q = pDv + 12 * (size_t)i; return V3{ f32(q + 8), f32(q), f32(q + 4) }; };

        t.polys.resize(polyCount);
        for (uint32_t i = 0; i < polyCount; ++i)
        {
            size_t q = pPolys + 32 * (size_t)i;
            uint8_t vc = b[q + 30], at = b[q + 31];
            ParsedPoly& pp = t.polys[i];
            // Off-mesh connections, and steep ground (55-70 degrees, NAV_AREA_GROUND_STEEP
            // = 10): the mmaps generator keeps that for creatures in combat, players
            // slide off it. Kept, it carries the flood up every mountainside.
            if ((at >> 6) == 1 || vc == 0 || (!gKeepSteep && (at & 0x3F) == 10))
            {
                pp.offmesh = true;
                continue;
            }
            for (int k = 0; k < vc; ++k)
                pp.verts.push_back(rv(u16(q + 4 + 2 * k)));
            for (int k = 0; k < vc; ++k)
            {
                uint16_t n = u16(q + 16 + 2 * k);
                if (!n)
                    continue;
                if (n & 0x8000)
                    pp.ext.push_back({ k, n & 0xFF });
                else
                    pp.nb.push_back(n - 1);
            }
            if (i < dmCount)
            {
                size_t d = pDm + 12 * (size_t)i;
                uint32_t vb = u32(d), tb = u32(d + 4);
                uint8_t tcnt = b[d + 9];
                for (uint32_t k = 0; k < tcnt; ++k)
                {
                    size_t tq = pDt + 4 * (size_t)(tb + k);
                    for (int m = 0; m < 3; ++m)
                    {
                        uint8_t idx = b[tq + m];
                        pp.tris.push_back(idx < vc ? pp.verts[idx] : dv(vb + (idx - vc)));
                    }
                }
            }
            if (pp.tris.empty())
                for (int k = 1; k + 1 < vc; ++k)
                {
                    pp.tris.push_back(pp.verts[0]);
                    pp.tris.push_back(pp.verts[k]);
                    pp.tris.push_back(pp.verts[k + 1]);
                }
            if (gMaxSlope > 0)
            {
                // Mostly (by area) steeper than --max-slope: not ground a player walks.
                double steep = 0, all = 0;
                double const cosMax = std::cos(gMaxSlope * M_PI / 180.0);
                for (size_t k = 0; k + 2 < pp.tris.size(); k += 3)
                {
                    V3 const& a = pp.tris[k];
                    V3 const& b = pp.tris[k + 1];
                    V3 const& c = pp.tris[k + 2];
                    double const ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
                    double const vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
                    double const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                    double const len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len < 1e-9)
                        continue;
                    all += len;
                    if (std::fabs(nz) / len < cosMax)
                        steep += len;
                }
                if (all > 0 && steep > 0.5 * all)
                {
                    pp.offmesh = true;
                    pp.tris.clear();
                }
            }
        }
        return true;
    }

    template <class Emit>
    void RasterTri(V3 const& a, V3 const& b, V3 const& c, Emit emit)
    {
        double const det = (double)(b.y - c.y) * (a.x - c.x) + (double)(c.x - b.x) * (a.y - c.y);
        if (std::fabs(det) < 1e-9)
            return;
        int gx0 = CellOf(std::min({ a.x, b.x, c.x })), gx1 = CellOf(std::max({ a.x, b.x, c.x }));
        int gy0 = CellOf(std::min({ a.y, b.y, c.y })), gy1 = CellOf(std::max({ a.y, b.y, c.y }));
        bool hit = false;
        for (int gx = gx0; gx <= gx1; ++gx)
        {
            double const px = CellCenter(gx);
            for (int gy = gy0; gy <= gy1; ++gy)
            {
                double const py = CellCenter(gy);
                double const l1 = ((b.y - c.y) * (px - c.x) + (c.x - b.x) * (py - c.y)) / det;
                double const l2 = ((c.y - a.y) * (px - c.x) + (a.x - c.x) * (py - c.y)) / det;
                double const l3 = 1 - l1 - l2;
                if (l1 >= -1e-6 && l2 >= -1e-6 && l3 >= -1e-6)
                {
                    emit(gx, gy, l1 * a.z + l2 * b.z + l3 * c.z);
                    hit = true;
                }
            }
        }
        if (!hit)   // sliver: keep its centroid
            emit(CellOf((a.x + b.x + c.x) / 3.0), CellOf((a.y + b.y + c.y) / 3.0), (a.z + b.z + c.z) / 3.0);
    }

    struct Box { bool legit; double x1, y1, z1, x2, y2, z2; };
    std::vector<Box> gForbid;       // forbid boxes: never legit, and no move starts inside one

    bool InForbid(double x, double y, double z)
    {
        for (Box const& b : gForbid)
            if (x >= std::min(b.x1, b.x2) && x <= std::max(b.x1, b.x2) && y >= std::min(b.y1, b.y2) &&
                y <= std::max(b.y1, b.y2) && z >= std::min(b.z1, b.z2) && z <= std::max(b.z1, b.z2))
                return true;
        return false;
    }

    // ------------------------------------------------------------------ state
    std::vector<std::string> gFiles;                 // mmtiles
    std::vector<uint32_t> gPolyBase;                 // first global poly id per file
    std::vector<std::vector<int>> gTileFiles;        // DJS2 tile -> files
    std::vector<uint32_t> gParent;                   // union-find over polys
    std::vector<uint32_t> gIsland;                   // poly -> island
    uint32_t gIslands = 0;
    std::vector<uint32_t> gIslandTileStart;          // CSR island -> DJS2 tiles
    std::vector<uint16_t> gIslandTiles;
    std::vector<uint32_t> gIslandSamples;            // samples per island (from the output pass)

    uint32_t Find(uint32_t k)
    {
        while (gParent[k] != k)
        {
            gParent[k] = gParent[gParent[k]];
            k = gParent[k];
        }
        return k;
    }

    void Union(uint32_t a, uint32_t b)
    {
        a = Find(a);
        b = Find(b);
        if (a != b)
            gParent[std::max(a, b)] = std::min(a, b);
    }

    // A rasterised DJS2 tile: per cell (row-major, y outer) its samples.
    struct Raster
    {
        std::vector<uint32_t> start;     // cells + 1
        std::vector<int16_t> z;          // eighths
        std::vector<uint32_t> isl;
        uint64_t lastUse = 0;
        int pin = 0;
        size_t Bytes() const { return start.size() * 4 + z.size() * 2 + isl.size() * 4; }
    };

    std::unordered_map<int, Raster*> gCache;
    size_t gCacheMax = 120;
    uint64_t gClock = 0;
    size_t gRasterBuilds = 0;

    void BuildRaster(int tile, Raster& r)
    {
        int const tx = tile % TILES, ty = tile / TILES;
        int const gx0 = tx * TC, gy0 = ty * TC;
        struct S { uint32_t cell; int16_t z; uint32_t isl; };
        std::vector<S> tmp;
        for (int fi : gTileFiles[tile])
        {
            std::vector<uint8_t> b;
            ParsedTile pt;
            if (!ReadFile(gFiles[fi], b) || !ParseTile(b, pt, gFiles[fi]))
                continue;
            for (size_t pi = 0; pi < pt.polys.size(); ++pi)
            {
                ParsedPoly const& pp = pt.polys[pi];
                if (pp.offmesh)
                    continue;
                uint32_t const isl = gIsland[gPolyBase[fi] + pi];
                for (size_t k = 0; k + 2 < pp.tris.size(); k += 3)
                    RasterTri(pp.tris[k], pp.tris[k + 1], pp.tris[k + 2], [&](int gx, int gy, double z) {
                        int lx = std::min(std::max(gx - gx0, 0), TC - 1);    // clamp float jitter at the border
                        int ly = std::min(std::max(gy - gy0, 0), TC - 1);
                        double zq = std::round(z * DoubleJump::kZScale);
                        zq = std::min(32767.0, std::max(-32768.0, zq));
                        tmp.push_back({ uint32_t(ly * TC + lx), int16_t(zq), isl });
                    });
            }
        }
        size_t const cells = (size_t)TC * TC;
        r.start.assign(cells + 1, 0);
        for (S const& s : tmp)
            ++r.start[s.cell + 1];
        for (size_t i = 0; i < cells; ++i)
            r.start[i + 1] += r.start[i];
        r.z.resize(tmp.size());
        r.isl.resize(tmp.size());
        std::vector<uint32_t> fill(r.start.begin(), r.start.end() - 1);
        for (S const& s : tmp)
        {
            uint32_t at = fill[s.cell]++;
            r.z[at] = s.z;
            r.isl[at] = s.isl;
        }
        ++gRasterBuilds;
    }

    Raster* GetRaster(int tx, int ty)
    {
        if (tx < 0 || ty < 0 || tx >= TILES || ty >= TILES)
            return nullptr;
        int const tile = ty * TILES + tx;
        if (gTileFiles[tile].empty())
            return nullptr;
        auto it = gCache.find(tile);
        if (it != gCache.end())
        {
            it->second->lastUse = ++gClock;
            return it->second;
        }
        while (gCache.size() >= gCacheMax)
        {
            auto victim = gCache.end();
            for (auto i = gCache.begin(); i != gCache.end(); ++i)
                if (!i->second->pin && (victim == gCache.end() || i->second->lastUse < victim->second->lastUse))
                    victim = i;
            if (victim == gCache.end())
                break;
            delete victim->second;
            gCache.erase(victim);
        }
        Raster* r = new Raster();
        BuildRaster(tile, *r);
        r->lastUse = ++gClock;
        gCache[tile] = r;
        return r;
    }

    // Cell lookup within a loaded 3x3 block (centre tile ctx, cty).
    struct Block
    {
        int ctx, cty;
        Raster* r[3][3];

        bool Cell(int gx, int gy, Raster*& rr, uint32_t& b, uint32_t& e) const
        {
            int const tx = (gx >= 0 ? gx / TC : -1) - ctx + 1;
            int const ty = (gy >= 0 ? gy / TC : -1) - cty + 1;
            if (tx < 0 || ty < 0 || tx > 2 || ty > 2 || !(rr = r[ty][tx]))
                return false;
            uint32_t const c = uint32_t((gy % TC) * TC + (gx % TC));
            b = rr->start[c];
            e = rr->start[c + 1];
            return b < e;
        }
    };

    std::vector<uint8_t> gReached;
    std::vector<uint8_t> gDirty;
    std::vector<std::unordered_set<uint32_t>> gDone;   // per tile: islands already used as sources there
    std::vector<uint32_t> gStamp;
    uint32_t gPass = 0;
    size_t gReachedCount = 0;

    void Reach(uint32_t isl)
    {
        if (gReached[isl])
            return;
        gReached[isl] = 1;
        ++gReachedCount;
        for (uint32_t i = gIslandTileStart[isl]; i < gIslandTileStart[isl + 1]; ++i)
            gDirty[gIslandTiles[i]] = 1;
    }

    // Offsets within MAX_REACH, with their distance.
    struct Off { int dx, dy; float dist; };
    std::vector<Off> gOffsets;

    size_t ProcessTile(int tile)
    {
        int const tx = tile % TILES, ty = tile / TILES;
        Block blk;
        blk.ctx = tx;
        blk.cty = ty;
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i)
            {
                blk.r[j][i] = GetRaster(tx + i - 1, ty + j - 1);
                if (blk.r[j][i])
                    ++blk.r[j][i]->pin;
            }
        Raster* r = blk.r[1][1];
        size_t sources = 0;
        // Coarse map of the 3x3 block: 16x16-cell squares holding any sample of an
        // island not reached yet. Reaching only grows, so a square found empty
        // here stays empty, and a source with nothing unreached around it is skipped.
        int const CB = 16, CW = (3 * TC + CB - 1) / CB;
        int const bx0 = (tx - 1) * TC, by0 = (ty - 1) * TC;
        std::vector<uint8_t> coarse;
        if (r)
        {
            coarse.assign(size_t(CW) * CW, 0);
            for (int j = 0; j < 3; ++j)
                for (int i = 0; i < 3; ++i)
                    if (Raster* nr = blk.r[j][i])
                        for (int ly = 0; ly < TC; ++ly)
                            for (int lx = 0; lx < TC; ++lx)
                            {
                                uint32_t const c = uint32_t(ly * TC + lx);
                                for (uint32_t k = nr->start[c]; k < nr->start[c + 1]; ++k)
                                    if (!gReached[nr->isl[k]])
                                    {
                                        coarse[size_t((j * TC + ly) / CB) * CW + (i * TC + lx) / CB] = 1;
                                        break;
                                    }
                            }
        }
        auto anyUnreachedNear = [&](int gx, int gy) {
            int const R = int(MAX_REACH) + 1;
            int const cx0 = std::max(0, (gx - R - bx0) / CB), cx1 = std::min(CW - 1, (gx + R - bx0) / CB);
            int const cy0 = std::max(0, (gy - R - by0) / CB), cy1 = std::min(CW - 1, (gy + R - by0) / CB);
            for (int cy = cy0; cy <= cy1; ++cy)
                for (int cx = cx0; cx <= cx1; ++cx)
                    if (coarse[size_t(cy) * CW + cx])
                        return true;
            return false;
        };
        if (r)
        {
            ++gPass;
            std::vector<uint32_t> batch;
            auto& done = gDone[tile];
            for (uint32_t isl : r->isl)
                if (gReached[isl] && gStamp[isl] != gPass && !done.count(isl))
                {
                    gStamp[isl] = gPass;
                    batch.push_back(isl);
                }
            if (!batch.empty())
            {
                int const gx0 = tx * TC, gy0 = ty * TC;
                for (int ly = 0; ly < TC; ++ly)
                    for (int lx = 0; lx < TC; ++lx)
                    {
                        uint32_t const c = uint32_t(ly * TC + lx);
                        for (uint32_t s = r->start[c]; s < r->start[c + 1]; ++s)
                        {
                            uint32_t const isl = r->isl[s];
                            if (gStamp[isl] != gPass)
                                continue;
                            int const gx = gx0 + lx, gy = gy0 + ly;
                            // Edge sample? Some neighbour cell without this island.
                            bool edge = false;
                            for (int dy = -1; dy <= 1 && !edge; ++dy)
                                for (int dx = -1; dx <= 1 && !edge; ++dx)
                                {
                                    if (!dx && !dy)
                                        continue;
                                    Raster* nr;
                                    uint32_t b, e;
                                    bool has = false;
                                    if (blk.Cell(gx + dx, gy + dy, nr, b, e))
                                        for (uint32_t k = b; k < e && !has; ++k)
                                            has = nr->isl[k] == isl;
                                    edge = !has;
                                }
                            if (!edge || !anyUnreachedNear(gx, gy))
                                continue;
                            double const zr = r->z[s] / (double)DoubleJump::kZScale;
                            if (!gForbid.empty() && InForbid(CellCenter(gx), CellCenter(gy), zr))
                                continue;
                            ++sources;
                            for (Off const& o : gOffsets)
                            {
                                Raster* nr;
                                uint32_t b, e;
                                if (!blk.Cell(gx + o.dx, gy + o.dy, nr, b, e))
                                    continue;
                                for (uint32_t k = b; k < e; ++k)
                                {
                                    uint32_t const j = nr->isl[k];
                                    if (gReached[j])
                                        continue;
                                    double const dz = nr->z[k] / (double)DoubleJump::kZScale - zr;
                                    bool ok = dz > 0 ? (dz <= JUMP_UP && o.dist <= JUMP_REACH) : (o.dist <= DropReach(-dz));
                                    if (ok)
                                        Reach(j);
                                }
                            }
                        }
                    }
                for (uint32_t isl : batch)
                    done.insert(isl);
            }
        }
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i)
                if (blk.r[j][i])
                    --blk.r[j][i]->pin;
        return sources;
    }

    // ------------------------------------------------------------------ output
    void PutVarint(std::vector<uint8_t>& o, uint32_t v)
    {
        while (v >= 0x80)
        {
            o.push_back(uint8_t(v | 0x80));
            v >>= 7;
        }
        o.push_back(uint8_t(v));
    }

    // counts[TC*TC], zs = runs in cell order. Mirrors Detail::DecodeTile.
    void EncodeTile(std::vector<uint8_t> const& counts, std::vector<int16_t> const& zs, std::vector<uint8_t>& o)
    {
        o.clear();
        uint32_t const zCount = (uint32_t)zs.size();
        o.resize(4);
        memcpy(o.data(), &zCount, 4);
        size_t const cells = counts.size();
        for (size_t c = 0; c < cells;)
        {
            size_t e = c;
            while (e < cells && counts[e] == counts[c])
                ++e;
            o.push_back(counts[c]);
            PutVarint(o, uint32_t(e - c));
            c = e;
        }
        int32_t const kNone = -0x7FFFFFFF;
        std::vector<int32_t> prev(TC, kNone), cur(TC, kNone);
        int32_t last = 0;
        size_t zi = 0;
        uint32_t acc = 0, nacc = 0;   // bit writer, low bit first
        auto put = [&](uint32_t v, uint32_t n) {
            for (uint32_t i = 0; i < n; ++i)
            {
                acc |= ((v >> i) & 1) << nacc;
                if (++nacc == 8)
                {
                    o.push_back(uint8_t(acc));
                    acc = nacc = 0;
                }
            }
        };
        auto big = [&](uint32_t v) {
            uint32_t n = 1;
            while (n < 24 && (v >> n))
                ++n;
            put(n, 5);
            put(v, n);
        };
        for (int y = 0; y < TC; ++y)
        {
            for (int x = 0; x < TC; ++x)
            {
                uint8_t const k = counts[size_t(y) * TC + x];
                if (!k)
                {
                    cur[x] = kNone;
                    continue;
                }
                int32_t const L = x ? cur[x - 1] : kNone, U = prev[x], UL = x ? prev[x - 1] : kNone;
                int32_t pred = (L != kNone && U != kNone && UL != kNone) ? L + U - UL
                             : L != kNone ? L : U != kNone ? U : last;
                int32_t const z0 = zs[zi++];
                int32_t const r = z0 - pred;
                int32_t const ar = r < 0 ? -r : r;
                if (r == 0)
                    put(0, 1);
                else if (ar == 1)
                {
                    put(1, 2);                       // bits 1, 0
                    put(r < 0, 1);
                }
                else if (ar <= 17)
                {
                    put(3, 3);                       // bits 1, 1, 0
                    put(uint32_t(ar - 2), 4);
                    put(r < 0, 1);
                }
                else
                {
                    put(7, 3);                       // bits 1, 1, 1
                    big(r < 0 ? uint32_t(-r) * 2 - 1 : uint32_t(r) * 2);
                }
                cur[x] = last = z0;
                int32_t zp = z0;
                for (int i = 1; i < k; ++i)
                {
                    int32_t const zn = zs[zi++];
                    big(uint32_t(zn - zp));
                    zp = zn;
                }
            }
            std::swap(prev, cur);
        }
        if (nacc)
            o.push_back(uint8_t(acc));
    }

    class FileReader : public DoubleJump::Reader
    {
    public:
        explicit FileReader(FILE* f) : _f(f) {}
        ~FileReader() override { fclose(_f); }
        bool Read(uint32_t offset, void* dst, uint32_t size) override
        {
            return fseek(_f, long(offset), SEEK_SET) == 0 && fread(dst, 1, size, _f) == size;
        }
    private:
        FILE* _f;
    };

    struct ClassMap
    {
        std::string name;
        int gx0, gy0, gx1, gy1;      // inclusive cell bounds
        int scale;
        int w, h;
        std::vector<uint8_t> px;     // north (+x) up, west (+y) left

        void Init()
        {
            w = (gy1 - gy0) / scale + 1;
            h = (gx1 - gx0) / scale + 1;
            px.assign(size_t(w) * h, 0);
        }
        // Downscaled pixels keep the worst class among their cells (2 > 3 > 1).
        void Put(int gx, int gy, uint8_t cls)
        {
            if (gx < gx0 || gx > gx1 || gy < gy0 || gy > gy1)
                return;
            int const col = (gy1 - gy) / scale, row = (gx1 - gx) / scale;
            uint8_t& p = px[size_t(row) * w + col];
            static const uint8_t rank[4] = { 0, 1, 3, 2 };
            if (rank[cls] > rank[p])
                p = cls;
        }
    };
}

int main(int argc, char** argv)
{
    std::string mmaps, out, seedsPath, boxesPath;
    int map = -1, overviewScale = 4;
    std::vector<ClassMap> maps;
    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        auto next = [&]() { if (i + 1 >= argc) { fprintf(stderr, "%s needs a value\n", a.c_str()); exit(2); } return std::string(argv[++i]); };
        if (a == "--mmaps") mmaps = next();
        else if (a == "--map") map = atoi(next().c_str());
        else if (a == "--out") out = next();
        else if (a == "--seeds") seedsPath = next();
        else if (a == "--boxes") boxesPath = next();
        else if (a == "--overview-scale") overviewScale = std::max(1, atoi(next().c_str()));
        else if (a == "--keep-steep") gKeepSteep = true;
        else if (a == "--no-pad") gPad = false;
        else if (a == "--max-slope") gMaxSlope = atof(next().c_str());
        else if (a == "--cache") gCacheMax = std::max<size_t>(16, atoi(next().c_str()));
        else if (a == "--crop")
        {
            ClassMap c;
            c.name = next();
            double x0 = atof(next().c_str()), y0 = atof(next().c_str()), x1 = atof(next().c_str()), y1 = atof(next().c_str());
            c.gx0 = CellOf(std::min(x0, x1));
            c.gx1 = CellOf(std::max(x0, x1));
            c.gy0 = CellOf(std::min(y0, y1));
            c.gy1 = CellOf(std::max(y0, y1));
            c.scale = 1;
            maps.push_back(c);
        }
        else
        {
            fprintf(stderr, "unknown argument %s\n", a.c_str());
            return 2;
        }
    }
    if (mmaps.empty() || out.empty() || seedsPath.empty() || map < 0)
    {
        fprintf(stderr, "usage: djsurf_tiled --mmaps DIR --map N --out DIR --seeds FILE [--boxes FILE] "
                        "[--overview-scale S] [--crop NAME X0 Y0 X1 Y1]... [--cache N]\n");
        return 2;
    }
    double const t0 = Now();

    std::vector<V3> seeds;
    if (FILE* f = fopen(seedsPath.c_str(), "r"))
    {
        V3 s;
        while (fscanf(f, "%f %f %f", &s.x, &s.y, &s.z) == 3)
            seeds.push_back(s);
        fclose(f);
    }
    std::vector<Box> boxes;
    if (!boxesPath.empty())
        if (FILE* f = fopen(boxesPath.c_str(), "r"))
        {
            char kind[16];
            Box b;
            while (fscanf(f, "%15s %lf %lf %lf %lf %lf %lf", kind, &b.x1, &b.y1, &b.z1, &b.x2, &b.y2, &b.z2) == 7)
            {
                b.legit = !strcmp(kind, "legit");
                boxes.push_back(b);
                if (!b.legit)
                    gForbid.push_back(b);
            }
            fclose(f);
        }
    if (seeds.empty())
    {
        fprintf(stderr, "map %d: no seeds\n", map);
        return 1;
    }

    // ---- files
    char prefix[16];
    snprintf(prefix, sizeof(prefix), "%03d", map);
    if (DIR* d = opendir(mmaps.c_str()))
    {
        while (dirent* e = readdir(d))
        {
            std::string n = e->d_name;
            size_t const pl = strlen(prefix);     // map id (3+ digits), then yyxx, then .mmtile
            if (n.size() == pl + 11 && n.compare(0, pl, prefix) == 0 && n.compare(pl + 4, 7, ".mmtile") == 0)
                gFiles.push_back(mmaps + "/" + n);
        }
        closedir(d);
    }
    std::sort(gFiles.begin(), gFiles.end());
    if (gFiles.empty())
    {
        fprintf(stderr, "no tiles for map %d in %s\n", map, mmaps.c_str());
        return 1;
    }

    // ---- pass 1: polys, islands
    struct Ext { float c, a0, a1, z0, z1, climb; uint32_t gid; uint8_t axis, plus; };
    std::vector<Ext> exts;
    gTileFiles.assign(TILES * TILES, {});
    std::vector<int> fileTile(gFiles.size(), -1);
    uint32_t total = 0;
    for (size_t fi = 0; fi < gFiles.size(); ++fi)
    {
        std::vector<uint8_t> b;
        ParsedTile pt;
        gPolyBase.push_back(total);
        if (!ReadFile(gFiles[fi], b) || !ParseTile(b, pt, gFiles[fi]))
            continue;
        // recast (x, y, z) -> WoW (z, x, y): WoW x = recast z, WoW y = recast x
        double const cx = (pt.bmin[2] + pt.bmax[2]) / 2, cy = (pt.bmin[0] + pt.bmax[0]) / 2;
        int const tx = CellOf(cx) / TC, ty = CellOf(cy) / TC;
        if (tx < 0 || ty < 0 || tx >= TILES || ty >= TILES)
        {
            fprintf(stderr, "%s: outside the 64x64 grid, skipped\n", gFiles[fi].c_str());
            continue;
        }
        fileTile[fi] = ty * TILES + tx;
        gTileFiles[ty * TILES + tx].push_back(int(fi));
        uint32_t const base = total;
        total += (uint32_t)pt.polys.size();
        gParent.resize(total);
        for (uint32_t i = base; i < total; ++i)
            gParent[i] = i;
        for (size_t pi = 0; pi < pt.polys.size(); ++pi)
        {
            ParsedPoly const& pp = pt.polys[pi];
            if (pp.offmesh)
                continue;
            for (int n : pp.nb)
                if (n >= 0 && size_t(n) < pt.polys.size() && !pt.polys[n].offmesh)
                    Union(base + uint32_t(pi), base + uint32_t(n));
            for (auto const& ed : pp.ext)
            {
                V3 const& a = pp.verts[ed.first];
                V3 const& c = pp.verts[(ed.first + 1) % pp.verts.size()];
                Ext x;
                x.gid = base + uint32_t(pi);
                x.climb = std::max(pt.climb, 0.5f) + 0.01f;
                if (std::fabs(a.x - c.x) < std::fabs(a.y - c.y))
                {   // border at constant x, runs along y
                    x.axis = 0;
                    x.c = (a.x + c.x) / 2;
                    bool const sw = a.y > c.y;
                    x.a0 = sw ? c.y : a.y; x.a1 = sw ? a.y : c.y;
                    x.z0 = sw ? c.z : a.z; x.z1 = sw ? a.z : c.z;
                    x.plus = x.c > (float)cx;
                }
                else
                {
                    x.axis = 1;
                    x.c = (a.y + c.y) / 2;
                    bool const sw = a.x > c.x;
                    x.a0 = sw ? c.x : a.x; x.a1 = sw ? a.x : c.x;
                    x.z0 = sw ? c.z : a.z; x.z1 = sw ? a.z : c.z;
                    x.plus = x.c > (float)cy;
                }
                exts.push_back(x);
            }
        }
        gPolyBase[fi] = base;
    }
    gPolyBase.push_back(total);

    // Match external edges: same border line, opposite sides, overlapping span, close heights.
    size_t joined = 0;
    {
        std::unordered_map<uint64_t, std::vector<uint32_t>> buckets;
        auto key = [](int axis, float c, int seg) {
            return (uint64_t(axis) << 62) ^ (uint64_t(uint32_t(int32_t(std::lround(c * 4)))) << 24) ^ uint64_t(uint32_t(seg) & 0xFFFFFF);
        };
        for (uint32_t i = 0; i < exts.size(); ++i)
        {
            Ext const& e = exts[i];
            for (int s = (int)std::floor(e.a0 / 16); s <= (int)std::floor(e.a1 / 16); ++s)
                buckets[key(e.axis, e.c, s)].push_back(i);
        }
        for (auto const& kv : buckets)
        {
            auto const& v = kv.second;
            for (size_t i = 0; i < v.size(); ++i)
                for (size_t j = i + 1; j < v.size(); ++j)
                {
                    Ext const& a = exts[v[i]];
                    Ext const& b = exts[v[j]];
                    if (a.plus == b.plus || a.axis != b.axis || std::fabs(a.c - b.c) > 0.1f)
                        continue;
                    float const lo = std::max(a.a0, b.a0), hi = std::min(a.a1, b.a1);
                    if (hi - lo < 0.01f)
                        continue;
                    auto zat = [](Ext const& e, float t) {
                        float const len = e.a1 - e.a0;
                        return len > 1e-6f ? e.z0 + (e.z1 - e.z0) * (t - e.a0) / len : e.z0;
                    };
                    float const climb = std::max(a.climb, b.climb);
                    if (std::fabs(zat(a, lo) - zat(b, lo)) <= climb || std::fabs(zat(a, hi) - zat(b, hi)) <= climb)
                    {
                        if (Find(a.gid) != Find(b.gid))
                            ++joined;
                        Union(a.gid, b.gid);
                    }
                }
        }
    }
    exts.clear();
    exts.shrink_to_fit();

    gIsland.resize(total);
    {
        std::vector<uint32_t> rootId(total, UINT32_MAX);
        for (uint32_t i = 0; i < total; ++i)
        {
            uint32_t const r = Find(i);
            if (rootId[r] == UINT32_MAX)
                rootId[r] = gIslands++;
            gIsland[i] = rootId[r];
        }
    }
    gParent.clear();
    gParent.shrink_to_fit();
    {
        std::vector<uint64_t> pairs;
        for (size_t fi = 0; fi < gFiles.size(); ++fi)
            if (fileTile[fi] >= 0)
                for (uint32_t g = gPolyBase[fi]; g < gPolyBase[fi + 1]; ++g)
                    pairs.push_back((uint64_t(gIsland[g]) << 16) | uint64_t(fileTile[fi]));
        std::sort(pairs.begin(), pairs.end());
        pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
        gIslandTileStart.assign(gIslands + 1, 0);
        for (uint64_t p : pairs)
            ++gIslandTileStart[(p >> 16) + 1];
        for (uint32_t i = 0; i < gIslands; ++i)
            gIslandTileStart[i + 1] += gIslandTileStart[i];
        gIslandTiles.resize(pairs.size());
        for (size_t i = 0; i < pairs.size(); ++i)
            gIslandTiles[i] = uint16_t(pairs[i] & 0xFFFF);
    }
    int usedTiles = 0;
    for (auto const& v : gTileFiles)
        usedTiles += !v.empty();
    printf("map %d: %zu mmtiles in %d tiles, %u polys, %zu cross-tile joins, %u islands (%.0f s)\n",
           map, gFiles.size(), usedTiles, total, joined, gIslands, Now() - t0);
    fflush(stdout);

    // ---- seeds
    gReached.assign(gIslands, 0);
    gStamp.assign(gIslands, 0);
    gDirty.assign(TILES * TILES, 0);
    gDone.resize(TILES * TILES);
    int seedsOn = 0, seedsOff = 0;
    for (V3 const& s : seeds)
    {
        int const gx = CellOf(s.x), gy = CellOf(s.y);
        uint32_t best = UINT32_MAX;
        double bd = 1e9;
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = -2; dy <= 2; ++dy)
            {
                int const cx = gx + dx, cy = gy + dy;
                if (cx < 0 || cy < 0)
                    continue;
                Raster* r = GetRaster(cx / TC, cy / TC);
                if (!r)
                    continue;
                uint32_t const c = uint32_t((cy % TC) * TC + (cx % TC));
                for (uint32_t k = r->start[c]; k < r->start[c + 1]; ++k)
                {
                    double const d = std::fabs(r->z[k] / (double)DoubleJump::kZScale - s.z) + std::abs(dx) + std::abs(dy);
                    if (d < bd)
                    {
                        bd = d;
                        best = r->isl[k];
                    }
                }
            }
        if (best == UINT32_MAX || bd > 6)
        {
            ++seedsOff;
            continue;
        }
        ++seedsOn;
        Reach(best);
    }
    printf("  seeds: %d on the navmesh, %d not (skipped), %zu islands seeded\n", seedsOn, seedsOff, gReachedCount);
    fflush(stdout);

    // ---- flood
    for (int dy = -int(MAX_REACH); dy <= int(MAX_REACH); ++dy)
        for (int dx = -int(MAX_REACH); dx <= int(MAX_REACH); ++dx)
        {
            float const d = float(std::hypot(dx, dy) * CS);
            if ((dx || dy) && d <= MAX_REACH)
                gOffsets.push_back({ dx, dy, d });
        }
    std::sort(gOffsets.begin(), gOffsets.end(), [](Off const& a, Off const& b) { return a.dist < b.dist; });
    for (int sweep = 1;; ++sweep)
    {
        size_t processed = 0, sources = 0;
        double const ts = Now();
        // Serpentine order keeps the 3x3 neighbourhoods in the raster cache.
        for (int ty = 0; ty < TILES; ++ty)
            for (int i = 0; i < TILES; ++i)
            {
                int const tx = (ty & 1) ? TILES - 1 - i : i;
                int const tile = ty * TILES + tx;
                if (!gDirty[tile])
                    continue;
                gDirty[tile] = 0;
                sources += ProcessTile(tile);
                ++processed;
            }
        printf("  sweep %d: %zu tiles, %zu edge samples, %zu islands legit, %zu rasters built (%.0f s)\n",
               sweep, processed, sources, gReachedCount, gRasterBuilds, Now() - ts);
        fflush(stdout);
        if (!processed)
            break;
    }
    printf("  flood fill: %zu islands legit, %zu prohibited\n", gReachedCount, size_t(gIslands) - gReachedCount);

    // ---- output
    int minTx = TILES, minTy = TILES, maxTx = -1, maxTy = -1;
    for (int t = 0; t < TILES * TILES; ++t)
        if (!gTileFiles[t].empty())
        {
            minTx = std::min(minTx, t % TILES);
            maxTx = std::max(maxTx, t % TILES);
            minTy = std::min(minTy, t / TILES);
            maxTy = std::max(maxTy, t / TILES);
        }
    {
        ClassMap ov;
        ov.name = "overview";
        ov.gx0 = minTx * TC;
        ov.gx1 = (maxTx + 1) * TC - 1;
        ov.gy0 = minTy * TC;
        ov.gy1 = (maxTy + 1) * TC - 1;
        ov.scale = overviewScale;
        maps.insert(maps.begin(), ov);
    }
    for (ClassMap& m : maps)
        m.Init();

    struct BadIsland { uint32_t samples = 0; int gx0 = INT32_MAX, gy0 = INT32_MAX, gx1 = INT32_MIN, gy1 = INT32_MIN; int16_t z0 = 32767, z1 = -32768; };
    std::unordered_map<uint32_t, BadIsland> bad;

    std::vector<DoubleJump::TileEntry> index(TILES * TILES);
    memset(index.data(), 0, index.size() * sizeof(index[0]));
    std::vector<std::vector<uint8_t>> blocks(TILES * TILES);
    size_t legitCells = 0, heights = 0, payload = 0, overrideHits = 0, padded = 0;
    gCacheMax = std::max<size_t>(16, gCacheMax);
    for (int t = 0; t < TILES * TILES; ++t)
    {
        if (gTileFiles[t].empty())
            continue;
        int const tx = t % TILES, ty = t / TILES;
        Raster* r = GetRaster(tx, ty);
        // Neighbour tiles for the edge padding (pinned while this tile is written).
        Block blk;
        blk.ctx = tx;
        blk.cty = ty;
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i)
            {
                blk.r[j][i] = (i == 1 && j == 1) ? r : GetRaster(tx + i - 1, ty + j - 1);
                if (blk.r[j][i])
                    ++blk.r[j][i]->pin;
            }
        // Legit heights of a neighbour cell, override boxes applied at that cell.
        auto legitAt = [&](int ngx, int ngy, std::vector<int16_t>& outZ) {
            Raster* nr;
            uint32_t b, e;
            if (!blk.Cell(ngx, ngy, nr, b, e))
                return;
            double const nx = CellCenter(ngx), ny = CellCenter(ngy);
            for (uint32_t k = b; k < e; ++k)
            {
                double const z = nr->z[k] / (double)DoubleJump::kZScale;
                bool g = gReached[nr->isl[k]] != 0;
                for (Box const& bx : boxes)
                    if (nx >= std::min(bx.x1, bx.x2) && nx <= std::max(bx.x1, bx.x2) &&
                        ny >= std::min(bx.y1, bx.y2) && ny <= std::max(bx.y1, bx.y2) &&
                        z >= std::min(bx.z1, bx.z2) && z <= std::max(bx.z1, bx.z2))
                        g = bx.legit;
                if (g)
                    outZ.push_back(nr->z[k]);
            }
        };
        std::vector<int16_t> nbZ;
        std::vector<uint8_t> counts(size_t(TC) * TC, 0);
        std::vector<int16_t> zs;
        std::vector<int16_t> run;
        for (int ly = 0; ly < TC; ++ly)
            for (int lx = 0; lx < TC; ++lx)
            {
                uint32_t const c = uint32_t(ly * TC + lx);
                int const gx = tx * TC + lx, gy = ty * TC + ly;
                double const wx = CellCenter(gx), wy = CellCenter(gy);
                run.clear();
                bool anyLegit = false, topLegit = false;
                int16_t topZ = -32768;
                for (uint32_t k = r->start[c]; k < r->start[c + 1]; ++k)
                {
                    double const z = r->z[k] / (double)DoubleJump::kZScale;
                    bool g = gReached[r->isl[k]] != 0;
                    for (Box const& b : boxes)
                        if (wx >= std::min(b.x1, b.x2) && wx <= std::max(b.x1, b.x2) &&
                            wy >= std::min(b.y1, b.y2) && wy <= std::max(b.y1, b.y2) &&
                            z >= std::min(b.z1, b.z2) && z <= std::max(b.z1, b.z2))
                        {
                            if (g != b.legit)
                                ++overrideHits;
                            g = b.legit;
                        }
                    if (g)
                        run.push_back(r->z[k]);
                    anyLegit |= g;
                    if (k == r->start[c] || r->z[k] >= topZ)
                    {
                        topZ = r->z[k];
                        topLegit = g;
                    }
                    if (!gReached[r->isl[k]])
                    {
                        BadIsland& bi = bad[r->isl[k]];
                        ++bi.samples;
                        bi.gx0 = std::min(bi.gx0, gx); bi.gx1 = std::max(bi.gx1, gx);
                        bi.gy0 = std::min(bi.gy0, gy); bi.gy1 = std::max(bi.gy1, gy);
                        bi.z0 = std::min(bi.z0, r->z[k]); bi.z1 = std::max(bi.z1, r->z[k]);
                    }
                }
                if (r->start[c] < r->start[c + 1])
                {
                    // What you see from above: the top surface legit (1), a
                    // prohibited top over legit ground (3), nothing legit (2).
                    uint8_t const cls = topLegit ? 1 : anyLegit ? 3 : 2;
                    for (ClassMap& m : maps)
                        m.Put(gx, gy, cls);
                }
                if (gPad)
                {
                    // Recast shrinks the navmesh by the agent radius from every
                    // edge and simplifies the outline, so the real rim of a
                    // floor, a ledge or a roof sits 1-2 yd outside the samples,
                    // beyond the rule's 1.5 yd reach. Grow every legit surface
                    // by one cell so the rim counts as what it belongs to.
                    nbZ.clear();
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            if (dx || dy)
                                legitAt(gx + dx, gy + dy, nbZ);
                    // Only where the cell has no legit height within kUpTol: on a
                    // slope every neighbour differs by up to ~1.5 yd, and those
                    // add nothing but bytes. A rim differs by far more.
                    for (int16_t z : nbZ)
                    {
                        bool near = false;
                        for (size_t q = 0; q < run.size() && !near; ++q)
                            near = std::abs(int(run[q]) - int(z)) <= int(DoubleJump::kUpTol * DoubleJump::kZScale);
                        if (!near && (gForbid.empty() || !InForbid(wx, wy, z / (double)DoubleJump::kZScale)))
                        {
                            run.push_back(z);
                            ++padded;
                        }
                    }
                }
                if (run.empty())
                    continue;
                std::sort(run.begin(), run.end());
                size_t n = 0;
                for (int16_t z : run)
                    if (!n || (z - zs.back()) / (double)DoubleJump::kZScale > DEDUPE_Z)
                    {
                        if (n == MAX_PER_CELL)
                            break;
                        zs.push_back(z);
                        ++n;
                    }
                counts[c] = uint8_t(n);
                ++legitCells;
            }
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i)
                if (blk.r[j][i])
                    --blk.r[j][i]->pin;
        if (zs.empty())
            continue;
        heights += zs.size();
        EncodeTile(counts, zs, blocks[t]);
        // Self-check: the shared header must read back exactly what we meant.
        DoubleJump::Tile back;
        if (!DoubleJump::Detail::DecodeTile(blocks[t].data(), uint32_t(blocks[t].size()), TC, back) ||
            memcmp(back.count, counts.data(), counts.size()) != 0 ||
            memcmp(back.z, zs.data(), zs.size() * 2) != 0)
        {
            fprintf(stderr, "tile %d,%d: encode/decode mismatch\n", tx, ty);
            return 1;
        }
        back.Free();
        payload += blocks[t].size();
    }

    uint32_t const version = uint32_t(time(nullptr));
    char name[64];
    snprintf(name, sizeof(name), "/%03d.djs", map);
    std::string const outPath = out + name;
    {
        FILE* f = fopen(outPath.c_str(), "wb");
        if (!f)
        {
            fprintf(stderr, "cannot write %s\n", outPath.c_str());
            return 1;
        }
        DoubleJump::FileHeader2 h;
        h.magic = DoubleJump::kMagic2;
        h.format = DoubleJump::kFormat2;
        h.mapId = uint32_t(map);
        h.dataVersion = version;
        h.cellSize = CS;
        h.originX = ORIGIN;
        h.originY = ORIGIN;
        h.tileCells = TC;
        h.tilesX = TILES;
        h.tilesY = TILES;
        uint32_t off = uint32_t(sizeof(h) + index.size() * sizeof(index[0]));
        for (int t = 0; t < TILES * TILES; ++t)
            if (!blocks[t].empty())
            {
                index[t].offset = off;
                index[t].size = uint32_t(blocks[t].size());
                off += index[t].size;
            }
        fwrite(&h, sizeof(h), 1, f);
        fwrite(index.data(), sizeof(index[0]), index.size(), f);
        for (auto const& b : blocks)
            if (!b.empty())
                fwrite(b.data(), 1, b.size(), f);
        fclose(f);
    }
    printf("  wrote %s: %zu legit cells, %zu heights, %zu bytes of tiles, dataVersion %u, %zu override flips, %zu padding heights offered\n",
           outPath.c_str(), legitCells, heights, payload, version, overrideHits, padded);

    // Read it back through the runtime class: every seed that hit the navmesh should be legit.
    {
        DoubleJump::Surface s;
        FILE* f = fopen(outPath.c_str(), "rb");
        fseek(f, 0, SEEK_END);
        uint32_t size = uint32_t(ftell(f));
        if (!s.Open(new FileReader(f), size, 9) || !s.Tiled() || s.MapId() != uint32_t(map))
        {
            fprintf(stderr, "runtime class refused %s\n", outPath.c_str());
            return 1;
        }
        int legit = 0;
        for (V3 const& sd : seeds)
            legit += s.IsLegitGround(sd.x, sd.y, sd.z);
        printf("  runtime check: %d of %zu seeds read back as legit ground (seeds off the navmesh or in forbid boxes are not)\n",
               legit, seeds.size());
    }

    for (ClassMap const& m : maps)
    {
        std::string const p = out + "/" + std::string(prefix) + "_" + m.name + ".cls";
        FILE* f = fopen(p.c_str(), "wb");
        if (!f)
            continue;
        uint32_t hdr[2] = { uint32_t(m.w), uint32_t(m.h) };
        fwrite("DJC1", 4, 1, f);
        fwrite(hdr, 4, 2, f);
        double bounds[4] = { CellCenter(m.gx0), CellCenter(m.gy0), CellCenter(m.gx1), CellCenter(m.gy1) };
        fwrite(bounds, 8, 4, f);
        fwrite(m.px.data(), 1, m.px.size(), f);
        fclose(f);
    }

    {
        std::vector<std::pair<uint32_t, BadIsland>> v(bad.begin(), bad.end());
        std::sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.second.samples > b.second.samples; });
        if (v.size() > 3000)
            v.resize(3000);
        std::string const p = out + "/" + std::string(prefix) + "_prohibited.json";
        if (FILE* f = fopen(p.c_str(), "w"))
        {
            fprintf(f, "[\n");
            for (size_t i = 0; i < v.size(); ++i)
            {
                BadIsland const& b = v[i].second;
                fprintf(f, " {\"samples\": %u, \"x\": [%.1f, %.1f], \"y\": [%.1f, %.1f], \"z\": [%.1f, %.1f]}%s\n",
                        b.samples, CellCenter(b.gx0), CellCenter(b.gx1), CellCenter(b.gy0), CellCenter(b.gy1),
                        b.z0 / 8.0, b.z1 / 8.0, i + 1 < v.size() ? "," : "");
            }
            fprintf(f, "]\n");
            fclose(f);
        }
    }
    printf("  done in %.0f s\n", Now() - t0);
    return 0;
}
