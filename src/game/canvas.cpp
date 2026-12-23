#include "game/canvas.h"

#include <algorithm>

namespace hdk {

void Canvas::fill(int x, int y, int w, int h, uint8_t color)
{
    const int x0 = std::max(x, left), x1 = std::min(x + w, right);
    for (int row = std::max(y, top); row < std::min(y + h, bottom); ++row)
        if (x0 < x1) std::fill_n(pixels.begin() + row * kWidth + x0, x1 - x0, color);
}

void Canvas::blit(const Bitmap& sheet, Rect16 src, int x, int y, bool keyed)
{
    const int x0 = std::max({0, left - x, -int(src.x)});
    const int y0 = std::max({0, top - y, -int(src.y)});
    const int x1 = std::min({int(src.w), right - x, sheet.width - src.x});
    const int y1 = std::min({int(src.h), bottom - y, sheet.height - src.y});
    for (int row = y0; row < y1; ++row) {
        const uint8_t* from = sheet.pixels.data() + size_t(src.y + row) * size_t(sheet.width) + src.x;
        uint8_t* to = pixels.data() + (y + row) * kWidth + x;
        for (int col = x0; col < x1; ++col)
            if (!keyed || from[col]) to[col] = from[col];
    }
}

}  // namespace hdk
