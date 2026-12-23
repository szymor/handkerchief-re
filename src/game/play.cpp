#include "game/play.h"

#include <algorithm>
#include <cstdlib>

namespace hdk {

namespace {

constexpr uint32_t kPlayerDef = 0x480510, kRisingSoul = 0x493328;
constexpr uint32_t kVehicle = 0xc0000;  // among the traits

// The enemies that are ported so far, by their name in the level.
struct Kind {
    const char* name;
    uint32_t def;
};
constexpr Kind kKinds[] = {{"CAPistol", 0x47ea50}, {"CAGunner", 0x47ec40}, {"CABomber", 0x47eb48}};
constexpr uint32_t kBomberDef = 0x47eb48;
constexpr std::pair<const char*, PostControl::Kind> kControls[] = {
    {"CCtrlArea", PostControl::Area}, {"CCtrlEarth", PostControl::Earth}, {"CCtrlChase", PostControl::Chase}};

const Object& entrance(const Level& level, const std::string& name)
{
    for (const Object& o : level.outs.children)
        if (o.text.count("name") && o.text.at("name") == name) return o;
    throw std::runtime_error("the level has no entrance " + name);
}

}  // namespace

Play::Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level)
    : machine_(machine), sounds_(sounds), scene_(assets, machine, load_level(find_nocase(assets.root, "System/" + level + ".hdk"))), motions_(assets.exe),
      armoury_(assets.exe),
      player_(motions_, kPlayerDef, entrance(scene_.level(), "0").x, entrance(scene_.level(), "0").y)
{
    assets.load_hud();
    assets.load_sky(scene_.sky_number());  // the palette was just reset
    machine_.level_random_index = 0;
    player_.weapon = armoury_.get(player_.def().weapon);
    player_.status |= 1;
    spawn();
}

void Play::spawn()  // 0x445df3, 0x43dd53
{
    for (const Object& m : scene_.level().enemies.children) {
        if (!scene_.condition(uint32_t(m.num.at("a")), m.text.at("name"))) continue;
        const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& k) { return m.text.at("leader") == k.name; });
        const auto control = std::find_if(std::begin(kControls), std::end(kControls),
                                          [&](const auto& c) { return m.text.at("controller") == c.first; });
        if (kind == std::end(kKinds) || control == std::end(kControls)) continue;
        Actor a(motions_, kind->def, m.x, m.y);
        a.status |= 0x201;
        a.right = m.num.at("flags") & 1;
        a.weapon = armoury_.get(a.def().weapon);
        if (kind->def == kBomberDef) {  // 0x42f8d2, 0x42f98c
            a.weapon = armoury_.get(a.def().side_arm);
            a.bombs = armoury_.get(a.def().weapon);
            a.shoots_crouched = true;
            a.reach = 0xb4;
        }
        PostControl c(control->second, post_of(m));
        enemies_.push_back({int(enemies_.size()), std::move(a), c});
    }
}

Wind Play::wind() const { return {scene_.conditions().wind, scene_.conditions().wind_dir == 1}; }

void Play::sound_at(int id, int x, int y, int volume, int pitch)
{
    if (id == 0xff) return;
    const int dx = x - player_.body.x, dy = std::abs(y - player_.body.y);
    int pan = 0;
    if (std::abs(dx) > 160) pan = (dx < 0 ? dx + 160 : dx - 160) * 100 >> 4;
    if (std::abs(dx) > 320) volume += (320 - std::abs(dx)) * 100 >> 4;
    if (dy > 160) volume += (160 - dy) * 100 >> 3;
    if (volume <= -10000) return;
    if ((player_.result & 0x6000) == 0x2000) pitch -= pitch >> 2;  // under water
    sounds_.play(id, false, volume, std::clamp(pan, -10000, 10000), pitch);
}

void Play::flash(uint32_t sequence, int x, int y)
{
    if (!sequence) return;
    Effect e{x, y, {}, motions_.step(sequence, 0).frame};
    e.anim.sequence = sequence;
    e.anim.ticks = e.anim.left = motions_.step(sequence, 0).ticks;
    effects_.push_back(e);
}

