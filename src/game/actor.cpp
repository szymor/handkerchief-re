#include "game/actor.h"

#include "game/shot.h"

#include <algorithm>
#include <cstdlib>

namespace hdk {

namespace {

// Bits of Actor::result.
enum Result : uint32_t {
    kOnFloor = 1,
    kFloorBelow = 2,
    kDropping = 4,
    kNoControl = 8,
    kWalked = 0x10,
    kBlocked = 0x20,
    kTurning = 0x40,
    kJumped = 0x80,
    kRising = 0x100,
    kSinking = 0x200,
    kHitCeiling = 0x400,
    kLanded = 0x800,
    kSidestepped = 0x1000,
    kInWater = 0x2000,
    kUnderWater = 0x4000,
    kWaterMove = 0x8000,
    kAtLadder = 0x20000,
    kClimbedUp = 0x40000,
    kClimbedDown = 0x80000,
    kLadderTop = 0x100000,
    kLadderBlocked = 0x200000,
    kNoShooting = 0x400000,
    kShooting = 0x800000,
    kNoThrowing = 0x1000000,
    kThrowing = 0x2000000,
    kOpenSky = 0x10000000,
    kCrouching = 0x20000000,
    kHelpless = 0x40000000,
    kTurnStarted = 0x80000000,
};
// Bits of Actor::intent and Actor::status.
constexpr uint32_t kWantShoot = 1, kWantBomb = 2, kWantBombHeld = 4, kWantJump = 0x20, kWantCrouch = 0x40;
constexpr uint32_t kLeads = 1, kSpent = 2, kTurnInProgress = 4, kThrowHeld = 0x20, kThrowReady = 0x40, kLookSwapped = 0x400, kWasInWater = 0x800, kPassBodies = 0x2000, kUntouchable = 0xc000;
// Bits of ActorDef::traits.
constexpr uint32_t kUsesDoors = 0x20000000;
constexpr uint32_t kSlowTurn = 0x400000, kFollowsSlope = 0x800000, kCrouches = 0x40000000, kCrouchThrows = 0xc0000;

constexpr int kFullSearch = 0x20;  // how far to look sideways when stuck, in pixels

int sign_of(uint32_t bits, uint32_t minus, uint32_t plus)
{
    return bits & minus ? (bits & plus ? 0 : -1) : (bits & plus ? 1 : 0);
}

// Puts the feet on the last pixel row above the floor.
int snapped(int y, int step, int rows) { return (y & ~3) + (step & ~3) - rows * 4 + 3; }

}  // namespace

// The animation sets are {class, table} pairs that small start-up functions
// between these addresses write with two MOV instructions each.
Motions::Motions(const Exe& exe) : exe_(exe)
{
    constexpr uint32_t kFirst = 0x45b6f0, kLast = 0x45be00;
    std::map<uint32_t, uint32_t> memory;
    for (uint32_t at = kFirst; at < kLast; ++at)
        if ((exe.u32(at) & 0xffff) == 0x05c7) memory[exe.u32(at + 2)] = exe.u32(at + 6);
    for (const auto& [at, value] : memory)
        if (value >= 0x472600 && value <= 0x472610 && memory.count(at + 4)) sets_[at] = {value, memory[at + 4]};
}

AnimStep Motions::step(uint32_t sequence, int index) const
{
    const uint32_t at = sequence + uint32_t(index) * 8, timing = exe_.u32(at + 4);
    return {exe_.u32(at), uint8_t(timing), int8_t(timing >> 8), uint16_t(timing >> 16)};
}

uint32_t Motions::sequence(uint32_t set, int pose, int variant, int slope, bool right) const
{
    if (!set) return 0;
    // The set's class decides which properties choose the sequence.
    constexpr uint32_t kByPose = 0x472600, kBySlope = 0x47260c;
    const auto [cls, table] = sets_.at(set);
    const auto entry = [this](uint32_t t, int i) { return exe_.u32(t + uint32_t(i) * 4); };
    if (cls == kBySlope) return entry(entry(table, slope), right);
    if (cls != kByPose) return 0;
    return entry(entry(entry(table, pose), pose == kCrouched ? slope : variant), right);
}

ActorDef Motions::actor(uint32_t va) const
{
    const auto i32 = [&](uint32_t offset) { return int(exe_.u32(va + offset)); };
    ActorDef d;
    d.box.left = i32(0);
    d.box.top = i32(4);
    d.box.w = i32(8) - i32(0);
    d.box.h = i32(12) - i32(4);
    d.walk_speed = i32(0x24);
    d.jump_speed = i32(0x28);
    d.headroom = i32(0x2c);
    d.step = i32(0x30);
    d.climb = i32(0x34);
    d.flags = exe_.u32(va + 0x38);
    d.traits = exe_.u32(va + 0xb8);
    d.health = i32(0xb4);
    d.protection = exe_.u32(va + 0x3c);
    d.armour = exe_.u32(va + 0x40);
    d.weapon = exe_.u32(va + 0xd4);
    d.side_arm = exe_.u32(va + 0xd8);
    d.drops = exe_.u32(va + 0xdc);
    d.drops_money = i32(0xe0);
    d.status_tile = exe_.u32(va + 0xe8);
    d.throw_x = i32(0xac);
    d.throw_y = i32(0xb0);
    for (uint32_t i = 0; i < 24; ++i) d.muzzle[i / 2][i % 2] = i32(0x4c + i * 4);
    for (uint32_t i = 0; i < 3; ++i) {
        d.look[i] = exe_.u32(va + 0xbc + i * 4);
        d.moves[i] = exe_.u32(va + 0xc8 + i * 4);
    }
    return d;
}

int Motions::slope_after(int slope, int ground) const { return int(exe_.u32(0x47b890 + uint32_t(slope * 12 + ground) * 4)); }

void Animation::load(const Motions& m)
{
    const AnimStep s = m.step(sequence, index);
    ticks = left = s.ticks;
    flags = s.flags;
}

void Animation::select(const Motions& m, bool right, bool keep_place)
{
    const uint32_t next = m.sequence(set, pose, variant, slope, right);
    if (next == sequence) return;
    sequence = next;
    if (!keep_place || !next) index = 0;
    if (next) return load(m);
    flags = 0;
    ticks = left = 1;
}

void Animation::turn(const Motions& m, bool right, bool start, int new_slope)
{
    const bool same = new_slope == slope;
    slope = new_slope;
    select(m, right, same || !start);
}

bool Animation::finished(const Motions& m) const { return !sequence || !m.step(sequence, index).frame; }

uint32_t Animation::advance(const Motions& m, uint32_t shown)
{
    if (!sequence) return shown;
    AnimStep s = m.step(sequence, index);
    flags = s.flags;
    if (!s.frame) {
        index = 0;
        load(m);
        s = m.step(sequence, 0);
    }
    if (--left == 0) {
        index += m.step(sequence, index).jump + 1;
        load(m);
    }
    return s.frame;
}

uint32_t Animation::hold(const Motions& m, uint32_t shown)
{
    if (!sequence) return shown;
    const AnimStep s = m.step(sequence, index);
    flags = s.flags;
    return s.frame ? s.frame : shown;
}

uint32_t KeyControl::actions(uint32_t keys, uint32_t last_result)
{
    constexpr uint32_t kPressedDown = kDown << kPressedShift, kPressedCrouch = kCrouch << kPressedShift;
    uint32_t out = keys & ~(kCrouch | kPressedCrouch);
    if (keys & (kUp | kJump)) {
        if (!crouching_) out |= kJump;
        crouching_ = false;
    }
    if (out & 0x40000) out |= 0x6040000;
    if (!(last_result & kCrouching)) crouching_ = false;
    if (keys & (kPressedCrouch | kPressedDown))
        crouching_ = !crouching_;
    else if ((keys & (kDown | kLeft | kRight)) == kDown && (last_result & (kWalked | kBlocked)) == kWalked)
        crouching_ = true;
    return crouching_ ? out | kCrouch : out;
}

Actor::Actor(const Motions& motions, uint32_t definition, int x, int y) : motions_(motions)  // 0x417f6c
{
    set_definition(definition);
    body = def_.box;
    body.x = x;
    body.y = y;
    health = max_health = def_.health;
    status = kUntouchable;
    anim.set = def_.moves[0];
    anim.select(motions_, right, false);
    frame = anim.hold(motions_, 0);
}

void Actor::set_definition(uint32_t va) { def_ = motions_.actor(va); }

void Actor::place(int x, int y)
{
    body.x = x;
    body.y = y;
    fall_speed = fraction_x = fraction_y = 0;
    state = Move::Stand;
    result = effects = 0;
    shoot_ticks = throw_ticks = stunned = 0;
    anim.set = def_.moves[0];
    anim.select(motions_, right, false);
    frame = anim.hold(motions_, frame);
}

void Actor::begin_tick()
{
    // Being untouchable wears off in two ticks.
    status = (status & ~kUntouchable) | (status >> 1 & 0x4000);
    intent = effects = 0;
    launched.reset();
    thrown.reset();
}

void Actor::lose(int amount)  // 0x41cfaa
{
    if (!(effects & 1)) change_health(-amount);
}

void Actor::end_tick(const Pond* pond)
{
    const auto fade = [](int v) { return v < 0 ? std::min(v + 2, 0) : std::max(v - 2, 0); };
    const auto shift = [](int v, int by) { return std::clamp(v + by, -200, 200); };
    if (health && !(def_.traits & 0x80000000) && !(status & kUntouchable)) {
        const bool vehicle = def_.traits & kCrouchThrows;
        if (!pond || (status & 0x200)) {
            const int loss = (cold ? 0x400 : 0) + (poison ? 0x4000 : 0);
            cold = fade(cold);
            poison = fade(poison);
            if (loss && !vehicle) lose(loss);
        } else {
            if (!vehicle) lose(-(result & 0x4000 ? pond->harm_afloat : pond->harm));
            if (pond->flags & 3) {
                poison = 0;
                cold = shift(cold, pond->flags & 1 ? -4 : 4);
            } else {
                poison = pond->flags & 4 ? shift(poison, -4) : 0;
                cold = 0;
            }
        }
    }
    hit &= 0xffff0000;
    effects |= def_.protection;
}

bool Actor::touches(const Rect& r) const
{
    if (!health || (effects & 2)) return false;
    Rect own = body.rect();
    if (result & kCrouching) {
        if (def_.traits & kCrouchThrows)
            own.top += body.h / 4;
        else
            own.top = own.bottom - body.h / 4;
    }
    return own.left < r.right && own.top < r.bottom && r.left < own.right && r.top < own.bottom;
}

void Actor::change_health(int by)
{
    if (!health || (status & kUntouchable)) return;
    if (by < 0 || health < max_health) health = std::clamp(health + by, 0, std::max(health, max_health));
}

// 0x41cc9b and 0x41cfaa. Not included: passing damage to followers, and rain
// washing off poison, acid, cold and heat.
uint32_t Actor::take_hit(uint32_t kind, int damage, bool from_left)
{
    uint32_t out = def_.armour;
    if (!health || (status & kUntouchable)) return out | kNoEffect;
    if (def_.traits & kind & 0xfff) return kArmour | kStopped;
    if (kind & 0x40) {
        hit |= def_.traits & kCrouchThrows && kind & 0x80 ? 0x300 : 0x100;
        return kStopped;
    }
    if (def_.traits & 0x10000) damage /= def_.traits & 0x40000 ? 4 : 2;
    const bool vehicle = def_.traits & kCrouchThrows, washed = result & kInWater;
    // One of the two may act at a time, and its opposite does nothing.
    const auto affect = [&](int& value, int other, int by, uint32_t immune) {
        if ((by > 0 ? value < 0 : value > 0) || other) {
            damage = 0;
            out |= kUseless;
        } else if (!washed && !(def_.traits & immune)) {
            value = std::clamp(value + by, -200, 200);
        }
    };
    if (kind & 0x1000)
        affect(poison, cold, 10, 0x1000);
    else if (kind & 0x2000)
        affect(poison, cold, -10, 0x2000);
    else if (kind & 0x4000)
        affect(cold, poison, -10, 0x4000);
    else if (kind & 0x8000)
        affect(cold, poison, 10, 0x8000);
    if (vehicle) cold = poison = 0;
    if (damage && !(effects & 1)) {
        hit |= from_left ? 0x10 : 0x20;
        change_health(-damage);
        if (!health) out |= kKilled;
    }
    return out;
}

bool Actor::press(Actor& target) const
{
    if (!health || (status & (kUntouchable | 0x82)) || (hit & 0x300) || !target.touches(body.rect())) return false;
    return !(target.take_hit(0x10, def_.health / 32, right) & (kNoEffect | kStopped));
}

// `result` is still last tick's here and below, as in the original.
const Weapon* Actor::gun() const { return shoots_crouched && !(result & kCrouching) ? nullptr : weapon; }

bool Actor::throw_bomb(int dx)
{
    if (!bombs) return throw_ticks = 0, false;
    throw_ticks = uint8_t(throw_ticks ? throw_ticks - 1 : bombs->cooldown);
    if (throw_ticks != bombs->fire_at) return true;
    Launch l;
    l.x = body.x + (right ? -def_.throw_x : def_.throw_x);
    l.y = body.y + def_.throw_y;
    l.right = right;
    l.vx = dx >> 1;
    l.floor = uint8_t((floor_before & 0x41) | (floor_before & 0xe ? 10 : 0));
    l.floor_y = floor_y;
    thrown = l;
    return true;
}

bool Actor::shoot(int dx)
{
    const Weapon* w = gun();
    if (!w) return shoot_ticks = 0, false;
    if (shoot_ticks == 0 || --shoot_ticks == 0) shoot_ticks = uint8_t(w->cooldown);
    if (shoot_ticks != w->fire_at) return true;
    int at = anim.slope;
    if (right)
        at = at + 6 < 12 ? at + 6 : at == 6 ? 6 : at - 6;
    else if (at == 6)
        at = 0;
    Launch l;
    l.x = body.x + (right ? -def_.muzzle[at][0] : def_.muzzle[at][0]);
    l.y = body.y + def_.muzzle[at][1];
    if ((result & kCrouching) && (at == 0 || at == 6)) l.y = body.y - ((body.y - l.y) >> 2);
    l.right = right;
    l.slope = anim.slope;
    l.vx = dx >> 2;
    l.floor = uint8_t((floor_before & 0x41) | (floor_before & 0xe ? 10 : 0));
    l.floor_y = floor_y;
    l.wet = result & kInWater;
    launched = l;
    return true;
}

// 0x419c4f. Not included yet: following a leader, vehicles,
// pushing them, splashes and bubbles.
bool Actor::move(const Rock& start, const Decide& decide, const Use& use)
{
    std::reference_wrapper<const Rock> rock = start;  // another level's after an exit
    const uint32_t flags = def_.flags, before = result;
    const int rows = body.h >> 2;  // height in cells
    const uint8_t pass = status & kPassBodies ? 0xbf : 0xff;
    uint8_t foot = kAnyFloor;  // the floors that count this tick

    if (poison < 0)
        effects |= 0x1800;
    else if (cold)
        effects |= cold < 0 ? 0x800 : 0x1000;

    int speed, step;  // step: how far the feet may go up or down by themselves
    if (before & kDropping) {
        speed = 0x80000;
        step = 8;
    } else {
        speed = effects & 0x800 ? def_.walk_speed / 2 : def_.walk_speed;
        step = def_.step >> 16;
    }
    int step_rows = step >> 2;

    const Rect here = body.rect();
    const Probe around(rock, {here.left, here.top, here.right, here.bottom + step});
    floor = around.bottom_bits(step_rows) & kAnyFloor;

    Move next = Move::Stand;
    bool face = right, turn_starts = false, hold_frame = false;
    int variant = 0, pose = kStanding, slope = 0, dx = 0, dy = 0;
    uint32_t r = 0;

    if (!(hit & 0x30)) {
        tile_base = def_.look[0];
        anim.set = def_.moves[0];
        status &= ~kLookSwapped;
    } else {
        r = hit & 0x10 ? 0x4000000 : 0x8000000;
        const int swap = status & kLookSwapped ? 0 : 1;
        tile_base = def_.look[swap];
        anim.set = def_.moves[swap];
        status = swap ? status | kLookSwapped : status & ~kLookSwapped;
    }
    anim.select(motions_, right, true);

    if (health == 0) {
        next = Move::Dead;
        r |= kHelpless | kNoThrowing | kNoShooting | kNoControl;
    } else if (stunned) {
        --stunned;
        r |= kHelpless | kNoThrowing | kNoShooting | kNoControl;
    }

    enum { kWaist = 1, kDeep = 2, kSink = 4, kRise = 8 };
    unsigned water = 0;
    const int wet = around.first_row(kWater, rows >> 1);
    if (wet >= 0) {
        speed /= 2;
        if (!(flags & kFullSpeedInWater)) {
            step_rows /= 2;
            step /= 2;
        }
        r |= kInWater;
        if (wet == rows >> 1) {
            effects |= 0x200;
            r |= kUnderWater;
            water = kDeep | (flags & (kSinks | kFloats) ? kSink : 0);
        } else {
            effects |= 0x400;
            water = kWaist | (flags & kFloats ? kRise : flags & kSinks ? kSink : 0);
        }
    }
    if (rock.get().open_sky(body.x, here.top)) {
        r |= kOpenSky;
        effects |= 0x100;
    }

    int ladder = -1;  // 0: on the left side, 1: on the right
    if ((flags & kCanClimb) && health) {
        if (!(before & kAtLadder)) {
            ladder = around.side_bits(false) & kLadder ? 0 : around.side_bits(true) & kLadder ? 1 : -1;
        } else {
            ladder = around.left_edge(kLadder) ? 0 : around.right_edge(kLadder) ? 1 : -1;
            if (ladder >= 0) fall_speed = 0;
        }
        if (ladder >= 0) r |= kAtLadder;
    }

    status |= kLeads;
    if (!(status & 0x200)) status |= 0x100;
    const uint32_t in = decide(floor, r);
    if (health) {
        if (in & 0x220) {
            intent |= kWantShoot;
            effects |= 0x10;
        }
        if ((in & 0x420) && !(status & 0x60)) {
            intent |= kWantBomb;
            effects |= 0x20;
        } else if (in & 0x40) {
            intent |= kWantBombHeld;
        }
        if (in & 0x2000000) intent |= 8;
        if (in & 0x4000000) intent |= 0x10;
        if (use && (def_.traits & kUsesDoors))
            if (const Rock* now = use()) rock = *now;
        if (!(r & kNoControl)) {
            dx = sign_of(in, kLeft, kRight);
            dy = sign_of(in, kUp, kDown);
            if (speed) {
                dx *= speed;
            } else if (dx) {
                face = dx > 0;
                dx = 0;
                next = Move::Walk;
            }
            if (in & kJump) intent |= kWantJump;
        }
    }

    if (ladder >= 0) {
        face = ladder;
        const bool still = !dx && !dy;
        constexpr int kClimbSpeed = 0x40000;
        if (!floor) {
            next = still ? Move::Hang : Move::Climb;
            if (dx && (intent & kWantJump) && ladder != (dx > 0)) {
                face = dx > 0;
                next = Move::Jump;
            }
            dy *= kClimbSpeed;
        } else if (!(before & kAtLadder)) {
            if (dy < 0) {
                next = Move::Climb;
                dy *= kClimbSpeed;
            }
        } else {
            next = still ? Move::Hang : Move::Climb;
            dy *= kClimbSpeed;
        }
    }

    if (next == Move::Stand) {
        const bool crouch = (in & kCrouch) && !dx && (def_.traits & kCrouches);
        const auto do_crouch = [&] {
            intent |= kWantCrouch;
            dx = dy = 0;
        };
        if (!water || !(flags & kCanSwim)) {
            if (crouch && floor) {
                do_crouch();
            } else if (!dx && !dy) {
                if ((floor & pass) && (intent & kWantJump)) next = Move::Jump;
            } else {
                next = Move::Walk;
                if (flags & kNoVertical) {
                    dy = 0;
                } else if (floor & pass) {
                    if (intent & kWantJump) next = Move::Jump;
                    if (dy < 0) {
                        dy = -speed;
                    } else if (dy > 0) {
                        // Down drops through a floor that allows it.
                        dy = 0;
                        const bool pressed = in >> kPressedShift & kDown;
                        if (floor == kThinDrop && (flags & kCanDrop) && ((floor_before & ~kThinDrop & 0xff) || (!dx && pressed))) dy = speed;
                    }
                }
            }
        } else {
            if (!(floor & kThinWater) || around.fit_down(kThinWater, rows) < 0) {
                floor = floor & ~kThinWater & 0xff;
                foot = foot & ~kThinWater & 0xff;
            }
            next = Move::Float;
            if (crouch && floor) {
                do_crouch();
            } else if (dx || dy) {
                next = Move::Swim;
                if (flags & kFullSpeedInWater)
                    dy = 0;
                else if (dy < 0)
                    dy = water & kWaist ? -def_.walk_speed : -speed;
                else if (dy > 0 && floor == kThinDrop && (flags & kCanDrop))
                    dy = speed;
            }
        }
        if (speed) face = dx ? dx > 0 : right;
    }

    effects |= hit & 15;
    if ((before & kDropping) && (flags & kNoAirControl) && (!water || !(flags & (kSinks | kFloats)))) dx = 0;
    if (!water) {
        if (!(before & kInWater)) status &= ~kWasInWater;
    } else {
        status |= kWasInWater;
        if (water & (kSink | kRise)) {
            dy = water & kSink ? 0 : -speed;
            step = step_rows = 0;
        }
    }

    if (def_.traits & kSlowTurn) {
        if (status & kTurnInProgress) {
            if (anim.finished(motions_)) {
                status &= ~kTurnInProgress;
            } else {
                r |= kNoThrowing | kNoShooting | kTurning;
                if (face != right && !(flags & kTurnMoving)) dx = dy = 0;
                pose = anim.pose;
                next = state;
                variant = anim.variant;
                face = right;
            }
        }
        if (!(status & kTurnInProgress) && face != right && (next == Move::Walk || next == Move::Swim || next == Move::Jump)) {
            r |= kTurnStarted | kNoThrowing | kNoShooting | kTurning;
            turn_starts = true;
            status |= kTurnInProgress;
            if (!(flags & kTurnMoving)) dx = dy = 0;
        }
    }
    if ((anim.flags & 0x10) && face != right) {
        dx = 0;
        face = right;
    }
    switch (anim.flags & 15) {
    case 1: dx = 0; break;
    case 2: dx /= 3; break;
    case 3: dx >>= 1; break;
    case 4: dx += dx >> 1; break;
    default: break;
    }

    Body b = body;
    if (fall_speed) {
        fall_speed += flags & kLowerGravity ? 0x6000 : flags & kLowGravity ? 0xc000 : 0x18000;
        if (fall_speed < def_.jump_speed) {
            next = Move::Air;
            dy = effects & 0x1000 ? fall_speed - fall_speed / 2 : fall_speed;
        } else {
            body.y = (body.y & ~3) + 3;
            b = body;
            fall_speed = 0;
            r |= kLanded;
            next = Move::Walk;
        }
    }

    const int total_x = fraction_x + dx, total_y = fraction_y + dy;
    b.x += total_x >> 16;
    b.y += total_y >> 16;

    const uint8_t hard = pass & (kSolid | kBody);
    uint8_t blocked = 0;
    const auto thin = [&](const Probe& p) { return uint8_t(((p.bottom_bits(step_rows) & foot) | kSolid | kBody) & pass); };
    const auto was_falling = [&] { return !floor && (state == Move::Fall || state == Move(11) || state == Move::Drop || state == Move(8)); };
    const auto in_water = [&] {
        if (water) next = Move(int(next) + 1);
    };
    const auto face_by_motion = [&] {
        if (b.x != body.x) face = b.x > body.x;
    };
    // The body is stuck deep in the ground: look for the nearest free place to
    // the side. Too deep kills. Returns the rows to go up.
    const int limit = step_rows + 3;
    const auto dig_out = [&](int n) {
        const Rect box = b.rect();
        const int straight = Probe(rock, {box.left, box.top, box.right, box.bottom + 4}).fit_up(hard, 0xfb, rows);
        if (straight >= 0 && straight <= limit) return straight - 1;
        int best = 0;
        const int top = box.top - n * 4;
        for (int off = -kFullSearch; off < kFullSearch; off += 4) {
            if (!off) continue;
            const int s = face ? -off : off;
            const int up = Probe(rock, {box.left + s, top, box.right + s, box.bottom + step}).fit_up(hard, 0xfb, rows);
            if (up < n) {
                best = off;
                n = up;
            }
        }
        b.x += face ? -best : best;
        if (rows + step_rows <= n) {
            if (health == 0) intent |= 0x8000;
            health = 0;
        }
        return n;
    };
    const auto find_slope = [&] {
        if (water & kSink) return;
        slope = anim.slope;
        if (!(r & kFloorBelow) || (water && (flags & kSinks))) return;
        const uint8_t any = uint8_t(blocked | kAnyFloor);
        const Probe p(rock, b.rect());
        const int unit = (p.span() >> 1) + 1, most = (unit >> 1) + unit;
        const int gap_left = p.gap(any, most, false) * 4, gap_right = p.gap(any, most, true) * 4;
        const auto grade = [&](int first, int last, int gap) {
            int i = first;
            for (int t = unit; t <= gap && i < last; t += unit) ++i;
            return i;
        };
        int ground = 0;
        if (gap_left == 0 || gap_right > gap_left)
            ground = grade(6, 11, gap_right);
        else if (gap_right < gap_left)
            ground = grade(0, 5, gap_left);
        slope = motions_.slope_after(anim.slope, ground);
    };

    for (bool again = true; again;) {
        again = false;
        const Rect box = b.rect();
        const auto give_up = [&] {
            again = true;
            next = Move::Stand;
            b = body;
        };
        switch (next) {
        case Move::Dead: {
            r |= kHelpless | kNoThrowing | kNoShooting | kNoControl;
            const Probe p(rock, {box.left, 0, box.right, box.bottom + step});
            blocked = thin(p);
            variant = 0;
            pose = kFalling;
            face = right;
            int n = p.fit_up(blocked, 0xfb, rows);
            if (n < 0) {
                b.x = body.x, b.y = body.y;
                break;
            }
            if (n == 0) {
                b.y += step;
                r |= kDropping | (water ? uint32_t(kWaterMove) : 0u);
                find_slope();
                break;
            }
            if (n <= limit) {
                b.y = snapped(b.y, step, n);
                r |= kOnFloor | kFloorBelow;
                find_slope();
                break;
            }
            n = dig_out(n);
            b.y = snapped(b.y, step, n);
            if (n > limit)
                b.x = body.x, b.y = body.y;
            else if (def_.traits & kFollowsSlope)
                find_slope();
            break;
        }
        case Move::Float:
        case Move::Stand: {
            const Probe p(rock, {box.left, 0, box.right, box.bottom + step});
            blocked = thin(p);
            int n = p.fit_up(blocked, 0xfb, rows);
            if (n < 0) {
                next = Move::Dead;
                again = true;
                pose = kFalling;
                b = body;
                r |= kBlocked;
                break;
            }
            if (n == 0) {
                b.y += step;
                if (was_falling()) {
                    next = Move::Fall;
                    r |= kDropping | (water ? uint32_t(kWaterMove) : 0u);
                } else {
                    next = Move::Drop;
                    r |= kOnFloor | kFloorBelow;
                }
                pose = kStanding;
            } else {
                if (n > limit) {
                    int up = blocked & kThinWater ? p.fit_up(hard, 0xfb, rows) : limit + 1;
                    n = up > limit ? dig_out(n) : up;
                }
                b.y = snapped(b.y, step, n);
                next = Move::Stand;
                if (intent & kWantCrouch) {
                    if (!(def_.traits & kCrouchThrows)) r |= kNoThrowing;
                    r |= kHelpless | kCrouching | kOnFloor | kFloorBelow;
                    effects |= 0x80;
                    pose = kCrouched;
                } else {
                    r |= kOnFloor | kFloorBelow;
                    pose = kStanding;
                }
            }
            in_water();
            if ((def_.traits & kFollowsSlope) || (r & kCrouching)) find_slope();
            break;
        }
        case Move::Hang: {
            r |= kNoThrowing | kNoShooting;
            const int n = Probe(rock, {box.left, 0, box.right, box.bottom}).climb_up(hard, rows);
            if (n < 0) {
                give_up();
                break;
            }
            b.y -= n * 4;
            r |= kAtLadder | kOnFloor;
            hold_frame = true;
            pose = kOnLadder;
            break;
        }
        case Move::Climb: {
            r |= kNoThrowing | kNoShooting;
            const bool up = dy < 0;
            const Probe p(rock, {box.left, up ? box.top : box.top - 4, box.right, up ? box.bottom + 4 : box.bottom});
            const int n = up ? p.fit_down(hard, rows) : p.climb_up(uint8_t(pass & foot & (flags & kCanDrop ? ~kThinDrop : 0xff)), rows);
            if (n < 0) {
                r |= kLadderBlocked;
                again = true;
                if (b.x == body.x)
                    next = Move::Hang;
                else
                    b.x = body.x;
                break;
            }
            if (n == 0) {
                r |= kAtLadder | (up ? kClimbedUp : kClimbedDown);
            } else if (up) {
                b.y = (b.y & ~3) + n * 4;
                r |= kAtLadder | kLadderTop;
            } else {
                next = Move::Stand;
                b.y = (b.y & ~3) - n * 4 + 3;
                r |= kFloorBelow;
            }
            pose = kOnLadder;
            break;
        }
        case Move::Jump:
            if (!(flags & kCanJump)) {
                again = true;
                next = Move::Walk;
                break;
            }
            if (fall_speed == 0) {
                b.y -= def_.jump_speed >> 16;
                r |= kJumped;
                fall_speed = -def_.jump_speed;
            }
            [[fallthrough]];
        case Move::Air: {
            const Rect box_now = b.rect();
            bool lands = (floor_before & (kThin | kThinWater | kThinDrop)) &&
                         (Probe(rock, box_now).row_below() & (kThin | kThinWater | kThinDrop));
            int n = 0;
            if (!lands && fall_speed < 0) {
                n = Probe(rock, {box_now.left, box_now.top, box_now.right, here.bottom}).fit_down(hard, rows);
                if (n > 0) {
                    b.y = (b.y & ~3) + n * 4;
                    fall_speed = -0x800;
                    r |= kHitCeiling;
                }
                if (n >= 0) r |= kRising;
            } else if (!lands) {
                const Probe p(rock, {box_now.left, body.rect().top, box_now.right, box_now.bottom + step});
                blocked = thin(p);
                n = p.fit_up(blocked, 0xfb, rows);
                if (n > 0) {
                    b.y = snapped(b.y, step, n);
                    lands = true;
                } else if (n == 0) {
                    r |= kSinking;
                }
            }
            if (n < 0) {
                if (dx == 0) {
                    give_up();
                    r &= ~kJumped;
                    fall_speed = 0;
                    break;
                }
                again = true;
                b.x = body.x;
                if (r & kSidestepped) {
                    dx = 0;
                } else {
                    dx = dx < 0 ? -0x40000 : 0x40000;
                    b.x += dx >> 16;
                }
                r |= kSidestepped;
                break;
            }
            if (lands) {
                fall_speed = 0;
                r |= kLanded;
                next = Move::Walk;
            }
            face_by_motion();
            pose = kAirborne;
            break;
        }
        default: {  // walking, swimming, falling
            const bool wet_state = next == Move::Swim || next == Move(8) || next == Move(11);
            if (wet_state && dy <= 0 && water) {
                const int reach = dy ? ((def_.headroom >> 1) - dy) >> 16 : 0;
                const int n = Probe(rock, {box.left, box.top, box.right, box.bottom + reach}).fit_down(pass & (kSolid | kThin | kBody), rows);
                if (n >= 1) {
                    b.y = (b.y & ~3) + n * 4;
                    face_by_motion();
                    r |= kWalked | kDropping | kWaterMove | 0x10000;
                    pose = kWalking;
                    break;
                }
            }
            const Probe p(rock, {box.left, box.top - (def_.headroom >> 16), box.right, box.bottom + step});
            blocked = thin(p);
            const int n = p.fit_up(blocked, 0xfb, rows);
            if (n < 0) {
                r |= kBlocked;
                if (dx == 0) {
                    give_up();
                    break;
                }
                again = true;
                b.x &= ~3;
                if (dx < 0 ? body.x < b.x : b.x < body.x)
                    next = Move::Stand;
                else
                    b.x += dx < 0 ? 4 : -4;
                break;
            }
            if (n == 0) {
                b.y += step;
                if (was_falling()) {
                    next = Move::Fall;
                    r |= kDropping | (water ? uint32_t(kWaterMove) : 0u);
                } else {
                    r |= kFloorBelow;
                    next = Move::Drop;
                }
            } else {
                r |= kFloorBelow;
                next = Move::Walk;
                if (def_.climb + step < n * 4 && std::abs(body.x - b.x) > 4) {
                    again = true;  // too steep: try half the distance
                    b.x = (b.x + body.x) >> 1;
                    break;
                }
                b.y = snapped(b.y, step, n);
                if (b.x == body.x && b.y == body.y) r |= kBlocked;
            }
            in_water();
            face_by_motion();
            pose = fall_speed ? kAirborne : kWalking;
            r |= kWalked;
            if (def_.traits & kFollowsSlope) find_slope();
            break;
        }
        }
    }

    if (r & (kLanded | kJumped | kFloorBelow)) {
        floor_before = floor;
        floor_y = body.y;
    }
    const bool may_shoot = !(r & kNoShooting) && (def_.flags & 0x200);
    if (shoot_ticks == 0) {
        if ((intent & kWantShoot) && may_shoot && shoot(dx)) r |= kShooting, variant |= 1;
    } else if (gun() && ((intent & kWantShoot) || shoot_ticks >= gun()->keep) && may_shoot && shoot(dx)) {
        r |= kShooting;
        variant |= 1;
    } else {
        shoot_ticks = 0;
    }
    const bool may_throw = !(r & kNoThrowing) && (def_.flags & 0x400);
    if (throw_ticks) {
        r |= kThrowing;
        if (!bombs || (!(intent & (kWantBomb | kWantBombHeld)) && throw_ticks < bombs->keep) || !may_throw) {
            throw_ticks = 0;
            status &= ~kThrowHeld;
        } else {
            if (!anim.finished(motions_) && (anim.variant & 2)) variant |= 2;
            throw_bomb(dx);
        }
    } else if (intent & kWantBombHeld) {
        status |= kThrowReady;
    } else if ((status & kThrowReady) || (intent & kWantBomb)) {
        if (may_throw && throw_bomb(dx)) {
            if (status & kThrowReady) status |= kThrowHeld;
            r |= kThrowing;
            variant |= 2;
        }
        status &= ~kThrowReady;
    }
    const bool moved = b.x != body.x || b.y != body.y;
    if (moved) {
        body = b;
        fraction_x = total_x & 0xffff;
        fraction_y = total_y & 0xffff;
    }
    right = face;
    state = next;
    result = r;
    anim.variant = variant;
    anim.pose = pose;
    if (health == 0) {
        tile_base = def_.look[2];
        anim.set = def_.moves[2];
        anim.flags = 0;
        anim.variant = 0;
        anim.ticks = anim.left = 1;
        anim.index = 1;
        anim.pose = kFalling;
        anim.slope = slope;
        anim.select(motions_, right, false);
        frame = anim.hold(motions_, frame);
        return !moved;
    }
    if (status & kTurnInProgress) {
        anim.turn(motions_, right, turn_starts, slope);
    } else {
        anim.slope = slope;
        anim.select(motions_, right, false);
    }
    if (pose != kStanding) status &= ~0x1000u;
    anim.ticks = water ? 2 : 1;
    frame = hold_frame ? anim.hold(motions_, frame) : anim.advance(motions_, frame);
    return !moved;
}

}  // namespace hdk
