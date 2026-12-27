#include "game/title.h"

#include <algorithm>

#include "game/panel.h"
#include "game/text.h"

namespace hdk {

namespace {
constexpr uint32_t kTitleTile = 0x28008000, kFrameTile = 0x8003, kMarkerTile = 0xd801e;
constexpr int kCopyrightText = 4;

// A menu entry that the original has no picture for: heavier letters in its colours.
void draw_entry(Canvas& canvas, const Assets& assets, const char* text, int middle, int y, bool bright)
{
    static Canvas letters;
    const int w = 120, h = tile_text_height(assets, kLargeFont), left = middle - w / 2;
    letters.fill(0, 0, w, h, 0);
    draw_tile_text(letters, assets, text, kLargeFont, w / 2, 0, Align::Centre);
    const auto stamp = [&](int dx, int dy, uint8_t color) {
        for (int row = 0; row < h; ++row)
            for (int x = 0; x < w; ++x)
                if (letters.pixels[size_t(row * Canvas::kWidth + x)]) canvas.fill(left + x + dx, y + row + dy, 1, 1, color);
    };
    for (int dx : {1, 2}) stamp(dx, 1, 0x51);
    for (int dx : {0, 1}) stamp(dx, 0, bright ? 0xd5 : 0xa1);
}

}  // namespace

Logo::Logo(Assets& assets, SoundQueue& sounds, Which which) : assets_(assets), which_(which)
{
    static constexpr struct {
        const char* file;
        int sound;
    } kLogos[Count] = {{"XSIV", sound::kLogoXsiv}, {"OPUS", sound::kLogoOpus}, {"ASK", sound::kLogoAsk}};
    sounds.stop_all();
    sounds.play(kLogos[which].sound);
    assets_.load_logo(kLogos[which].file);
}

bool Logo::step(Canvas& canvas)
{
    canvas.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0);
    const Bitmap& b = assets_.sky;
    canvas.blit(b, {0, 0, int16_t(b.width), int16_t(b.height)}, 320 - b.width / 2, 208 - b.height / 2, true);
    const bool running = which_ == Opus ? step_opus() : step_plain();
    assets_.palette.clear_offsets();
    assets_.palette.offset(Slot::Backdrop, r_, g_, b_);
    return running;
}

bool Logo::step_plain()
{
    const auto fade = [&](int by) { r_ += by, g_ += by, b_ += by; };
    switch (phase_) {
    case 0:
        if (b_ < 0) fade(16);
        else phase_ = 1, timer_ = 110;
        break;
    case 1:
        if (--timer_ == 0) phase_ = 2;
        break;
    case 2:
        if (r_ < -255) phase_ = 3, timer_ = 64;
        else fade(-16);
        break;
    default: return --timer_ != 0;
    }
    return true;
}

bool Logo::step_opus()
{
    const auto fade = [&](int by) { r_ += by, g_ += by, b_ += by; };
    switch (phase_) {
    case 0:
        if (b_ >= 0) phase_ = 1;
        else fade(16);
        break;
    case 1:
        if (b_ < -79) phase_ = 2, timer_ = 110;
        else b_ -= 4;
        break;
    case 2:
        --timer_;
        if (timer_ == 2) r_ = g_ = b_ = 0;
        if (timer_ == 0) r_ = g_ = 0, b_ = -80, phase_ = 3;
        break;
    case 3:
        if (r_ < -255) phase_ = 4, timer_ = 64;
        else fade(-16);
        break;
    default: return --timer_ != 0;
    }
    b_ = std::max(b_, -256);
    return true;
}

int Menu::update(const MenuInput& input, SoundQueue& sounds)
{
    constexpr int kItems = 4;
    if (input.move) {
        selected_ += input.move;
        sounds.play(sound::kMenuMove);
    }
    if (selected_ >= kItems) selected_ = 0;
    if (selected_ < 0) selected_ = kItems - 1;
    if (!input.confirm) return -1;
    sounds.play(sound::kMenuSelect);
    return selected_;
}