void Play::update_effects()
{
    const Wind blow = wind();
    std::erase_if(effects_, [&](Effect& e) {
        if (!e.ticks && e.anim.finished(motions_)) return true;
        e.frame = e.anim.advance(motions_, e.frame);
        if (!e.rises) return false;
        int push = 0;  // 0x416566
        if (blow.strength && scene_.rock().open_sky(e.x, e.y)) push = (blow.strength == 2 ? 0x40000 : 0x18000) * (blow.left ? -1 : 1);
        e.vx = push < e.vx ? std::max(e.vx - 0x4000, push) : std::min(e.vx + 0x4000, push);
        e.fraction_x += e.vx;
        e.x += e.fraction_x >> 16;
        e.fraction_x &= 0xffff;
        --e.y;
        return e.ticks && --e.ticks == 0;
    });
}

void Play::die(const Actor& who)  // 0x42df5e, without the dropped items
{
    flash(kRisingSoul, who.body.x, who.body.y - 16);
    effects_.back().rises = true;
    effects_.back().ticks = 75;
    sound_at(0x49 + (machine_.random() & 1), who.body.x, who.body.y);
}

void Play::fire(const Actor& who, int list, int owner)
{
    if (who.launched) launch(who, *who.launched, *who.weapon, list, owner);
    if (who.thrown) launch(who, *who.thrown, *who.bombs, list, owner);
}

void Play::launch(const Actor& who, const Launch& from, const Weapon& w, int list, int owner)
{
    Shot s(motions_, w, from);
    s.owner = owner;
    shots_[list].push_back(s);
    if (!from.wet) flash(w.flash[from.right], from.x, from.y);
    const bool enemy = who.status & 0x200;
    sound_at(w.sound[enemy], who.body.x, who.body.y, who.status & 0x100 ? 0 : -200, enemy ? any_pitch() : 0x1000);
}

// What a projectile leaves behind when it ends at x, y (0x428cf6, 0x428e95).
void Play::burst(const Shot& s, int list, int x, int y)
{
    const Weapon& w = *s.weapon;
    if (w.smoke && !(s.wet && (w.flags & 0x1000))) {
        flash(w.smoke, s.body.x, s.body.y);
        effects_.back().rises = w.flags & 0x800;
    }
    if (s.explodes()) blasts_[list].emplace_back(motions_, s, x, y);
}

void Play::update_shots(int list)
{
    std::erase_if(shots_[list], [&](Shot& s) {
        const Weapon& w = *s.weapon;
        if (!s.fly(scene_.rock(), wind())) return true;
        const auto strike = [&](Actor& target) {  // 0x428526
            if (!target.touches(s.body.rect())) return false;
            const uint32_t effect = target.take_hit(w.damage_kind, s.damage, s.vx > 0);
            if (effect & Actor::kNoEffect) return false;
            for (Enemy& e : enemies_)
                if (e.id == s.owner) e.control.on_target_hit();
            const bool vehicle = target.def().traits & kVehicle, right = s.vx >= 0;
            const bool armour = effect & Actor::kArmour;
            const int x = s.hit_x(target.body), y = s.hit_y(target.body);
            sound_at(armour ? w.wall_sound : w.hit_sound[vehicle], s.body.x, s.body.y, 0, any_pitch());
            const bool explodes = s.explodes() && !(effect & 0x10);
            if (!(effect & 0x20)) burst(s, list, x, y);
            if (!explodes || !(w.flags & 0x10)) flash(armour ? w.wall_effect : vehicle ? w.armour_effect[right] : w.hit_effect[right], x, y);
            return true;
        };
        if (list == 0) {
            if (strike(player_)) return true;
        } else {
            for (Enemy& e : enemies_)
                if (strike(e.actor)) return true;
        }
        const Shot::End end = s.land(motions_, scene_.rock());
        if (end == Shot::Bounced) sound_at(w.bounce_sound, s.body.x, s.body.y, 0, any_pitch());
        if (end == Shot::HitWall) {  // 0x428af4
            burst(s, list, s.body.x, s.body.y);
            if (!s.explodes() || !(w.flags & 0x10)) flash(w.wall_effect, s.body.x, s.body.y);
            sound_at(w.wall_sound, s.body.x, s.body.y, 0, any_pitch());
        }
        return end == Shot::HitWall || end == Shot::Expired;
    });
}

