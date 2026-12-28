#include "game/shot.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace hdk {

Weapon load_weapon(const Exe& exe, uint32_t va)
{
    const auto i32 = [&](uint32_t at) { return int(exe.u32(at)); };
    const auto byte = [&](uint32_t at) { return int(exe.u32(at) & 0xff); };
    Weapon w;
    w.flags = exe.u32(va);
    w.damage_kind = exe.u32(va + 0xc);
    w.cooldown = byte(va + 0x10);
    w.fire_at = byte(va + 0x11);
    w.keep = byte(va + 0x12);
    w.w = int16_t(exe.u32(va + 0x14));
    w.h = int16_t(exe.u32(va + 0x16));
    w.bounce_effect = exe.u32(va + 0x28);
    w.wall_effect = exe.u32(va + 0x2c);
    w.smoke = exe.u32(va + 0x44);
    w.wet_smoke = exe.u32(va + 0x48);
    w.tail = exe.u32(va + 0x20);
    w.trail = exe.u32(va + 0x24);
    w.sound_loops = exe.u32(va + 0x50) & 1;
    if (const uint32_t blast = exe.u32(va + 0x4c)) {
        load_blast(exe, blast, w);
    }
    w.trap_sound = byte(va + 0x57);
    w.carrier_sound = byte(va + 0x56);
    w.bounce_sound = byte(va + 0x5a);
    w.wall_sound = byte(va + 0x5b);
    w.damage = i32(va + 0x64);
    w.damage_step = i32(va + 0x68);
    w.damage_step_wet = i32(va + 0x6c);
    for (uint32_t i = 0; i < 2; ++i) {
        w.sound[i] = byte(va + 0x52 + i);
        w.hit_sound[i] = byte(va + 0x5e + i);
        w.flash[i] = exe.u32(va + 0x18 + i * 4);
        w.hit_effect[i] = exe.u32(va + 0x34 + i * 4);
        w.armour_effect[i] = exe.u32(va + 0x3c + i * 4);
        w.look[i] = exe.u32(va + 0x70 + i * 4);
    }
    for (uint32_t side = 0; side < 2; ++side)
        for (uint32_t n = 0; n < 3; ++n) {
            const uint32_t table = exe.u32(va + 0x78);
            w.crew_look[side][n] = table ? exe.u32(table + side * 16 + n * 4) : w.look[side];
        }
    load_flight(exe, exe.u32(va + 4), exe.u32(va + 8), w);
    w.own_life = w.life;
    if (i32(va + 0x60) >= 0) w.life = i32(va + 0x60);
    return w;
}

void load_blast(const Exe& exe, uint32_t va, Weapon& w)
{
    const auto i32 = [&](uint32_t at) { return int(exe.u32(va + at)); };
    w.explodes = true;
    w.blast_at = i32(0);
    w.blast_kind = exe.u32(va + 4);
    w.blast_look = exe.u32(va + 8);
    w.blast_area = {i32(0x10), i32(0x14), i32(0x18), i32(0x1c)};
    w.blast_damage = i32(0x20);
    w.blast_step = i32(0x24);
}

void load_flight(const Exe& exe, uint32_t ball, uint32_t dirs, Weapon& w)
{
    const auto i32 = [&](uint32_t at) { return int(exe.u32(at)); };
    w.ball_flags = exe.u32(ball);
    w.drag_x = i32(ball + 4);
    w.drag_y = i32(ball + 8);
    w.wet_drag_x = i32(ball + 0xc);
    w.wet_drag_y = i32(ball + 0x10);
    w.rising = i32(ball + 0x14);
    w.gravity = i32(ball + 0x18);
    w.max_fall = i32(ball + 0x1c);
    for (uint32_t i = 0; i < 3; ++i) w.stops[i] = uint8_t(exe.u32(ball + 0x20 + i));
    w.life = i32(ball + 0x24);
    // Four stored directions: level, up 14, 27 and 45 degrees; the rest mirror
    // them. The y value is taken along the direction of flight.
    static const int kStored[12] = {0, 1, 1, 2, 2, 3, 0, 1, 1, 2, 2, 3};
    static const int kSign[12] = {1, -1, -1, -1, -1, -1, 1, 1, 1, 1, 1, 1};
    for (int slope = 0; slope < 12; ++slope) {
        w.speed[slope][0] = i32(dirs + uint32_t(kStored[slope]) * 8);
        w.speed[slope][1] = kSign[slope] * i32(dirs + uint32_t(kStored[slope]) * 8 + 4);
    }
}

Shot::Shot(const Motions& motions, const Weapon& w, const Launch& from)
    : weapon(&w), life(w.life), extra_stops(from.floor), floor_y(from.floor_y), damage(w.damage)
{
    const int side = from.right ? 1 : -1;
    body = {from.x, from.y, w.w, w.h, w.w / -2, w.h / -2};
    vx = w.speed[from.slope][0] * side + from.vx;
    // On level ground the y value is not mirrored; it lifts grenades both ways.
    vy = w.speed[from.slope][1] * (from.slope % 6 && !from.debris ? side : 1) + from.vy;
    if (from.aimed) vx = from.vx, vy = from.vy, life = w.own_life;
    if (!floor_y) floor_y = from.y;  // 0x426e91, which does not know the height yet
    const bool right = from.aimed ? vx >= 0 : from.right;
    anim.sequence = from.crew > 0 ? w.crew_look[right][std::min(from.crew, 3) - 1] : w.look[right];
    const AnimStep s = motions.step(anim.sequence, 0);
    anim.ticks = anim.left = s.ticks;
    anim.flags = s.flags;  // the picture itself appears one tick later
}

