#include "game/play.h"

#include <algorithm>
#include <cstdlib>

namespace hdk {

namespace {

// The player starts in one form and takes the other with the first "Master0" item (0x43a8b7).
constexpr uint32_t kPlayerStart = 0x480608, kPlayerMaster = 0x480510, kRisingSoul = 0x493328;
constexpr uint32_t kItemGone = 0x496458, kHealed = 0x492e78, kPaid = 0x492ed8, kMastered = 0x492f70;
constexpr int kMostHealth = 0x1500000;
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

// Fills in an exit's target name from the current level's name (0x426457):
// ? keeps a letter, + and - take the next or previous one, * keeps the letters
// up to the next _ and _ skips to it. Nothing means the same level.
static std::string resolve(const std::string& pattern, const std::string& now)
{
    if (pattern.empty()) return now;
    std::string out;
    size_t at = 0;
    const auto letter = [&](int by) {
        if (at < now.size()) out += char(now[at++] + by);
    };
    for (char c : pattern) {
        if (c == '*') {
            while (at < now.size() && now[at] != '_') letter(0);
        } else if (c == '+' || c == '-') {
            letter(c == '+' ? 1 : -1);
        } else if (c == '?') {
            letter(0);
        } else {
            if (c == '_')
                while (at < now.size() && now[at] != '_') ++at;
            out += c;
            if (at < now.size()) ++at;
        }
    }
    return out;
}

static std::string lower(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

Play::Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level)
    : assets_(assets), machine_(machine), sounds_(sounds), here_(&load(lower(level))), motions_(assets.exe), armoury_(assets.exe),
      player_(motions_, kPlayerStart, entrance(here_->scene.level(), "0").x, entrance(here_->scene.level(), "0").y), hud_(assets)
{
    assets.load_hud();
    assets.load_sky(here_->scene.sky_number());  // the palette was just reset
    machine_.level_random_index = 0;
    player_.weapon = armoury_.get(player_.def().weapon);
    player_.status |= 1;
    player_.health = player_.max_health / 2;  // 0x43a647
    item_flight_ = item_flight(assets.exe);
    spawn();
    announce();
}

Play::Place& Play::load(const std::string& level)
{
    auto& place = places_[level];
    if (!place) {
        Level l = load_level(find_nocase(assets_.root, "System/" + level + ".hdk"));
        l.name = level;
        place = std::make_unique<Place>(Place{Scene(assets_, machine_, std::move(l)), {}});
    }
    return *place;
}

void Play::enter(const std::string& level)  // 0x425fc3
{
    const bool known = places_.count(level);
    const Scene& from = here_->scene;
    Place& next = load(level);
    next.scene.continue_weather(from);
    here_ = &next;
    if (!known) spawn();
    for (auto& list : shots_) list.clear();
    for (auto& list : blasts_) list.clear();
    effects_.clear();
    items_.clear();
    announce();
}

// 0x45525d: the first visit to each part of a world's day is announced.
void Play::announce()
{
    const std::string& name = here_->scene.level().name;
    const int world = name[0] - 'a', part = name[1] - '0';
    if (world < 0 || world > 9 || part < 0 || part > 2 || part < progress_[size_t(world)]) return;
    progress_[size_t(world)] = part + 1;
    pause_ = 75;
    banner_ = 50;
    sounds_.stop_all();
    music_handle_ = 0;
    jingle_ = part == 0 ? 0x5f : 0x5d;
    const bool quiet = name.size() == 2 && (world < 4 || world == 9);
    music_ = part == 0 ? (quiet ? -1 : 0x68) : part == 1 ? 0x65 : -1;
}

void Play::spawn()  // 0x445df3, 0x43dd53
{
    for (const Object& m : here_->scene.level().enemies.children) {
        if (!here_->scene.condition(uint32_t(m.num.at("a")), m.text.at("name"))) continue;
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
        here_->enemies.push_back({int(here_->enemies.size()), std::move(a), c});
    }
}

Wind Play::wind() const { return {here_->scene.conditions().wind, here_->scene.conditions().wind_dir == 1}; }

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
        if (e.follows) e.x = player_.body.x, e.y = player_.body.y;
        e.frame = e.anim.advance(motions_, e.frame);
        if (!e.rises) return false;
        int push = 0;  // 0x416566
        if (blow.strength && here_->scene.rock().open_sky(e.x, e.y)) push = (blow.strength == 2 ? 0x40000 : 0x18000) * (blow.left ? -1 : 1);
        e.vx = push < e.vx ? std::max(e.vx - 0x4000, push) : std::min(e.vx + 0x4000, push);
        e.fraction_x += e.vx;
        e.x += e.fraction_x >> 16;
        e.fraction_x &= 0xffff;
        --e.y;
        return e.ticks && --e.ticks == 0;
    });
}

