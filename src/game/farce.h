// Scripted scenes (CFarce): an object in the level, such as the house in the
// first one, that also directs the characters around it. Kind 0 has no script,
// 1 is the opening, 2 to 4 are the scenes in b0, C0 and D0.
#pragma once
#include <optional>

#include "game/actor.h"

namespace hdk {

struct Farce {
    // Of the opening scene, in order. The other scenes just count, see farce.cpp.
    enum Phase : int {
        Over = -1,
        Asleep = 0,
        Rumble,    // something approaches
        Arrives,   // the boss drives up
        StepsOut,
        Walks,
        Fires,     // at the house
        Returns,   // to its vehicle
        RunsOver,  // the player
        Thrown,    // the player goes left
        Settled,
        Chases,    // the player goes right again, shooting
        Awake,
    };

    // Definition, for example 0x486170.
    int kind = 0;
    uint32_t flags = 0;               // +4, see .cpp
    uint32_t whole = 0, ruin = 0, struck_look = 0;  // +0x1c: pictures
    int bang_x = 0, bang_y = 0;       // +0x28: where it explodes
    int smoke_x = 0, smoke_y = 0;     // +0x30

    int x = 0, y = 0;
    Rect box{};                       // where shots hit it
    int strength = 0;                 // +0x18 of the definition
    int health = 0;                   // +0x5c; 0: destroyed
    int sunk = 0;                     // +0x68: ticks since then, up to 64
    Phase phase = Asleep;             // +0x6a
    int ticks = 0;                    // +0x6c: in this phase
    int mark = 0;                     // +0x70: where the boss left its vehicle or the player ran; in kind 4 the look
    bool shows_player = false, shows_boss = false, frees_hen = false, climbed = false;  // +0x74, kind 4
    bool met = false;                 // +0x7c: updated since the player came
    int struck = 0;                   // +0x78: 1 from the right, 2 from the left; until drawn

    bool running() const { return kind && phase != Over; }
    void enter(int p) { phase = Phase(p), ticks = 0; }
    void next() { enter(phase + 1); }
    uint32_t look() const
    {
        if (kind == 4) return whole + uint32_t(mark) * 0x30;  // 0x44e91a
        return !health ? ruin : struck ? struck_look : whole;
    }
};

}  // namespace hdk
