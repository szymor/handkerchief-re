// Characters (CCast): state, movement against the collision grid, animation.
// Field comments give the offset in the original's object.
#pragma once
#include <functional>
#include <map>
#include <optional>


#include "game/input.h"
#include "game/rock.h"

namespace hdk {

// Actions are the bits of Button: 0-13 are held, 14-27 mean "pressed just now"
// (0x414c2a).
constexpr uint32_t kActionBits = 0x3fff;
constexpr int kPressedShift = 14;
inline uint32_t with_pressed(uint32_t held, uint32_t held_before)
{
    held &= kActionBits;
    return held | (held & ~held_before) << kPressedShift;
}

// Position plus a box relative to it (0x410e16).
struct Body {
    int x = 0, y = 0;             // +0x18; the feet
    int w = 0, h = 0;             // +0x20
    int left = 0, top = 0;        // +0x28, relative
    Rect rect() const { return {x + left, y + top, x + left + w, y + top + h}; }
    bool operator==(const Body&) const = default;
};

// The part of a character's definition that movement needs (for example 0x480510).
struct ActorDef {
    Body box;
    int walk_speed = 0, jump_speed = 0, headroom = 0, step = 0, climb = 0;  // +0x24 to +0x34, 1/65536 pixels; `climb` in pixels
    int health = 0;           // +0xb4
    uint32_t flags = 0;       // +0x38
    uint32_t traits = 0;      // +0xb8
    uint32_t protection = 0;  // +0x3c: goes into Actor::effects
    uint32_t armour = 0;      // +0x40: bits every hit returns
    uint32_t weapon = 0;      // +0xd4, address; 0: none. A bomber's grenade
    uint32_t side_arm = 0;    // +0xd8: a bomber's pistol
    int throw_x = 0, throw_y = 0;  // +0xac: where grenades start
    int muzzle[12][2] = {};   // +0x4c: where shots start, by slope; 6-11 are used facing right
    uint32_t look[3] = {};    // +0xbc: tile base standing, with +0x108 bits 4-5 set, dead
    uint32_t moves[3] = {};   // +0xc8: animation sets for the same three
    uint32_t drops = 0;       // +0xdc: item left behind, address; 0: none
    int drops_money = 0;      // +0xe0: how many coins; negative: bags
    uint32_t status_tile = 0; // +0xe8: its picture in the HUD
};

// Bits of ActorDef::flags as movement uses them.
enum DefFlag : uint32_t {
    kCanJump = 1,
    kCanSwim = 2,
    kSinks = 4,
    kFloats = 8,
    kFullSpeedInWater = 0x10,
    kNoVertical = 0x20,
    kNoAirControl = 0x40,
    kCanDrop = 0x80,
    kCanClimb = 0x100,
    kTurnMoving = 0x8000,
    kLowGravity = 0x10000,
    kLowerGravity = 0x20000,
};

enum class Move : int {  // +0xfc
    Dead = 0,
    Stand = 1,
    Float = 2,
    Hang = 3,
    Walk = 4,
    Swim = 5,
    Climb = 6,
    Drop = 7,  // stepping off an edge
    Fall = 10,
    Jump = 12,
    Air = 13,
};

enum Pose : int { kStanding, kPose1, kFalling, kCrouched, kWalking, kAirborne, kOnLadder };  // +0x68

struct AnimStep {
    uint32_t frame = 0;  // address; 0 ends the loop
    uint8_t ticks = 0;
    int8_t jump = 0;
    uint16_t flags = 0;  // bits 0-3: speed while shown, bit 4: no turning
};

// Animation data and definitions, read from HDKWIN.exe when first used.
class Motions {
public:
    explicit Motions(const Exe& exe);
    AnimStep step(uint32_t sequence, int index) const;
    uint32_t sequence(uint32_t set, int pose, int variant, int slope, bool right) const;  // 0x45b70a, 0x45b95a
    ActorDef actor(uint32_t va) const;
    int slope_after(int slope, int ground) const;  // table at 0x47b890

private:
    struct Set {
        uint32_t cls = 0, table = 0;
    };
    const Exe& exe_;
    std::map<uint32_t, Set> sets_;
};

class Animation {  // CMove, +0x54
public:
    uint32_t sequence = 0;  // +4; 0: nothing playing
    uint8_t ticks = 0, left = 0;
    uint16_t flags = 0;
    int index = 0;
    uint32_t set = 0;
    int pose = 0, variant = 0, slope = 0;

