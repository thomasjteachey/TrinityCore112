/*
 * DoubleJumpSurface.h - legit-ground lookup for the double jump.
 *
 * SHARED FILE: an identical copy lives in the client DLL
 * (clientedits/src/djsurface.h). Keep the two byte-identical so the client's
 * prediction and the server's enforcement apply exactly the same rule.
 *
 * Data: contrib/doublejump/djsurf_gen.py (small maps, DJS1) and
 * djsurf_tiled.cpp (continents, DJS2) flood-fill a map's navmesh from known
 * start points (plus ordinary jumps and drops) and write <map>.djs: for every
 * grid cell, the heights of the walkable surfaces a player can reach WITHOUT a
 * double jump. Everything else (roofs, wall tops, out-of-bounds terrain, ground
 * with no navmesh) is absent.
 *
 * Rule: a point of ground is legit when some reachable surface lies within
 * kNearRadius sideways and between kDownTol below and kUpTol above it - i.e.
 * the ground is the navmesh itself, or something an ordinary jump from it
 * already reaches. No height caps, no area lists.
 *
 * Two file formats, one rule:
 *   DJS1 - one flat grid, loaded whole (battlegrounds, arenas).
 *   DJS2 - the map cut into tiles of tileCells x tileCells cells (the generator
 *          uses ADT tiles: 533 cells of 533.33/533 yd), each block compressed
 *          on its own behind a tile index. Blocks are read and inflated only
 *          when a lookup needs them; Focus() keeps the 3x3 around the player
 *          and drops the rest, and a small LRU caps the total.
 *
 * Plain C++ with no dependencies (the DLL builds it with MSVC /MT, the server
 * with its own toolchain). Not thread safe: a DJS2 lookup loads tiles, so
 * callers sharing a Surface across threads must lock around it.
 */

#ifndef DOUBLE_JUMP_SURFACE_H
#define DOUBLE_JUMP_SURFACE_H

#include <stdint.h>
#include <string.h>
#include <math.h>

namespace DoubleJump
{
    static const uint32_t kMagic   = 0x31534A44;   // "DJS1"
    static const uint32_t kFormat  = 1;
    static const uint32_t kMagic2  = 0x32534A44;   // "DJS2"
    static const uint32_t kFormat2 = 2;

    // 3.3.5 movement constants (client: jump launch = -7.955547 at CMovement+0xB8).
    static const float kJumpSpeed = 7.955547f;     // yd/s upward at launch ([0xAA33DC] = -7.955547)
    static const float kGravity   = 19.29110527f;  // yd/s^2
    static const float kJumpApex  = kJumpSpeed * kJumpSpeed / (2.0f * kGravity); // ~1.64 yd

    // Landing rule.
    static const float kNearRadius = 1.5f;   // yd sideways
    static const float kUpTol      = 1.75f;  // ground up to this far above reachable nav (ordinary jump)
    static const float kDownTol    = 1.0f;   // ground up to this far below it (navmesh detail error)
    static const float kZScale     = 8.0f;   // z stored as int16 eighths of a yard

#pragma pack(push, 1)
    struct FileHeader
    {
        uint32_t magic;
        uint32_t format;
        uint32_t mapId;
        uint32_t dataVersion;   // generator timestamp; client and server should match
        float    cellSize;
        float    minX;
        float    minY;
        uint32_t width;         // cells along x
        uint32_t height;        // cells along y
        uint32_t zCount;
    };
    // DJS1 file = FileHeader, uint8 count[width*height] (row-major, y outer),
    // zero pad to an even offset, int16 z[zCount] (cell order, each cell's run
    // ascending).

