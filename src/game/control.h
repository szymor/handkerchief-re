// How computer-controlled characters decide what to do (CCtrlArea, CCtrlEarth,
// CCtrlChase and others). Each returns the same action bits a player's keys give.
#pragma once
#include "game/actor.h"
#include "game/machine.h"

namespace hdk {

// Where a character was placed in the level (CCastMK).
struct Post {
    int x = 0, y = 0;
    Rect sight;                       // relative to the character
    int before = 0, after = 0;        // +0x8e, +0x90: how far it may go from x
    uint32_t flags = 0;               // +0x80
};

Post post_of(const Object& mark);  // a CCastMK from the level
Post no_post();  // for one that was not placed there

// The player and the followers, in this order; empty if the player is dead or away.
using Squad = std::vector<Actor*>;
// The first of them that can be seen or hit there (0x419818).
Actor* first_at(const Squad& squad, const Rect& r);

class PostControl {
public:
    // Stay near the post, patrol, hunt, stand and shoot, keep away, one or the
    // other of Area and Escape by turns or by being a vehicle, do nothing.
    // Runs and Sent are for small soldiers: dropped off by a carrier, sent off by the
    // player. Errand is a key man on the way to a key hole.
    enum Kind { Area, Earth, Chase, Guard, Escape, AreaEscape, VehicleArea, None, Runs, Sent, Errand };
    enum Voice { Silent, Alert, Idle };

    PostControl(Kind kind, const Post& post) : kind_(kind), post_(post) {}
    void stand_at(const Body& at) { last_x = at.x, last_y = at.y; }  // 0x41f3df: it has been there for a tick

    uint32_t decide(const Actor& self, uint8_t floor, uint32_t now, const Squad& targets, uint32_t tick, Machine& machine);
    Voice voice() const { return voice_; }
    void start_run(const Actor& self, int ticks, Machine& machine);  // Runs, Sent
    bool gives_up = false;  // it dies now
    bool arrived = false, leaves = false;  // Errand: is at the post; goes away now
    // Its bullet struck someone (0x420ab7): stand still for a second.
    void on_target_hit() { if (kind_ == Area || kind_ >= Escape) hold = 25; }

    int last_x = 0, last_y = 0;  // +0x10
    int hold = 0;                // +0x20, Area only: ticks without approaching; also Escape

private:
    friend struct Snapshot;
    friend struct Import;
    struct Sight {
        int from = 0, to = 0;    // the allowed stretch
        const Actor* target = nullptr;
        bool far = false;
        int side = -1, level = -1;  // 0 left or above, 1 right or below
    };
    Sight look(const Actor& self, const Squad& targets) const;  // 0x4200d0, 0x42028d
    uint32_t area(const Actor&, uint32_t can, const Sight&, uint32_t tick);
    uint32_t escape(const Actor&, uint32_t can, const Sight&, uint32_t tick);
    uint32_t guard(const Actor&, const Sight&, int gun, const Squad&, uint32_t tick, Machine&);
    uint32_t earth(const Actor&, uint32_t can, uint32_t tick, Machine&);
    uint32_t chase(const Actor&, uint32_t can, const Sight&, uint32_t tick, Machine&);
    uint32_t run(const Actor&, uint32_t can, const Squad&, uint32_t tick, Machine&);
    uint32_t sent(const Actor&, uint32_t now, Machine&);
    uint32_t errand(const Actor&);
    void speak(Voice v, bool now) { if (now) voice_ = v; }

    Kind kind_;
    Post post_;
    Voice voice_ = Silent;
    int run_ticks_ = 0, seed_ = 0, turns_ = 0, turn_ticks_ = 0;
    uint32_t heading_ = kLeft;
};

}  // namespace hdk
