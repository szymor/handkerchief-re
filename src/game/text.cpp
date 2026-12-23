#include "game/text.h"

#include <algorithm>

#include "game/font_data.h"

namespace hdk {

namespace {

const font::Glyph& glyph(char c) { return font::kGlyphs[c >= 32 && c < 127 ? c - 32 : '?' - 32]; }

void draw_line(Canvas& canvas, const std::string& line, int x, int y, uint8_t color, int gap = 0)
{
    for (char c : line) {
        const font::Glyph& g = glyph(c);
        for (int row = 0; row < font::kHeight; ++row)
            for (int col = 0; col < 16; ++col)
                if (g.rows[row] >> col & 1) canvas.fill(x + g.left + col, y + row, 1, 1, color);
        x += g.advance + gap;
    }
}

template <typename F>
void each_line(const std::string& text, F&& f)
{
    int n = 0;
    for (size_t from = 0; from <= text.size(); ++n) {
        const size_t to = std::min(text.find('\n', from), text.size());
        f(text.substr(from, to - from), n);
        from = to + 1;
    }
}

}  // namespace

int text_width(const std::string& line)
{
    int w = 0;
    for (char c : line) w += glyph(c).advance;
    return w;
}

void draw_text_centered(Canvas& canvas, const std::string& text, int x, int bottom, int line_height, uint8_t color,
                        uint8_t edge)
{
    const auto pass = [&](int dx, int dy, uint8_t c) {
        each_line(text, [&](const std::string& line, int n) {
            draw_line(canvas, line, x - text_width(line) / 2 + dx, bottom - font::kHeight + n * line_height + dy, c);
        });
    };
    pass(1, 0, edge);
    pass(0, 1, edge);
    pass(-1, 0, edge);
    pass(0, -1, edge);
    pass(0, 0, color);
}

TextSize speech_size(const std::string& text)
{
    TextSize size;
    each_line(text, [&](const std::string& line, int) {
        if (line.empty()) return;
        size.width = std::max(size.width, text_width(line) + int(line.size()));
        size.height += font::kHeight;
    });
    return size;
}

void draw_speech(Canvas& canvas, const std::string& text, int x, int top, uint8_t color)
{
    const auto pass = [&](int dx, int dy, uint8_t c) {
        each_line(text, [&](const std::string& line, int n) {
            draw_line(canvas, line, x - (text_width(line) + int(line.size())) / 2 + dx, top + n * 15 + dy, c, 1);
        });
    };
    pass(1, 0, 0);
    pass(1, 1, 0);
    pass(0, 0, color);
}

}  // namespace hdk