    struct FileHeader2
    {
        uint32_t magic;         // kMagic2
        uint32_t format;        // kFormat2
        uint32_t mapId;
        uint32_t dataVersion;
        float    cellSize;
        float    originX;       // world x of cell column 0 of tile column 0
        float    originY;
        uint32_t tileCells;     // cells along a tile edge
        uint32_t tilesX;        // tile columns (along x)
        uint32_t tilesY;        // tile rows (along y)
    };
    struct TileEntry
    {
        uint32_t offset;        // from the start of the file
        uint32_t size;          // 0 = the tile holds no legit ground
    };
#pragma pack(pop)
    // DJS2 file = FileHeader2, TileEntry[tilesX * tilesY] (index ty * tilesX + tx),
    // then the blocks. Global cell (gx, gy) covers world
    // [originX + gx * cellSize, +cellSize) x [originY + gy * cellSize, +cellSize);
    // its tile is (gx / tileCells, gy / tileCells).
    //
    // Block (one tile; cells row-major, y outer, tileCells x tileCells):
    //   uint32 zCount
    //   counts: pairs (uint8 count, varint run >= 1) until every cell is covered
    //   heights: a bit stream (bytes read low bit first), per cell with count
    //   k > 0, in cell order:
    //     the first (lowest) z minus its prediction from the first z of the
    //       left (L), upper (U = previous row) and upper-left (UL) cells:
    //       L + U - UL if all three hold surfaces, else L, else U, else the last
    //       first z decoded in this block (0 at the start). Code:
    //         0              residual 0
    //         1 0 s          +1 / -1 (s = 1: negative)
    //         1 1 0 mmmm s   +-(2 + m), m = 4 bits
    //         1 1 1 Big      anything else, as zigzag (0, -1, 1, -2, ... =
    //                        0, 1, 2, 3, ...)
    //     k - 1 times Big: each further z minus the one below it (ascending).
    //   Big = 5 bits n (1..24), then n bits of the value.
    // varint = unsigned LEB128 (7 bits per byte, low first).
    // Bit fields are stored low bit first.

    // Random access to a surface file (the client and server bring their own I/O).
    class Reader
    {
    public:
        virtual ~Reader() {}
        virtual bool Read(uint32_t offset, void* dst, uint32_t size) = 0;
    };

    // One inflated DJS2 tile.
    struct Tile
    {
        uint8_t*  count;    // tileCells^2
        uint32_t* block;    // z index of the first surface of every 16th cell
        int16_t*  z;

        Tile() : count(0), block(0), z(0) {}
        void Free()
        {
            delete[] count;
            delete[] block;
            delete[] z;
            count = 0;
            block = 0;
            z = 0;
        }
    };

    namespace Detail
    {
        inline bool Varint(const uint8_t*& p, const uint8_t* end, uint32_t& v)
        {
            v = 0;
            for (int shift = 0; shift < 35; shift += 7)
            {
                if (p >= end)
                    return false;
                uint8_t const b = *p++;
                v |= (uint32_t)(b & 0x7F) << shift;
                if (!(b & 0x80))
                    return true;
            }
            return false;
        }

        struct Bits
        {
            const uint8_t* p;
            const uint8_t* end;
            uint32_t bit;        // next bit within *p

            bool Read(uint32_t n, uint32_t& v)
            {
                v = 0;
                for (uint32_t i = 0; i < n; ++i)
                {
                    if (p >= end)
                        return false;
                    v |= (uint32_t)((*p >> bit) & 1) << i;
                    if (++bit == 8)
                    {
                        bit = 0;
                        ++p;
                    }
                }
                return true;
            }

            bool Big(uint32_t& v)
            {
                uint32_t n;
                return Read(5, n) && n >= 1 && n <= 24 && Read(n, v);
            }
        };

