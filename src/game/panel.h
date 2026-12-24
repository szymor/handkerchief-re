// Framed windows and text made of tiles, used by menus and signs.
#pragma once
#include "game/scene.h"

namespace hdk {

// Fonts: the tile of character 0 of each.
constexpr uint32_t kSmallFont = 0x8000, kLargeFont = 0x8060;

enum class Align { Left, Centre, Right };

// 0x4091b2. `y` is the top of the first line; lines end with \n.
void draw_tile_text(Canvas& canvas, const Assets& assets, const std::string& text, uint32_t font, int x, int y, Align align);
int tile_text_height(const Assets& assets, uint32_t font);  // of a line

// 0x4142aa: 16x16 corners, joined by strips that repeat every 32 pixels.
// `fill`: a colour, kNoFill or kPatternFill for the middle of the picture.
constexpr int kNoFill = -1, kPatternFill = -2;
void draw_frame(Canvas& canvas, const Assets& assets, uint32_t tile, int x, int y, int w, int h, int fill);

}  // namespace hdk