    void select(const Motions& m, bool right, bool keep_place);  // 0x415b21, 0x415b50
    void turn(const Motions& m, bool right, bool start, int new_slope);  // 0x415b9c
    bool finished(const Motions& m) const;                        // 0x415981
    uint32_t advance(const Motions& m, uint32_t shown);           // 0x4158b6
    uint32_t hold(const Motions& m, uint32_t shown);              // 0x415826

private:
    void load(const Motions& m);
};

// Turns the player's keys into actions (CCtrlKey, 0x41f2e5): up jumps, down
// crouches, and crouching stays on until down, jump or the crouch key is pressed.
class KeyControl {
public:
    explicit KeyControl(bool crouching = false) : crouching_(crouching) {}
    uint32_t actions(uint32_t keys, uint32_t last_result);

private:
    bool crouching_;
};

// Where and how a shot leaves its shooter (0x41db15).
struct Launch {
    int x = 0, y = 0;
    bool right = false;
    int slope = 0;
    int vx = 0, vy = 0;   // added to the weapon's speed
    uint8_t floor = 0;    // kinds of floor the shooter stood on; they stop the shot too
    int floor_y = 0;
    bool wet = false;
};

struct Weapon;

// What a pond does to those in it (0x47c658 list).
struct Pond {
    uint32_t flags = 0;             // +0: 1 cold, 2 hot, 4 poisonous
    int harm = 0, harm_afloat = 0;  // +0x30, +0x34: change of health per tick
};

class Actor {
public:
    Actor(const Motions& motions, uint32_t definition, int x, int y);

    void set_definition(uint32_t va);
    void begin_tick();  // the start of 0x418e47
    // One tick of 0x419c4f for a character without a leader. `decide` gets the
    // floor underfoot and what is known of this tick's result, and returns the
    // actions. Returns true if the character stayed where it was.
    using Decide = std::function<uint32_t(uint8_t floor, uint32_t now)>;
    // `use` tries the doors and other things the character stands at. If it went
    // through one, `use` has moved it and returns the ground it is on now.
    using Use = std::function<const Rock*()>;
    bool move(const Rock& rock, const Decide& decide, const Use& use = {});
    void place(int x, int y);  // 0x41d14e: puts the character there, standing
    // The end of 0x418e47: poison, cold and heat, and the pond it was in if any.
    // Not included: harm from rain.
    void end_tick(const Pond* pond = nullptr);

    bool touches(const Rect& r) const;  // 0x419818: can be seen or hit there
    // Takes a hit from the given side; returns bits as 0x41cc9b does.
    enum Hit : uint32_t { kNoEffect = 1, kStopped = 2, kKilled = 4, kArmour = 8, kUseless = 0x52 };
    uint32_t take_hit(uint32_t kind, int damage, bool from_left);
    void change_health(int by);  // 0x41cf3b
    // Enemies hurt whoever they touch, every tick (in 0x418e47). True if it did.
    bool press(Actor& target) const;

    // State, public because the comparison with the original sets and reads it.
    Body body;
    bool right = true;            // +0x70
    int health = 0, max_health = 0;  // +0x8c, 1/65536
    uint32_t status = 0;          // +0x80
    int cold = 0, poison = 0;     // +0x84, +0x88
    uint8_t shoot_ticks = 0;      // +0x94: until the next shot; 0 when not shooting
    uint8_t throw_ticks = 0;      // +0x95: the same for grenades
    uint8_t stunned = 0;          // +0x96, ticks without control
    int fall_speed = 0;           // +0xa8; not 0 while jumping
    int fraction_x = 0, fraction_y = 0;  // +0xac
    uint8_t floor = 0, floor_before = 0;  // +0xf4, +0xf5: cells underfoot
    int floor_y = 0;              // +0xf8
    Move state = Move::Stand;     // +0xfc
    uint32_t result = 0;          // +0x100: what happened this tick, see .cpp
    uint32_t hit = 0;             // +0x108
    uint32_t intent = 0;          // +0x10a: actions accepted this tick
    uint32_t effects = 0;         // +0x10c
    Animation anim;
    uint32_t frame = 0;           // +0x44, address
    uint32_t tile_base = 0;       // +0x40
    const Weapon* weapon = nullptr;
    const Weapon* bombs = nullptr;
    bool shoots_crouched = false;  // CABomber: uses the pistol only when crouching
    int reach = 0x50;              // message 0x11: preferred distance to a target
    std::optional<Launch> launched, thrown;  // shots fired this tick
    const ActorDef& def() const { return def_; }

private:
    const Weapon* gun() const;
    bool shoot(int dx);  // 0x41db15; true while the shooting pose shows
    bool throw_bomb(int dx);  // 0x41e329
    void lose(int amount);

    const Motions& motions_;
    ActorDef def_;
};

}  // namespace hdk