        // Inflates one block into `t` (freed first). False on any malformed byte.
        inline bool DecodeTile(const uint8_t* data, uint32_t size, uint32_t tileCells, Tile& t)
        {
            t.Free();
            if (size < 4 || tileCells == 0 || tileCells > 1024)
                return false;
            const uint8_t* p = data + 4;
            const uint8_t* const end = data + size;
            uint32_t zCount;
            memcpy(&zCount, data, 4);
            uint32_t const cells = tileCells * tileCells;
            if (zCount > cells * 32u)                  // the generator keeps at most 32 per cell
                return false;

            t.count = new uint8_t[cells];
            t.block = new uint32_t[(cells + 15) / 16 + 1];
            t.z = new int16_t[zCount ? zCount : 1];

            bool ok = true;
            uint32_t sum = 0;
            for (uint32_t c = 0; c < cells && ok;)
            {
                uint32_t run;
                if (p >= end)
                {
                    ok = false;
                    break;
                }
                uint8_t const v = *p++;
                if (!Varint(p, end, run) || run == 0 || run > cells - c)
                {
                    ok = false;
                    break;
                }
                for (uint32_t i = 0; i < run; ++i, ++c)
                {
                    if ((c & 15) == 0)
                        t.block[c >> 4] = sum;
                    t.count[c] = v;
                    sum += v;
                }
            }
            if (ok && sum != zCount)
                ok = false;
            if (ok)
                t.block[(cells + 15) / 16] = sum;

            // Heights.
            int32_t const kNone = -0x7FFFFFFF;
            int32_t* rows = ok ? new int32_t[2 * tileCells] : 0;
            if (rows)
            {
                int32_t* prev = rows;
                int32_t* cur = rows + tileCells;
                for (uint32_t x = 0; x < tileCells; ++x)
                    prev[x] = kNone;
                int32_t last = 0;
                uint32_t zi = 0;
                Bits bits = { p, end, 0 };
                for (uint32_t y = 0; y < tileCells && ok; ++y)
                {
                    for (uint32_t x = 0; x < tileCells && ok; ++x)
                    {
                        uint8_t const k = t.count[y * tileCells + x];
                        if (!k)
                        {
                            cur[x] = kNone;
                            continue;
                        }
                        int32_t const L = x ? cur[x - 1] : kNone;
                        int32_t const U = prev[x];
                        int32_t const UL = x ? prev[x - 1] : kNone;
                        int32_t pred;
                        if (L != kNone && U != kNone && UL != kNone)
                            pred = L + U - UL;
                        else if (L != kNone)
                            pred = L;
                        else if (U != kNone)
                            pred = U;
                        else
                            pred = last;
                        int32_t resid = 0;
                        uint32_t b, m, sgn;
                        if (!bits.Read(1, b))
                        {
                            ok = false;
                            break;
                        }
                        if (b)
                        {
                            if (!bits.Read(1, b))
                            {
                                ok = false;
                                break;
                            }
                            if (!b)
                            {
                                if (!bits.Read(1, sgn))
                                {
                                    ok = false;
                                    break;
                                }
                                resid = sgn ? -1 : 1;
                            }
                            else
                            {
                                if (!bits.Read(1, b))
                                {
                                    ok = false;
                                    break;
                                }
                                if (!b)
                                {
                                    if (!bits.Read(4, m) || !bits.Read(1, sgn))
                                    {
                                        ok = false;
                                        break;
                                    }
                                    resid = sgn ? -(int32_t)(2 + m) : (int32_t)(2 + m);
                                }
                                else
                                {
                                    if (!bits.Big(m))
                                    {
                                        ok = false;
                                        break;
                                    }
                                    resid = (m & 1) ? -(int32_t)((m + 1) >> 1) : (int32_t)(m >> 1);
                                }
                            }
                        }
                        int32_t z = pred + resid;
                        if (z < -32768 || z > 32767)
                        {
                            ok = false;
                            break;
                        }
                        cur[x] = last = z;
                        t.z[zi++] = (int16_t)z;
                        for (uint8_t i = 1; i < k; ++i)
                        {
                            uint32_t d;
                            if (!bits.Big(d) || d > 65535u)
                            {
                                ok = false;
                                break;
                            }
                            z += (int32_t)d;
                            if (z > 32767)
                            {
                                ok = false;
                                break;
                            }
                            t.z[zi++] = (int16_t)z;
                        }
                    }
                    int32_t* swap = prev;
                    prev = cur;
                    cur = swap;
                }
                delete[] rows;
                if (ok && zi != zCount)
                    ok = false;
            }
            if (!ok)
                t.Free();
            return ok;
        }
    }

