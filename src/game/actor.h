// Characters (CCast): state, movement against the collision grid, animation.
// Field comments give the offset in the original's object.
#pragma once
#include <functional>
#include <map>
#include <optional>
#include <vector>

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
    uint32_t va = 0;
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
    uint32_t face_tile = 0, status_tile = 0;  // +0xe4, +0xe8: its pictures in the HUD
    uint32_t wreck_flash = 0;  // +0x44: shown when it is shot dead or blows up
    int trail = 0;            // +0x10: steps remembered for a follower
    int lag[3] = {};          // +0x14: steps a follower stays behind: on land, in water, on a ladder
    int least_lag = 0;        // +0x20: and while the leader stands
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

// CChibi: one definition for each colour of its uniform.
constexpr uint32_t kRunner = 0x47e460;
constexpr bool is_runner(uint32_t def) { return def >= kRunner && def < kRunner + 6 * 0xf8; }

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
    void after_end(const Motions& m);                             // 0x4157b6, -1
    void restart(const Motions& m) { index = 0, load(m); }        // 0x4157b6, 0

private:
    void load(const Motions& m);
};

// Turns the player's keys into actions (CCtrlKey, 0x41f2e5): up jumps, down
// crouches, and crouching stays on until down, jump or the crouch key is pressed.
class KeyControl {
public:
    explicit KeyControl(bool crouching = false) : crouching_(crouching) {}
    uint32_t actions(uint32_t keys, uint32_t last_result);
    bool up_jumps = true, down_crouches = true;  // the player's choice

private:
    friend struct Snapshot;
    friend struct Import;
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
    bool aimed = false;   // vx, vy are the whole speed (0x4279da)
    bool debris = false;  // rises to both sides alike (0x427c5a)
    int crew = 0;         // how many fire it from a vehicle; it looks stronger
    bool strays = false;  // starts a little to the side, at random
};

struct Weapon;

// Where a character was; its follower goes there (0x417e46).
constexpr uint32_t kThroughDoor = 0xc0;  // Actor::hit: appeared elsewhere in this level

struct Footstep {
    int x = 0, y = 0;
    bool jumped = false;
    int pose = 0;
    bool right = false;
    bool door = false;  // it came out of a door here: followers appear here too
};

struct Shower {
    int rain = 0;  // 0-2
    int harm = 0;  // change of health per tick; worse in the wind (0x46e2a8)
};

// What a pond does to those in it (0x47c658 list).
struct Pond {
    uint32_t flags = 0;             // +0: 1 cold, 2 hot, 4 poisonous
    int harm = 0, harm_afloat = 0;  // +0x30, +0x34: change of health per tick
    uint8_t surface = 0;            // +4: the cells it is made of
    uint32_t splash = 0, plunge = 0, bubble = 0;  // +0x38: pictures
    uint32_t steam = 0;             // +0x44: rises from it
};

class Actor {
public:
    Actor(const Motions& motions, uint32_t definition, int x, int y);

    void set_definition(uint32_t va);
    void begin_tick(const Actor* leader = nullptr);  // the start of 0x418e47
    // One tick of 0x419c4f. `decide` gets the floor underfoot and what is known of
    // this tick's result, and returns the actions. With a leader, the character goes
    // where the leader's trail says instead. Returns true if it stayed where it was.
    using Decide = std::function<uint32_t(uint8_t floor, uint32_t now)>;
    // `use` tries the doors and other things the character stands at. If it went
    // through one, `use` has moved it and returns the ground it is on now.
    using Use = std::function<const Rock*()>;
    // `board` says whether there is a vehicle to get into; the character then stops
    // right there, and the caller puts it inside.
    using Board = std::function<bool()>;
    // `push` moves solid things out of the way of heavy ones; it gets the pixels
    // to go sideways and returns how many are left.
    using Push = std::function<int(int dx)>;
    bool move(const Rock& rock, const Decide& decide, const Use& use = {}, const Actor* leader = nullptr, const Board& board = {}, const Push& push = {});
    bool solid() const { return (def_.flags & 0x800) && !(status & 0x10); }  // a container
    bool heavy() const { return def_.traits & 0x8000000; }  // pushes those
    void shove(const Rock& rock, int dx);  // the end of 0x41c892; it must not be in the grid
    void leave_trail(bool still, const Actor* leader = nullptr);  // in 0x418e47, after moving
    void reset_trail();            // 0x41d290: as if it had always been here
    void place(int x, int y, std::optional<bool> facing = {});      // 0x41d14e: puts the character there, standing
    void turn_coat();              // 0x419acf: forget what it was doing
    void charge_bomb();            // in 0x42eb46: health goes into the bomb while the button is held
    void drop_charge();            // 0x42ed5b
    // The end of 0x418e47: poison, cold and heat, and the pond it was in if any.
    // Rain falls on those under the open sky. `flinch`: harm shows this tick.
    void end_tick(const Pond* pond = nullptr, const Shower& shower = {}, bool flinch = false);
    enum Fumes : uint32_t { kFrost = 1, kHeat = 2, kPoison = 4 };
    uint32_t fumes = 0;  // what may rise from it after end_tick

