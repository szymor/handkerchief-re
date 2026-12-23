// Text in the small font. The original uses Windows for this (0x410900).
#pragma once
#include "game/canvas.h"

namespace hdk {

int text_width(const std::string& line);

// Draws lines centred on x. `bottom` is the lower edge of the first line; each
// further line is `line_height` lower. Every line is drawn first in `edge`,
// moved one pixel in the four main directions, then in `color` (0x410b49).
void draw_text_centered(Canvas& canvas, const std::string& text, int x, int bottom, int line_height, uint8_t color,
                        uint8_t edge);

// Text in a speech balloon: lines centred on x from `top` down, 15 pixels apart,
// with one more pixel between letters and a black shadow to the right.
void draw_speech(Canvas& canvas, const std::string& text, int x, int top, uint8_t color);
struct TextSize {
    int width = 0, height = 0;
};
TextSize speech_size(const std::string& text);  // 0x410c13

}  // namespace hdk