    class Surface
    {
    public:
        Surface() : m_start(0), m_z(0), m_reader(0), m_index(0), m_slots(0), m_maxTiles(0), m_clock(0)
        {
            memset(&m_h, 0, sizeof(m_h));
            memset(&m_h2, 0, sizeof(m_h2));
        }
        ~Surface() { Clear(); }

        void Clear()
        {
            delete[] m_start;
            delete[] m_z;
            m_start = 0;
            m_z = 0;
            memset(&m_h, 0, sizeof(m_h));
            if (m_slots)
                for (uint32_t i = 0; i < m_maxTiles; ++i)
                    m_slots[i].tile.Free();
            delete[] m_slots;
            delete[] m_index;
            delete m_reader;
            m_slots = 0;
            m_index = 0;
            m_reader = 0;
            m_maxTiles = 0;
            m_clock = 0;
            memset(&m_h2, 0, sizeof(m_h2));
        }

        bool     Loaded() const      { return m_start != 0 || m_index != 0; }
        bool     Tiled() const       { return m_index != 0; }
        uint32_t MapId() const       { return Tiled() ? m_h2.mapId : m_h.mapId; }
        uint32_t DataVersion() const { return Tiled() ? m_h2.dataVersion : m_h.dataVersion; }

        uint32_t TilesLoaded() const
        {
            uint32_t n = 0;
            for (uint32_t i = 0; i < m_maxTiles; ++i)
                n += m_slots[i].tx >= 0;
            return n;
        }

        // DJS1 from memory. Copies what it needs; `data` can be freed afterwards.
        bool Load(const uint8_t* data, size_t size)
        {
            Clear();
            if (!data || size < sizeof(FileHeader))
                return false;
            FileHeader h;
            memcpy(&h, data, sizeof(h));
            if (h.magic != kMagic || h.format != kFormat || !(h.cellSize > 0.1f) ||
                h.width == 0 || h.height == 0 || h.width > 8192 || h.height > 8192)
                return false;
            size_t const cells = (size_t)h.width * h.height;
            size_t off = sizeof(FileHeader);
            if (size < off + cells)
                return false;
            uint8_t const* counts = data + off;
            off += cells;
            off += off & 1;
            if (size < off + (size_t)h.zCount * 2)
                return false;

            uint32_t* start = new uint32_t[cells + 1];
            uint32_t run = 0;
            for (size_t i = 0; i < cells; ++i)
            {
                start[i] = run;
                run += counts[i];
            }
            start[cells] = run;
            if (run != h.zCount)
            {
                delete[] start;
                return false;
            }
            int16_t* z = new int16_t[h.zCount ? h.zCount : 1];
            if (h.zCount)
                memcpy(z, data + off, (size_t)h.zCount * 2);
            m_h = h;
            m_start = start;
            m_z = z;
            return true;
        }

