// See test_oil_paint.py: <raw in> <w> <h> <seed> <raw out>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "WoW/Source/WorldClient/OilPaint.h"

int main(int count, char** args) {
    if (count != 6) {
        return 2;
    }
    const int w = atoi(args[2]);
    const int h = atoi(args[3]);
    std::vector<uint32_t> pixels(static_cast<size_t>(w) * h);
    FILE* file = fopen(args[1], "rb");
    if (!file || fread(pixels.data(), 4, pixels.size(), file) != pixels.size()) {
        return 1;
    }
    fclose(file);
    const auto began = std::chrono::steady_clock::now();
    OilPaint::Paint(pixels, w, h, static_cast<uint32_t>(atoi(args[4])));
    printf("%.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    file = fopen(args[5], "wb");
    fwrite(pixels.data(), 4, pixels.size(), file);
    fclose(file);
    return 0;
}
