// Things to pick up: dropped by enemies (CItem) or placed in the level (CGimkItem).
#pragma once
#include "game/shot.h"

namespace hdk {

class Machine;

struct ItemDef {  // for example 0x47fac8; found by name in the list at 0x47fcd8
    // +8: what it does, see Play::take.
    enum Kind { Glucose = 0, Grenades = 1, Bullets = 2, Laser = 3, Flames = 4, Rockets = 5, Medal = 6, Money = 8, Life = 9, Star = 10, Master = 11, Heat = 12, Cold = 13, Skull = 14 };
    uint32_t look = 0, look_landed = 0;  // frames
    int kind = 0, amount = 0;
    int bounce_sound = 0, take_sound = 0;
};
ItemDef load_item(const Exe& exe, uint32_t va);

struct Item {
    enum End { Lying, Bounced, Gone };

    // `flight` is the shared CBall definition, `box` the size of the first frame.
    // side 0: chosen at random (0x4397cb, 0x426e91).
    Item(const ItemDef& def, const Weapon& flight, const Body& box, int side, uint8_t extra_stops, int floor_y, Machine& machine);
    // One tick in two halves, like Shot; between them the caller tests whether
    // someone takes it, if takeable() (0x42729f).
    bool fly(const Rock& rock, const Wind& wind);
    End land(const Rock& rock);
    bool takeable() const { return landed || ball.vy >= 0; }
    int amount() const { return landed ? def.amount : def.amount + def.amount / 2; }  // more if caught in the air

    ItemDef def;
    Shot ball;
    bool landed = false;  // +0x68 bit 7
    uint32_t frame = 0;
};

Weapon item_flight(const Exe& exe, uint32_t ball = 0x47fd90);  // how all dropped items fly

// What a character leaves behind when it dies (0x41eb66).
void drop_items(const Exe& exe, const Weapon& flight, const Actor& who, std::vector<Item>& items, Machine& machine);

}  // namespace hdk
