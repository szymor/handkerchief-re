#include "game/trade.h"

#include <algorithm>
#include <cstdio>

#include "game/hud.h"

namespace hdk {

Trade::Entry Trade::entry(const Exe& exe, uint32_t actor, int medals)
{
    constexpr uint32_t kFirst = 0x480700, kStrong = kFirst + 5 * 0xf8, kEnd = kFirst + 10 * 0xf8;  // those with weapons
    Entry e{exe.u32(actor + 0xec), exe.u32(actor + 0xe4), int(exe.u32(actor + 0xf0))};
    if (actor >= kFirst && actor < kStrong) e.medal = 0x10008180, e.medals = medals, e.value += medals * 10;
    if (actor >= kStrong && actor < kEnd) e.medal = 0x10008184, e.medals = 1;
    return e;
}

void Trade::step()
{
    if (ticks_) {
        --ticks_;
    } else if (shown_ < sold_.size()) {
        total_ += sold_[shown_++].value;
        ticks_ = 12;
    } else if (!last_) {
        last_ = true;
        ticks_ = 50;
    } else {
        done_ = true;
    }
}

void Trade::draw(Canvas& canvas, const Assets& assets, const Machine& machine, const Progress& progress) const  // 0x457345
{
    constexpr int x = 8, y = 8;
    constexpr uint32_t kAnyButton = 6, kLabels = 7;  // texts in HDKWIN.exe
    const Exe& exe = assets.exe;
    const auto& n = progress.counts;
    char text[160];
    const auto dollars = [&](int value, int right, int top) {
        std::snprintf(text, sizeof text, "$%d", value);
        draw_tile_text(canvas, assets, text, kLargeFont, right, top, Align::Right);
    };
    canvas.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0);
    draw_frame(canvas, assets, 0x8003, x, y, 0x270, 0x1d0, kNoFill);
    assets.draw_tile(canvas, 0x8100, x + 0x1e0, y + 0x20);
    const Rect16 sign = assets.tile_rect(0x8100);
    if (done_ && (machine.frame & 0x30))
        draw_tile_text(canvas, assets, exe.resource_string(kAnyButton), kSmallFont, x + 0x1e0 + sign.w / 2, y + 0x2a + sign.h, Align::Centre);
    assets.draw_tile(canvas, 0x18008002, x + 0x6e, y + 100);
    assets.draw_tile(canvas, 0x8104, x + 0xc, y + 0xc);
    assets.draw_tile(canvas, 0x8001, x + 0x66, y + 0x24);
    const int seconds = n[Progress::Ticks] / 25;
    std::snprintf(text, sizeof text, "TIME    %.2d:%.2d:%.2d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    draw_tile_text(canvas, assets, text, kLargeFont, x + 0x66, y + 0x44, Align::Left);

    const uint32_t place = Hud::place_sign(world_), emblem = Hud::emblem(world_);
    const int width = assets.tile_rect(place).w, left = x + 600 - width;
    assets.draw_tile(canvas, place, left, y + 0x1a4);
    assets.draw_tile(canvas, emblem, left + width / 2 - assets.tile_rect(emblem).w / 2, y + 0x1a4 - 0x50);

    draw_tile_text(canvas, assets, exe.resource_string(kLabels), kLargeFont, x + 0x168, y + 0x70, Align::Left);
    std::snprintf(text, sizeof text, "%d/%d\n\n%d/%d\n\n%d/%d\n\n$%d\n\n%d\n\n%d\n\n%d", n[Progress::Hits], n[Progress::Shots], n[Progress::BombHits],
                  n[Progress::Bombs], n[Progress::TurningHits], n[Progress::Turning], n[Progress::Spent], n[Progress::Kills], n[Progress::Wrecks],
                  n[Progress::Losses]);
    draw_tile_text(canvas, assets, text, kLargeFont, x + 0x168 + 0xf0, y + 0x70, Align::Right);

    const int row_x = x + 0x72;
    int row_y = y + 0x9c;
    for (size_t i = shown_ > kRows ? shown_ - kRows : 0; i < shown_; ++i, row_y += 0x24) {
        const Entry& e = sold_[i];
        assets.draw_tile(canvas, e.portrait, row_x, row_y);
        assets.draw_tile(canvas, e.name, row_x + 0x50 - assets.tile_rect(e.name).w / 2, row_y + 10);
        for (int m = 0; m < e.medals; ++m) assets.draw_tile(canvas, e.medal + uint32_t(machine.step(7)), row_x - 0x14 - m * 0x16, row_y + 8);
        dollars(e.value, row_x + 200, row_y + 8);
    }
    canvas.fill(x + 0xe, row_y + 4, 0x144 - 0xe, 1, 10);
    draw_tile_text(canvas, assets, "Trade In", kLargeFont, row_x + 0x10, row_y + 0xc, Align::Centre);
    dollars(total_, row_x + 200, row_y + 0xc);
}

}  // namespace hdk
