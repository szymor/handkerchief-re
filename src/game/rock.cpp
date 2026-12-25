#include "game/rock.h"

#include <algorithm>

namespace hdk {

Rock::Rock(const Grid& grid) : width_(int(grid.width)), height_(int(grid.height)), cells_(grid.cells) { find_roofs(); }

int Rock::surface(int x, int y, uint8_t bits) const
{
    int row = y >> 2;
    if (!(at(x >> 2, row) & bits)) {
        while (++row < height_)
            if (at(x >> 2, row) & bits) return row * 4;
    } else {
        for (; row > 0; --row)
            if (!(at(x >> 2, row - 1) & bits)) return row * 4;
    }
    return y;
}

uint8_t Rock::at(int column, int row) const
{
    if (column < 0 || row < 0 || column >= width_ || row >= height_) return 0;
    return cells_[size_t(row) * size_t(width_) + size_t(column)];
}

template <typename F> void Rock::each(const Rect& r, F f)
{
    const int left = std::max(r.left, 0) / 4, top = std::max(r.top, 0) / 4;
    const int right = std::min(r.right, width_ * 4), bottom = std::min(r.bottom, height_ * 4);
    for (int row = top; row * 4 < bottom; ++row)
        for (int column = left; column * 4 < right; ++column) f(cells_[size_t(row) * size_t(width_) + size_t(column)]);
}

void Rock::set(const Rect& r, uint8_t bits)
{
    each(r, [bits](uint8_t& c) { c = uint8_t(c | bits); });
}

void Rock::clear(const Rect& r, uint8_t bits)
{
    each(r, [bits](uint8_t& c) { c = uint8_t(c & ~bits); });
}

void Rock::set_side(int x, int top, int bottom, bool there)
{
    if (x < 0 || top < 0 || x >= width_ * 4 || top >= height_ * 4) return;
    bool first = true;
    each({x & ~3, top, (x & ~3) + 4, bottom}, [&](uint8_t& c) {
        if (!there) {
            if (c & kBodyOutline) c = 0;
        } else if (!c) {
            c = kBodyOutline | (first ? kThinDrop : kLadder);
        }
        first = false;
    });
}

void Rock::remove(const Grid& piece, int x, int y)
{
    each({x, y, x + int(piece.width) * 4, y + int(piece.height) * 4}, [](uint8_t& c) {
        if (c & kBodyOutline) c = 0;
    });
}

void Rock::stamp(const Grid& piece, int x, int y, uint8_t keep)
{
    const int left = x >> 2, top = y >> 2, w = int(piece.width);
    if (x < 0 || y < 0 || left + w > width_ || piece.cells.empty()) return;
    for (int row = 0; row < int(piece.height) && top + row < height_; ++row)
        for (int column = 0; column < w; ++column) {
            const uint8_t from = piece.cells[size_t(row) * piece.width + size_t(column)];
            uint8_t& to = cells_[size_t(top + row) * size_t(width_) + size_t(left + column)];
            if (from && !(to & keep)) to = from;
        }
}

// The roof is the top of the first run of five filled cells.
void Rock::find_roofs()
{
    roofs_.assign(size_t(width_), 0);
    for (int column = 0; column < width_; ++column) {
        int run = 0, top = 0;
        for (int row = 0; row < height_; ++row) {
            if (!at(column, row)) {
                run = 0;
                top = row + 1;
            } else if (++run > 4) {
                roofs_[size_t(column)] = top;
                break;
            }
        }
    }
}

bool Rock::open_sky(int x, int y) const
{
    const int column = std::min(std::max(x, 0) >> 2, width_ - 1);
    return std::max(y, 0) >> 2 < roofs_[size_t(column)];
}

Probe::Probe(const Rock& rock, const Rect& r)
    : rock_(rock), left_(r.left >> 2), top_(r.top >> 2), columns_(((r.right - 1) >> 2) - left_ + 1),
      rows_(((r.bottom - 1) >> 2) - top_ + 1)
{
}

uint8_t Probe::row_bits(int row) const
{
    uint8_t bits = 0;
    for (int c = 0; c < columns_; ++c) bits = uint8_t(bits | at(c, row));
    return bits;
}

uint8_t Probe::bottom_bits(int rows) const
{
    uint8_t bits = 0;
    for (int i = 0; i < rows; ++i) bits = uint8_t(bits | row_bits(rows_ - 1 - i));
    return bits;
}

int Probe::first_row(uint8_t bits, int last) const
{
    for (int row = 0; row <= last; ++row)
        if (row_bits(row) & bits) return row;
    return -1;
}

bool Probe::edge(uint8_t bits, int column) const
{
    for (int row = 0; row < rows_; ++row)
        if (at(column, row) & bits) return true;
    return false;
}

int Probe::fit_up(uint8_t blocked, uint8_t always, int need) const
{
    int free = 0, last_hit = -1;
    for (int i = 0; i < rows_; ++i) {
        ++free;
        uint8_t seen = 0;
        for (int c = 0; c < columns_; ++c) {
            seen = uint8_t(seen | at(c, rows_ - 1 - i));
            if (seen & blocked) {
                free = 0;
                last_hit = i;
                break;
            }
        }
        if (free == need) return last_hit + 1;
        blocked = uint8_t(blocked & (seen | always));
    }
    return -1;
}

int Probe::fit(uint8_t blocked, int need, int row, int step) const
{
    int free = 0, last_hit = -1;
    for (int i = 0; i < rows_; ++i, row += step) {
        ++free;
        if (row_bits(row) & blocked) {
            free = 0;
            last_hit = i;
        }
        if (free == need) return last_hit + 1;
    }
    return -1;
}

int Probe::gap(uint8_t bits, int limit, bool right) const
{
    for (int row = 0; row < limit; ++row)
        for (int c = 0; c < columns_ / 2; ++c)
            if (at(right ? columns_ - 1 - c : c, rows_ - 1 + row) & bits) return row;
    return limit;
}

}  // namespace hdk
