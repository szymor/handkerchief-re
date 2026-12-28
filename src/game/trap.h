// Things that shoot, explode or stand in the way (CTrap): mines, fixed guns, the
// parts of ships, and walls that can be shot to pieces.
#pragma once
#include "formats/level.h"
#include "game/rock.h"

namespace hdk {

struct Trap {
    enum Flag : uint32_t {
        kShoots = 1,
        kExplodes = 2,        // when its time is up
        kFacesLeft = 4,
        kBothWays = 8,
        kOnce = 0x10,         // it is gone after it went off
        kSeesYou = 0x20,      // goes off by itself; others only when a machine works them
        kNear = 0x40, kFar = 0x80, kAbove = 0x100, kBelow = 0x200,  // how far it looks
        kSprays = 0x400,
        kFloats = 0x800,
        kArmoured = 0x1000,   // while any of the traps that belong to it still stands
        kWide = 0x2000,       // more explosions to both sides
        kHeavyJolt = 0x4000,
        kKeepsBurning = 0x8000,
        kLowBang = 0x10000,
        kStands = 0x20000,    // in the way
        kQuakes = 0x40000, kQuakesLong = 0x80000,
        kBlinks = 0x100000,   // while it falls to pieces
    };
    static constexpr int kRuinTicks = 25;

    Trap(const Exe& exe, uint32_t definition, const Object& o, const Rect& box);
    void reset();             // as it is when the level is entered again
    Rect sight() const;       // 0x449596
    void trigger();           // 0x449356
    bool is(Flag f) const { return flags & f; }
    // The picture and which state's tiles of it (0x44968a).
    uint32_t look(bool odd_frame) const;
    uint32_t state(bool odd_frame) const;

    // Definition, for example 0x4866e0.
    uint32_t flags;
    int max_health;           // +0x14
    uint32_t whole, firing, ruin;  // +0x18
    int duration;             // +0x24: of its fire
    int muzzle_x, muzzle_y;   // +0x28
    uint32_t weapon;          // +0x30
    bool smokes;              // +0x34: at each shot
    uint32_t blast, bang, debris, smoke;  // +0x38

    const Object* object;
    int order = 0;            // among the carriers and machines
    int x, y;
    Rect box;                 // where shots hit it

    int health;               // +0x74; 0: gone
    int waiting = 0;          // +0x6e: times it still has to go off
    int timer = 0;            // +0x70: until it goes off; below 0: while it fires
    int reload = 0;           // +0x72
    int ruin_ticks = 0;       // +0x73
    int struck = 0;           // +0x78: 1 from the right, 2 from the left; until drawn
    int lift = 0;             // +0x7c: of a floating one
    bool gone = false;        // +0x53 bit 7: was drawn as a ruin

private:
    bool as_ruin(bool odd_frame) const { return !health && !(ruin_ticks && is(kBlinks) && odd_frame); }
};

}  // namespace hdk
