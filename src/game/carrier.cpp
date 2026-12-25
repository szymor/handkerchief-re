// Carriers and billboards, and the parts of Play that run them.
#include "game/carrier.h"

#include "game/play.h"

namespace hdk {

namespace {

constexpr int kFloat[16] = {0, 1, 2, 3, 4, 5, 6, 7, 7, 6, 5, 4, 3, 2, 1, 0};  // 0x4717f0
constexpr uint32_t kSmoke = 0x492a18, kRuinSmoke = 0x492978, kBangSmoke = 0x492a90, kBang = 0x494160, kSoul = 0x493328, kBag = 0x47fc48;

}  // namespace

Carrier::Carrier(const Exe& exe, uint32_t def, const Object& o, const Rect& r) : object(&o), x(o.x), y(o.y)
{
    const auto i32 = [&](uint32_t at) { return int(exe.u32(def + at)); };
    flags = exe.u32(def);
    still = {r.left - i32(4), r.top - i32(8), r.right + i32(0xc), r.bottom + i32(0x10)};
    health = i32(0x14);
    whole = exe.u32(def + 0x18), ruin = exe.u32(def + 0x1c), hurt = exe.u32(def + 0x20);
    bang_x = i32(0x24), bang_y = i32(0x28);
    smoke_x = i32(0x2c), smoke_y = i32(0x30);
    item = exe.u32(def + 0x34);
    souls = i32(0x38), bags = i32(0x3c);
    sound = i32(0x40);
    sight = {i32(0x44), i32(0x48), i32(0x4c), i32(0x50)};
    for (uint32_t i = 0; i < 4; ++i)
        guns[i] = {exe.u32(def + 0x54 + i * 4), i32(0x64 + i * 8), i32(0x68 + i * 8), !(exe.u32(def + 0x84) >> (i * 8 + 7) & 1)};
    crew = i32(0x88);
    door_x = i32(0x8c), door_y = i32(0x90);
}

Billboard::Billboard(const Exe& exe, uint32_t def, const Object& o, const Rect& r) : object(&o), box{r.left + 8, r.top + 8, r.right - 8, r.bottom - 8}
{
    flags = exe.u32(def);
    whole = exe.u32(def + 4), hurt = exe.u32(def + 8), ruin = exe.u32(def + 0xc);
    bang = exe.u32(def + 0x10), smoke = exe.u32(def + 0x14);
    health = int(exe.u32(def + 0x18));
}

void Play::wreck_bang(int x, int y, int from_x, int from_y)
{
    flash(kBang, x, y);
    effects_.back().behind = true;
    puff(kBangSmoke, x, y);
    for (int i = 0; i < 4; ++i) throw_piece(x, y);
    sound_at(0x1e | (~machine_.random() & 1), from_x, from_y);
}

void Play::smoulder(int x, int y)  // what is left of a house or a carrier
{
    if (machine_.level_random() & 3) return;
    x += machine_.level_random() >> 2;
    y += (machine_.level_random() >> 4) - 32;
    puff(kRuinSmoke, x, y);
}

void Play::update_carrier(Carrier& c)  // 0x44b566
{
    Scene& scene = here_->scene;
    const uint32_t phase = tick_ + uint32_t(c.x);
    if (c.is(Carrier::kFloats)) c.lift = kFloat[phase >> 3 & 15];
    if (c.is(Carrier::kDrifts) && !(phase & 1) && scene.rock().open_sky(c.x, c.y)) {
        const Wind w = wind();
        const int to = w.strength * 0x10 * (w.left ? -1 : 1);
        c.sway += (to > c.sway) - (to < c.sway);
    }
    int x = c.x + c.sway, y = c.y + c.lift;
    if (c.health) {
        run_carrier(c, x, y);
    } else {
        x += c.bang_x;
        y += c.bang_y + (c.is(Carrier::kSinks) ? c.sunk / 2 : 0);
        if (c.sunk >= Carrier::kRuinTicks) {
            smoulder(x, y);
        } else {
            if (!c.sunk) {
                if (c.noise) sounds_.fade(std::exchange(c.noise, 0), -400);
                const auto leave = [&](uint32_t item, int top, int side, uint8_t stops) {
                    items_.emplace_back(load_item(assets_.exe, item), item_flight_, Body{x, top, 16, 16, -8, -8}, side, stops, 0, machine_);
                };
                for (int left = c.bags; left; --left) leave(kBag, y, left & 1 ? 1 : -1, 0x41);
                if (c.item) leave(c.item, y - 8, 0, 0);
                for (int i = 0; i < c.souls; ++i) {
                    const int dx = machine_.level_random() >> 2, dy = machine_.level_random() >> 3;
                    puff(kSoul, c.x + dx, c.y + dy);
                    effects_.back().ticks = 75;
                }
            } else if (c.sunk % 4 == 0) {
                x += machine_.level_random() >> 2;
                y += machine_.level_random() >> 3;
            }
            if (c.sunk % 4 == 0) wreck_bang(x, y, c.x, c.y);
            ++c.sunk;
        }
    }
    if (c.health) scene.block(c, false);
    c.settle();
    if (c.health) scene.block(c, true);
}

void Play::run_carrier(Carrier& c, int x, int y)
{
    if (c.is(Carrier::kSmokes) && !(machine_.level_random() & 7)) {
        // The shots and the door move along with the smoke in this tick, as in the original.
        x += c.smoke_x, y += c.smoke_y;
        puff(kSmoke, x, y);
    }
    const Rect b = c.box();
    const Actor* const target = first_at(squad(), {b.left + c.sight.left, b.top + c.sight.top, b.right + c.sight.right, b.bottom + c.sight.bottom});
    if (target) {
        uint32_t t = tick_;
        for (const Carrier::Gun& g : c.guns) {
            if (!(t & 0x27) && g.weapon) {
                Launch from;
                from.x = x + g.x, from.y = y + g.y;
                if (c.is(Carrier::kUnsteady)) {
                    from.y += machine_.level_random() >> 5;
                    from.x += machine_.level_random() >> 5;
                }
                from.right = g.right;
                const Weapon& w = *armoury_.get(g.weapon);
                shots_[0].emplace_back(motions_, w, from);
                sound_at(w.carrier_sound, from.x, from.y);
            }
            t += 4;
        }
        t += 4;
        if (!(t & 0x3f) && (c.crew == Carrier::Everywhere || (c.crew == Carrier::LaterWorlds && world() > 3))) {
            Actor a = runner(x + c.door_x, y + c.door_y, target->body.x >= c.x);
            PostControl control(PostControl::Runs, no_post());
            control.start_run(a, 150, machine_);
            here_->enemies.push_back({next_id_++, std::move(a), control});
        }
    }
    if (c.sound < 0) return;
    if (!c.noise) return start_loop(c.noise, c.sound & 0xff, Body{c.x, c.y}, 0, 0x1000);
    const Heard h = hear(c.x, c.y, 0, 0x1000);
    if (h.volume > -10000)
        sounds_.place(c.noise, h.volume, h.pan, h.pitch);
    else
        sounds_.stop(std::exchange(c.noise, 0));
}

bool Play::strike_carrier(Carrier& c, const Shot& s, int list)  // 0x44bfdb
{
    if (!c.health || (s.weapon->damage_kind & 0x40)) return false;
    if (s.damage) {
        c.health -= s.damage;
        c.struck = s.vx > 0 ? 2 : 1;
        if (c.health <= 0) {
            c.health = 0;
            if (list > 0) count(Progress::Wrecks);
            here_->scene.block(c, false);
            here_->scene.switches().operate(c.object->text.at("switch"), int8_t(c.object->num.at("value")));
            if (c.is(Carrier::kQuakes)) shake(c.is(Carrier::kQuakesLong) ? 0x40 : 0x20, Quaking);
        }
    }
    end_at_thing(s, list);
    return true;
}

bool Play::strike_billboard(Billboard& b, const Shot& s, int list)  // 0x4422b3
{
    if (!b.health || (s.weapon->damage_kind & 0x40)) return false;
    if (s.damage) {
        b.struck = s.vx > 0 ? 2 : 1;
        hud_.react(Hud::Disturbed);
        b.health = std::max(b.health - s.damage, 0);
        if (!b.health) {
            if (list > 0) count(Progress::Wrecks);
            if (b.flags & Billboard::kCounts)
                count_billboard();
            else if (b.flags & Billboard::kCallsNurse)
                here_->scene.switches().set("nurse", 2);
            shake(25, Quaking);
            const int x = b.object->x, y = b.object->y;
            flash(b.bang, x, y);
            flash(b.smoke, x, y);
            effects_.back().rises = true;
            sound_at(0x1f, x, y);
            sound_at(0x5b, x, y);
        }
    }
    end_at_thing(s, list);
    return true;
}

void Play::count_billboard()  // 0x44d1ae, 0x440f88
{
    constexpr uint32_t kDestroyed = 0x8007, kNumbers = 0x80ac;
    Switches& switches = here_->scene.switches();
    const Scene::Count n = here_->scene.count_billboards();
    const int w = world();
    const bool shown = level()[1] < '2' && w >= 0 && w < Progress::kWorlds;
    if (n.left) {
        if (shown) caption_ = {kDestroyed, 0, std::to_string(n.all - n.left) + "/" + std::to_string(n.all), kNumbers, 100};
        return;
    }
    const bool before = switches.value("skey") == 2;
    switches.set_all("skey", 2);
    if (before || w < 0 || w >= Progress::kWorlds) return;
    int& left = progress_.keys[size_t(w)];
    left = std::max(left - 1, 0);
    show_progress(switches, w);
    if (shown) caption_ = {kDestroyed, Hud::world_sign(w), {}, 0, 100};
}

// Whatever stands there besides characters: true if the shot ends at it.
bool Play::strike_thing(Shot& s, int list)
{
    if (!(s.weapon->ball_flags & 0x40)) return false;
    Scene& scene = here_->scene;
    const Object* const o = scene.target_at(s.body.rect(), &s.touches);
    if (!o) return false;
    s.touches = true;  // even a ruin counts, and the next hit is then silent
    for (Trap& t : scene.traps())
        if (t.object == o) return strike_trap(t, s, list);
    for (Carrier& c : scene.carriers())
        if (c.object == o) return strike_carrier(c, s, list);
    for (Billboard& b : scene.billboards())
        if (b.object == o) return strike_billboard(b, s, list);
    return false;
}

}  // namespace hdk