// Tries what the player stands at. Gives the ground after going through an exit.
const Rock* Play::use()
{
    Scene& scene = here_->scene;
    const Object* o = scene.usable(player_.body.rect(), player_.intent & 0x10, player_.right);
    if (!o) return nullptr;
    if (o->cls == "CExit") {
        go_through(*o);
        return &here_->scene.rock();
    }
    if (const uint32_t definition = scene.item_definition(*o)) {  // 0x445137
        const ItemDef item = load_item(assets_.exe, definition);
        take(item, item.amount);
        sound_at(item.take_sound, o->x, o->y, 0, any_pitch());
    }
    scene.take(*o);
    return nullptr;
}

void Play::go_through(const Object& exit)  // 0x42a917
{
    const std::string now = here_->scene.level().name, next = resolve(exit.text.at("target"), now);
    const std::string arrival = exit.text.at("arrival");
    const int kind = exit.num.at("kind");
    int x = kind & 1 ? player_.body.x - exit.x : 0, y = kind & 2 ? std::min(player_.body.y - exit.y, 0) : 0;
    if (next != now) enter(next);
    const Object* out = nullptr;
    for (const Object& o : here_->scene.level().outs.children)
        if (!out && o.text.count("name") && o.text.at("name") == arrival) out = &o;
    x = out ? x + out->x : player_.body.x;
    y = out ? y + out->y : player_.body.y;
    if (next == now) {
        player_.place(x, y);
    } else {
        player_.body.x = x;
        player_.body.y = y;
        player_.anim.sequence = 0;  // starts anew
        player_.anim.index = 0;
    }
    // Not closer than 16 pixels to the edge of the level (0x40ba51).
    const Rect r = player_.body.rect();
    if (r.right > here_->scene.width() - 16) player_.body.x += here_->scene.width() - 16 - r.right;
    else if (r.left < 16) player_.body.x += 16 - r.left;
    if (r.bottom > here_->scene.height() - 16) player_.body.y += here_->scene.height() - 16 - r.bottom;
    else if (r.top < 16) player_.body.y += 16 - r.top;
}

// 0x43ac97, 0x42f03d, 0x42e3f1. Not included: weapons and ammunition, which go to
// the player's followers.
void Play::take(ItemDef item, int amount)
{
    const auto sparkle = [&](uint32_t sequence) {
        flash(sequence, player_.body.x, player_.body.y);
        effects_.back().follows = true;
    };
    const int x = player_.body.x, y = player_.body.y;
    switch (item.kind) {
    case ItemDef::Glucose:
    case ItemDef::Heat:
    case ItemDef::Cold:
        if (player_.health < player_.max_health) {
            player_.health = std::min(player_.health + amount, player_.max_health);
            sparkle(kHealed);
            sound_at(0x3e, x, y);
        }
        if (item.kind != ItemDef::Glucose) {
            player_.cold = 0;
            player_.poison = std::clamp(player_.poison + (item.kind == ItemDef::Heat ? 40 : -40), -200, 200);
        }
        break;
    case ItemDef::Money:
        money_ += amount;
        sparkle(kPaid);
        break;
    case ItemDef::Life:
        player_.health = player_.max_health = std::min(player_.max_health + amount, kMostHealth);
        invert_ = 10;
        sound_at(0x4d, x, y);
        break;
    case ItemDef::Star:
        shield_ += amount;
        solarize_ = 10;
        break;
    case ItemDef::Master:
        master_ = true;
        hud_.react(Hud::Changed);
        sparkle(kMastered);
        sound_at(0x5b, x, y);
        break;
    default: break;
    }
}