        // DJS1 or DJS2 from a file. Takes ownership of `reader` (deleted on
        // failure and by Clear). A DJS1 file is read whole at once; a DJS2 file
        // keeps the reader and loads tiles on demand, at most maxTiles (>= 9) at
        // a time.
        bool Open(Reader* reader, uint32_t fileSize, uint32_t maxTiles)
        {
            Clear();
            uint32_t magic = 0;
            if (!reader || fileSize < 8 || !reader->Read(0, &magic, 4))
            {
                delete reader;
                return false;
            }
            if (magic == kMagic)
            {
                bool ok = false;
                if (fileSize <= 64u * 1024 * 1024)
                {
                    uint8_t* buf = new uint8_t[fileSize];
                    ok = reader->Read(0, buf, fileSize) && Load(buf, fileSize);
                    delete[] buf;
                }
                delete reader;
                return ok;
            }
            FileHeader2 h;
            if (magic != kMagic2 || fileSize < sizeof(h) || !reader->Read(0, &h, sizeof(h)) ||
                h.format != kFormat2 || !(h.cellSize > 0.1f) || h.tileCells == 0 || h.tileCells > 1024 ||
                h.tilesX == 0 || h.tilesY == 0 || h.tilesX > 256 || h.tilesY > 256)
            {
                delete reader;
                return false;
            }
            uint32_t const n = h.tilesX * h.tilesY;
            TileEntry* index = new TileEntry[n];
            if (fileSize < sizeof(h) + n * sizeof(TileEntry) ||
                !reader->Read(sizeof(h), index, n * (uint32_t)sizeof(TileEntry)))
            {
                delete[] index;
                delete reader;
                return false;
            }
            for (uint32_t i = 0; i < n; ++i)
                if (index[i].size && (index[i].offset > fileSize || index[i].size > fileSize - index[i].offset))
                    index[i].size = 0;                  // out of the file: treat as empty
            m_h2 = h;
            m_index = index;
            m_reader = reader;
            m_maxTiles = maxTiles < 9 ? 9 : maxTiles;
            m_slots = new Slot[m_maxTiles];
            return true;
        }

        // DJS2: make sure the 3x3 tiles around (x, y) are loaded and drop every
        // other tile. Cheap when nothing changed. No-op for DJS1.
        void Focus(float x, float y)
        {
            if (!Tiled())
                return;
            int tx, ty;
            if (!TileOf(x, y, tx, ty))
                return;
            for (uint32_t i = 0; i < m_maxTiles; ++i)
            {
                Slot& s = m_slots[i];
                if (s.tx >= 0 && (Abs(s.tx - tx) > 1 || Abs(s.ty - ty) > 1))
                {
                    s.tile.Free();
                    s.tx = s.ty = -1;
                }
            }
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    GetTile(tx + dx, ty + dy);
        }

        // Is (x, y, groundZ) ground a player may stand on without having needed
        // a double jump to get there?
        bool IsLegitGround(float x, float y, float groundZ)
        {
            if (!Loaded() || !(groundZ == groundZ))   // NaN guard
                return false;
            float const lo = groundZ - kUpTol;     // nav z >= ground - up tolerance
            float const hi = groundZ + kDownTol;   // nav z <= ground + down tolerance
            if (Tiled())
                return LegitTiled(x, y, lo, hi);

            float const cs = m_h.cellSize;
            int x0 = (int)floorf((x - kNearRadius - m_h.minX) / cs);
            int x1 = (int)floorf((x + kNearRadius - m_h.minX) / cs);
            int y0 = (int)floorf((y - kNearRadius - m_h.minY) / cs);
            int y1 = (int)floorf((y + kNearRadius - m_h.minY) / cs);
            if (x1 < 0 || y1 < 0 || x0 >= (int)m_h.width || y0 >= (int)m_h.height)
                return false;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 >= (int)m_h.width)  x1 = (int)m_h.width - 1;
            if (y1 >= (int)m_h.height) y1 = (int)m_h.height - 1;

            for (int cy = y0; cy <= y1; ++cy)
                for (int cx = x0; cx <= x1; ++cx)
                {
                    size_t const c = (size_t)cy * m_h.width + cx;
                    for (uint32_t i = m_start[c]; i < m_start[c + 1]; ++i)
                    {
                        float const nz = m_z[i] / kZScale;
                        if (nz >= lo && nz <= hi)
                            return true;
                    }
                }
            return false;
        }

    private:
        Surface(Surface const&);
        Surface& operator=(Surface const&);

        struct Slot
        {
            int32_t  tx, ty;     // -1 = free
            uint32_t lastUse;
            bool     bad;        // block failed to read or inflate: holds nothing
            Tile     tile;
            Slot() : tx(-1), ty(-1), lastUse(0), bad(false) {}
        };

        static int Abs(int v) { return v < 0 ? -v : v; }

