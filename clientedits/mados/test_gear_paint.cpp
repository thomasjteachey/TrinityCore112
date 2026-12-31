// Offline test of WoW/Common/ComponentCore/GearPaint.cpp; built and run by test_gear_paint.py.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "WoW/Common/ComponentCore/GearPaint.h"

static int s_failed = 0;
#define CHECK(what) do { if (!(what)) { printf("FAILED line %d: %s\n", __LINE__, #what); s_failed++; } } while (0)

static MipBits* Texture(int32_t size, uint32_t levels) {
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

    // thin paint: a color of its own, there and back, and half of the armor still shows
    Painting thin;
    CHECK(thin.ColorCell(0xFF0000) == 1 && thin.ColorCell(0x80FF0000) == 2 && thin.ColorCell(0x80FF0000) == 2);
    thin.cells.fill(2);
    const std::vector<uint8_t> thinPacked = Pack(thin);
    CHECK(Unpack(thinPacked.data(), thinPacked.size(), two) && two.colors == thin.colors && two.colors[1] == 0x80FF0000u);
    const Picture half(thin.cells.data(), kSize, thin.colors);
    for (const int32_t size : { 512, 256, 64 }) {
        const Picture::Texel texel = half.Sample(size / 2, size / 4, size, size);
        CHECK(texel.a > 126 && texel.a < 128 && texel.r > 126 && texel.r < 128 && texel.g == 0);
    }

    // full paint is the same on dark and on bright armor, thin paint is not
    Piece all;
    all.key = 5;
    all.cells.fill(1);
    uint8_t reds[2][2] = {};
    for (int32_t bright = 0; bright < 2; bright++) {
        for (int32_t t = 0; t < 2; t++) {
            const uint8_t grey = bright ? 240 : 15;
            C4Pixel from[16], to[16];
            std::fill(from, from + 16, C4Pixel{ grey, grey, grey, 255 });
            C4Pixel* fromBits = from;
            C4Pixel* toBits = to;
            PieceCanvas(all, { t ? 0x80C81E1Eu : 0xC81E1Eu }).Blend(reinterpret_cast<MipBits*>(&toBits), reinterpret_cast<MipBits*>(&fromBits), 4, 4, 1, Cells::All());
            reds[t][bright] = to[5].m_r;
            CHECK(t || (to[5].m_r == 0xC8 && to[5].m_g == 0x1E && to[5].m_b == 0x1E));
        }
    }
    CHECK(reds[1][1] > reds[1][0] + 60);

    // more colors than fit: unused ones go first, then the nearest is taken
    Painting many;
    for (uint32_t i = 0; i < kColors; i++) many.cells[i] = many.ColorCell(i * 3);
    many.cells[0] = 0;
    const uint8_t late = many.ColorCell(0xFFFFFF);
    CHECK(late == kColors && many.colors.size() == kColors && many.colors[many.cells[1] - 1] == 3);
    many.cells[0] = late;                           // now all of them are in use
    CHECK(many.colors[many.ColorCell(0x000004) - 1] == 3 || many.colors[many.ColorCell(0x000004) - 1] == 6);

    // an armor that covers the right half, on a grey body, at 256 and at 512; over it, from three quarters on, another
    // item: clean, then with its own paint
    const Canvas canvas(one);
    Painting other;
    const uint8_t green = other.ColorCell(0x00FF00);
    for (int32_t y = 0; y < 64; y++) for (int32_t x = 0; x < kSize; x++) other.cells[y * kSize + x] = green;
    const Canvas over(other);
    for (const Canvas* upper : { static_cast<const Canvas*>(nullptr), &over })
    for (int32_t size = 256; size <= 512; size *= 2) {
        const uint32_t levels = size == 256 ? 8 : 9;
        const C2iVector pos(0, 0), extent(size / 2, size / 4);
        MipBits* body = Texture(size, levels);
        MipBits* black = Texture(size, levels);
        MipBits* white = Texture(size, levels);
        Cover(body, size, levels, 0, 128);
        Fill(black, pos, extent, size, levels, 0);
        Fill(white, pos, extent, size, levels, 255);
        Cover(black, size, levels, size / 4, 90);
        Cover(white, size, levels, size / 4, 90);
        MipBits* open = Texture(size, levels);
        Fill(open, pos, extent, size, levels, 255);
        MipBits* upperBlack = Texture(size, levels);
        MipBits* upperWhite = Texture(size, levels);
        Fill(upperBlack, pos, extent, size, levels, 0);
        Fill(upperWhite, pos, extent, size, levels, 255);
        Cover(upperBlack, size, levels, size * 7 / 16, 128);
        Cover(upperWhite, size, levels, size * 7 / 16, 128);
        CHECK(canvas.Covers(pos, extent, size) && !canvas.Covers(C2iVector(size / 2, size * 7 / 8), C2iVector(size / 2, size / 8), size));
        Lay(upper, body, upperBlack, upperWhite, open, pos, extent, size, levels);
        Lay(&canvas, body, black, white, open, pos, extent, size, levels);
        Owners owners;
        owners.fill(kNobody);
        Own(owners, 8, upperBlack, upperWhite, pos, extent, size);
        Own(owners, 3, black, white, pos, extent, size);
        const auto owner = [&](int32_t x, int32_t y) { return owners[y * kSize + x]; };
        CHECK(owner(63, 5) == kNobody && owner(64, 5) == 3 && owner(111, 63) == 3 && owner(112, 5) == 8 && owner(127, 5) == 8);
        CHECK(owner(128, 5) == kNobody && owner(100, 64) == kNobody);
        Widen(owners, pos, extent, size);
        CHECK(owner(61, 5) == kNobody && owner(62, 5) == 3 && owner(112, 5) == 8 && owner(111, 5) == 3 && owner(128, 5) == kNobody);
        for (uint32_t level = 0; level < 4; level++) {
            const int32_t n = size >> level;
            const C4Pixel skin = body->m_mip[level][(n / 16) * n + n / 8];
            const C4Pixel armor = body->m_mip[level][(n / 16) * n + n * 3 / 8];
            const C4Pixel top = body->m_mip[level][(n / 16) * n + n * 15 / 32];
            CHECK(upper ? top.m_g > 200 && top.m_r < 8 : top.m_g == 128 && top.m_r == 128);     // never the red below it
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

    // ---- helm, shoulders, cape and weapons
    CHECK(PieceKey("Item\\ObjectComponents\\Weapon\\Axe_1H_A.blp") == PieceKey("ITEM\\OBJECTCOMPONENTS\\WEAPON\\AXE_1H_A"));
    CHECK(PieceKey("Item\\ObjectComponents\\Weapon\\Axe.blp") != PieceKey("Item\\ObjectComponents\\Shield\\Axe.blp"));
    CHECK(PieceKey("Item\\ObjectComponents\\Cape\\Cape_A.blp") == kCape && PieceKey("Item/ObjectComponents/Cape/Cape_B.blp") == kCape);
    CHECK(PieceKey(nullptr) > kCape && PieceKey("x") > kCape);

    CHECK(packed.size() && Pack(one) == packed);
    Painting full = one;
    for (uint32_t i = 0; i < kPieces; i++) {
        full.pieces.emplace_back().key = 100 + i;
        full.pieces.back().cells[i] = 2;
    }
    const std::vector<uint8_t> withPieces = Pack(full);
    printf("with %zu pieces: %zu bytes\n", kPieces, withPieces.size());
    CHECK(Unpack(withPieces.data(), withPieces.size(), two) && two.pieces == full.pieces && two.cells == full.cells);
    CHECK(two.Find(102) && !two.Find(5) && !two.Empty());
    CHECK(Unpack(packed.data(), packed.size(), two) && two.pieces.empty());     // nothing left of the one before
    for (size_t i = 0; i < withPieces.size(); i++) {
        std::vector<uint8_t> bad = withPieces;
        bad[i] ^= 0x55;
        Unpack(bad.data(), bad.size(), two);
    }
    const auto refused = [&](const Painting& painting) {
        const std::vector<uint8_t> data = Pack(painting);
        return !Unpack(data.data(), data.size(), two);
    };
    Painting evil = full;
    evil.pieces[3].cells[77] = 200;
    CHECK(refused(evil));
    evil = full;
    evil.pieces[1].key = evil.pieces[2].key;
    CHECK(refused(evil));
    evil = full;
    evil.pieces[0].key = 0;
    CHECK(refused(evil));
    evil = full;
    evil.pieces.emplace_back().key = 999;
    CHECK(refused(evil));
    full.pieces[1].cells.fill(0);
    full.DropEmptyPieces();
    CHECK(full.pieces.size() == kPieces - 1 && !full.Find(101));

    // a color used on a piece alone is in use, and follows when the palette is packed together
    Painting shared;
    shared.ColorCell(0x111111);
    shared.pieces.emplace_back().key = 7;
    shared.pieces[0].cells[0] = shared.ColorCell(0xABCDEF);
    for (uint32_t i = 0; i < kColors - 2; i++) shared.ColorCell(i + 1);
    shared.ColorCell(0x777777);
    CHECK(shared.colors[shared.pieces[0].cells[0] - 1] == 0xABCDEF);

    // on textures of any shape; what was transparent stays so
    Piece blade;
    blade.key = 9;
    for (int32_t y = 0; y < kPieceSize / 2; y++) for (int32_t x = 0; x < kPieceSize; x++) blade.cells[y * kPieceSize + x] = 1;
    const PieceCanvas paint(blade, { 0xFF0000 });
    const PieceCanvas thinPaint(blade, { 0x80FF0000 });
    const int32_t shapes[][2] = { { 128, 128 }, { 64, 256 }, { 256, 64 }, { 512, 512 }, { 32, 32 }, { 8, 256 } };
    for (const auto& shape : shapes) {
        const int32_t w = shape[0], h = shape[1];
        uint32_t levels = 1;
        while ((w >> levels) || (h >> levels)) levels++;
        std::vector<std::vector<C4Pixel>> from(levels), to(levels);
        std::vector<C4Pixel*> fromBits, toBits;
        for (uint32_t i = 0; i < levels; i++) {
            const size_t count = static_cast<size_t>(std::max(w >> i, 1)) * std::max(h >> i, 1);
            from[i].assign(count, C4Pixel{ 128, 128, 128, 40 });
            to[i].assign(count, C4Pixel{ 1, 2, 3, 4 });
            fromBits.push_back(from[i].data());
            toBits.push_back(to[i].data());
        }
        auto* plain = reinterpret_cast<MipBits*>(fromBits.data());
        auto* target = reinterpret_cast<MipBits*>(toBits.data());
        paint.Blend(target, plain, w, h, levels, Cells::All());
        for (uint32_t i = 0; i < 3; i++) {
            const int32_t lw = std::max(w >> i, 1), lh = std::max(h >> i, 1);
            const C4Pixel on = to[i][(lh / 4) * lw + lw / 2], off = to[i][(lh * 3 / 4) * lw + lw / 2];
            CHECK(on.m_r > 200 && on.m_g < 8 && on.m_b < 8 && on.m_a == 40);
            CHECK(off.m_r == 128 && off.m_g == 128 && off.m_a == 40);
        }
        for (uint32_t i = 0; i < levels; i++) for (const C4Pixel& texel : to[i]) CHECK(texel.m_a == 40);   // every texel written

        thinPaint.Blend(target, plain, w, h, levels, Cells::All());
        const C4Pixel through = to[0][(h / 4) * w + w / 2];
        CHECK(through.m_r > 160 && through.m_r < 230 && through.m_g > 55 && through.m_g < 75 && through.m_a == 40);
        paint.Blend(target, plain, w, h, levels, Cells::All());

        // a dab alone: only its corner is mixed again, and all of it
        for (auto& level : to) for (C4Pixel& texel : level) texel = { 1, 2, 3, 4 };
        Cells dab;
        CHECK(dab.Empty());
        dab.Add(3, 3);
        dab.Add(6, 5);
        CHECK(!dab.Empty() && dab.left == 3 && dab.right == 7 && dab.top == 3 && dab.bottom == 6);
        paint.Blend(target, plain, w, h, levels, dab);
        CHECK(to[0][(4 * h / kPieceSize) * w + 4 * w / kPieceSize].m_a == 40);
        CHECK(w < 128 || h < 128 || to[0][static_cast<size_t>(w) * h - 1].m_a == 4);
    }

    printf(s_failed ? "%d FAILED\n" : "OK\n", s_failed);
    return s_failed != 0;
}