void Play::update_items()
{
    std::erase_if(items_, [&](Item& i) {
        if (!i.fly(here_->scene.rock(), wind())) return true;
        if (i.takeable() && player_.touches(i.ball.body.rect())) {  // 0x439af8
            take(i.def, i.amount());
            sound_at(i.def.take_sound, i.ball.body.x, i.ball.body.y, 0, any_pitch());
            return true;
        }
        const Item::End end = i.land(here_->scene.rock());
        if (end == Item::Bounced) sound_at(i.def.bounce_sound, i.ball.body.x, i.ball.body.y, 0, any_pitch());
        if (end == Item::Gone && !i.ball.life) flash(kItemGone, i.ball.body.x, i.ball.body.y);
        return end == Item::Gone;
    });
}

void Play::die(const Actor& who)  // 0x42df5e
{
    drop_items(assets_.exe, item_flight_, who, items_, machine_);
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
        if (!s.fly(here_->scene.rock(), wind())) return true;
        const auto strike = [&](Actor& target) {  // 0x428526
            if (!target.touches(s.body.rect())) return false;
            const uint32_t effect = target.take_hit(w.damage_kind, s.damage, s.vx > 0);
            if (effect & Actor::kNoEffect) return false;
            if (&target == &player_) hud_.react(Hud::Struck);
            for (Enemy& e : here_->enemies)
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
            for (Enemy& e : here_->enemies)
                if (strike(e.actor)) return true;
        }
        const Shot::End end = s.land(motions_, here_->scene.rock());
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
            for (Enemy& e : here_->enemies)
                if (burn(e.actor)) break;  // only the first one, as in the original
        }
        return !b.update(motions_);
    });
}