bool Shot::fly(const Rock& rock, const Wind& wind)
{
    const Weapon& w = *weapon;
    touched = std::exchange(touches, false);
    damage = std::clamp(damage + (wet ? w.damage_step_wet : w.damage_step), 0, w.damage);

    const int x = fraction_x + vx, y = fraction_y + vy;
    fraction_x = x & 0xffff;
    fraction_y = y & 0xffff;
    body.x += x >> 16;
    body.y += y >> 16;

    if (!wet && !rolling && (w.ball_flags & 0x2000) && wind.strength && rock.open_sky(body.x, body.y)) {
        int push = wind.strength == 2 ? 0x4ccc : 0x1999;
        const int lift = w.ball_flags & 0x10000 ? (wind.strength == 2 ? -0x3333 : -0x1999) : 0;
        if (w.ball_flags & 0x8000) push += push / 2;
        if (wind.left ? vx > 0 : vx < 0) vy += lift;
        vx += wind.left ? -push : push;
    }
    const auto slow = [](int v, int by) { return v < 0 ? std::min(v + by, 0) : std::max(v - by, 0); };
    const int drag = wet ? w.wet_drag_x : w.drag_x, before = vx;
    vx = slow(vx, drag);
    // Some never quite come to rest.
    if (!vx && (w.ball_flags & 0x1000) && std::abs(before) != drag) vx = before < 0 ? -drag : drag;
    vy = slow(vy, wet ? w.wet_drag_y : w.drag_y);
    if (!rolling) vy = vy < w.max_fall ? vy + w.gravity : w.max_fall;
    stops_ = vy < w.rising ? w.stops[0] : uint8_t(extra_stops | w.stops[floor_y < body.y ? 2 : 1]);

    const Rect r = body.rect();
    return r.left < rock.width() * 4 && r.right > 0 && r.top < rock.height() * 4 && r.bottom > 0;
}

// What the flags mean here: 0x100, 0x200, 0x400, 0x800: does not simply stop.
// 0x200 stops at floors, 0x400 keeps its speed along them, 0x800 stops at walls.
Shot::Bounce Shot::bounce(const Rock& rock)
{
    const uint32_t flags = weapon->ball_flags;
    if (!(flags & 0xf00)) return Stopped;
    const Rect r = body.rect();
    const int need = (r.bottom - r.top) >> 2;
    const uint8_t blocked = uint8_t(weapon->stops[1] | extra_stops);
    const Probe column(rock, {r.left, 0, r.right, r.bottom});
    int up = column.climb_up(blocked, need);
    const bool floor_near = up >= 1 && up <= 3;
    const uint8_t below = column.row_below();
    if (!(below & weapon->stops[0]) && !rolling && vy < weapon->max_fall && !floor_near) {
        const int down = Probe(rock, {r.left, r.top, r.right, rock.height() * 4}).fit_down(blocked, need);
        if (down < 0) return Stopped;
        body.y += down * 4;
        fraction_x = fraction_y = 0;
        bounced = false;
        vy = -vy;
        if (vy < 0) {
            if (flags & 0x200) return Stopped;
            vy /= 2;
        }
        return Turned;
    }
    fraction_x = fraction_y = 0;
    rolling = true;
    if (up < 0 || up > 3) {  // a wall
        if (bounced || (flags & 0x800) || !vx) return Stopped;
        if (std::abs(vx) < 0x40000) vx += vx < 0 ? -0x40000 : 0x40000;
        vx = -vx;
        rolling = false;
        bounced = true;
        return Turned;
    }
    if (flags & 0x200) return Stopped;
    const bool held = below & blocked;
    Bounce result = Slid;
    if (up == 0) {
        if (!held) {
            up = -1;
            rolling = false;
        }
        vy = 0;
    } else {
        vy = vy / -2;
        if (weapon->gravity * -4 <= vy) {
            if (!held) --up;
            vy = 0;
        } else {
            rolling = false;
            result = Turned;
        }
    }
    body.y -= up * 4;
    if (!(flags & 0x400)) vx = 0;
    bounced = false;
    return result;
}

uint8_t Shot::cells_touched(const Rock& rock) const
{
    const Rect r = body.rect();
    uint8_t cells = 0;
    for (int row = std::max(r.top, 0) >> 2; row <= (r.bottom - 1) >> 2; ++row)
        for (int column = std::max(r.left, 0) >> 2; column <= (r.right - 1) >> 2; ++column)
            cells = uint8_t(cells | rock.at(column, row));
    return cells;
}

Shot::End Shot::land(const Motions& motions, const Rock& rock)
{
    const uint8_t cells = cells_touched(rock);
    wet = cells & kWater;
    Bounce turn = Slid;
    if ((cells & stops_) || rolling)
        turn = bounce(rock);
    else
        bounced = false;
    bounced_now = turn == Turned;
    if (turn == Stopped) return HitWall;
    if (life && --life == 0) return TimedOut;
    if (!(weapon->damage_kind & 0x20000) && anim.finished(motions)) return BurntOut;
    frame = anim.advance(motions, frame);
    return Flying;
}

Blast::Blast(const Motions& motions, const Shot& s, int at_x, int at_y)
    : weapon(s.weapon), x(at_x), y(at_y), damage(s.weapon->blast_damage), side(int8_t(s.vx) == -1 ? -1 : int8_t(s.vx) != 0)
{
    const Rect& a = weapon->blast_area;
    area = {x + a.left, y + a.top, x + a.right, y + a.bottom};
    anim.sequence = weapon->blast_look;
    const AnimStep first = motions.step(anim.sequence, 0);
    anim.ticks = anim.left = first.ticks;
    frame = first.frame;
}

bool Blast::update(const Motions& motions)
{
    damage = std::max(damage + weapon->blast_step, 0);
    if (anim.finished(motions)) return false;
    frame = anim.advance(motions, frame);
    return true;
}

}  // namespace hdk