    bool touches(const Rect& r) const;  // 0x419818: can be seen or hit there
    // Takes a hit from the given side; returns bits as 0x41cc9b does.
    enum Hit : uint32_t { kNoEffect = 1, kStopped = 2, kKilled = 4, kBorne = 0x80000000u /* `bearer` took it */, kArmour = 8, kUseless = 0x52 };
    // `rain`: heavy rain keeps off poison, acid, cold and heat, as water does.
    // `side`: 1 from the left, 0 from the right, -1 does not show.
    uint32_t take_hit(uint32_t kind, int damage, int side, int rain = 0);
    Actor* bearer = nullptr;  // the last follower takes the damage (0x41cbcf)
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
    uint32_t noise = 0;           // +0x98: the long sound of its weapon
    uint32_t suffering = 0, contact = 0, steps = 0;  // +0x9c, +0xa0, +0xa4: long sounds
    uint32_t engine = 0;          // +0x11c: a vehicle's, while somebody is inside
    int alarm = 0;                // +0x118: a vehicle after a turning bomb; the second one ends it
    int crew = 1;                 // message 2: how many arms fire from a vehicle
    struct Dip {                  // the water it moved in this tick
        unsigned water = 0;       // 1: up to the waist, 2: deeper
        bool again = false;       // it was in already
        bool plunges = false;     // a leader who falls in
        int x = 0, y = 0;
        Rect box;
    } dip;
    uint32_t intent = 0;          // +0x10a: actions accepted this tick
    uint32_t effects = 0;         // +0x10c
    Animation anim;
    uint32_t frame = 0;           // +0x44, address
    uint32_t tile_base = 0;       // +0x40
    const Weapon* weapon = nullptr;
    const Weapon* bombs = nullptr;
    int reach = 0x50;              // message 0x11: preferred distance to a target
    std::vector<Launch> launched, thrown;  // shots fired this tick
    const Weapon* thrown_with = nullptr;
    bool* sends = nullptr;  // the first follower is a small soldier: to shoot is to send it off
    int *rounds = nullptr, *bomb_rounds = nullptr;  // ammunition; null: no limit
    int bomb_price = 0;  // not 0: `bomb_rounds` is money, and each throw costs so much
    // The leader's own bombs turn enemies. The second needs a full charge.
    const Weapon* turning_bombs[2] = {};
    int charge = 0;                        // +0x11c, 1/65536 health
    uint32_t history[8] = {};              // +0xbc: 1 shot, 2 threw, 4 crouched
    int history_at = 0;                    // +0xb8
    std::vector<Footstep> trail;           // +0xdc, a ring
    int trail_lag = 0, trail_write = 0, trail_read = 0, trail_back = 0, trail_hold = 0;  // +0xe0
    const Footstep& footstep() const { return trail[size_t(trail_read)]; }
    const ActorDef& def() const { return def_; }

private:
    const Weapon* grenades() const;
    bool spend_charge(bool now);
    void hurt(int amount, uint32_t side);
    bool shoot(int dx);  // 0x41db15; true while the shooting pose shows
    bool throw_bomb(int dx);  // 0x41e329
    void lose(int amount, uint32_t side = 0);

    std::reference_wrapper<const Motions> motions_;
    ActorDef def_;
};

}  // namespace hdk
