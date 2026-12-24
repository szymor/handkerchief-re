#include "game/panel.h"

#include <algorithm>

namespace hdk {

int tile_text_height(const Assets& assets, uint32_t font) { return assets.tile_rect(font + 0x20).h; }

void draw_tile_text(Canvas& canvas, const Assets& assets, const std::string& text, uint32_t font, int x, int y, Align align)
{
    const auto tile = [&](char c) { return font + uint32_t(uint8_t(c)); };
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        int w = 0;
        for (size_t i = at; i < end; ++i) w += assets.tile_rect(tile(text[i])).w;
        int left = align == Align::Left ? x : align == Align::Right ? x - w : x - w / 2;
        for (size_t i = at; i < end; ++i) {
            assets.draw_tile(canvas, tile(text[i]), left, y);
            left += assets.tile_rect(tile(text[i])).w;
        }
        y += tile_text_height(assets, font);
        at = end + 1;
    }
}

void draw_frame(Canvas& canvas, const Assets& assets, uint32_t tile, int x, int y, int w, int h, int fill)
{
    constexpr int kBorder = 16;
    const Rect16 at = assets.tile_rect(tile);
    const Bitmap& sheet = assets.sheets[tile >> 26 & 15];
    const auto part = [&](int sx, int sy, int pw, int ph, int px, int py) {
        canvas.blit(sheet, {int16_t(at.x + sx), int16_t(at.y + sy), int16_t(pw), int16_t(ph)}, px, py, true);
    };
    const int left = x + kBorder, top = y + kBorder, right = x + w - kBorder, bottom = y + h - kBorder;
    if (fill >= 0) canvas.fill(left, top, right - left, bottom - top, uint8_t(fill));
    for (int px = left; px < right; px += 32) {
        const int pw = std::min(32, right - px);
        part(16, 0, pw, 16, px, y);
        part(16, 48, pw, 16, px, bottom);
        for (int py = top; fill == kPatternFill && py < bottom; py += 32) part(16, 16, pw, std::min(32, bottom - py), px, py);
    }
    for (int py = top; py < bottom; py += 32) {
        const int ph = std::min(32, bottom - py);
        part(0, 16, 16, ph, x, py);
        part(48, 16, 16, ph, right, py);
    }
    part(0, 0, 16, 16, x, y);
    part(48, 0, 16, 16, right, y);
    part(48, 48, 16, 16, right, bottom);
    part(0, 48, 16, 16, x, bottom);
}

}  // namespace hdk
