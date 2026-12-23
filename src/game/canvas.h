// 640x480 8-bit frame buffer and the one blit the original uses (0x408b7b).
#pragma once
#include "formats/bmp.h"
#include "formats/exe.h"

namespace hdk {

struct Canvas {
    static constexpr int kWidth = 640, kHeight = 480;
    std::vector<uint8_t> pixels = std::vector<uint8_t>(size_t(kWidth * kHeight));

    // Drawing is limited to this area.
    int left = 0, top = 0, right = kWidth, bottom = kHeight;

    struct Area {
        int left, top, right, bottom;
    };
    Area area() const { return {left, top, right, bottom}; }
    void set_area(Area a) { left = a.left, top = a.top, right = a.right, bottom = a.bottom; }

    void fill(int x, int y, int w, int h, uint8_t color);
    // Copies `src` from the sheet. With `keyed`, colour 0 is transparent.
    void blit(const Bitmap& sheet, Rect16 src, int x, int y, bool keyed);
};

}  // namespace hdk
