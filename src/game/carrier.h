// Large things that shoot and drop off soldiers (CZeppelin): airships, forts,
// submarines, buses, houses, water tanks. And billboards that can be shot (CBillboard).
#pragma once
#include "formats/level.h"
#include "game/rock.h"

namespace hdk {

struct Carrier {
    enum Flag : uint32_t {
        kDrifts = 1,          // with the wind
        kFloats = 2,
        kTrembles = 4,
        kUnsteady = 8,        // its shots leave from here and there
        kSinks = 0x10,        // once destroyed
        kWholePicture = 0x20,  // the box is that of the whole picture, else of its first tile
        kStands = 0x40,       // in the way
        kQuakes = 0x80, kQuakesLong = 0x100,
        kSmokes = 0x200,
    };
    enum Crew { Nobody = 0, LaterWorlds = 1, Everywhere = 2 };
    static constexpr int kRuinTicks = 64;

    Carrier(const Exe& exe, uint32_t definition, const Object& o, const Rect& box);
    void reset() { sunk = health ? sunk : kRuinTicks; }  // the level is entered again
    bool is(Flag f) const { return flags & f; }
    uint32_t look() const { return !health ? ruin : struck ? hurt : whole; }
    int dx() const { return sway; }
    int dy() const { return lift + (is(kSinks) ? sunk / 2 : 0); }
    Rect box() const { return {still.left + shown_x, still.top + shown_y, still.right + shown_x, still.bottom + shown_y}; }
    void settle() { shown_x = dx(), shown_y = dy(); }

    // Definition, for example 0x4877f0.
    uint32_t flags;
    uint32_t whole, ruin, hurt;  // +0x18
    int bang_x, bang_y, smoke_x, smoke_y;  // +0x24
    uint32_t item;               // +0x34: left behind
    int souls, bags;             // +0x38
    int sound;                   // +0x40; below 0: none
    Rect sight;                  // +0x44: added to the edges of the box
    struct Gun {
        uint32_t weapon;         // +0x54
        int x, y;                // +0x64
        bool right;              // +0x84
    } guns[4];
    int crew;                    // +0x88
    int door_x, door_y;

    const Object* object;
    int order = 0;               // among the traps and machines
    int x, y;
    Rect still;                  // the box before it moves
    int shown_x = 0, shown_y = 0;  // where the box is now

    int health;                  // +0x70
    int sway = 0, lift = 0;      // +0x74
    int sunk = 0;                // +0x7c: ticks since its end, up to 64
    int struck = 0;              // +0x80: 1 from the right, 2 from the left; until drawn
    uint32_t noise = 0;          // +0x6c
};

struct Billboard {
    enum Flag : uint32_t { kCounts = 1, kCallsNurse = 2 };  // 1: the last one in the level sets "skey"
    Billboard(const Exe& exe, uint32_t definition, const Object& o, const Rect& picture);
    uint32_t look() const { return !health ? ruin : struck ? hurt : whole; }

    uint32_t flags, whole, hurt, ruin, bang, smoke;
    int health;                  // +0x5c
    const Object* object;
    Rect box;
    int struck = 0;              // +0x60
};

}  // namespace hdk
