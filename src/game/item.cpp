#include "game/item.h"

#include <cstdlib>

#include "game/machine.h"

namespace hdk {

ItemDef load_item(const Exe& exe, uint32_t va)
{
    ItemDef d;
    d.look = exe.u32(va);
    d.look_landed = exe.u32(va + 4);
    d.kind = int(exe.u32(va + 8));
    d.amount = int(exe.u32(va + 0xc));
    d.bounce_sound = int(exe.u32(va + 0x10) & 0xff);
    d.take_sound = int(exe.u32(va + 0x14) & 0xff);
    return d;
}

Item::Item(const ItemDef& item, const Weapon& flight, const Body& box, int side, uint8_t extra_stops, int floor_y, Machine& machine)
    : def(item), frame(item.look)
{
    const int slope = machine.level_random() & 3;
    const int more_x = machine.level_random(), more_y = machine.level_random();
    if (!side) side = machine.level_random() & 1 ? -1 : 1;
    ball.weapon = &flight;
    ball.body = box;
    ball.vx = flight.speed[slope][0] * side + more_x;
    ball.vy = flight.speed[slope][1] + more_y;
    ball.life = flight.life;
    ball.extra_stops = extra_stops;
    ball.floor_y = floor_y ? floor_y : box.y + box.h * 2;
}

Weapon item_flight(const Exe& exe, uint32_t ball)
{
    Weapon w;
    load_flight(exe, ball, 0x47fe08, w);
    return w;
}

void drop_items(const Exe& exe, const Weapon& flight, const Actor& who, std::vector<Item>& items, Machine& machine)
{
    constexpr uint32_t kCoin = 0x47fc30, kBag = 0x47fc48;
    if (who.status & 0x80) return;
    const Rect r = who.body.rect();
    const int x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2, money = who.def().drops_money;
    const uint8_t stops = uint8_t((who.floor_before & 0x41) | (who.floor_before & 0xe ? 0xe : 0));
    const auto add = [&](uint32_t va, int top, int side) {
        items.emplace_back(load_item(exe, va), flight, Body{x, top, 16, 16, -8, -8}, side, stops, who.floor_y, machine);
    };
    for (int left = std::abs(money); left > 0; --left) add(money < 0 ? kBag : kCoin, y, left & 1 ? 1 : -1);
    if (who.def().drops) add(who.def().drops, y - 16, 0);
}

bool Item::fly(const Rock& rock, const Wind& wind)
{
    frame = ball.rolling ? def.look_landed : def.look;
    return ball.fly(rock, wind);
}

Item::End Item::land(const Rock& rock)
{
    const uint8_t cells = ball.cells_touched(rock);
    ball.wet = cells & kWater;
    Shot::Bounce turn = Shot::Slid;
    if ((cells & ball.stops_) || ball.rolling) {
        turn = ball.bounce(rock);
        if (turn == Shot::Stopped) return Gone;
        landed = true;
    } else {
        ball.bounced = false;
    }
    if (ball.life && --ball.life == 0) return Gone;
    return turn == Shot::Turned ? Bounced : Lying;
}

}  // namespace hdk