void Play::update_enemies()
{
    std::erase_if(here_->enemies, [&](Enemy& e) {
        Actor& a = e.actor;
        a.begin_tick();
        a.move(here_->scene.rock(), [&](uint8_t floor, uint32_t now) { return e.control.decide(a, floor, now, &player_, tick_, machine_); });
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
    camera_x_ = axis(camera_x_, r.left, r.right, kFreeLeft, kFreeRight, here_->scene.width(), Canvas::kWidth);
    camera_y_ = axis(camera_y_, r.top, r.bottom, kFreeTop - kTop, kFreeBottom - kTop, here_->scene.height(), kViewHeight);
}

int Play::enemy_state() const
{
    int sum = 0;
    for (const Enemy& e : here_->enemies) sum = int(uint32_t(sum) * 31u + uint32_t(e.actor.body.x * 7 + e.actor.body.y + e.actor.health));
    for (const auto& list : shots_)
        for (const Shot& s : list) sum = int(uint32_t(sum) * 31u + uint32_t(s.body.x * 7 + s.body.y));
    for (const Item& i : items_) sum = int(uint32_t(sum) * 31u + uint32_t(i.ball.body.x * 7 + i.ball.body.y));
    return int(uint32_t(sum) * 31u + uint32_t(money_ + pause_));
}

void Play::step(Canvas& canvas, uint32_t buttons)
{
    const uint32_t input = with_pressed(buttons, held_);
    held_ = buttons & kActionBits;
    if (pause_) {  // 0x454908
        if (jingle_ >= 0) sounds_.play(std::exchange(jingle_, -1));
        if (banner_) --banner_;
        if (--pause_ == 0) {
            fade_ = 0x100;
            if (music_ >= 0) music_handle_ = sounds_.play(music_, true);
        }
        canvas.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0);
        assets_.palette.clear_offsets();
        const std::string& name = here_->scene.level().name;
        if (banner_) hud_.draw_announcement(canvas, machine_, name[0] - 'a', name[1] - '0');
        return;
    }

    ++tick_;
    here_->scene.update();
    update_effects();
    update_items();
    for (int list : {0, 1}) {
        update_shots(list);
        update_blasts(list);
    }
    update_enemies();
    if (dead_ticks_) {
        // Only where there is music.
        if (++dead_ticks_ > 1 && std::exchange(music_handle_, 0)) {
            sounds_.stop_all();
            sounds_.play(0x5c);
        }
    } else {
        const Rect stood = player_.body.rect();
        player_.set_definition(master_ ? kPlayerMaster : kPlayerStart);
        if (shield_) {  // 0x42ec3d
            player_.hit |= 1;
            --shield_;
        }
        player_.begin_tick();
        player_.move(here_->scene.rock(), [&](uint8_t, uint32_t) { return keys_.actions(input, player_.result); }, [&] { return use(); });
        fire(player_, 1, -1);
        if (!player_.health) {
            die(player_);
            dead_ticks_ = 1;
        } else {
            const std::optional<Pond> pond = player_.result & 0x2000 ? here_->scene.pond_at(stood) : std::nullopt;
            player_.end_tick(pond ? &*pond : nullptr);
        }
    }

    follow();
    tint();
    draw(canvas);
}

// 0x43d4ff: the fade from black, rain and the sky's flashes.
void Play::tint()
{
    Palette& p = assets_.palette;
    p.clear_offsets();
    if (fade_) {
        for (Slot s : {Slot::Scene, Slot::Backdrop}) p.offset(s, -fade_, -fade_, -fade_);
        fade_ -= fade_ < 0x80 ? 8 : 16;
    }
    if (invert_) --invert_, p.effect(Slot::Backdrop, Palette::Invert);
    if (solarize_) --solarize_, p.effect(Slot::Backdrop, Palette::Solarize);
    if (dead_ticks_)
        for (Slot s : {Slot::Scene, Slot::Backdrop}) p.effect(s, Palette::Grey);
    const int rain = here_->scene.conditions().rain;
    if (rain == 1) p.offset(Slot::Backdrop, -10, -10, -2), p.offset(Slot::Scene, -15, -15, -5);
    if (rain == 2) p.offset(Slot::Backdrop, -15, -15, -5), p.offset(Slot::Scene, -20, -20, -10);
}

void Play::draw(Canvas& canvas)
{
    const Canvas::Area whole = canvas.area();
    canvas.set_area({0, kTop, Canvas::kWidth, kTop + kViewHeight});
    here_->scene.draw(canvas, camera_x_, camera_y_, kAllLayers & ~unsigned(kFront));
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    // The order of 0x42309e: rising souls, characters, projectiles, flashes.
    for (const Effect& e : effects_)
        if (e.rises) sprite(e.frame, 0, e.x, e.y);
    for (const Enemy& e : here_->enemies) sprite(e.actor.frame, e.actor.tile_base, e.actor.body.x, e.actor.body.y);
    if (!dead_ticks_) sprite(player_.frame, player_.tile_base, player_.body.x, player_.body.y);
    for (const Item& i : items_) sprite(i.frame, 0, i.ball.body.x, i.ball.body.y);
    for (const auto& list : shots_)
        for (const Shot& s : list) sprite(s.frame, 0, s.body.x, s.body.y);
    for (const auto& list : blasts_)
        for (const Blast& b : list) sprite(b.frame, 0, b.x, b.y);
    for (const Effect& e : effects_)
        if (!e.rises) sprite(e.frame, 0, e.x, e.y);
    here_->scene.draw(canvas, camera_x_, camera_y_, kFront);
    canvas.set_area(whole);
    hud_.draw(canvas, machine_, player_, money_, std::clamp(level()[0] - 'a', 0, 9));
}

}  // namespace hdk
