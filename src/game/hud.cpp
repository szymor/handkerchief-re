#include "game/hud.h"

#include <cstdio>

namespace hdk {

namespace {

constexpr int kPanelTop = 352, kRowX = 0x30, kRowY = kPanelTop + 6;  // rows for followers come below
constexpr uint32_t kTopBar = 0x28008005, kPanel[] = {0x28000001, 0x28000002, 0x28000004};
constexpr uint32_t kPistolIcon = 0x8012, kDigits = 0xb8;
// By world, from 0x489bd0, 0x489bf8 and 0x489c20.
constexpr uint32_t kAbove[10] = {0x8105, 0x8106, 0x8107, 0x8108, 0x8105, 0x8106, 0x8107, 0x8108, 0x8109, 0x8104};
constexpr uint32_t kMiddle[10] = {0x8113, 0x8114, 0x8115, 0x8116, 0x8113, 0x8114, 0x8115, 0x8116, 0x8117, 0x8111};
constexpr uint32_t kBelow[10] = {0x810b, 0x810c, 0x810d, 0x810e, 0x810b, 0x810c, 0x810d, 0x810e, 0x810f, 0x8001};
constexpr uint32_t kNightText = 0x8110;

void box(Canvas& canvas, int left, int top, int right, int bottom, int color)
{
    canvas.fill(left, top, right - left, bottom - top, uint8_t(color));
}

}  // namespace

void Hud::react(Mood mood)
{
    mood_ = mood;
    mood_ticks_ = mood == Struck ? 2 : mood == Changed ? 50 : 0;
}

void Hud::draw(Canvas& canvas, const Machine& machine, const Actor& player, int money, int world)
{
    assets_.draw_tile(canvas, kTopBar, 0, 0);
    int x = 0;
    for (uint32_t tile : kPanel) {
        assets_.draw_tile(canvas, tile, x, kPanelTop);
        x += assets_.tile_rect(tile).w;
    }
    const uint32_t status = player.health ? player.def().status_tile : 0x80fb;
    const uint32_t tile = status + uint32_t(machine.tile_step(status));
    const Rect16 r = assets_.tile_rect(tile);
    assets_.draw_tile(canvas, tile, kRowX + 0x40 - r.w / 2, kRowY + 0xf - r.h);
    draw_health(canvas, kRowX + 0x80, kRowY + 2, player);
    draw_weapon(canvas);
    draw_screen(canvas, machine, money, world);
}

void Hud::draw_health(Canvas& canvas, int x, int y, const Actor& player)  // 0x4140ec, 0x41e6bb
{
    constexpr int kHeight = 6, kBorder = 0, kEmpty = 0x15, kHealthy = 0xaa;
    const int color = !player.health ? kHealthy
                      : player.poison ? (player.poison < 0 ? 0xfb : 0xf9)
                      : player.cold   ? (player.cold < 0 ? 0xfd : 0xfe)
                                      : kHealthy;
    const int full = player.max_health >> 16, now = player.health >> 16;
    if (max_shown_ && full > max_shown_) {
        risen_ = full - max_shown_;
        risen_ticks_ = 125;
    }
    max_shown_ = full;
    box(canvas, x, y, x + full + 2, y + kHeight + 2, kBorder);
    box(canvas, x + 1, y + 1, x + 1 + now, y + 1 + kHeight, color);
    box(canvas, x + 1 + now, y + 1, x + 1 + full, y + 1 + kHeight, kEmpty);
    if (!risen_ticks_) return;
    box(canvas, x + 1 + full - risen_, y + 1, x + 1 + full, y + 1 + kHeight, --risen_ticks_ & 1 ? 0x2b : 0x6d);
}

void Hud::draw_weapon(Canvas& canvas)  // 0x435c94
{
    assets_.draw_tile(canvas, kPistolIcon, 8, kPanelTop + 0x1c + slide_);
    if (slide_) slide_ -= 2;
}

void Hud::draw_screen(Canvas& canvas, const Machine& machine, int money, int world)  // 0x4357f9
{
    const uint32_t frame = machine.frame;
    const int x = 0x212, y = kPanelTop + 8;
    uint32_t back = frame & 1 ? 0 : 0x173, emblem = kAbove[world];
    if (noise_ticks_) {
        --noise_ticks_;
        emblem = 0;
        back = 0x175 + (frame & 1);
    }
    if (mood_ == Struck && (frame & 1)) back = 0x8177;
    if (mood_ == Changed) back = 0x8174 + (frame >> 1 & 3);
    if (mood_ticks_ && --mood_ticks_ == 0) mood_ = Calm;
    if (back) assets_.draw_tile(canvas, back & 0x7fff, x, y);
    if (emblem) assets_.draw_tile(canvas, emblem, x + 8, y + 4);
    char text[16];
    std::snprintf(text, sizeof text, "%.7d", money);
    int at = x + 8;
    for (const char* c = text; *c; ++c) {
        const uint32_t digit = kDigits + uint32_t(*c);
        assets_.draw_tile(canvas, digit, at, y + 0x51);
        at += assets_.tile_rect(digit).w;
    }
}

void Hud::draw_announcement(Canvas& canvas, const Machine& machine, int world, int part) const
{
    const int x = Canvas::kWidth / 2, y = 160;
    const auto centred = [&](uint32_t tile, int top) { assets_.draw_tile(canvas, tile, x - assets_.tile_rect(tile).w / 2, top); };
    centred(kAbove[world], y - 8 - assets_.tile_rect(kAbove[world]).h);
    if (part == 0 || (machine.frame & 8)) centred(part == 2 ? kNightText : kMiddle[world], y);
    centred(kBelow[world], y + 24);
}

}  // namespace hdk