        bool TileOf(float x, float y, int& tx, int& ty) const
        {
            float const span = m_h2.cellSize * m_h2.tileCells;
            float const fx = floorf((x - m_h2.originX) / span);
            float const fy = floorf((y - m_h2.originY) / span);
            if (!(fx >= 0.0f) || !(fy >= 0.0f) || fx >= (float)m_h2.tilesX || fy >= (float)m_h2.tilesY)
                return false;
            tx = (int)fx;
            ty = (int)fy;
            return true;
        }

        Tile const* GetTile(int tx, int ty)
        {
            if (tx < 0 || ty < 0 || tx >= (int)m_h2.tilesX || ty >= (int)m_h2.tilesY)
                return 0;
            TileEntry const& e = m_index[(uint32_t)ty * m_h2.tilesX + (uint32_t)tx];
            if (!e.size)
                return 0;
            ++m_clock;
            Slot* victim = 0;
            for (uint32_t i = 0; i < m_maxTiles; ++i)
            {
                Slot& s = m_slots[i];
                if (s.tx == tx && s.ty == ty)
                {
                    s.lastUse = m_clock;
                    return s.bad ? 0 : &s.tile;
                }
                if (!victim || (victim->tx >= 0 && (s.tx < 0 || s.lastUse < victim->lastUse)))
                    victim = &s;
            }
            victim->tile.Free();
            victim->tx = tx;
            victim->ty = ty;
            victim->lastUse = m_clock;
            uint8_t* buf = new uint8_t[e.size];
            victim->bad = !m_reader->Read(e.offset, buf, e.size) ||
                          !Detail::DecodeTile(buf, e.size, m_h2.tileCells, victim->tile);
            delete[] buf;
            return victim->bad ? 0 : &victim->tile;
        }

        bool LegitTiled(float x, float y, float lo, float hi)
        {
            float const cs = m_h2.cellSize;
            int const tc = (int)m_h2.tileCells;
            int const w = (int)m_h2.tilesX * tc;
            int const h = (int)m_h2.tilesY * tc;
            float const fx0 = floorf((x - kNearRadius - m_h2.originX) / cs);
            float const fx1 = floorf((x + kNearRadius - m_h2.originX) / cs);
            float const fy0 = floorf((y - kNearRadius - m_h2.originY) / cs);
            float const fy1 = floorf((y + kNearRadius - m_h2.originY) / cs);
            if (!(fx1 >= 0.0f) || !(fy1 >= 0.0f) || !(fx0 < (float)w) || !(fy0 < (float)h))
                return false;
            int x0 = fx0 < 0.0f ? 0 : (int)fx0;
            int y0 = fy0 < 0.0f ? 0 : (int)fy0;
            int x1 = fx1 >= (float)w ? w - 1 : (int)fx1;
            int y1 = fy1 >= (float)h ? h - 1 : (int)fy1;

            for (int gy = y0; gy <= y1; ++gy)
                for (int gx = x0; gx <= x1; ++gx)
                {
                    Tile const* t = GetTile(gx / tc, gy / tc);
                    if (!t)
                        continue;
                    uint32_t const c = (uint32_t)(gy % tc) * (uint32_t)tc + (uint32_t)(gx % tc);
                    uint32_t i = t->block[c >> 4];
                    for (uint32_t j = c & ~15u; j < c; ++j)
                        i += t->count[j];
                    for (uint32_t const e = i + t->count[c]; i < e; ++i)
                    {
                        float const nz = t->z[i] / kZScale;
                        if (nz >= lo && nz <= hi)
                            return true;
                    }
                }
            return false;
        }

        // DJS1
        FileHeader m_h;
        uint32_t*  m_start;
        int16_t*   m_z;

        // DJS2
        FileHeader2 m_h2;
        Reader*     m_reader;
        TileEntry*  m_index;
        Slot*       m_slots;
        uint32_t    m_maxTiles;
        uint32_t    m_clock;
    };
}

#endif
