// Weapons and projectiles (CShot on top of CBall). Field comments give offsets
// in the original's data or object.
#pragma once
#include "game/actor.h"

namespace hdk {

struct Weapon {  // for example 0x481498, the pistol
    uint32_t va = 0;           // where it was read; 0: made up here
    uint32_t flags = 0;        // +0, see 0x41db15
    uint32_t damage_kind = 0;  // +0xc, bits 12-15: poison, acid, cold, heat
    int cooldown = 0, fire_at = 0, keep = 0;  // +0x10: ticks per shot, tick it fires, shortest hold
    int w = 0, h = 0;          // +0x14
    uint32_t flash[2] = {};    // +0x18: muzzle effect, left and right
    uint32_t tail = 0;         // +0x20: left behind at every step
    uint32_t trail = 0;        // +0x24: smoke left behind now and then
    uint32_t bounce_effect = 0;  // +0x28
    uint32_t wall_effect = 0;  // +0x2c
    uint32_t smoke = 0, wet_smoke = 0;  // +0x44: left behind where it ends, dry or in rain
    uint32_t hit_effect[2] = {}, armour_effect[2] = {};  // +0x34, +0x3c
    int sound[2] = {};         // +0x52: fired by the player, by an enemy
    bool sound_loops = false;  // +0x50 bit 0: one long sound while it fires
    int bounce_sound = 0;      // +0x5a
    int trap_sound = 0, carrier_sound = 0;  // +0x57, +0x56: fired by a trap or a carrier
    int wall_sound = 0, hit_sound[2] = {};  // +0x5b, +0x5e: flesh, vehicle; 0xff: none
    int life = 0;              // +0x60
    int own_life = 0;          // the ball's own, for a fan of shots
    int damage = 0, damage_step = 0, damage_step_wet = 0;  // +0x64
    uint32_t look[2] = {};     // +0x70: animation, left and right
    uint32_t crew_look[2][3] = {};  // +0x78: the same when one, two or three fire it from a vehicle
    // The explosion at +0x4c, if there is one.
    bool explodes = false;
    bool only_blast = false;   // see Armoury::blast
    int blast_at = 0;          // whom it hurts when nobody fired it: 2 enemies, 4 the player's side
    uint32_t blast_kind = 0, blast_look = 0;
    Rect blast_area{};
    int blast_damage = 0, blast_step = 0;
    // Flight (the CBall definition at +4).
    uint32_t ball_flags = 0;
    int drag_x = 0, drag_y = 0, wet_drag_x = 0, wet_drag_y = 0;
    int rising = 0, gravity = 0, max_fall = 0;
    uint8_t stops[3] = {};     // cells that stop it: rising, falling, below the shooter's floor
    // Start speed for each of the six slopes, both directions (0x426b95).
    int speed[12][2] = {};
};
Weapon load_weapon(const Exe& exe, uint32_t va);
// The part of the above that every thrown thing has: CBall definition and speeds.
void load_flight(const Exe& exe, uint32_t ball, uint32_t speeds, Weapon& w);

void load_blast(const Exe& exe, uint32_t va, Weapon& w);

// Weapons by address, read when first asked for.
class Armoury {
public:
    explicit Armoury(const Exe& exe) : exe_(exe) {}
    const Weapon* get(uint32_t va)
    {
        if (!va) return nullptr;
        auto it = weapons_.find(va);
        if (it == weapons_.end()) it = weapons_.emplace(va, load_weapon(exe_, va)).first, it->second.va = va;
        return &it->second;
    }
    // An explosion without a weapon.
    const Weapon* blast(uint32_t va)
    {
        if (!va) return nullptr;
        auto [it, fresh] = weapons_.try_emplace(va);
        if (fresh) load_blast(exe_, va, it->second), it->second.va = va, it->second.only_blast = true;
        return &it->second;
    }

private:
    const Exe& exe_;
    std::map<uint32_t, Weapon> weapons_;
};

struct Wind {
    int strength = 0;  // 0-2
    bool left = false;
};

struct Shot {
    enum End { Flying, HitWall, TimedOut, BurntOut };  // the last: its pictures are over

    Shot() = default;
    Shot(const Motions& motions, const Weapon& weapon, const Launch& from);  // 0x427b2e
    // One tick without the test for characters, which the caller makes between
    // the two halves (0x428235, 0x42729f).
    bool bounced_now = false;  // in this tick, even if it was its last
    bool fly(const Rock& rock, const Wind& wind);  // false: left the level
    End land(const Motions& motions, const Rock& rock);

    const Weapon* weapon = nullptr;
    Body body;
    int fraction_x = 0, fraction_y = 0;  // +0x54
    int vx = 0, vy = 0;                  // +0x5c
    int life = 0;                        // +0x64
    bool wet = false;                    // +0x68 bit 0
    bool rolling = false;                // +0x68 bit 1: on a floor
    bool bounced = false;                // +0x68 bit 3: off a wall; another one before it flies free stops it
    bool touches = false;                // +0x68 bit 8: somebody or something in this tick
    bool touched = false;                // +0x68 bit 9: the same in the tick before
    uint8_t extra_stops = 0;             // +0x6d
    int floor_y = 0;                     // +0x70
    int damage = 0;                      // +0x8c
    int owner = -1;                      // +0x90: which enemy fired it
    Animation anim;                      // +0x74
    uint32_t frame = 0;

    // Where its effects show when it hits a character (0x428ff4).
    int hit_x(const Body& target) const { return weapon->flags & 6 ? (target.x + body.x) >> 1 : body.x; }
    int hit_y(const Body& target) const { return (weapon->flags & 6) == 2 ? (target.y + body.y) >> 1 : body.y; }
    bool explodes() const { return weapon->explodes && !(wet && (weapon->flags & 8)); }

private:
    friend struct Item;
    friend struct Snapshot;
    friend struct Import;
    uint8_t cells_touched(const Rock& rock) const;
    // 0x4276bc. Stopped: the end; Slid: no change of direction worth a sound.
    enum Bounce { Stopped, Slid, Turned };
    Bounce bounce(const Rock& rock);
    uint8_t stops_ = 0;
};

// An explosion (CFlashHIT, 0x416ea8). It hurts whoever touches it, every tick.
struct Blast {
    Blast() = default;
    Blast(const Motions& motions, const Shot& from, int x, int y);
    // 0x416f82, after the caller has tested for characters; false: over.
    bool update(const Motions& motions);

    const Weapon* weapon = nullptr;
    int x = 0, y = 0;
    Rect area{};
    int damage = 0;      // +0x68
    int side = 0;        // +0x70: as in Actor::take_hit
    Animation anim;
    uint32_t frame = 0;
};

}  // namespace hdk
