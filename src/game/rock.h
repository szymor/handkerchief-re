// The collision grid while a level runs: one byte per 4x4 pixels (CRock).
#pragma once
#include "formats/level.h"

namespace hdk {

enum Cell : uint8_t {
    kSolid = 1,
    kThin = 2,       // stops a character only from above
    kThinWater = 4,  // the same, but a swimmer passes
    kThinDrop = 8,   // the same, but some characters can drop through
    kLadder = 0x10,
    kWater = 0x20,
    kBody = 0x40,        // a vehicle or trap
    kBodyOutline = 0x80,
    kAnyFloor = kSolid | kThin | kThinWater | kThinDrop | kBody,
};

struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

class Rock {
public:
    explicit Rock(const Grid& grid);

    int width() const { return width_; }    // in cells
    int height() const { return height_; }  // in cells
    uint8_t at(int column, int row) const;  // 0 outside the grid

    void set(const Rect& r, uint8_t bits);    // 0x40bc5d
    void clear(const Rect& r, uint8_t bits);  // 0x40bd1d
    // The side of a moving body that can be climbed: a ladder with a thin top, only
    // where nothing else is (0x40bddd); and away again (0x40be7f).
    void set_side(int x, int top, int bottom, bool there);
    // Copies the grid of a moving piece of ground, but not onto cells that have
    // any of the `keep` bits (0x40c38b).
    void stamp(const Grid& piece, int x, int y, uint8_t keep);
    // Takes such a piece away again: its cells are marked with 0x80 (0x40c44f).
    void remove(const Grid& piece, int x, int y);

    int surface(int x, int y, uint8_t bits) const;  // 0x40bb19: where such cells begin, seen from there
    bool open_sky(int x, int y) const;  // 0x40c600: nothing overhead, so rain falls here
    int roof(int column) const { return roofs_[size_t(column)]; }  // the first covered row
    void find_roofs();                  // 0x40c4f2

private:
    friend struct Snapshot;
    template <typename F> void each(const Rect& r, F f);
    int width_, height_;
    std::vector<uint8_t> cells_;
    std::vector<int> roofs_;  // per column
};

// A rectangle of cells under test (0x40c6aa). Rows and columns are relative to
// its corner; `found` collects the bits seen, as the original does.
class Probe {
public:
    Probe(const Rock& rock, const Rect& r);

    // Bits in the lowest `rows` rows (0x40ce49).
    uint8_t bottom_bits(int rows) const;
    uint8_t row_above() const { return row_bits(-1); }                // 0x40cb21
    uint8_t row_below() const { return row_bits(rows_); }             // 0x40cebf
    // First row from the top with any of the bits, up to row `last`, or -1 (0x40d005).
    int first_row(uint8_t bits, int last) const;
    bool left_edge(uint8_t bits) const { return edge(bits, 0); }              // 0x40d05a
    bool right_edge(uint8_t bits) const { return edge(bits, columns_ - 1); }  // 0x40d092
    // The cells tested for grabbing a ladder: top row and last row but one (0x419f72).
    uint8_t side_bits(bool right) const
    {
        const int c = right ? columns_ - 1 : 0;
        return uint8_t(at(c, 0) | at(c, rows_ - 2));
    }

    // How many rows a body `need` rows high must move away from the bottom edge
    // to stand free of `blocked` cells; -1 if there is no room.
    //  - fit_up: from the bottom; once a row is free of a thin floor, that floor
    //    no longer blocks (0x40cbe5)
    //  - climb_up: from the bottom, every bit blocks everywhere (0x40cb4a)
    //  - fit_down: from the top edge downwards (0x40ca88)
    int fit_up(uint8_t blocked, uint8_t always, int need) const;
    int climb_up(uint8_t blocked, int need) const { return fit(blocked, need, rows_ - 1, -1); }
    int fit_down(uint8_t blocked, int need) const { return fit(blocked, need, 0, 1); }

    // Free rows below the left or right half, at most `limit` (0x40d0cb, 0x40d125).
    int gap(uint8_t bits, int limit, bool right) const;
    int span() const { return columns_ - 1; }

private:
    uint8_t at(int column, int row) const { return rock_.at(left_ + column, top_ + row); }
    uint8_t row_bits(int row) const;
    bool edge(uint8_t bits, int column) const;
    int fit(uint8_t blocked, int need, int row, int step) const;
    const Rock& rock_;
    int left_, top_, columns_, rows_;
};

}  // namespace hdk
