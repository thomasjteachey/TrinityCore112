// Offline test of WoW/Common/ComponentCore/GearPaint.cpp; built and run by test_gear_paint.py.
#include <cstdio>
#include <cstdlib>
#include "WoW/Common/ComponentCore/GearPaint.h"

static int s_failed = 0;
#define CHECK(what) do { if (!(what)) { printf("FAILED line %d: %s\n", __LINE__, #what); s_failed++; } } while (0)

static MipBits* Picture(int32_t size, uint32_t levels) {
    auto* bits = static_cast<MipBits*>(calloc(levels, sizeof(C4Pixel*)));
    for (uint32_t i = 0; i < levels; i++) {
        bits->m_mip[i] = static_cast<C4Pixel*>(calloc((size >> i) * (size >> i), sizeof(C4Pixel)));
    }
    return bits;
}

static void Cover(MipBits* bits, int32_t size, uint32_t levels, int32_t from, uint8_t value) {   // columns from `from` on
    for (uint32_t i = 0; i < levels; i++) {
        const int32_t n = size >> i;
        for (int32_t y = 0; y < n; y++) for (int32_t x = from >> i; x < n; x++) bits->m_mip[i][y * n + x] = { value, value, value, 255 };
    }
}

int main() {
    using namespace GearPaint;
    Painting one;
    CHECK(one.Empty());
    const uint8_t red = one.ColorCell(0xFF0000);
    CHECK(red == 1 && one.ColorCell(0xFF0000) == 1 && one.ColorCell(0x0000FF) == 2);
    for (int32_t y = 0; y < 64; y++) for (int32_t x = 0; x < kSize; x++) one.cells[y * kSize + x] = red;
    CHECK(!one.Empty());

    // there and back; damaged and hostile data
    const std::vector<uint8_t> packed = Pack(one);
    printf("a plain painting: %zu bytes\n", packed.size());
    Painting two;
    CHECK(Unpack(packed.data(), packed.size(), two) && two.cells == one.cells && two.colors == one.colors);
    CHECK(!Unpack(packed.data(), packed.size() / 2, two));
    CHECK(!Unpack(nullptr, 0, two));
    for (size_t i = 0; i < packed.size(); i++) {
        std::vector<uint8_t> bad = packed;
        bad[i] ^= 0x55;
        Unpack(bad.data(), bad.size(), two);        // may not crash
    }
    Painting wrong = one;
    wrong.cells[5] = 200;                           // a color it does not have
    const std::vector<uint8_t> hostile = Pack(wrong);
    CHECK(!Unpack(hostile.data(), hostile.size(), two));

    // more colors than fit: unused ones go first, then the nearest is taken
    Painting many;
    for (uint32_t i = 0; i < kColors; i++) many.cells[i] = many.ColorCell(i * 3);
    many.cells[0] = 0;
    const uint8_t late = many.ColorCell(0xFFFFFF);
    CHECK(late == kColors && many.colors.size() == kColors && many.colors[many.cells[1] - 1] == 3);
    many.cells[0] = late;                           // now all of them are in use
    CHECK(many.colors[many.ColorCell(0x000004) - 1] == 3 || many.colors[many.ColorCell(0x000004) - 1] == 6);

    // an armor that covers the right half, on a grey body, at 256 and at 512
    const Canvas canvas(one);
    for (int32_t size = 256; size <= 512; size *= 2) {
        const uint32_t levels = size == 256 ? 8 : 9;
        const C2iVector pos(0, 0), extent(size / 2, size / 4);
        MipBits* body = Picture(size, levels);
        MipBits* black = Picture(size, levels);
        MipBits* white = Picture(size, levels);
        Cover(body, size, levels, 0, 128);
        Fill(black, pos, extent, size, levels, 0);
        Fill(white, pos, extent, size, levels, 255);
        Cover(black, size, levels, size / 4, 90);
        Cover(white, size, levels, size / 4, 90);
        CHECK(canvas.Covers(pos, extent, size) && !canvas.Covers(C2iVector(size / 2, size * 7 / 8), C2iVector(size / 2, size / 8), size));
        canvas.Blend(body, black, white, pos, extent, size, levels);
        for (uint32_t level = 0; level < 4; level++) {
            const int32_t n = size >> level;
            const C4Pixel skin = body->m_mip[level][(n / 16) * n + n / 8];
            const C4Pixel armor = body->m_mip[level][(n / 16) * n + n * 3 / 8];
            const C4Pixel outside = body->m_mip[level][(n / 16) * n + n * 3 / 4];
            CHECK(skin.m_r == 128 && skin.m_g == 128 && skin.m_b == 128);
            CHECK(armor.m_r > 200 && armor.m_g < 8 && armor.m_b < 8);
            CHECK(outside.m_r == 128 && outside.m_g == 128);
        }
    }

    // the face is never painted
    Painting face;
    const uint8_t blue = face.ColorCell(0x0000FF);
    face.cells.fill(blue);
    CHECK(!Canvas(face).Covers(C2iVector(0, 320), C2iVector(256, 192), 512));

    printf(s_failed ? "%d FAILED\n" : "OK\n", s_failed);
    return s_failed != 0;
}
