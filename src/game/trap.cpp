// Traps themselves and the parts of Play that run them.
#include "game/trap.h"

#include <algorithm>
#include <climits>

#include "game/play.h"

namespace hdk {

namespace {

constexpr int kFloat[16] = {0, 1, 2, 3, 4, 5, 6, 7, 7, 6, 5, 4, 3, 2, 1, 0};  // 0x4717f0
constexpr int kPieces = 6;

}  // namespace

Trap::Trap(const Exe& exe, uint32_t def, const Object& o, const Rect& r) : object(&o), x(o.x), y(o.y), box(r)
{
    const auto i32 = [&](uint32_t at) { return int(exe.u32(def + at)); };
    flags = exe.u32(def);
    max_health = health = i32(0x14);
    whole = exe.u32(def + 0x18), firing = exe.u32(def + 0x1c), ruin = exe.u32(def + 0x20);
    duration = int16_t(i32(0x24));
    muzzle_x = i32(0x28), muzzle_y = i32(0x2c);
    weapon = exe.u32(def + 0x30);
    smokes = i32(0x34);
    blast = exe.u32(def + 0x38), bang = exe.u32(def + 0x3c), debris = exe.u32(def + 0x40), smoke = exe.u32(def + 0x44);
    // The four numbers at +4 move the edges outwards.
    box = {r.left - i32(4), r.top - i32(8), r.right + i32(0xc), r.bottom + i32(0x10)};
}

void Trap::reset()  // 0x448de3
{
    waiting = timer = reload = ruin_ticks = struck = 0;
    if (object->num.at("a") & 1) health = max_health;
    gone = !health;
}

Rect Trap::sight() const
{
    const int side = flags & kFar ? 0x100 : flags & kNear ? 0x80 : 0;
    Rect r = box;
    if (flags & (kBothWays | kFacesLeft)) r.left -= side;
    if ((flags & kBothWays) || !(flags & kFacesLeft)) r.right += side;
    if (flags & kAbove) r.top -= 0x40;
    if (flags & kBelow) r.bottom += 0x40;
    return r;
}

void Trap::trigger()
{
    if (!health) return;
    if (timer) {
        ++waiting;
        return;
    }
    reload = 0;
    timer = object->num.at("b") * 4 + 1;
}

uint32_t Trap::look(bool odd_frame) const { return as_ruin(odd_frame) ? ruin : health && timer < 0 ? firing : whole; }

uint32_t Trap::state(bool odd_frame) const
{
    return as_ruin(odd_frame) ? 0xc0000000 : health && struck ? 0x80000000 : 0x40000000;
}

// Traps, carriers and vending machines act in the order in which they stand in the level.
void Play::update_traps()
{
    Scene& scene = here_->scene;
    auto c = scene.carriers().begin();
    auto m = scene.sales().begin();
    const auto machines_before = [&](int order) {
        for (; m != scene.sales().end() && m->second.order < order; ++m) update_vending(*m->first, m->second);
    };
    const auto others_before = [&](int order) {
        for (; c != scene.carriers().end() && c->order < order; ++c) {
            machines_before(c->order);
            update_carrier(*c);
        }
        machines_before(order);
    };
    for (Trap& t : scene.traps()) {
        others_before(t.order);
        update_trap(t);
    }
    others_before(INT_MAX);
}

void Play::update_trap(Trap& t)  // 0x448f91
{
    Scene& scene = here_->scene;
    const bool active = !t.is(Trap::kArmoured) || scene.stripped(*t.object);
    if (t.is(Trap::kFloats)) {
        if (t.health) scene.block(t, false);
        t.lift = kFloat[tick_ >> 3 & 15];
        if (t.health) scene.block(t, true);
    }
    if (!active || !t.health) {
        if (t.ruin_ticks && --t.ruin_ticks % 16 == 0 && t.is(Trap::kKeepsBurning)) blow_up(t, true);
        return;
    }
    const auto vanish = [&] {
        scene.block(t, false);
        t.health = 0;
        t.ruin_ticks = Trap::kRuinTicks;
    };
    if (!t.timer) {
        if (!t.waiting) return;
        t.timer = 25;
        --t.waiting;
        t.reload = 0;
    } else if (t.timer > 0) {
        if (--t.timer) return;
        if (t.is(Trap::kExplodes)) blow_up(t, false);
        if (t.is(Trap::kOnce)) vanish();
        t.timer = -t.duration;
        t.reload = 0;
    } else {
        ++t.timer;
        if (t.is(Trap::kShoots)) {
            if (t.reload)
                --t.reload;
            else
                fire(t);
        }
        if (!t.timer && t.is(Trap::kOnce)) vanish();
    }
}

void Play::fire(Trap& t)
{
    const Weapon* w = armoury_.get(t.weapon);
    if (!w) return;
    Launch from;
    from.x = t.x + t.muzzle_x;
    from.y = t.y + t.muzzle_y + t.lift;
    from.right = !t.is(Trap::kBothWays) && !t.is(Trap::kFacesLeft);
    from.wet = here_->scene.rock().at(from.x >> 2, from.y >> 2) & kWater;
    t.reload = w->cooldown;
    Launch other = from;  // at the height before it is varied
    if (t.is(Trap::kSprays)) from.y += machine_.level_random() >> 6;
    const auto shoot = [&](const Launch& l) {
        if (!l.wet) {
            flash(w->flash[l.right], l.x, l.y);
            if (w->flash[l.right]) effects_.back().behind = true;
        }
        shots_[0].emplace_back(motions_, *w, l);
        shots_[0].back().wet = l.wet;
    };
    shoot(from);
    if (t.is(Trap::kBothWays)) {
        other.x = t.x - t.muzzle_x;
        other.right = true;
        shoot(other);
    }
    if (t.smokes) puff(t.smoke, from.x, from.y);
    sound_at(w->trap_sound, from.x, from.y);
}

void Play::blow_up(const Trap& t, bool anywhere)  // 0x44971c
{
    int x = t.x, y = t.y + t.muzzle_y;
    if (anywhere) {
        x += (machine_.level_random() & 7) - 4;
        y += (machine_.level_random() & 7) - 4;
    }
    if (t.is(Trap::kLowBang)) y += 0x30;
    const bool wet = here_->scene.rock().at(x >> 2, y >> 2) & kWater;
    const Weapon* bomb = armoury_.blast(t.blast);
    for (int i = 0; i < kPieces; ++i) {
        const int longer = machine_.level_random() >> 3;
        if (bomb && t.debris) throw_fragment(t.debris, x, y, wet, longer);
    }
    const bool right = machine_.level_random() & 1;
    if (bomb) {
        Shot s;
        s.weapon = bomb;
        s.vx = right;
        loose_blasts_.emplace_back(motions_, s, x, y);
    }
    if (t.smoke) puff(t.smoke, x, y);
    if (t.bang) {
        flash(t.bang, x, y);
        if (t.is(Trap::kWide)) {
            for (const auto& [from, by] : {std::pair{t.box.left + 0x20, 0x40}, std::pair{t.box.right - 0x20, -0x40}}) {
                flash(t.bang, from, y);
                flash(t.bang, from + by, y);
                sound_at(0x1d, from + by, y);
            }
        }
    }
    sound_at(0x1e, t.x, t.y);
}

// 0x427c5a. These are shots like others and hurt.
void Play::throw_fragment(uint32_t weapon, int x, int y, bool wet, int longer)
{
    const Weapon& w = *armoury_.get(weapon);
    Launch from;
    from.x = x, from.y = y;
    from.slope = machine_.level_random() & 3;
    from.vx = machine_.level_random();
    from.vy = machine_.level_random();
    from.right = !(machine_.level_random() & 1);
    from.wet = wet;
    from.debris = true;
    Shot s(motions_, w, from);
    s.anim.sequence = w.look[0];  // whichever way it flies
    s.life = std::max(s.life + longer, 0);
    s.wet = wet;
    shots_[0].push_back(s);
}

bool Play::strike_trap(Trap& t, const Shot& s, int list)
{
    if (s.weapon->damage_kind & 0x40) return false;
    hit_trap(t, s, list);
    end_at_thing(s, list);
    return true;
}

// A button, a lever or something a machine works (0x445622, 0x42a34b).
void Play::work(const Object& o)
{
    if (o.cls == "CGimkSW") {
        if (here_->scene.switches().operate(o.text.at("switch"), int8_t(o.num.at("value")))) sound_at(0x3f, o.x, o.y);
    } else if (o.cls == "CTrap") {
        for (Trap& t : here_->scene.traps())
            if (t.object == &o) t.trigger();
    }
}

void Play::update_ground()  // after the scene has moved it
{
    Scene& scene = here_->scene;
    if (scene.lift_shook()) shake(25, Rumbling);
    const bool dived = (player_.result & 0x6000) == 0x2000;
    for (Scene::Pool& p : scene.pools()) {
        const Object& o = *p.object;
        const Rect box = scene.pool_rect(o);
        const auto loop = [&](uint32_t& handle, int id) {
            if (!handle) start_loop(handle, id, Body{o.x, o.y}, 0, 0x1000);
            if (!handle) return;
            const Body& me = player_.body;  // 0x4269aa: heard from the nearest point
            const Heard h = hear(std::clamp(me.x, box.left, box.right), std::clamp(me.y, box.top, box.bottom), 0, 0x1000);
            if (h.volume > -10000)
                sounds_.place(handle, h.volume, h.pan, h.pitch);
            else
                sounds_.stop(std::exchange(handle, 0));
        };
        const auto fade = [&](uint32_t& handle) {
            if (handle) sounds_.fade(std::exchange(handle, 0), -400);
        };
        if (!p.depth || dived)
            fade(p.splash);
        else
            loop(p.splash, 0x34);
        if (p.depth != p.depth_before) {
            if (!dived) {
                if (p.flow || p.depth_before) loop(p.flow, 0x35);
                p.moving = 25;
            }
        } else if (!p.moving) {
            fade(p.flow);
        } else {
            --p.moving;
        }

        const auto pond = scene.pond(o);
        if (!pond->steam) continue;
        const int line = scene.water_line(o).value_or(0), y = line ? line : box.top;
        if (y >= box.bottom) continue;
        for (int column = box.left + 20; column < box.right; column += 40) {
            const int x = column + (machine_.random() >> 3);
            if (x < 0 || y < 0 || x >= scene.width() || y >= scene.height()) continue;
            const int top = scene.rock().surface(x, y, pond->surface);
            if (top > box.bottom || top < box.top || (scene.rock().at(x >> 2, top >> 2) & (kSolid | kBody))) continue;
            if (machine_.random() & 0x1f) continue;
            flash(pond->steam, x, top);
            effects_.back().rises = true;
        }
    }
}

void Play::hit_trap(Trap& t, const Shot& s, int list)  // 0x4494a4
{
    if (!s.damage || (t.is(Trap::kArmoured) && !here_->scene.stripped(*t.object))) return;
    t.health -= s.damage;
    t.struck = s.vx > 0 ? 2 : 1;
    if (t.health > 0) return;
    if (list > 0) count(Progress::Wrecks);
    blow_up(t, false);
    here_->scene.block(t, false);
    here_->scene.switches().operate(t.object->text.at("switch"), int8_t(t.object->num.at("value")));
    if (t.is(Trap::kQuakes)) shake(t.is(Trap::kQuakesLong) ? 0x32 : 12, Quaking);
    t.health = 0;
    t.ruin_ticks = Trap::kRuinTicks;
}

}  // namespace hdk
