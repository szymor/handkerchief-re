#include "game/panel.h"

#include <algorithm>

namespace hdk {

int tile_text_height(const Assets& assets, uint32_t font) { return assets.tile_rect(font + 0x20).h; }

int tile_text_width(const Assets& assets, const std::string& text, uint32_t font)
{
    int longest = 0, w = 0;
    for (char c : text) {
        w = c == '\n' ? 0 : w + assets.tile_rect(font + uint32_t(uint8_t(c))).w;
        longest = std::max(longest, w);
    }
    return longest;
}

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

namespace {
constexpr uint32_t kFrameTile = 0x8003, kMarkerTile = 0xd801e;
}

Window::Window(Canvas& canvas, const Assets& assets, int width, int height, const std::string& title)
    : x((Canvas::kWidth - width) / 2), y((Canvas::kHeight - height) / 2), w(width), h(height), canvas_(canvas), assets_(assets),
      dark_(assets.nearest({16, 20, 36})), shade_(assets.nearest({28, 36, 58})), light_(assets.nearest({104, 118, 156})),
      pick_(assets.nearest({67, 58, 137})), dim_(assets.nearest({118, 126, 150}))
{
    metal(x + 1, y + 3, w - 2, h - 6);  // the frame's corners are round
    metal(x + 3, y + 1, w - 6, h - 2);
    draw_frame(canvas, assets, kFrameTile, x, y, w, h, kNoFill);
    if (title.empty()) return;
    text(title, x + w / 2, y + kEdge - 4, Align::Centre);
    canvas_.fill(x + kEdge, y + kBar, w - 2 * kEdge, 1, dark_);
    canvas_.fill(x + kEdge, y + kBar + 1, w - 2 * kEdge, 1, light_);
}

void Window::metal(int left, int top, int width, int height) const
{
    const Bitmap& m = assets_.metal;
    for (int dy = 0; dy < height; dy += m.height)
        for (int dx = 0; dx < width; dx += m.width)
            canvas_.blit(m, {0, 0, int16_t(std::min(m.width, width - dx)), int16_t(std::min(m.height, height - dy))}, left + dx, top + dy, false);
}

void Window::edges(int left, int top, int width, int height, uint8_t above, uint8_t below) const
{
    canvas_.fill(left, top, width, 1, above);
    canvas_.fill(left, top, 1, height, above);
    canvas_.fill(left, top + height - 1, width, 1, below);
    canvas_.fill(left + width - 1, top, 1, height, below);
}

void Window::sunk(int left, int top, int width, int height) const
{
    canvas_.fill(left, top, width, height, shade_);
    edges(left, top, width, height, dark_, light_);
}

void Window::picked(int left, int top, int width, int height) const { canvas_.fill(left, top, width, height, pick_); }

void Window::text(const std::string& s, int at, int top, Align align, bool dim) const
{
    if (!dim) return draw_tile_text(canvas_, assets_, s, kLargeFont, at, top, align);
    const int width = tile_text_width(assets_, s, kLargeFont);
    int left = align == Align::Left ? at : align == Align::Right ? at - width : at - width / 2;
    for (char c : s) {
        const uint32_t tile = kLargeFont + uint32_t(uint8_t(c));
        const Rect16 r = assets_.tile_rect(tile);
        const Bitmap& sheet = assets_.sheets[tile >> 26 & 15];
        for (int py = 0; py < r.h; ++py)
            for (int px = 0; px < r.w; ++px)
                if (const uint8_t p = sheet.pixels[size_t((r.y + py) * sheet.width + r.x + px)]; p && assets_.palette.base[p].g > 96) canvas_.fill(left + px, top + py, 1, 1, dim_);
        left += r.w;
    }
}

void Window::button(const std::string& s, int middle, int top, int width, bool chosen, bool dim) const
{
    const int left = middle - width / 2;
    if (chosen) picked(left, top, width, kButtonHeight);
    edges(left, top, width, kButtonHeight, light_, dark_);
    text(s, middle, top + (kButtonHeight - tile_text_height(assets_, kLargeFont)) / 2, Align::Centre, dim);
    if (!chosen) return;
    const Rect16 r = assets_.tile_rect(kMarkerTile);
    for (int at : {left + 6, left + width - 6 - r.w}) assets_.draw_tile(canvas_, kMarkerTile, at, top + (kButtonHeight - r.h) / 2);
}

void Window::hint(const std::string& s, int top) const
{
    const bool fits = tile_text_width(assets_, s, kLargeFont) <= w - 2 * kEdge;
    draw_tile_text(canvas_, assets_, s, fits ? kLargeFont : kSmallFont, x + w / 2, top + (fits ? 0 : 4), Align::Centre);
}

}  // namespace hdk
