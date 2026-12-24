#include "game/rain.h"

#include <algorithm>

namespace hdk {

namespace {
constexpr int kTile = 32, kColumns = 32, kRows = 16;
constexpr int kStride = 16;  // as in the original, rows overlap by half
}  // namespace

RainLayer::RainLayer(const Exe& exe, uint32_t table)
    : looks_{exe.u32(table), exe.u32(table + 4), exe.u32(table + 8)},
      drift_{int(exe.u32(table + 12)), int(exe.u32(table + 16)), int(exe.u32(table + 20))}, fall_(int(exe.u32(table + 24)))
{
}

void RainLayer::update(const Conditions& now, Machine& machine)
{
    if (now.rain != rain_ || now.wind != wind_ || now.wind_dir != wind_dir_) {
        rain_ = now.rain, wind_ = now.wind, wind_dir_ = now.wind_dir;
        scatter(machine);
    }
    if (wind_dir_) x_ += wind_dir_ == 1 ? -drift_[size_t(wind_)] : drift_[size_t(wind_)];
    y_ += fall_;
}

void RainLayer::scatter(Machine& machine)
{
    tiles_.fill(0);
    if (!rain_) return;
    const uint32_t look = looks_[size_t(wind_ ? wind_dir_ : 0)];
    const int drops = rain_ == 2 ? 4 : rain_;
    for (int row = kRows - 1; row >= 0; --row)
        for (int i = 0; i < drops; ++i) {
            const uint32_t which = uint32_t(machine.random()) & 3;
            tiles_[size_t(row * kStride + (machine.random() & 31))] = look + which;
        }
}

void RainLayer::draw(Canvas& canvas, const Assets& assets, const Rock& rock, int x, int y) const
{
    if (!rain_) return;
    const int origin_x = canvas.left - x, origin_y = canvas.top - y;
    const int across = (x_ + origin_x) & (kColumns * kTile - 1), down = (y_ + origin_y) & (kRows * kTile - 1);
    const int columns = (across + kTile - 1) / kTile, rows = (down + kTile - 1) / kTile;
    int row = -rows;
    for (int to_y = canvas.top + down - rows * kTile; to_y < canvas.bottom; to_y += kTile, ++row) {
        int column = -columns;
        for (int to_x = canvas.left + across - columns * kTile; to_x < canvas.right; to_x += kTile, ++column) {
            const uint32_t tile = tiles_[size_t((row & (kRows - 1)) * kStride + (column & (kColumns - 1)))];
            // It stops at roofs and at water (0x421cba, 0x40c643).
            const int at_x = to_x - origin_x + 16, at_y = to_y - origin_y + 24;
            if (!tile || !rock.open_sky(at_x, at_y)) continue;
            const int cell_x = std::clamp(at_x >> 2, 0, rock.width() - 1), cell_y = std::clamp(at_y >> 2, 0, rock.height() - 1);
            if (!(rock.at(cell_x, cell_y) & kWater)) assets.draw_tile(canvas, tile, to_x, to_y);
        }
    }
}

}  // namespace hdk
