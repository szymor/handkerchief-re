// Framed windows and text made of tiles, used by menus and signs.
#pragma once
#include "game/scene.h"

namespace hdk {

// Fonts: the tile of character 0 of each.
constexpr uint32_t kSmallFont = 0x8000, kLargeFont = 0x8060;

enum class Align { Left, Centre, Right };

// 0x4091b2. `y` is the top of the first line; lines end with \n.
void draw_tile_text(Canvas& canvas, const Assets& assets, const std::string& text, uint32_t font, int x, int y, Align align);
int tile_text_width(const Assets& assets, const std::string& text, uint32_t font);  // of the longest line
int tile_text_height(const Assets& assets, uint32_t font);  // of a line

// 0x4142aa: 16x16 corners, joined by strips that repeat every 32 pixels.
// `fill`: a colour, kNoFill or kPatternFill for the middle of the picture.
constexpr int kNoFill = -1, kPatternFill = -2;
void draw_frame(Canvas& canvas, const Assets& assets, uint32_t tile, int x, int y, int w, int h, int fill);

// The port's own windows, which look like the panel below the game's picture:
// blue metal inside the frame of the title menu.
class Window {
public:
    // With a title, the first kBar pixels below the edge are a bar for it.
    static constexpr int kEdge = 14, kBar = 30;
    Window(Canvas& canvas, const Assets& assets, int w, int h, const std::string& title = {});  // in the middle of the picture
    int x, y, w, h;

    void text(const std::string& s, int x, int y, Align align = Align::Left, bool dim = false) const;
    void sunk(int x, int y, int w, int h) const;    // a dark field for lists
    void picked(int x, int y, int w, int h) const;  // behind the chosen line
    void button(const std::string& s, int middle, int y, int w, bool chosen, bool dim = false) const;
    void hint(const std::string& s, int y) const;   // centred; in small letters only if it is too long
    static constexpr int kButtonHeight = 24;

private:
    void metal(int x, int y, int w, int h) const;
    void edges(int x, int y, int w, int h, uint8_t above, uint8_t below) const;
    Canvas& canvas_;
    const Assets& assets_;
    uint8_t dark_, shade_, light_, pick_, dim_;
};

}  // namespace hdk
