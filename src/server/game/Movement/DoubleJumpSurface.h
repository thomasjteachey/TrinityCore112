/*
 * DoubleJumpSurface.h - legit-ground lookup for the double jump.
 *
 * SHARED FILE: an identical copy lives in the client DLL
 * (clientedits/src/djsurface.h). Keep the two byte-identical so the client's
 * prediction and the server's enforcement apply exactly the same rule.
 *
 * Data: contrib/doublejump/djsurf_gen.py flood-fills a map's navmesh from known
 * start points (plus ordinary jumps and drops) and writes <map>.djs: for every
 * grid cell, the heights of the walkable surfaces a player can reach WITHOUT a
 * double jump. Everything else (roofs, wall tops, out-of-bounds terrain, ground
 * with no navmesh) is absent.
 *
 * Rule: a point of ground is legit when some reachable surface lies within
 * kNearRadius sideways and between kDownTol below and kUpTol above it - i.e.
 * the ground is the navmesh itself, or something an ordinary jump from it
 * already reaches. No height caps, no area lists.
 *
 * Plain C++ with no dependencies (the DLL builds it with MSVC /MT, the server
 * with its own toolchain).
 */

#ifndef DOUBLE_JUMP_SURFACE_H
#define DOUBLE_JUMP_SURFACE_H

#include <stdint.h>
#include <string.h>
#include <math.h>

namespace DoubleJump
{
    static const uint32_t kMagic  = 0x31534A44;   // "DJS1"
    static const uint32_t kFormat = 1;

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
#pragma pack(pop)
    // File = FileHeader, uint8 count[width*height] (row-major, y outer),
    // zero pad to an even offset, int16 z[zCount] (cell order, each cell's run
    // ascending).

    class Surface
    {
    public:
        Surface() : m_start(0), m_z(0) { memset(&m_h, 0, sizeof(m_h)); }
        ~Surface() { Clear(); }

        void Clear()
        {
            delete[] m_start;
            delete[] m_z;
            m_start = 0;
            m_z = 0;
            memset(&m_h, 0, sizeof(m_h));
        }

        bool     Loaded() const      { return m_start != 0; }
        uint32_t MapId() const       { return m_h.mapId; }
        uint32_t DataVersion() const { return m_h.dataVersion; }

        // Copies what it needs; `data` can be freed afterwards.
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

        // Is (x, y, groundZ) ground a player may stand on without having needed
        // a double jump to get there?
        bool IsLegitGround(float x, float y, float groundZ) const
        {
            if (!Loaded() || !(groundZ == groundZ))   // NaN guard
                return false;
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

            float const lo = groundZ - kUpTol;     // nav z >= ground - up tolerance
            float const hi = groundZ + kDownTol;   // nav z <= ground + down tolerance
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

        FileHeader m_h;
        uint32_t*  m_start;
        int16_t*   m_z;
    };
}

#endif
