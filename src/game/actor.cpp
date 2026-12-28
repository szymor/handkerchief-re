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
constexpr uint32_t kManned = 0x80000;  // ActorDef::flags: a vehicle, fired by those inside
constexpr uint32_t kSlowTurn = 0x400000, kFollowsSlope = 0x800000, kCrouches = 0x40000000, kCrouchThrows = 0xc0000;

constexpr uint32_t kMoved = 0x80;  // Actor::hit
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
    constexpr uint32_t kByPose = 0x472600, kPlain = 0x472604, kMoving = 0x472608, kBySlope = 0x47260c, kByAll = 0x472610;
    const auto [cls, table] = sets_.at(set);
    const auto entry = [this](uint32_t t, int i) { return exe_.u32(t + uint32_t(i) * 4); };
    switch (cls) {
    case kByPose: return entry(entry(entry(table, pose), pose == kCrouched ? slope : variant), right);
    case kPlain: return entry(entry(table, pose), right);
    case kMoving: return entry(table, pose != 0);
    case kBySlope: return entry(entry(table, slope), right);
    case kByAll: return entry(entry(entry(table, pose), variant) + uint32_t(slope) * 8, right);
    default: return 0;
    }
}

ActorDef Motions::actor(uint32_t va) const
{
    const auto i32 = [&](uint32_t offset) { return int(exe_.u32(va + offset)); };
    ActorDef d;
    d.va = va;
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
    d.wreck_flash = exe_.u32(va + 0x44);
    d.weapon = exe_.u32(va + 0xd4);
    d.side_arm = exe_.u32(va + 0xd8);
    d.drops = exe_.u32(va + 0xdc);
    d.drops_money = i32(0xe0);
    d.face_tile = exe_.u32(va + 0xe4);
    d.status_tile = exe_.u32(va + 0xe8);
    d.trail = i32(0x10);
    for (uint32_t i = 0; i < 3; ++i) d.lag[i] = i32(0x14 + i * 4);
    d.least_lag = i32(0x20);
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
    // Another slope alone does not restart the picture that is showing.
    const bool same = !start && new_slope != slope && sequence && m.sequence(set, pose, variant, slope, right) == sequence;
    slope = new_slope;
    if (same) {
        sequence = m.sequence(set, pose, variant, slope, right);
        flags = m.step(sequence, index).flags;
        return;
    }
    if (!start) return select(m, right, true);
    // The pictures of the turn come after the end of the usual ones.
    const uint32_t next = m.sequence(set, pose, variant, slope, right);
    if (next == sequence) return;
    sequence = next;
    if (next) after_end(m);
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

void Animation::after_end(const Motions& m)
{
    for (index = 0; m.step(sequence, index).frame; ++index) {}
    ++index;
    load(m);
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
    if (keys & (up_jumps ? kUp | kJump : kJump)) {
        if (!crouching_) out |= kJump;
        crouching_ = false;
    }
    if (out & 0x40000) out |= 0x6040000;
    if (!(last_result & kCrouching)) crouching_ = false;
    if (keys & (down_crouches ? kPressedCrouch | kPressedDown : kPressedCrouch))
        crouching_ = !crouching_;
    else if (down_crouches && (keys & (kDown | kLeft | kRight)) == kDown && (last_result & (kWalked | kBlocked)) == kWalked)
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
    // As if it had been standing here for a while.
    trail_lag = def_.lag[0];
    trail_write = std::max(trail_lag - 1, 0);
    trail_read = trail_back = trail_hold = def_.least_lag;
    trail.resize(size_t(def_.trail));
    if (def_.trail && trail_read >= def_.trail) trail_read = 0;  // 0x483a40 has just one, and nobody follows it
    reset_trail();
}

void Actor::reset_trail()
{
    for (Footstep& s : trail) s = {body.x, body.y, bool(result & kJumped), anim.pose, right};
}

void Actor::set_definition(uint32_t va) { def_ = motions_.get().actor(va); }

void Actor::place(int x, int y, std::optional<bool> facing)
{
    body.x = x;
    body.y = y;
    fall_speed = fraction_x = fraction_y = 0;
    state = Move::Stand;
    std::fill(std::begin(history), std::end(history), 0u);
    history_at = 0;
    reset_trail();  // the footsteps still look the old way
    right = facing.value_or(right);
    result = effects = 0;
    shoot_ticks = throw_ticks = stunned = 0;
    anim.pose = anim.variant = anim.slope = 0;
    anim.set = def_.moves[0];
    // It is turned to the left first (0x4181dd), so to the left the count goes on.
    anim.sequence = motions_.get().sequence(anim.set, 0, 0, 0, false);
    anim.select(motions_, right, true);
    frame = anim.hold(motions_, frame);
}

void Actor::turn_coat()
{
    status &= ~0x146cu;
    cold = poison = 0;
    shoot_ticks = throw_ticks = stunned = 0;
    fall_speed = fraction_x = fraction_y = 0;
    std::fill(std::begin(history), std::end(history), 0u);
    history_at = 0;
    state = Move::Dead;
    floor_before = floor;
    floor_y = body.y;
    hit = effects = 0;
}

void Actor::leave_trail(bool still, const Actor* leader)
{
    if (trail.empty()) return;
    const int size = int(trail.size());
    const auto advance = [size](int& at) { at = (at + 1) % size; };
    const int want = effects & 0x40 ? size : result & kAtLadder ? def_.lag[2] : result & kInWater ? def_.lag[1] : def_.lag[0];
    if (int(state) > 9 || (hit & 0x40)) trail_hold = trail_lag;
    if (def_.least_lag < trail_hold) {
        still = false;
        --trail_hold;
    }
    if (!still) {
        if (trail_back)
            --trail_back;
        else if (trail_lag < want)
            ++trail_lag;
        else
            advance(trail_read);
        Footstep& s = trail[size_t(trail_write)] = {body.x, body.y, bool(result & kJumped), anim.pose, right};
        if (hit & kMoved) {  // 0x417e75
            if (leader) s.x = leader->footstep().x, s.y = leader->footstep().y;
            s.door = true;
        }
        advance(trail_write);
    } else if (trail_back < trail_hold) {
        advance(trail_read);
        ++trail_back;
    } else if (want < trail_lag) {
        advance(trail_read);
        --trail_lag;
    }
}

void Actor::drop_charge()
{
    change_health(charge);
    charge = 0;
    status &= ~kThrowReady;
}

void Actor::charge_bomb()
{
    constexpr int kEnough = 0x140000, kPerTick = 0x20000;
    if (!(status & kThrowReady)) return;
    if (charge + health <= kEnough) {
        result |= kNoThrowing;
    } else if (charge < kEnough && health > kPerTick) {
        change_health(-kPerTick);
        charge += kPerTick;
    }
    if (charge && (result & kNoThrowing)) drop_charge();
}

// Message 10 (0x42ee30): is there enough charge? `now` uses it up.
bool Actor::spend_charge(bool now)
{
    constexpr int kEnough = 0x140000;
    if (charge) {
        if (now ? charge >= kEnough || health > kEnough - charge : charge + health >= kEnough) {
            if (now) {
                if (charge < kEnough) change_health(charge - kEnough);
                charge = 0;
            }
            return true;
        }
        change_health(charge);
        charge = 0;
    }
    status &= ~kThrowHeld;
    return false;
}

void Actor::begin_tick(const Actor* leader)
{
    // Being untouchable wears off in two ticks.
    status = (status & ~kUntouchable) | (status >> 1 & 0x4000);
    intent = 0;
    effects = leader ? leader->effects : 0;
    launched.clear();
    thrown.clear();
}

void Actor::lose(int amount, uint32_t side)  // 0x41cfaa
{
    if (!(effects & 1) && !(status & kUntouchable)) hurt(amount, side);
}

void Actor::hurt(int amount, uint32_t side)  // 0x41cfaa
{
    hit |= side;
    if (bearer) bearer->hit |= side;
    (bearer ? *bearer : *this).change_health(-amount);
}

void Actor::shove(const Rock& rock, int dx)
{
    Body b = body;
    b.x += dx;
    const int step = def_.flags & (kSinks | kFloats) ? 0 : 4;
    const Rect r = b.rect();
    const Probe p(rock, {r.left, r.top - (def_.headroom >> 16), r.right, r.bottom + step});
    const uint8_t pass = status & kPassBodies ? uint8_t(~kBody) : 0xff;
    const int n = p.fit_up(uint8_t(((p.bottom_bits(step / 4) & (kThin | kThinWater | kThinDrop)) | kSolid | kBody) & pass), 0xfb, b.h >> 2);
    if (n < 0) return;
    if (n >= step / 4) b.y = snapped(b.y, step, n);
    body = b;
}

void Actor::end_tick(const Pond* pond, const Shower& shower, bool flinch)
{
    fumes = 0;
    const auto fade = [](int v, int by) { return v < 0 ? std::min(v + by, 0) : std::max(v - by, 0); };
    const auto shift = [](int v, int by) { return std::clamp(v + by, -200, 200); };
    if (health && !(def_.traits & 0x80000000) && !(status & kUntouchable)) {
        const bool vehicle = def_.traits & kCrouchThrows;
        if (!pond || (status & 0x200)) {
            fumes = (cold < 0 ? kFrost : cold ? kHeat : 0u) | (poison ? kPoison : 0u);
            const int loss = (cold ? 0x400 : 0) + (poison ? 0x4000 : 0);
            cold = fade(cold, 2);
            poison = fade(poison, 2);
            if (loss && !vehicle) lose(loss, !flinch ? 0 : right ? 0x20 : 0x10);
        } else {
            // It hurts a group only once; followers get this mark from their leader.
            if (!vehicle && !(effects & 0x20000)) {
                lose(-(result & 0x4000 ? pond->harm_afloat : pond->harm));
                effects |= 0x20000;
            }
            if (pond->flags & 3) {
                poison = 0;
                cold = shift(cold, pond->flags & 1 ? -4 : 4);
            } else {
                poison = pond->flags & 4 ? shift(poison, -4) : 0;
                cold = 0;
            }
        }
        if (shower.rain && (result & kOpenSky) && (!pond || (result & kUnderWater))) {  // 0x419324
            if (!(status & 0x200) && !vehicle && !(effects & 0x40000)) {
                lose(-shower.harm);
                effects |= 0x40000;
            }
            if (cold)
                cold = fade(cold, shower.rain);
            else
                poison = fade(poison, shower.rain * 2);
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

// 0x41cc9b
uint32_t Actor::take_hit(uint32_t kind, int damage, int side, int rain)
{
    uint32_t out = def_.armour;
    if (!health || (status & kUntouchable) || (is_runner(def_.va) && (status & 0x201) == 1)) return out | kNoEffect;  // 0x437194
    if (def_.traits & kind & 0xfff) return kArmour | kStopped;
    if (kind & 0x40) {
        hit |= def_.traits & kCrouchThrows && kind & 0x80 ? 0x300 : 0x100;
        return kStopped;
    }
    if (def_.traits & 0x10000) damage /= def_.traits & 0x40000 ? 4 : 2;
    const bool vehicle = def_.traits & kCrouchThrows, washed = (result & kInWater) || ((result & kOpenSky) && rain == 2);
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
        hurt(damage, side < 0 ? 0 : side ? 0x10 : 0x20);
        if (!(bearer ? *bearer : *this).health) out |= kKilled;
        if (bearer) out |= kBorne;
    }
    return out;
}

bool Actor::press(Actor& target) const
{
    if (!health || (status & (kUntouchable | 0x82)) || (hit & 0x300) || !target.touches(body.rect())) return false;
    return !(target.take_hit(0x10, def_.health / 32, right) & (kNoEffect | kStopped));
}

// `result` is still last tick's here and below, as in the original.
const Weapon* Actor::grenades() const  // 0x42edf8
{
    if (status & (kThrowReady | kThrowHeld)) return turning_bombs[charge >= 0x140000];
    return bombs;
}

// Message 9 and 10. Enemies never run out. Gives how many there were.
static int spend(int* rounds, int many)
{
    if (!rounds) return many;
    many = std::min(many, *rounds);
    *rounds -= many;
    return many;
}

bool Actor::throw_bomb(int dx)
{
    const Weapon* w = grenades();
    const bool charged = status & (kThrowReady | kThrowHeld);
    const bool poor = !charged && bomb_price && bomb_rounds && !*bomb_rounds;
    if (!w || poor || (charged && !spend_charge(false))) return throw_ticks = 0, false;
    throw_ticks = uint8_t(throw_ticks ? throw_ticks - 1 : w->cooldown);
    if (throw_ticks != w->fire_at) return true;
    const int many = def_.flags & kManned ? std::min(crew, 12) : 1;
    if (charged)
        spend_charge(true);
    else if (bomb_price)
        spend(bomb_rounds, bomb_price);  // 0x43a9bb
    else
        spend(bomb_rounds, std::max(many / 2, 1));
    thrown_with = w;
    Launch l;
    l.x = body.x + (right ? -def_.throw_x : def_.throw_x);
    l.y = body.y + def_.throw_y;
    l.right = right;
    l.vx = dx >> 1;
    l.floor = uint8_t((floor_before & 0x41) | (floor_before & 0xe ? 10 : 0));
    l.floor_y = floor_y;
    for (int i = 0; i < many; ++i) {
        thrown.push_back(l);
        l.vx += right ? 0x8000 : -0x8000;
        l.vy -= 0x10000;
    }
    return true;
}

bool Actor::shoot(int dx)
{
    const Weapon* w = weapon;
    if (w && sends) *sends = true;
    if (!w || sends) return shoot_ticks = 0, false;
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
    if ((result & kCrouching) && (at == 0 || at == 6)) {
        if (def_.traits & kCrouchThrows) {
            l.x = body.x + (right ? -def_.muzzle[1][0] : def_.muzzle[1][0]);
            l.y = body.y + def_.muzzle[1][1];
        } else {
            l.y = body.y - ((body.y - l.y) >> 2);
        }
    }
    l.right = right;
    l.slope = anim.slope;
    l.vx = dx >> 2;
    l.floor = uint8_t((floor_before & 0x41) | (floor_before & 0xe ? 10 : 0));
    l.floor_y = floor_y;
    l.wet = result & kInWater;
    if (w->flags & 0xc0000000) {  // three or five at once, from about the same place
        constexpr int kDirections[5] = {4, 10, 6, 2, 8};
        spend(rounds, 1);
        l.x = body.x + (right ? -def_.muzzle[0][0] : def_.muzzle[0][0]);
        l.y = body.y + def_.muzzle[0][1];
        l.strays = true;
        for (int i = w->flags & 0x80000000 ? 0 : 2; i < 5; ++i) {
            l.slope = kDirections[i];
            launched.push_back(l);
        }
    } else if (!(def_.flags & kManned)) {
        spend(rounds, 1);
        launched.push_back(l);
    } else if (!(w->flags & 0x20000000)) {
        l.crew = spend(rounds, crew);
        launched.push_back(l);
    } else {  // everyone inside fires, in a fan
        constexpr int kFan[9][2] = {{0x100, 0}, {0xfe, 0x1f}, {0xfe, -0x1f}, {0xf8, 0x3d}, {0xf8, -0x3d}, {0xf0, 0x57}, {0xf0, -0x57}, {0xe5, 0x72}, {0xe5, -0x72}};
        const int many = std::min(crew, 8);
        spend(rounds, std::max(many / 2, 1));
        l.aimed = true;
        for (int i = 0; i < many; ++i) {
            const int x = w->speed[at][0], y = w->speed[at][1], c = kFan[i][0], s = kFan[i][1];
            int out = (x * c - y * s) >> 8, up = -((y * c + x * s) >> 8);
            if (def_.flags & 0x80000000) {
                const int turned = (up * 0x72 + out * 0xe5) >> 8;
                up = -((up * 0xe5 - out * 0x72) >> 8);
                out = turned;
            }
            l.vx = right ? out : -out;
            l.vy = up;
            launched.push_back(l);
        }
    }
    return true;
}

// 0x419c4f
bool Actor::move(const Rock& start, const Decide& decide, const Use& use, const Actor* leader, const Board& board, const Push& push)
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
    uint32_t r = 0, did = 0;  // `did` goes into the history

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

    uint32_t in = 0;
    if (!leader) {
        status |= kLeads;
        if (!(status & 0x200)) status |= 0x100;
        in = decide(floor, r);
    }
    if (health && !leader) {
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
        if (board && (intent & 8) && !(def_.traits & 0x2040000) && board()) {
            result = kOnFloor | kNoControl | kTurning | kNoShooting | kNoThrowing;
            return false;
        }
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

    constexpr int kClimbSpeed = 0x40000;
    if (leader) {
        status &= ~kLeads;
        const Footstep to = leader->footstep();
        const uint32_t copy = leader->history[leader->history_at];
        int rise = 0;
        if (to.door || (hit & kMoved)) {
            body.x = to.x;
            body.y = to.y;
            face = to.right;
            dx = 0;
            hit |= kThroughDoor;
        } else if (!(r & kNoControl)) {
            constexpr int kLostX = 0x1e0, kLostY = 0xf0;  // too far behind
            face = to.right;
            dx = to.x - body.x;
            rise = to.y - body.y;
            if (std::abs(dx) > kLostX || std::abs(rise) > kLostY) health = 0;
            dx = std::clamp(dx * 0x10000, -speed, speed);
            rise *= 0x10000;
            if (before & kBlocked) {
                intent |= kWantJump;
                next = Move::Jump;
            }
        }
        if (board && (leader->def_.traits & 0x40000) && board()) {  // whoever is right behind a vehicle gets in
            result = kOnFloor | kNoControl | kTurning | kNoShooting | kNoThrowing;
            return false;
        }
        if (copy & 3) intent |= 3;
        if (ladder >= 0) {
            face = ladder;
            if (rise < -kClimbSpeed)
                rise = -kClimbSpeed;
            else if (speed < rise)
                rise = kClimbSpeed;
            if (to.jumped) {
                next = Move::Jump;
                if (dx) face = dx > 0;
            } else if (!floor) {
                next = !rise && !dx ? Move::Hang : Move::Climb;
            } else if (before & kAtLadder) {
                next = Move::Hang;
            } else if (rise < 0) {
                next = Move::Climb;
            }
            dy = rise;
        }
        if (next == Move::Stand) {
            const bool crouch = (copy & 4) && (effects & 0x80) && (def_.traits & kCrouches);
            const bool there = body.x == to.x && body.y == to.y;
            dy = 0;
            if (!water || !(flags & kCanSwim)) {
                next = state;
                if (!floor) {
                    if (before & kAtLadder) next = Move::Stand;
                } else if (crouch) {
                    intent |= kWantCrouch;
                    next = Move::Stand;
                    dx = 0;
                } else if (!there) {
                    next = to.jumped && !(r & kNoControl) ? Move::Jump : Move::Walk;
                    if (rise < -speed)
                        dy = -speed;
                    else if ((floor & kThinDrop) && (flags & kCanDrop))  // even if it also stands on something else (0x41a3b2)
                        dy = rise < std::abs(to.x - body.x) * 0x20000 ? 0 : std::min(rise, speed);
                    else
                        dy = std::min(rise, 0);
                }
                if (!dx && next != Move::Jump && next != Move::Air) next = Move::Stand;
            } else {
                if (!(floor & kThinWater) || around.fit_down(kThinWater, rows) < 0) {
                    floor = floor & ~kThinWater & 0xff;
                    foot = foot & ~kThinWater & 0xff;
                }
                if (floor && crouch) {
                    dx = 0;
                    intent |= kWantCrouch;
                    next = Move::Float;
                } else if (there) {
                    next = floor ? Move::Float : Move::Swim;
                    if (!floor) dy = -speed;
                } else {
                    next = Move::Swim;
                    if (rise < 0) {
                        dy = -speed;
                        if (dy < rise) {
                            dy = 0;
                            if (floor && !dx)
                                next = Move::Float;
                            else if (water & kWaist)
                                dy = -speed;
                        } else if (water & kWaist) {
                            dy = speed * -2;
                        }
                    } else if (!rise) {
                        if (!floor) dy = -speed;
                    } else if (floor == kThinDrop && (flags & kCanDrop) && speed < rise) {
                        dy = speed;
                    }
                }
            }
            if (dx) face = dx > 0;
        }
    } else if (ladder >= 0) {
        face = ladder;
        const bool still = !dx && !dy;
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

    if (!leader && next == Move::Stand) {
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
    dip = {water, bool(status & kWasInWater), !floor && (status & kLeads), body.x, body.y, here};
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

    // Heavy ones push solid things in their way (0x41d072), by whole pixels.
    if ((water || floor) && (heavy() || (flags & 0x800))) dx = (push ? push(dx >> 16) : dx >> 16) * 0x10000;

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
    // A follower under water, or right under a ceiling, stays at its leader's height (0x41b041).
    const auto level = [&](const Probe& p) {
        return leader && !leader->trail.empty() && b.y == leader->footstep().y && ((p.row_above() & (kSolid | kThin | kBody)) || (water & kDeep));
    };
    const auto swim_on = [&] {
        face_by_motion();
        r |= kWalked | kDropping | kWaterMove | 0x10000;
        pose = kWalking;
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
        slope = motions_.get().slope_after(anim.slope, ground);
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
            if (dy <= 0 && water) {
                const Probe p(rock, box);
                if (p.fit_up(thin(p), 0xfb, rows) == 0 && (p.row_above() & (kSolid | kThin | kBody)) && level(p)) {
                    swim_on();
                    break;
                }
            }
            [[fallthrough]];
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
                    did |= 4;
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
                const Probe p(rock, {box.left, box.top, box.right, box.bottom + reach});
                const int n = p.fit_down(pass & (kSolid | kThin | kBody), rows);
                if (n >= 1 || (n == 0 && level(p))) {
                    if (n) b.y = (b.y & ~3) + n * 4;
                    swim_on();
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
        if ((intent & kWantShoot) && may_shoot && shoot(dx)) r |= kShooting, variant |= 1, did |= 1;
    } else if (weapon && ((intent & kWantShoot) || shoot_ticks >= weapon->keep) && may_shoot && shoot(dx)) {
        r |= kShooting;
        variant |= 1;
    } else {
        shoot_ticks = 0;
    }
    const bool may_throw = !(r & kNoThrowing) && (def_.flags & 0x400);
    if (throw_ticks) {
        r |= kThrowing;
        const Weapon* w = grenades();
        if (!w || (!(intent & (kWantBomb | kWantBombHeld)) && throw_ticks < w->keep) || !may_throw) {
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
            if (status & kThrowReady)
                status |= kThrowHeld;
            else
                did |= 2;  // only these are copied by followers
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
    history[history_at] = did;
    history_at = (history_at + 1) % 8;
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
    if ((hit & 0x1c00) && pose == kStanding) {  // rejoices: the second part of the sequence
        const bool ends = hit & 0x400;  // back to the usual one
        status = ends ? status & ~0x1000u : status | 0x1000;
        anim.slope = slope;
        anim.pose = kStanding;
        anim.select(motions_, right, false);
        if (anim.sequence) ends ? anim.restart(motions_) : anim.after_end(motions_);
    } else if (status & kTurnInProgress) {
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
