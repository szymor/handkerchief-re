#include "game/hud.h"

#include <cstdio>
#include <utility>

namespace hdk {

namespace {

constexpr uint32_t kDead = 0x80fb;
constexpr int kPanelTop = 352, kRowX = 0x30, kRowY = kPanelTop + 6;  // rows for followers come below
constexpr uint32_t kTopBar = 0x28008005, kPanel[] = {0x28000001, 0x28000002, 0x28000004};
constexpr uint32_t kDigits = 0xb8;
// By world, from 0x489bd0, 0x489bf8 and 0x489c20.
constexpr uint32_t kAbove[10] = {0x8105, 0x8106, 0x8107, 0x8108, 0x8105, 0x8106, 0x8107, 0x8108, 0x8109, 0x8104};
constexpr uint32_t kMiddle[10] = {0x8113, 0x8114, 0x8115, 0x8116, 0x8113, 0x8114, 0x8115, 0x8116, 0x8117, 0x8111};
constexpr uint32_t kBelow[10] = {0x810b, 0x810c, 0x810d, 0x810e, 0x810b, 0x810c, 0x810d, 0x810e, 0x810f, 0x8001};
constexpr uint32_t kNothingHere = 0x8103, kButterfly = 0x8104;  // a "parking" sign, the player's own emblem
constexpr uint32_t kNightText = 0x8110;

void box(Canvas& canvas, int left, int top, int right, int bottom, int color)
{
    canvas.fill(left, top, right - left, bottom - top, uint8_t(color));
}

// The name in a row, or what ails its owner (0x41e6bb).
uint32_t face_of(const Actor& a)
{
    if (!a.health) return kDead;
    if (a.poison) return a.poison < 0 ? 0x80fd : 0x80fc;
    if (a.cold) return a.cold < 0 ? 0x80fe : 0x80ff;
    return a.def().face_tile;
}

}  // namespace

void Hud::react(Mood mood)
{
    mood_ = mood;
    mood_ticks_ = mood == Struck ? 2 : mood == Disturbed ? 12 : mood == Changed ? 50 : 0;
}

WeaponLabel weapon_label(const Exe& exe, int kind)
{
    const uint32_t at = 0x487f58 + uint32_t(kind) * 16;
    return {exe.str(exe.u32(at)), uint8_t(exe.u32(at + 8)), exe.u32(at + 12)};
}

void Hud::draw(Canvas& canvas, const Machine& machine, const std::vector<Row>& rows, int weapon, bool strong, int money, int world, Goal goal, bool off)
{
    assets_.draw_tile(canvas, kTopBar, 0, 0);
    int x = 0;
    for (uint32_t tile : kPanel) {
        assets_.draw_tile(canvas, tile, x, kPanelTop);
        x += assets_.tile_rect(tile).w;
    }
    for (size_t i = 0; i < std::size(bars_); ++i) {
        if (i < rows.size())
            draw_row(canvas, machine, rows[i], bars_[i], int(i), rows.size() == 1);
        else
            bars_[i] = {};
    }
    draw_weapon(canvas, weapon_label(assets_.exe, weapon).icon, strong);
    draw_screen(canvas, machine, money, world, goal, off);
}

void Hud::draw_row(Canvas& canvas, const Machine& machine, const Row& row, Bars& bars, int place, bool alone)  // 0x434b01, 0x41e6bb
{
    constexpr int kHealthy = 0xaa, kAmmo[] = {0, 0x55, 0xb0, 0xbb, 0x54, 0x8b};
    constexpr uint32_t kPointer = 0x5817a, kPointerBelow = 0x5817b, kBothArms = 0x5817d, kRejoicing = 0x1000800c, kGhost = 0x47f9d0;
    const Actor& a = *row.who;
    const int x = kRowX, y = kRowY + place * 20;
    const uint32_t kind = a.def().traits & 0xe0000;
    if (bars.who != &a || bars.kind != kind) bars = {&a, kind, {}, {}};  // nothing blinks then
    const uint32_t face = face_of(a);
    uint32_t look = a.def().status_tile;
    if ((a.status & 0x400) && !(a.def().traits & 0xc0000)) look = a.def().va == kGhost ? 0x10008012 : kRejoicing + (place ? 0 : 0x80001b6);  // 0x42e388, 0x4395c1
    if ((a.status & 0x400) && is_runner(a.def().va)) look = a.def().status_tile + 1;  // 0x4371ce
    if ((a.status & 0x400) && a.def().va == 0x47f5f0) look = 0x1000800e;  // 0x438d2c
    if ((a.status & 0x400) && a.def().va == 0x47fe28) look = 0x10008010;  // 0x43205c
    if (row.novice && (a.status & 0x400)) look = 0x18008201;  // 0x43abe6
    int color = kHealthy;
    if (!a.health)
        look = kDead;
    else if (a.poison)
        color = a.poison < 0 ? 0xfb : 0xf9;
    else if (a.cold)
        color = a.cold < 0 ? 0xfd : 0xfe;
    const auto tile = [&](uint32_t id, int at_x, int at_y, bool centred, bool above) {
        if (!id) return;
        id += uint32_t(machine.tile_step(id));
        const Rect16 r = assets_.tile_rect(id);
        assets_.draw_tile(canvas, id, x + at_x - (centred ? r.w / 2 : 0), y + at_y - (above ? r.h : 0));
    };
    if (row.gone) return tile(face, 0x80, 0x12, false, false);
    if (row.heals && place) tile(0x8006, 0x40, 7, true, false);  // 0x43192c
    if (row.medals) {  // 0x43aeb9; the stronger ones have a single one of another kind (0x43c90b)
        const bool strong = a.def().traits & 0x20000;
        const uint32_t medal = strong ? 0x8005 : 0x8004;
        const int step = assets_.tile_rect(medal).w + 4, n = strong ? 1 : row.medals;
        for (int i = 0; i < n; ++i) tile(medal, 0x40 - (step * n - 4) / 2 + i * step, 7, false, false);
    }
    if (place && row.ammo) {  // 0x43540d
        if (a.def().traits & 0x20000)
            tile(kBothArms, 12, 0, false, false);
        else if (place == 1)
            tile(kPointer, 12, 0, false, false);  // lends its weapon
    }
    if (place) {
        tile(face, 0x40, -4, true, false);
    } else if (alone && (a.def().traits & 0xc0000)) {  // 0x43533b: only a vehicle, when nobody walks behind it
        tile(row.aboard ? face_of(*row.aboard) : face, 0x80, 0x12, false, false);
        if (row.ammo) tile(kPointerBelow, 0x70, 12, false, false);
    }
    tile(look, place ? 0x70 : 0x40, 0xf, true, true);
    draw_bar(canvas, machine, bars.health, x + 0x80, y + 2, a.max_health >> 16, a.health >> 16, place ? 5 : 6, color, 0x15, 125);
    draw_bar(canvas, machine, bars.ammo, x + 0x80, y + 10, row.ammo_max, row.ammo, 3, row.heals ? 0xcb : kAmmo[row.arms], 0x1f, 25);
}

void Hud::draw_bar(Canvas& canvas, const Machine& machine, Bar& bar, int x, int y, int full, int now, int height, int color, int empty,
                   int blink)  // 0x4140ec
{
    if (!full) return;
    if (!bar.shown || full < bar.shown) bar.shown = full;
    if (full > bar.shown) {
        if (!bar.ticks)
            bar.ticks = blink;
        else if (--bar.ticks == 0)
            bar.shown = full;
    }
    box(canvas, x, y, x + full + 2, y + height + 2, 0);
    box(canvas, x + 1, y + 1, x + 1 + now, y + 1 + height, color);
    box(canvas, x + 1 + now, y + 1, x + 1 + full, y + 1 + height, empty);
    if (full > bar.shown) box(canvas, x + 1 + bar.shown, y + 1, x + 1 + full, y + 1 + height, machine.frame & 1 ? 0x2b : 0x6d);
}

void Hud::draw_weapon(Canvas& canvas, uint32_t icon, bool strong)  // 0x435c94
{
    if (icon != icon_) {
        icon_ = icon;
        slide_ = 8;
    } else if (slide_) {
        slide_ -= 2;
    }
    if (strong) assets_.draw_tile(canvas, 0x178, 8, kPanelTop + 0x10);
    assets_.draw_tile(canvas, icon, 8, kPanelTop + 0x1c + slide_);
}

void Hud::draw_screen(Canvas& canvas, const Machine& machine, int money, int world, Goal goal, bool off)  // 0x4357f9
{
    const uint32_t frame = machine.frame;
    const int x = 0x212, y = kPanelTop + 8;
    uint32_t back = frame & 1 ? 0 : 0x173, emblem = goal == Goal::None ? kNothingHere : goal == Goal::Done ? kButterfly : kAbove[world];
    const int inset = goal == Goal::None ? 16 : 8;
    if (!off && std::exchange(emblem_, emblem) != emblem) noise_ticks_ = 12;
    if (off) {
        emblem = 0;
        back = 0x174;
        noise_ticks_ = 12;
    } else if (noise_ticks_) {
        --noise_ticks_;
        emblem = 0;
        back = 0x175 + (frame & 1);
    }
    if (mood_ == Struck && (frame & 1)) back = 0x8177;
    if (mood_ == Disturbed) back = 0x175 + (frame & 1);
    if (mood_ == Lost) back = 0x175 + (frame & 1), emblem = 0;
    if (mood_ == Changed) back = 0x8174 + (frame >> 1 & 3);
    if (mood_ticks_ && --mood_ticks_ == 0) mood_ = Calm;
    if (back) assets_.draw_tile(canvas, back & 0x7fff, x, y);
    if (emblem) assets_.draw_tile(canvas, emblem, x + inset, y + 4);
    char text[16];
    std::snprintf(text, sizeof text, "%.7d", money);
    int at = x + 8;
    for (const char* c = text; *c; ++c) {
        const uint32_t digit = kDigits + uint32_t(*c);
        assets_.draw_tile(canvas, digit, at, y + 0x51);
        at += assets_.tile_rect(digit).w;
    }
}

uint32_t Hud::emblem(int world) { return kAbove[world]; }
uint32_t Hud::world_sign(int world) { return kMiddle[world]; }
uint32_t Hud::place_sign(int world) { return kBelow[world]; }

Hud::Banner Hud::announcement(int world, int part)  // 0x45525d
{
    return {kAbove[world], part == 2 ? kNightText : kMiddle[world], kBelow[world], part != 0, 50, 0};
}

Hud::Banner Hud::cleared() { return {kButterfly, 0x8112, 0x810a, false, 75, 0}; }
Hud::Banner Hud::beaten(int world) { return {0, 0x8111, kBelow[world], true, 125, -48}; }  // 0x4554e2

void Hud::draw_banner(Canvas& canvas, const Machine& machine, const Banner& b) const  // 0x435ef4
{
    if (!b.ticks) return;
    const int x = Canvas::kWidth / 2, y = 160 + b.dy;
    const auto centred = [&](uint32_t tile, int top) {
        if (tile) assets_.draw_tile(canvas, tile, x - assets_.tile_rect(tile).w / 2, top);
    };
    centred(b.above, y - 8 - assets_.tile_rect(b.above).h);
    if (!b.blinks || (machine.frame & 8)) centred(b.middle, y);
    centred(b.below, y + 24);
}

}  // namespace hdk