void Play::update_blasts(int list)
{
    std::erase_if(blasts_[list], [&](Blast& b) {
        const auto burn = [&](Actor& who) {
            if (!b.damage || !who.touches(b.area)) return false;
            who.take_hit(b.weapon->blast_kind, b.damage, b.right);
            return true;
        };
        if (list == 0) {
            burn(player_);
        } else {
            for (Enemy& e : enemies_)
                if (burn(e.actor)) break;  // only the first one, as in the original
        }
        return !b.update(motions_);
    });
}

void Play::update_enemies()
{
    std::erase_if(enemies_, [&](Enemy& e) {
        Actor& a = e.actor;
        a.begin_tick();
        a.move(scene_.rock(), [&](uint8_t floor, uint32_t now) { return e.control.decide(a, floor, now, &player_, tick_, machine_); });
        fire(a, 0, e.id);  // even if it was shot dead this tick
        if (!a.health) {
            die(a);
            return true;
        }
        a.press(player_);
        a.end_tick();
        return false;
    });
}

// 0x411c60: move just enough to keep the player inside the free area, then stay
// inside the level.
void Play::follow()
{
    constexpr int kFreeLeft = 270, kFreeRight = 370, kFreeTop = 168, kFreeBottom = 256;  // on the screen
    const auto axis = [](int camera, int low, int high, int free_low, int free_high, int size, int view) {
        const int start = camera;
        if (low - start < free_low) camera = low - free_low;
        if (high - start > free_high) camera = high - free_high;
        return std::max(0, std::min(camera, size - view));
    };
    const Rect r = player_.body.rect();
    camera_x_ = axis(camera_x_, r.left, r.right, kFreeLeft, kFreeRight, scene_.width(), Canvas::kWidth);
    camera_y_ = axis(camera_y_, r.top, r.bottom, kFreeTop - kTop, kFreeBottom - kTop, scene_.height(), kViewHeight);
}

int Play::enemy_state() const
{
    int sum = 0;
    for (const Enemy& e : enemies_) sum = int(uint32_t(sum) * 31u + uint32_t(e.actor.body.x * 7 + e.actor.body.y + e.actor.health));
    for (const auto& list : shots_)
        for (const Shot& s : list) sum = int(uint32_t(sum) * 31u + uint32_t(s.body.x * 7 + s.body.y));
    return sum;
}

void Play::step(Canvas& canvas, uint32_t buttons)
{
    const uint32_t input = with_pressed(buttons, held_);
    held_ = buttons & kActionBits;

    ++tick_;
    scene_.update();
    update_effects();
    for (int list : {0, 1}) {
        update_shots(list);
        update_blasts(list);
    }
    update_enemies();
    if (dead_ticks_) {
        ++dead_ticks_;
    } else {
        const Rect stood = player_.body.rect();
        player_.begin_tick();
        player_.move(scene_.rock(), [&](uint8_t, uint32_t) { return keys_.actions(input, player_.result); });
        fire(player_, 1, -1);
        if (!player_.health) {
            die(player_);
            dead_ticks_ = 1;
        } else {
            const std::optional<Pond> pond = player_.result & 0x2000 ? scene_.pond_at(stood) : std::nullopt;
            player_.end_tick(pond ? &*pond : nullptr);
        }
    }

    follow();
    const Canvas::Area whole = canvas.area();
    canvas.set_area({0, kTop, Canvas::kWidth, kTop + kViewHeight});
    scene_.draw(canvas, camera_x_, camera_y_, kAllLayers & ~unsigned(kFront));
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) scene_.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    // The order of 0x42309e: rising souls, characters, projectiles, flashes.
    for (const Effect& e : effects_)
        if (e.rises) sprite(e.frame, 0, e.x, e.y);
    for (const Enemy& e : enemies_) sprite(e.actor.frame, e.actor.tile_base, e.actor.body.x, e.actor.body.y);
    if (!dead_ticks_) sprite(player_.frame, player_.tile_base, player_.body.x, player_.body.y);
    for (const auto& list : shots_)
        for (const Shot& s : list) sprite(s.frame, 0, s.body.x, s.body.y);
    for (const auto& list : blasts_)
        for (const Blast& b : list) sprite(b.frame, 0, b.x, b.y);
    for (const Effect& e : effects_)
        if (!e.rises) sprite(e.frame, 0, e.x, e.y);
    scene_.draw(canvas, camera_x_, camera_y_, kFront);
    canvas.set_area(whole);
}

}  // namespace hdk