void Menu::draw(Canvas& canvas, const Assets& assets, const Machine& machine)
{
    constexpr int kX = 220, kY = 342, kW = 200, kH = 104, kBorder = 16;
    const int right = kX + kW - kBorder, bottom = kY + kH - kBorder;
    draw_frame(canvas, assets, kFrameTile, kX, kY, kW, kH, kNoFill);

    // The entries are clipped to the inside of the frame.
    const Canvas::Area before = canvas.area();
    canvas.set_area({kX + kBorder, kY + kBorder, right, bottom});
    static constexpr struct {
        uint32_t tile;  // the next tile is the highlighted one
        int dx, dy;
    } kItems[] = {{0x800a, 0, -2}, {0x800c, 2, -2}, {0x800e, 4, -2}, {0x8010, 26, -2}};
    const uint32_t marker = kMarkerTile + uint32_t(machine.tile_step(kMarkerTile));
    for (int i = 0; i < 4; ++i) {
        const int x = kX + kBorder + 38 + kItems[i].dx, y = kY + kBorder + 2 + i * 20;
        // The highlight follows the markers one frame later, as in the original.
        const uint32_t tile = kItems[i].tile + (i == drawn_ ? 1 : 0);
        if (i == Title::Controls - Title::NewGame) {  // instead of the original's Network, which the port has not
            draw_entry(canvas, assets, "CONTROLS", kX + kW / 2, y - 4, i == drawn_);
        } else {
            assets.draw_tile(canvas, tile, x, y + kItems[i].dy);
        }
        if (i != selected_) continue;
        assets.draw_tile(canvas, marker, x - 4 - assets.tile_rect(kMarkerTile).w, y);
        assets.draw_tile(canvas, marker, x + assets.tile_rect(tile).w + 4, y);
    }
    drawn_ = selected_;
    canvas.set_area(before);
}

// 0x455548
Title::Title(Assets& assets, Machine& machine, SoundQueue& sounds, int selected)
    : assets_(assets), machine_(machine), play_(assets, machine, sounds, "t0", true), menu_(selected),
      music_(sounds.play(sound::kTitleMusic, true))
{
    assets_.load_title();
}

bool Title::step_scene(Canvas& canvas, SoundQueue& sounds)
{
    play_.step_demo(canvas);
    if (play_.player().body.x > 0x21fc && fade_ >= 0) fade_ = -1, result_ = DemoEnded;
    const Rect16 logo = assets_.tile_rect(kTitleTile);
    assets_.draw_tile(canvas, kTitleTile, (Canvas::kWidth - logo.w) / 2, 100 - logo.h / 2);
    draw_text_centered(canvas, assets_.exe.resource_string(kCopyrightText), Canvas::kWidth / 2, Canvas::kHeight - 16, 15,
                       0xd3, 0x8f);
    if (fade_ == 0) return true;
    if (fade_ > 0) {
        if (level_ == 0) fade_ = 0;
        else level_ += 16;
    } else {
        if (music_) sounds.fade(std::exchange(music_, 0), -400);
        if (level_ <= -256) {
            play_.silence();
            return false;
        }
        level_ -= 32;
    }
    assets_.palette.clear_offsets();
    for (Slot slot : {Slot::Panel, Slot::Scene, Slot::Backdrop}) assets_.palette.offset(slot, level_, level_, level_);
    return true;
}

// 0x45613a
Title::Result Title::step(Canvas& canvas, const MenuInput& input, SoundQueue& sounds)
{
    if (!step_scene(canvas, sounds)) return result_;
    if (chosen_ >= 0) {
        if (result_ == Running) result_ = Result(NewGame + chosen_);
        fade_ = -1;
    } else if (fade_ >= 0) {
        chosen_ = menu_.update(input, sounds);
        const bool asks = chosen_ == Continue - NewGame;
        const bool controls = chosen_ == Controls - NewGame;
        if (asks || controls) chosen_ = -1;
        menu_.draw(canvas, assets_, machine_);
        if (asks) return AskLoad;
        if (controls) return AskControls;
    }
    return Running;
}

std::array<uint32_t, 6> Title::state() const
{
    return {uint32_t(play_.player().body.x), uint32_t(play_.enemy_state()), uint32_t(play_.camera_x()), uint32_t(play_.camera_y()), uint32_t(level_),
            uint32_t(menu_.selected() << 8 | (chosen_ + 1) << 4 | (fade_ + 1))};
}

}  // namespace hdk
