#include "game/play.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ranges>

#include "game/panel.h"
#include "game/text.h"

namespace hdk {

namespace {

// The player starts in one form and takes the other with the first "Master0" item (0x43a8b7).
constexpr uint32_t kPlayerStart = 0x480608, kPlayerMaster = 0x480510, kRisingSoul = 0x493328;
constexpr uint32_t kItemGone = 0x496458, kHealed = 0x492e78, kPaid = 0x492ed8, kMastered = 0x492f70;
constexpr int kMostHealth = 0x1500000;
constexpr uint32_t kVehicle = 0xc0000;  // among the traits

// The enemies that are ported so far, by their name in the level, and what they
// become in the player's squad (0x43745e, 0x42fea8, 0x42f7f3).
struct Kind {
    const char* name;
    uint32_t def, friend_def;
    int ammo;
    int reach = 80;  // answer to message 0x11: how far it stays from its target
};
// The six bosses, on foot and their vehicles.
constexpr uint32_t kFirstBoss = 0x47de90, kLastBoss = kFirstBoss + 5 * 0xf8, kFirstBossVehicle = 0x483a40;
// Containers and steps are placed like enemies, but they are only scenery that can be shot.
constexpr std::pair<const char*, uint32_t> kProps[] = {{"CCntner0", 0x47f6e8}, {"CCntner1", 0x47f7e0}, {"CStepLR", 0x47f8d8}};
constexpr uint32_t kLampBlast = 0x486500;
constexpr uint32_t kSupplier = 0x47f4f8, kChicken = 0x47f5f0, kKeyMan = 0x47fe28;
constexpr uint32_t kGhost = 0x47f9d0, kFriendGunner = 0x4807f8, kFriendBomber = 0x480700;
constexpr uint32_t friend_of(int arms, bool strong) { return kFriendBomber + 0xf8 * uint32_t(arms - 1 + (strong ? 5 : 0)); }
constexpr Kind kKinds[] = {
    {"CAPistol", 0x47ea50, kFriendGunner, 64},
    {"CABomber", 0x47eb48, friend_of(1, false), 96, 180},
    {"CAGunner", 0x47ec40, friend_of(2, false), 96},
    {"CALaser", 0x47ed38, friend_of(3, false), 96, 100},
    {"CABlaze", 0x47ee30, friend_of(4, false), 96},
    {"CABazooka", 0x47ef28, friend_of(5, false), 96, 100},
    {"CBBomber", 0x47f020, friend_of(1, true), 192, 180},
    {"CBGunner", 0x47f118, friend_of(2, true), 192},
    {"CBLaser", 0x47f210, friend_of(3, true), 192, 100},
    {"CBBlaze", 0x47f308, friend_of(4, true), 192},
    {"CBBazooka", 0x47f400, friend_of(5, true), 192, 100},
    {"CZSuprier", kSupplier, 0, 0xa00000},  // what it can heal, 1/65536
    {"CZChicken", kChicken, 0, 0},
    {"CKeyMan0", kKeyMan, 0, 0},
    {"CChibi", kRunner, kRunner, 0},
    {"CGhost", kGhost, 0, 0},
    {"CABoss", kFirstBoss, 0, 0},
    {"CBBoss", kFirstBoss + 0xf8, 0, 0},
    {"CCBoss", kFirstBoss + 2 * 0xf8, 0, 0},
    {"CDBoss", kFirstBoss + 3 * 0xf8, 0, 0},
    {"CEBoss", kFirstBoss + 4 * 0xf8, 0, 0},
    {"CFBoss", kLastBoss, 0, 0}};
bool is_boss(const Actor& a) { return a.def().va >= kFirstBoss && a.def().va <= kLastBoss; }  // on foot
bool is_prop(const Actor& a) { return std::any_of(std::begin(kProps), std::end(kProps), [&](const auto& p) { return p.second == a.def().va; }); }
bool is_boss_vehicle(const Actor& a) { return a.def().va >= kFirstBossVehicle && a.def().va < kFirstBossVehicle + 6 * 0xf8; }
// Those have no weapon and join the player when he touches them (0x42e548).
bool willing(const Actor& a)
{
    const uint32_t def = a.def().va;
    return def == kGhost || def == kSupplier || def == kChicken || def == kKeyMan;
}
// What it says when it dies, sees someone or is bored (message 0xb); below 0: as usual.
int voice_of(const Actor& a, int when)
{
    const uint32_t def = a.def().va;
    if (is_runner(def)) return 0xff;
    if (def == kChicken) return 0x46 + when;
    if (is_boss(a)) {  // 0x42f4d2
        const bool other = a.def().flags & 0x1000;
        return when == 0 ? (other ? 0x4b : 0x4c) : when == 1 ? (other ? 0x41 : 0x40) : 0xff;
    }
    if (def == kSupplier || def == kKeyMan || def == kGhost) return when ? 0xff : 0x4b;
    return -1;
}
// All vehicles behave alike (one class, 0x432db6). Sounds: the engine standing and
// moving, a jump, climbing, turning round.
struct Vehicle {
    const char* name;
    uint32_t def;
    int sounds[5];
};
constexpr Vehicle kVehicles[] = {
    {"CRobot0", 0x483280, {0xff, 0x2b, 0x2a, 0x29, 0x2f}},
    {"CLeap0", 0x483378, {0xff, 0x28, 0x27, 0xff, 0x2f}},
    {"CTank0", 0x483470, {0x26, 0x2d, 0xff, 0xff, 0x2f}},
    {"CTire0", 0x483568, {0x26, 0x2e, 0xff, 0xff, 0x2f}},
    {"CFly0", 0x483660, {0x30, 0xff, 0x31, 0xff, 0x2f}},
    {"CSubMar0", 0x483758, {0x2c, 0xff, 0xff, 0xff, 0x2f}},
    {"CDefence0", 0x483850, {0x26, 0xff, 0xff, 0xff, 0x2f}},
    {"CDefence1", 0x483948, {0x26, 0xff, 0x2a, 0xff, 0x2f}},
    {"CBossA", kFirstBossVehicle, {0x36, 0x36, 0x2a, 0xff, 0x2f}},
    {"CBossB", kFirstBossVehicle + 0xf8, {0x36, 0x36, 0x2a, 0xff, 0x2f}},
    {"CBossC", kFirstBossVehicle + 2 * 0xf8, {0x36, 0x36, 0x2a, 0xff, 0x2f}},
    {"CBossD", kFirstBossVehicle + 3 * 0xf8, {0x36, 0x36, 0x2a, 0xff, 0x2f}},
    {"CBossE", kFirstBossVehicle + 4 * 0xf8, {0x36, 0x36, 0x2a, 0xff, 0x2f}},
    {"CBossEE", kFirstBossVehicle + 5 * 0xf8, {0x36, 0x36, 0x2a, 0xff, 0x2f}}};
constexpr int kRunnerHealth = 0x100000, kSentTicks = 150;
constexpr uint32_t kRunnerBlast = 0x486668, kSentBlast = 0x486690, kSkullBlast = kRunnerBlast;
uint32_t runner_def(const Exe& exe, int world)  // 0x436e08: a colour for each world
{
    const uint32_t color = exe.u32(0x489978 + 4 * uint32_t(std::clamp(world, 0, 9)));
    return exe.u32(0x47ea30 + 4 * color);
}
const Vehicle* vehicle_named(const std::string& name)
{
    const auto v = std::find_if(std::begin(kVehicles), std::end(kVehicles), [&](const Vehicle& i) { return name == i.name; });
    return v == std::end(kVehicles) ? nullptr : v;
}
const Kind* kind_named(const std::string& name)
{
    const auto k = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& i) { return name == i.name; });
    return k == std::end(kKinds) ? nullptr : k;
}
bool throws_bombs(const Actor& a)
{
    const uint32_t f = [&] { for (const Kind& k : kKinds) if (k.def == a.def().va) return k.friend_def; return 0u; }();
    return f == friend_of(1, false) || f == friend_of(1, true);
}
constexpr uint32_t kStrong = 0x20000;  // trait: has two arms and gives up its followers before itself
// What a follower brings: 1 grenades, 2 bullets, 3 laser, 4 flames, 5 rockets. Five
// ordinary ones are followed by five stronger ones.
int arms_of(uint32_t friend_def)
{
    const uint32_t n = (friend_def - kFriendBomber) / 0xf8;
    return friend_def >= kFriendBomber && n < 10 ? int(n % 5) + 1 : 0;
}
constexpr int kHealing = 6;  // among the weapon names
constexpr uint32_t kTurningBomb = 0x482590, kTurningBombFull = 0x48260c;
constexpr uint32_t kGhostSoul = 0x4932e0, kArrival = 0x494160, kCharging = 0x492e48, kCharged = 0x492e18, kShield = 0x46ee20;
constexpr uint32_t kWaitingMark = 0x46edf0, kNameArrow = 0x498e10, kBlinking = 0x50000;
constexpr uint32_t kEmptyMark = 0x46ee00, kAlarmMark = 0x46ee10, kRainMark = 0x46ee40, kRainOnHead = 0x46ee30;
constexpr uint32_t kGhostMark = 0x493340, kPausedTile = 0x8019;
constexpr uint8_t kSpeechColor = 0xd6;
constexpr uint32_t kUsualFollowers = 0x489928, kPriceByWorld = 0x489950, kPrizes = 0x4871b8, kSkull = 0x47fcc0, kGlucose = 0x47fac8, kServed = 0x4929f0,
                   kFrostSmoke = 0x492a68, kHeatSmoke = 0x492a40, kPoisonSmoke = 0x492978, kPoisonSmokeInRain = 0x4929a0, kSplash = 0x491c58, kDropSplash = 0x491cd0, kDigits = 0x8000;
constexpr int kLabelTicks = 100;
constexpr uint32_t kKeysByWorld = 0x489900, kDecorated = 0x492ef0, kPromoted = 0x492f08;
constexpr int kMostMedals = 5, kBossMusic = 0x62;
constexpr int kLastWorld = 9, kMoneyThrown = 1000;  // J
constexpr int kTradeMusic = 0x66;
constexpr uint32_t kMoneyBomb = 0x482688;
constexpr int kCoin = 1000;  // what the money box counts for each
constexpr uint32_t kTransforming = 0x492f70, kButterfly = 0x4931e8;
constexpr uint32_t kCredits = 0x472320, kLastCredit = 0x4723e0;
constexpr int kEndingMusic = 0x64;
constexpr int kFullCharge = 0x140000, kMostFollowers = 5, kGhostLife = 749, kWait = 125;

constexpr std::pair<const char*, PostControl::Kind> kControls[] = {
    {"CCtrlArea", PostControl::Area}, {"CCtrlEarth", PostControl::Earth}, {"CCtrlChase", PostControl::Chase},
    {"CCtrlDefn", PostControl::Guard}, {"CCtrlEscape", PostControl::Escape}, {"CCtrlAreaEsc", PostControl::AreaEscape},
    {"CCtrlVA_HE", PostControl::VehicleArea}, {"NULL", PostControl::None}};

const Object& entrance(const Level& level, const std::string& name)
{
    for (const Object& o : level.outs.children)
        if (o.text.count("name") && o.text.at("name") == name) return o;
    static const Object nowhere = [] {  // some levels can only be entered from another one
        Object o;
        o.x = o.y = 100;
        return o;
    }();
    return nowhere;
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

Play::Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level, bool demo)
    : demo_(demo), view_(demo ? kTitleView : kGameView), assets_(assets), machine_(machine), sounds_(sounds), here_(&load(lower(level))), motions_(assets.exe), armoury_(assets.exe),
      player_(motions_, kPlayerStart, entrance(here_->scene.level(), "0").x, entrance(here_->scene.level(), "0").y), hud_(assets),
      rain_front_(assets.exe, 0x47bbc8), rain_back_(assets.exe, 0x47bbe8)
{
    sounds_.set_list(sound_list(assets.exe));
    machine_.level_random_index = 0;
    player_.turning_bombs[0] = armoury_.get(kTurningBomb);
    player_.turning_bombs[1] = armoury_.get(kTurningBombFull);
    player_.status |= 1;
    player_.health = player_.max_health / 2;  // 0x43a647
    item_flight_ = item_flight(assets.exe);
    skull_flight_ = item_flight(assets.exe, 0x47fdb8);
    if (demo) {
        start_demo();
        return;
    }
    for (size_t i = 0; i < progress_.keys.size(); ++i) progress_.keys[i] = int(assets.exe.u32(kKeysByWorld + 4 * uint32_t(i)));
    assets.load_hud();
    assets.load_sky(here_->scene.sky_number());  // the palette was just reset
    show_progress(here_->scene.switches(), world());
    announce();
}

// 0x455548: one of two places and one of five squads, two of them more likely.
void Play::start_demo()
{
    const std::string name = machine_.random() ? "0" : "1";
    const Object& at = entrance(here_->scene.level(), name);
    player_.right = false;
    player_.place(at.x, at.y);
    master_ = true;
    constexpr uint32_t kNext = 0xf8, kStrong = 5 * kNext;
    static constexpr int kSquads[8][3] = {{1, 1}, {1, 1}, {2, 2, 2}, {2, 2}, {2, 2}, {4, 4}, {5, 5}, {3, 3}};
    const int* arms = kSquads[machine_.random() & 7];
    for (size_t i = 0; i < 3 && arms[i]; ++i) {
        const bool strong = i < 2 && arms[i + 1];  // all but the last
        const int ammo = strong ? 192 : 96;
        Actor a(motions_, kFriendBomber + uint32_t(arms[i] - 1) * kNext + (strong ? kStrong : 0), at.x, at.y);
        a.right = false;
        a.reset_trail();
        a.anim.select(motions_, a.right, false);
        if (!a.right) a.anim.left = 1;
        squad_.push_back({next_id_++, std::move(a), PostControl(PostControl::Area, no_post()), ammo, ammo});
    }
}

// 0x45651c
uint32_t Play::demo_actions()
{
    player_.health = player_.max_health;
    uint32_t out = kRight;
    if (player_.body.x <= 1000) return out;
    if (machine_.frame & 1) out |= 0x4000000;
    if (machine_.frame & 0x20) out |= kShoot;
    if (machine_.frame & 0x40) out |= kUp;
    if (machine_.frame & 0x10) out |= kSwitch << kPressedShift;
    if (!(machine_.random() & 0x1f)) out |= kTurncoat;
    if (!(machine_.random() & 0x3f)) out |= kJump;
    return out;
}

Play::Place& Play::load(const std::string& name)
{
    const std::string level = lower(name);
    auto& place = places_[level];
    if (!place) {
        Level l = load_level(find_nocase(assets_.root, "System/" + level + ".hdk"));
        l.name = level;
        place = std::make_unique<Place>(Place{Scene(assets_, machine_, std::move(l)), {}, {}, {}, {}, {}, {}, {}, {}});
        place->farces = load_farces(place->scene.level());
        const auto look = [&](const auto& self, const Object& o) -> void {
            if (const auto s = o.cls == "CMapKey" ? place->scene.sign(o) : std::nullopt; s && s->kind == Scene::Sign::MoneyBox) place->money_box = &o;
            for (const Object& c : o.children) self(self, c);
        };
        look(look, place->scene.level().gimk);
    }
    return *place;
}

void Play::enter(const std::string& level)  // 0x425fc3
{
    for (Soldiers* gone : {&here_->enemies, &here_->waiting}) {  // 0x423e25, 0x446340
        for (Soldier& s : *gone) {
            quiet(s.actor);
            for (Soldier& f : s.followers) quiet(f.actor);
        }
        gone->clear();
    }
    here_->gaps = 0;
    for (auto& [o, m] : here_->marks) {
        m.placed = m.placed && (m.spent || m.scenery);
        m.looked = false;
    }
    // The original takes a key man along, who then looks for a key hole that is gone.
    for (const Soldier& s : sent_)
        if (const Object* o = s.key_hole) here_->scene.switches().operate(o->text.at("switch"), int8_t(o->num.at("value")));
    const Scene& from = here_->scene;
    for (Actor& a : here_->wrecks) quiet(a);
    for (auto& side : here_->bodies)  // some fell in this very tick
        for (Actor& a : side) quiet(a);
    for (Actor& a : here_->vehicles) quiet(a);
    quiet_scene();
    Place& next = load(level);
    show_progress(here_->scene.switches(), next.scene.level().name[0] - 'a');
    if (next.scene.continue_from(from)) quiet_weather();
    here_ = &next;
    next.scene.turned_doors();  // what happened elsewhere is not heard
    for (auto& list : shots_) list.clear();
    for (auto& list : blasts_) list.clear();
    effects_.clear();
    items_.clear();
    debris_.clear();
    loose_blasts_.clear();
    for (Soldier& s : sent_) quiet(s.actor);
    sent_.clear();
    for (Farce& f : here_->farces) f.met = false;
    sign_ = nullptr;
    sign_ticks_ = 0;
    sign_read_ = false;
    announce();
}

void Play::show_progress(Switches& switches, int world) const
{
    if (world < 0 || world >= Progress::kWorlds) return;
    switches.set("clear", progress_.clear[size_t(world)]);
    switches.set("key", progress_.keys[size_t(world)] ? 0 : 2);
}

// 0x45525d: the first visit to each part of a world's day is announced.
void Play::announce()
{
    const std::string& name = here_->scene.level().name;
    const int w = world(), part = name[1] - '0';
    if (w < 0 || w >= Progress::kWorlds || part < 0 || part > 2) return;
    int& parts = progress_.parts[size_t(w)];
    if (progress_.clear[size_t(w)] == 2) {
        parts = 5;
        banner_ = Hud::cleared();
        return;
    }
    if (part < parts) {
        banner_ = {};
        return;
    }
    pause_ = 75;
    banner_ = Hud::announcement(w, part);
    quiet_weather();
    sounds_.stop_all();
    music_handle_ = 0;
    parts = part + 1;
    jingle_ = part == 0 ? 0x5f : 0x5d;
    music_ = part == 1 ? 0x65 : -1;
    if (part) return;
    if (!std::exchange(progress_.traded[size_t(w)], true)) start_trade();
    if (name.size() == 2 && (w < 4 || w == 9)) {
        if (!here_->scene.switches().value("nurse")) master_ = false;
    } else {
        music_ = 0x68;
        caption_ = {0, 0x801bu - (w < 4 || w > 7), {}, 0, 100};
    }
}

void Play::start_trade()
{
    std::vector<Trade::Entry> all;
    for (const Soldier& s : squad_) all.push_back(Trade::entry(assets_.exe, s.actor.def().va, s.medals));
    trade_.emplace(std::move(all), std::max(world() - 1, 0));  // the one that is left
    play_music(kTradeMusic);
    (rider_ ? *rider_ : player_).change_health(0xa0000);
}

void Play::step_trade(Canvas& canvas, bool button)  // 0x454f59
{
    trade_->step();
    assets_.palette.clear_offsets();
    trade_->draw(canvas, assets_, machine_, progress_);
    if (!button || !trade_->done()) return;
    for (Soldier& s : squad_) quiet(s.actor);
    squad_.clear();
    aboard_ = 0;
    arm();
    money_ += trade_->total();
    trade_.reset();
    play_music(-1);  // 0x4571f1
    wants_to_save_ = true;
}

void Play::count_save(bool alone)  // 0x452200
{
    if (alone) {
        count(Progress::Losses, int(squad_.size()));
        for (Soldier& s : squad_) quiet(s.actor);
        squad_.clear();
        aboard_ = 0;
        arm();
    }
    count(Progress::Saves);
}

void Play::beat_world()  // 0x44d332, 0x4554e2
{
    here_->scene.switches().set("clear", 2);
    const int w = world();
    if (w < 0 || w >= Progress::kWorlds) return;
    progress_.clear[size_t(w)] = 2;
    here_->scene.end_night();
    int& parts = progress_.parts[size_t(w)];
    if (parts >= 4) return;
    parts = 4;
    banner_ = Hud::beaten(w);
    sounds_.stop_all();
    music_handle_ = 0;
    sounds_.play(0x5a);
}

void Play::count_hit(const Weapon& w, int list, uint32_t effect)
{
    if (list <= 0 || (!(effect & Actor::kStopped) && (w.damage_kind & 0x10000))) return;
    if (w.damage_kind & 5) count(Progress::Hits);
    if (w.damage_kind & 2) count(Progress::BombHits);
    if (w.damage_kind & 0x40) count(Progress::TurningHits);
}

void Play::play_music(int id)  // 0x452439
{
    if (music_handle_ && music_id_ == id) return;
    if (music_handle_) sounds_.stop(std::exchange(music_handle_, 0));
    music_id_ = id;
    if (id >= 0) music_handle_ = sounds_.play(id, true);
}

void Play::bury(Actor&& who, int side)
{
    if (who.def().va == kGhost || is_runner(who.def().va)) return;  // 0x4394bd, 0x436fde
    who.turn_coat();
    who.bearer = nullptr;
    who.status |= 2;
    who.health = 0;
    lay_down(std::move(who), side);
}

void Play::lay_down(Actor&& who, int side)
{
    const size_t most = side ? 16 : 32;
    std::list<Actor>& bodies = here_->bodies[side];
    if (bodies.size() >= most) {
        quiet(bodies.back());
        bodies.pop_back();
    }
    bodies.push_front(std::move(who));
}

// 0x445df3, 0x43dd53: every tick, since a switch may call more enemies later.
void Play::spawn()
{
    for (const Object& m : here_->scene.level().enemies.children) {
        const uint32_t flags = uint32_t(m.num.at("flags"));
        const auto [known, first] = here_->marks.try_emplace(&m);
        Mark& mark = known->second;
        if (first) {
            // As many followers as the mark says, or as usual in this world.
            mark.followers = m.num.at("count") ? m.num.at("count") : int(assets_.exe.u32(kUsualFollowers + 4 * uint32_t(world())));
            mark.spent = flags & 0xc0;  // only for the game over a network
        }
        // Some come again, if nobody waits and no empty vehicle is left.
        if ((flags & 0x80000000) && !mark.looked && here_->waiting.empty() && here_->vehicles.empty()) mark.placed = mark.spent = mark.on_foot = false;
        if (mark.placed || mark.spent || !here_->scene.condition(uint32_t(m.num.at("a")), m.text.at("name"))) continue;
        mark.placed = mark.looked = true;
        const int role = int(flags >> 24 & 15);
        if (const auto prop = std::find_if(std::begin(kProps), std::end(kProps), [&](const auto& p) { return m.text.at("leader") == p.first; });
            prop != std::end(kProps)) {
            mark.scenery = true;
            Actor& a = here_->props.emplace_back(motions_, prop->second, m.x, m.y);
            a.right = flags & 1;
            a.anim.select(motions_, a.right, false);
            continue;
        }
        const Kind* const kind = kind_named(m.text.at("leader"));
        const Vehicle* const vehicle = mark.on_foot ? nullptr : vehicle_named(m.text.at("vehicle"));
        const bool empty = vehicle && m.text.at("leader") == "NULL";
        if (!vehicle && !mark.on_foot && m.text.at("vehicle") != "NULL") continue;
        const auto control = std::find_if(std::begin(kControls), std::end(kControls),
                                          [&](const auto& c) { return m.text.at("controller") == c.first; });
        if ((!kind && !empty) || control == std::end(kControls)) continue;
        const PostControl c(control->second, post_of(m));
        // 0x445fea: the mark can stand on moving ground.
        const auto height = flags & 0x20 ? here_->scene.switches().height(m.text.at("name")) : std::nullopt;
        const int y = height ? *height & ~3 : m.y;
        const auto place = [&](uint32_t def) {
            Actor a(motions_, def, m.x, y);
            a.status |= 0x201;
            a.right = false;  // the footsteps say left, whichever way it then looks (0x41d14e)
            a.reset_trail();
            a.right = flags & 1;
            a.anim.select(motions_, a.right, false);
            if (!a.right) a.anim.left = 1;  // then the first picture is only a glimpse (0x41d1e8)
            return a;
        };
        if (empty) {
            here_->enemies.push_back({next_id_++, place(vehicle->def), c});
            here_->enemies.back().actor.hit |= flags & 4 ? 0x200 : 0;
            here_->enemies.back().role = role;
            mark.on_foot = flags & 4;  // it comes once
            continue;
        }
        const auto recruit = [&](Soldiers& list, const Kind& k, bool turns) {
            Actor a = place(k.def == kRunner ? runner_def(assets_.exe, world()) : k.def);
            if (k.def == kRunner) {
                a.status |= 0x2000;
                a.health = kRunnerHealth;
            }
            a.reach = k.reach;
            if (turns) a.hit |= 0x100;  // it waits for the player from the start
            if (is_boss(a) && level()[1] == '2') play_music(kBossMusic);  // 0x42f165
            equip(a);
            list.push_back({next_id_++, std::move(a), c, k.ammo, k.ammo});
        };
        recruit(here_->enemies, *kind, flags & 2);
        if (const Kind* const second = kind_named(m.text.at("follower")))
            for (int i = 0; i < mark.followers; ++i) recruit(here_->enemies.back().followers, *second, flags & 8);
        if (vehicle) {
            Soldier& s = here_->enemies.back();
            s.rider.emplace(std::exchange(s.actor, place(vehicle->def)));
            s.aboard = int(s.followers.size());
            if (flags & 4) s.actor.hit |= 0x200;
            if (is_boss_vehicle(s.actor)) s.shielded = 125, s.runners = world();  // 0x433c73
        }
        here_->enemies.back().role = role;
        here_->enemies.back().mark = &mark;
        if ((flags & 2) || ((flags & 8) && !here_->enemies.back().followers.empty())) mark.spent = true;  // they come once
        if (vehicle && (flags & 4)) mark.on_foot = true;
        muster(here_->enemies.back());
        if ((kind->def == kGhost || kind->def == kKeyMan) && m.text.count("message")) {  // CCastMKsp, 0x44691e
            Soldier& s = here_->enemies.back();
            s.speech_tiles = assets_.exe.lookup(0x486608, m.text.at("color")).value_or(0x8145);
            if (const auto id = assets_.exe.lookup(0x486530, m.text.at("message"))) s.speech = assets_.exe.resource_string(*id);
            const auto key = assets_.exe.lookup(0x486410, m.text.at("special"));
            const size_t gap = s.speech.find("%s");
            if (gap != std::string::npos) s.speech.replace(gap, 2, key && *key == 1 ? "Z" : key && *key == 2 ? "X" : key && *key == 3 ? "C" : "");
        }
        if (m.num.at("flags") & 0x100) {
            flash(kArrival, m.x, m.y);
            effects_.back().behind = true;
            sound_at(0x1f - (machine_.random() & 1), m.x, m.y);
        }
    }
}

int Play::reach_of(uint32_t def)
{
    const auto k = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& i) { return def == i.def; });
    return k == std::end(kKinds) ? 80 : k->reach;
}

// An enemy's weapon. The pistol of a bomber is for its leader only (0x42f98c).
void Play::equip(Actor& a)
{
    if (willing(a) || is_runner(a.def().va)) return;  // 0x4320af, 0x431883, 0x438caf
    (throws_bombs(a) ? a.bombs : a.weapon) = armoury_.get(a.def().weapon);
}

// Who takes the harm in a row: always the last one (0x41cbcf).
template <typename At>
static void bear(Actor* leader, At first, At end)
{
    Actor* const last = first == end ? nullptr : &std::prev(end)->actor;
    if (leader) leader->bearer = last;
    for (; first != end; ++first) first->actor.bearer = &first->actor == last ? nullptr : last;
}

void Play::muster(Soldier& leader)
{
    Soldiers& row = leader.followers;
    if (leader.rider) {  // those inside belong to the rider, the others to the vehicle, which takes its harm itself
        const auto out = outside(row, leader.aboard);
        bear(&*leader.rider, row.begin(), out);
        bear(nullptr, out, row.end());
    } else {
        bear(&leader.actor, row.begin(), row.end());
    }
    const bool none = leader.rider ? !leader.aboard : row.empty();
    // Whoever has no bombs gets them from the first follower (message 0x4c, 0x41e67f, 0x42f9dd).
    Actor& head = leader.rider ? *leader.rider : leader.actor;
    if (!throws_bombs(head) && !is_boss(head) && head.def().va != kGhost) {
        const Actor* const first = none ? nullptr : &row.front().actor;
        head.bombs = first && throws_bombs(*first) ? first->bombs : nullptr;
    }
    head.sends = !none && is_runner(row.front().actor.def().va) ? &row.front().sent : nullptr;
    if (leader.rider) man(leader);
}

// How many arms a crew has besides its leader's (message 2, 0x41db15).
template <typename Crew>
static int arms_in(const Crew& crew, int aboard)
{
    int n = 0;
    for (auto s = crew.begin(); aboard > 0; --aboard, ++s)
        if (s->actor.def().traits & 0x200000) n += s->actor.def().traits & kStrong ? 2 : 1;
    return std::max(n, 1);
}

// A vehicle has the weapons of whoever drives it (0x433b96).
void Play::man(Soldier& s)
{
    s.actor.weapon = is_boss(*s.rider) ? armoury_.get(s.rider->def().side_arm) : s.rider->weapon;  // 0x42f3eb
    s.actor.bombs = s.rider->bombs;
    s.actor.sends = s.rider->sends;
    s.actor.reach = s.rider->reach;
    s.actor.bearer = nullptr;
    s.actor.crew = arms_in(s.followers, s.aboard);
}

// The start of 0x432db6.
void Play::brake(Actor& a, bool manned)
{
    if (manned && (a.intent & 8)) a.hit |= 0x200;  // asked to get out last tick
    if (a.alarm) ++a.stunned, --a.alarm;
}

// 0x43343a: does whoever is inside get out? A turning bomb only starts an alarm,
// a second one during it opens the door.
bool Play::leaves(Actor& a)
{
    if (!(a.hit & 0x300)) return false;
    if (a.hit & 0x200) return true;
    return std::exchange(a.alarm, a.alarm ? 0 : 75) != 0;
}

// 0x41d239: the rider and all others inside stand where the vehicle was. Those
// who still walked behind it come after them.
void Play::climb_out(const Actor& a, Actor& rider, Soldiers& crew, int aboard)
{
    const auto put = [&](Actor& who) {
        who.place(a.body.x, a.body.y, a.right);
        who.floor = a.floor;
    };
    put(rider);
    for (auto s = crew.begin(); s != outside(crew, aboard); ++s) put(s->actor);
    rider.status |= 1;
}

// The vehicle stays behind empty.
void Play::park(Actor&& a, Actor& rider, Soldiers& crew, int aboard)
{
    a.body.y -= 4;
    climb_out(a, rider, crew, aboard);
    a.body.y += 4;
    if (a.health) sound_at(0x52, a.body.x, a.body.y);
    here_->vehicles.push_front(std::move(a));
}

void Play::step_out(Soldiers::iterator v)
{
    Actor& a = v->actor;
    if (v->rider) {
        const auto who = here_->enemies.insert(v, {v->id, std::move(*v->rider), v->control, v->ammo, v->ammo_max, 0, {}, 0, 0, {}, v->role});
        who->followers = std::move(v->followers);
        who->mark = v->mark;
        if (who->mark) who->mark->on_foot = true;
        park(std::move(a), who->actor, who->followers, v->aboard);
        muster(*who);
    } else {
        here_->vehicles.push_front(std::move(a));
    }
    here_->drop(v);
    abandon(here_->vehicles.front());
}

// What is left when nobody is inside any more.
void Play::abandon(Actor& a)
{
    if (a.engine) sounds_.fade(std::exchange(a.engine, 0), -400);
    if (a.steps) sounds_.stop(std::exchange(a.steps, 0));
    a.reset_trail();
    a.turn_coat();
    a.weapon = a.bombs = nullptr;
    a.sends = nullptr;
    a.rounds = a.bomb_rounds = nullptr;
    a.alarm = 0;
    a.status |= 0x80;
}

// The empty vehicle that `who` stands at.
std::list<Actor>::iterator Play::vehicle_at(const Actor& who)
{
    const Rect r = who.body.rect();
    return std::find_if(here_->vehicles.begin(), here_->vehicles.end(), [&](const Actor& v) {
        const Rect o = v.body.rect();
        return v.health && r.left < o.right && o.left < r.right && r.top < o.bottom && o.top < r.bottom;
    });
}

// Messages 0xf and 1, for whoever gets in: healed, silent and turned to the left (0x4181dd).
void Play::settle(Actor& who)
{
    quiet(who);
    who.tile_base = who.def().look[0];
    who.anim.set = who.def().moves[0];
    who.right = false;
    who.poison = who.cold = 0;
    who.shoot_ticks = who.throw_ticks = 0;
}

// 0x432c96
Actor Play::take_vehicle(Actor& who)
{
    const auto v = vehicle_at(who);
    settle(who);
    sound_at(0x50, who.body.x, who.body.y);
    v->reset_trail();
    v->status = (v->status & ~0x80u) | 0xc001;
    Actor found = std::move(*v);
    here_->vehicles.erase(v);
    return found;
}

// Only for one that has found a vehicle, which still moves in the same tick.
void Play::board(Soldiers::iterator who)
{
    Actor vehicle = take_vehicle(who->actor);
    who->rider.emplace(std::exchange(who->actor, std::move(vehicle)));
    who->aboard = 0;  // the others follow
    muster(*who);
}

// 0x432c96 for one who walks right behind a vehicle with somebody inside.
bool Play::climb_in(Actor& who, const Actor& vehicle)
{
    if (!who.health || !who.touches(vehicle.body.rect())) return false;
    who.reset_trail();
    std::fill(std::begin(who.history), std::end(who.history), 0u);
    who.history_at = 0;
    settle(who);
    sound_at(0x50, who.body.x, who.body.y, -200);
    return true;
}

void Play::update_vehicles()
{
    for (Actor& a : here_->vehicles) {
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }, {}, nullptr, {}, pusher(a));
        after_move(a);
        a.status &= ~0x200u;
        a.end_tick();
        a.anim.pose = 1;  // 0x432db6
        a.anim.select(motions_, a.right, false);
        a.frame = a.anim.hold(motions_, a.frame);
    }
}

void Play::stand(const Actor& a, bool there)
{
    constexpr uint32_t kLeftSide = 0x2000, kRightSide = 0x4000;  // these can be climbed
    if (!a.solid()) return;
    Rock& rock = here_->scene.rock();
    Rect r = a.body.rect();
    r = {(r.left + 3) & ~3, r.top, (r.right & ~3) - 1, r.bottom & ~3};
    if (a.def().flags & kLeftSide) rock.set_side(r.left, r.top, r.bottom, there), r.left += 4;
    if (a.def().flags & kRightSide) rock.set_side(r.right, r.top, r.bottom, there), r.right -= 4;
    if (there)
        rock.set(r, kBody);
    else
        rock.clear(r, kBody);
}

// 0x41d072, 0x41c892: containers in the way are moved along, and those behind them.
int Play::push(Actor& by, int dx, bool chain)
{
    constexpr uint32_t kPushing = 8;
    Rect r = by.body.rect();
    if (!chain && by.heavy()) r.top -= 0x10, r.bottom -= 8;
    r.left += dx, r.right += dx;
    by.status |= kPushing;
    for (auto a = here_->props.rbegin(); dx && a != here_->props.rend(); ++a) {
        if (!a->solid() || (a->status & kPushing)) continue;
        const Rect o = a->body.rect();
        const int left = o.right - r.left, right = r.right - o.left;
        if (left < 1 || right < 1 || o.bottom - r.top < 1 || r.bottom - o.top < 1) continue;
        int way = left < right ? -left : right;
        if (a->heavy() || (((a->result & 0x2000) || a->floor) && !(way = push(*a, way, true)))) {
            dx = 0;
            break;
        }
        stand(*a, false);
        a->shove(here_->scene.rock(), way);
        stand(*a, true);
    }
    by.status &= ~kPushing;
    return dx;
}

void Play::rest(Actor& prop)
{
    prop.anim.pose = prop.result & 0xc000000 ? 1 : 0;
    prop.anim.select(motions_, prop.right, false);
    prop.frame = prop.anim.hold(motions_, prop.frame);
}

void Play::update_props()  // 0x4342aa
{
    for (auto at = here_->props.begin(); at != here_->props.end();) {
        Actor& a = *at;
        stand(a, false);
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }, {}, nullptr, {}, pusher(a));
        after_move(a);
        a.status &= ~0x200u;
        a.end_tick();
        stand(a, true);
        rest(a);
        if (a.health) {
            ++at;
            continue;
        }
        stand(a, false);
        a.status |= 0x10;  // 0x41cbb8
        wreck(std::move(a), -1);  // 0x4344c0
        drop_items(assets_.exe, item_flight_, here_->wrecks.front(), items_, machine_);
        at = here_->props.erase(at);
    }
}

// 0x43360f: nobody survives in the vehicle itself, but its rider does.
void Play::wreck(Actor&& a, int list)
{
    constexpr size_t kMostWrecks = 9;
    count(Progress::Wrecks);
    quiet(a);
    a.turn_coat();
    a.status |= 2;
    a.reset_trail();
    a.alarm = 0;
    blow_up(a, 8, list);
    shake(12, Quaking);
    sound_at(0x1e, a.body.x, a.body.y);
    auto& wrecks = here_->wrecks;  // 0x425538
    if (wrecks.size() >= kMostWrecks) {
        quiet(wrecks.back());
        wrecks.pop_back();
    }
    wrecks.push_front(std::move(a));
}

void Play::update_wrecks()
{
    for (Actor& a : here_->wrecks) {
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }, {}, nullptr, {}, pusher(a));
        after_move(a);
        a.end_tick();
        if (is_prop(a)) {
            rest(a);
            continue;
        }
        smoke(a, 7, kPoisonSmoke, kPoisonSmokeInRain, -0x20000);
        const Heard h = hear(a.body.x, a.body.y, -200, 0x1000);
        if (!a.suffering)
            start_loop(a.suffering, 0x20, a.body, -200, 0x1000);
        else
            sounds_.place(a.suffering, h.volume, h.pan, h.pitch);
        a.anim.pose = 1;
        a.anim.select(motions_, a.right, false);
        a.frame = a.anim.hold(motions_, a.frame);
    }
}

// The sounds of a vehicle with somebody inside, and rain splashing off it (0x432db6).
void Play::drive(Actor& a)
{
    const int* sounds = std::find_if(std::begin(kVehicles), std::end(kVehicles), [&](const Vehicle& v) { return v.def == a.def().va; })->sounds;
    const int x = a.body.x, y = a.body.y, volume = a.status & 0x100 ? 0 : -200;
    const auto loop = [&](uint32_t& handle, int id) {
        if (id == 0xff || silent()) return;
        const Heard h = hear(x, y, volume, 0x1000);
        if (!handle)
            handle = sounds_.play(id, true, std::max(h.volume, -9999), h.pan, h.pitch);
        else
            sounds_.place(handle, h.volume, h.pan, h.pitch);
    };
    loop(a.engine, sounds[0]);
    if ((a.result & 0x12) == 0x12) {
        if ((a.result & 0x10002000) == 0x10000000 && here_->scene.conditions().rain == 2 && !(a.def().flags & 0x40000)) {
            const int r = machine_.level_random();
            const Rect box = a.body.rect();
            const uint32_t look = kSplash + (a.right ? 0x28 : 0x50);
            if (!(r & 3)) flash(look, box.right - 8, y);
            if (!(r & 12)) flash(look, box.left + 8, y);
        }
        loop(a.steps, sounds[1]);
    } else if (a.steps) {
        sounds_.stop(std::exchange(a.steps, 0));
    }
    if ((a.result & 0xc0000) && !(tick_ & 3)) sound_at(sounds[3], x, y, volume);
    if (a.result & 0x80) sound_at(sounds[2], x, y, volume);
    if (a.result & 0x80000000) sound_at(sounds[4], x, y, volume);
}

// 0x41e92a: a flash and eight pieces.
void Play::blow_up(const Actor& a, int pieces, int list, uint32_t blast)  // 0x41e92a
{
    if (blast) {
        Shot s;
        s.weapon = armoury_.blast(blast);
        loose_blasts_.emplace_back(motions_, s, a.body.x, a.body.y);
        loose_blasts_.back().side = a.right ? 1 : -1;
    } else if (!a.def().wreck_flash) {
        return;
    } else {
        flash(a.def().wreck_flash, a.body.x, a.body.y);
    }
    const Rect r = a.body.rect();
    for (int i = 0; i < pieces; ++i) throw_piece((r.left + r.right) / 2, (r.top + r.bottom) / 2, list);
    sound_at(0x1e, a.body.x, a.body.y);
}

// What everybody's movement leads to (in 0x419c4f), also that of empty vehicles and the dead:
// a long shot ends when nobody shoots any more (0x41b85c).
void Play::after_move(Actor& a)
{
    if (!a.shoot_ticks) hush(a);
    splash(a);
}

// What happens at the surface and below it.
void Play::splash(const Actor& a)
{
    const Actor::Dip& d = a.dip;
    if (!d.water) return;
    const std::optional<Pond> pond = here_->scene.pond_at(d.box);
    if (!pond) return;
    const int top = d.box.top, y = here_->scene.rock().surface(d.x, d.y, pond->surface), volume = a.status & 0x100 ? 0 : -200;
    uint32_t& effects = const_cast<Actor&>(a).effects;
    if (y < top) {
        if (!a.health || y + 24 >= top || (machine_.random() & 15)) return;
        const int x = d.x - 2 + (machine_.random() & 3);
        flash(pond->bubble, x, top - 2 + (machine_.random() & 3));
        effects_.back().bubble = true;
        effects_.back().vy = -0x40000;
    } else if (!d.again) {
        flash(d.plunges ? pond->plunge : pond->splash, d.x, y);
        if (d.plunges) return sound_at(0x4f, d.x, d.y, volume);
        if (!(effects & 0x10000) && !(a.status & 0x200)) sound_at(0x54, d.x, d.y, volume);
        effects |= 0x10000;
    } else if (a.health && (d.water & 2)) {
        const int r = machine_.random();
        if (!(r & 3)) {
            flash(pond->splash, d.x, y);
            if (!(effects & 0x10000) && (a.status & 0x100)) sound_at(0x54, d.x, d.y, 0, any_pitch());
            effects |= 0x10000;
        }
        if (!(a.def().traits & kVehicle)) return;
        if (!(r & 0xc)) flash(pond->splash, d.box.right, y);
        if (!(r & 0x30)) flash(pond->splash, d.box.left, y);
    }
}

Squad Play::squad()
{
    Squad all;
    if (player_.health) {
        all.push_back(&player_);
        for (auto s = outside(squad_, aboard_); s != squad_.end(); ++s) all.push_back(&s->actor);
    }
    for (Soldier& s : sent_) all.push_back(&s.actor);
    return all;
}

const Actor* Play::find_friend(int id) const
{
    if (id == kPlayerId) return &player_;
    for (const Soldier& s : squad_)
        if (s.id == id) return &s.actor;
    return nullptr;
}

// 0x42e2aa: to the end of the squad. `turned`: straight from the enemy.
void Play::join(Soldiers& from, Soldiers::iterator who, bool turned)
{
    Actor& a = who->actor;
    a.reset_trail();
    std::fill(std::begin(a.history), std::end(a.history), 0u);
    a.history_at = 0;
    a.status = (a.status & ~0x80u) | 0xc000;
    a.weapon = a.bombs = nullptr;
    a.sends = nullptr;
    if (turned) {
        a.hit |= 0x800;
        a.stunned = 12;
    }
    a.hit &= ~0x300u;
    for (const Kind& k : kKinds)
        if (k.def == a.def().va && k.friend_def) {
            a.set_definition(k.friend_def);
            a.reach = 80;
            a.max_health = a.def().health;
        }
    who->ticks = 0;
    sound_at(0x4e, a.body.x, a.body.y);
    squad_.splice(squad_.end(), from, who);
    arm();
}

void Play::pick_up()  // 0x4251a2
{
    if (rider_ || squad_.size() >= size_t(kMostFollowers)) return;
    for (auto w = here_->waiting.begin(); w != here_->waiting.end(); ++w)
        if (w->actor.touches(player_.body.rect())) return join(here_->waiting, w, false);
}

void Play::swap()  // 0x41d7d2: the first follower goes to the end
{
    if (rider_ || squad_.size() < 2 || (player_.result & 0x20000003) != 3) return;
    Actor& a = squad_.front().actor;
    a.place(a.body.x, a.body.y);  // starts anew where it stands
    squad_.splice(squad_.end(), squad_, squad_.begin());
    player_.hit |= 0x800;
    swapped_ = true;
    sound_at(0x42, player_.body.x, player_.body.y);
    arm();
}

// Which weapon and grenades the player has (0x41e631, 0x41e67f), and who takes
// the harm: always the last follower (0x41cfaa).
void Play::arm()
{
    Actor& me = rider_ ? *rider_ : player_;
    me.weapon = armoury_.get(me.def().weapon);
    me.bombs = nullptr;
    me.rounds = me.bomb_rounds = nullptr;
    me.bearer = nullptr;
    Soldier* const first = const_cast<Soldier*>(first_ally());
    me.sends = first && is_runner(first->actor.def().va) ? &first->sent : nullptr;
    const auto out = outside(squad_, aboard_);
    if (rider_) {
        bear(&me, squad_.begin(), out);
        bear(nullptr, out, squad_.end());
    } else {
        bear(&me, squad_.begin(), squad_.end());
    }
    for (Soldier& s : squad_) {
        Actor& a = s.actor;
        // The stronger ones use their weapon themselves too (0x42fe43).
        const int own = (a.def().traits & 0x20000) && s.ammo ? arms_of(a.def().va) : 0;
        a.weapon = own > 1 ? armoury_.get(a.def().weapon) : nullptr;
        a.bombs = own == 1 ? armoury_.get(a.def().weapon) : nullptr;
        a.rounds = a.bomb_rounds = &s.ammo;
    }
    const int arms = first && first->ammo ? arms_of(first->actor.def().va) : 0;
    if (arms > 1) {
        me.weapon = armoury_.get(first->actor.def().weapon);
        me.rounds = &first->ammo;
    } else if (arms) {
        if (!(first->actor.result & 0x20000000)) me.weapon = nullptr;
        me.bombs = armoury_.get(first->actor.def().weapon);
        me.bomb_rounds = &first->ammo;
    }
    me.bomb_price = 0;
    if (world() == kLastWorld && master_) {  // 0x43a9bb, 0x43adf1: only money is thrown here
        me.weapon = nullptr;
        me.bombs = me.status & 0x60 ? nullptr : armoury_.get(kMoneyBomb);
        me.bomb_rounds = &money_;
        me.bomb_price = kMoneyThrown;
    } else if (!master_ && !demo_) {
        me.bombs = nullptr;
    }
    if (!rider_) return;
    player_.weapon = me.weapon;
    player_.bombs = me.bombs;
    player_.sends = me.sends;
    player_.rounds = me.rounds;
    player_.bomb_rounds = me.bomb_rounds;
    player_.bomb_price = me.bomb_price;
    player_.bearer = nullptr;
    player_.crew = arms_in(squad_, aboard_);
}

// Who lends the weapon: in a vehicle only somebody inside does (0x433b96).
const Play::Soldier* Play::first_ally() const
{
    return squad_.empty() || (rider_ && !aboard_) ? nullptr : &squad_.front();
}

// Its place in the original's list, with the empty slots.
int Play::Place::slot(Soldiers::const_iterator e) const
{
    int n = gaps;
    for (auto i = enemies.begin(); i != e; ++i) n += 1 + i->gaps_after;
    return n;
}

void Play::Place::vacate(Soldiers::iterator e)
{
    gaps_before(e) += std::exchange(e->gaps_after, 0) + 1;
}

void Play::Place::drop(Soldiers::iterator e)
{
    gaps_before(e) += e->gaps_after;
    enemies.erase(e);
}

// 0x42e0ab, 0x42dbc1: it stops fighting and waits for the player. `who` is the
// leader itself or one of its followers. Gives the one that did: a strong leader
// lets its last follower go instead. Another one leaves its squad to the next.
Play::Soldiers::iterator Play::turn(Soldiers::iterator leader, Soldiers::iterator who)
{
    Soldiers& row = leader->followers;
    Soldiers* from = &row;
    if (who != leader && leader->mark) --leader->mark->followers;
    if (who == leader) {
        Actor& a = who->actor;
        if (!row.empty() && (a.def().traits & kStrong) && !(a.hit & 0x200)) {
            a.hit &= ~0x100u;
            a.status |= 0xc000;
            return turn(leader, std::prev(row.end()));
        }
        from = &here_->enemies;
        Mark* const mark = std::exchange(who->mark, nullptr);
        if (mark) mark->spent = true;
        if (!row.empty()) {
            const auto heir = row.begin();
            heir->mark = mark;
            heir->gaps_after = std::exchange(who->gaps_after, 0);
            here_->enemies.splice(leader, row, heir);
            heir->followers = std::move(row);
            row.clear();
            heir->actor.status |= 1;
            heir->control = who->control;
            std::swap(heir->id, who->id);  // shots on their way report to the same mind
            muster(*heir);
        } else {
            here_->vacate(who);
        }
    }
    Actor& a = who->actor;
    quiet(a);
    a.reset_trail();
    a.turn_coat();
    a.bearer = nullptr;
    a.status |= 0xc080;
    who->ticks = kWait;
    here_->waiting.splice(here_->waiting.begin(), *from, who);
    if (from == &row) muster(*leader);
    muster(*who);  // on its own now, without the bombs of its first follower (0x41e67f)
    return who;
}

void Play::update_waiting()  // the end of 0x42dbc1
{
    for (auto at = here_->waiting.begin(); at != here_->waiting.end();) {
        const auto s = at++;
        Actor& a = s->actor;
        if (a.status & 2) {  // it exploded in the last tick; the original skips the next one in this tick (0x412aa3)
            here_->waiting.erase(s);
            if (at != here_->waiting.end()) ++at;
            continue;
        }
        tend_runner(a);
        a.begin_tick();
        a.leave_trail(a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }));
        after_move(a);
        a.status &= ~0x200u;
        if (!a.health && is_runner(a.def().va)) {
            die(a);
            a.turn_coat();
            a.status |= 2;
            continue;
        }
        a.end_tick();
        a.status |= 0xc000;
        if ((a.def().traits & 0x100000) || --s->ticks) continue;  // some wait for ever
        a.status = (a.status & ~0x80u) | 0x201;
        s->control = PostControl(tick_ & 1 ? PostControl::Chase : PostControl::Earth, no_post());
        s->control.stand_at(a.body);
        here_->enemies.splice(here_->enemies.end(), here_->waiting, s);
    }
}

void Play::update_bodies(int side)
{
    auto& bodies = here_->bodies[side];
    for (auto at = bodies.begin(); at != bodies.end();) {
        Actor& a = *at;
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; });
        after_move(a);
        if (a.status & 2) {
            a.end_tick();
            ++at;
            continue;
        }
        // It was in the squad of somebody who died in the last tick, and dies itself now.
        die(a);
        if (a.def().va == kGhost || is_runner(a.def().va)) {
            at = bodies.erase(at);
            continue;
        }
        a.turn_coat();
        a.status |= 2;
        // It moves to the front; the original then comes to the one before it once more (0x412aa3).
        const auto next = at == bodies.begin() ? at : std::prev(at);
        bodies.splice(bodies.begin(), bodies, at);
        at = next;
    }
}

// 0x43b2fd: five medals make an ordinary one a strong one, with what it has.
void Play::promote(Soldier& s)
{
    Actor& a = s.actor;
    a.set_definition(a.def().va + 5 * 0xf8);
    a.max_health = a.def().health;
    s.medals = 0;
    flash(kPromoted, a.body.x, a.body.y);
    effects_.back().follows = s.id;
    effects_.back().behind = true;
    a.hit |= 0x1000;
    sound_at(0x4d, a.body.x, a.body.y);
    arm();
}

void Play::update_squad()  // 0x4196af
{
    const Actor* ahead = &player_;
    for (auto at = outside(squad_, aboard_); at != squad_.end();) {  // the others sit inside
        const auto s = at++;
        Actor& a = s->actor;
        if (is_runner(a.def().va)) {  // 0x436fde
            tend_runner(a);
            if (std::exchange(s->sent, false) && !(a.effects & 0x10)) {
                a.right = player_.right;
                sound_at(0x50, a.body.x, a.body.y);
                a.bearer = nullptr;
                s->control = PostControl(PostControl::Sent, no_post());
                s->control.start_run(a, kSentTicks, machine_);
                sent_.splice(sent_.end(), squad_, s);
                arm();
                continue;
            }
        }
        const bool ghost = a.def().va == kGhost;
        if (ghost && !(a.status & 0x200) && ++s->ticks > kGhostLife) a.health = 0;  // 0x4394bd
        // Each walks in the steps of the one before it.
        const Actor& leader = *ahead;
        const Rect stood = a.body.rect();
        const bool first = s == outside(squad_, aboard_);
        bool boards = false;
        a.begin_tick(&leader);
        a.leave_trail(a.move(here_->scene.rock(), {}, {}, &leader, [&] { return boards = climb_in(a, leader); }), &leader);
        if (boards) {
            ++aboard_;
            arm();
        }
        after_move(a);
        a.status &= ~0x200u;
        if (!boards) fire(a, 1, -1);
        if (!a.health) {
            aboard_ -= boards;
            die(a);
            bury(std::move(a), 1);
            squad_.erase(s);
            arm();
            continue;
        }
        finish_tick(a, stood, int(std::distance(s, squad_.end())));
        ahead = &a;
        if (boards) continue;
        if (s->medals == kMostMedals && a.health) promote(*s);
        if (!s->speech.empty() && a.health && (a.result & 0x2003) == 3) {  // 0x431eb8
            if (!s->speech_wait) {
                sound_at(0x43, a.body.x, a.body.y, 0, any_pitch());
                say(a.body.x, a.body.y - 32, s->speech, s->speech_tiles, 400, 0, -0x5555);
                s->speech_wait = -1;
            } else if (!first) {
                s->speech_wait = 25;
            } else if (s->speech_wait > 0) {
                --s->speech_wait;
            }
        }
        if (a.def().va == kSupplier) supply(*s, first);
    }
}

// The first in the row heals one of the others at a time (0x43168a).
void Play::supply(Soldier& s, bool first)
{
    Actor& a = s.actor;
    Actor* who = nullptr;
    int id = kPlayerId;
    if (first && !rider_ && s.ammo && (a.result & 0x20002003) == 3) {  // a vehicle and those behind it get nothing
        const auto ill = [](const Actor& o) { return o.max_health - o.health > 0x10000; };
        if (ill(player_)) who = &player_;
        for (auto o = std::next(squad_.begin()); !who && o != squad_.end(); ++o)  // never himself (0x431713)
            if (ill(o->actor)) who = &o->actor, id = o->id;
    }
    if (!who) {
        if (a.status & 0x1000) a.hit |= 0x400;
        if (a.engine) sounds_.fade(std::exchange(a.engine, 0), -600);
        return;
    }
    who->change_health(0x10000);
    if (!(tick_ & 7)) {
        flash(kHealed, who->body.x, who->body.y);
        effects_.back().follows = id;
        effects_.back().behind = true;
        if (!(tick_ & 15)) who->hit |= 0x1000;
    }
    s.ammo = std::max(s.ammo - 0x4000, 0);
    if (a.status & 0x1000) return;
    a.hit |= 0x800;
    if (!a.engine) start_loop(a.engine, 0x3e, a.body, -200, 0x1000);
}

int Play::world() const { return std::tolower(level()[0]) - 'a'; }  // 0x4263ec

Actor Play::runner(int x, int y, bool right)  // 0x436dc3
{
    Actor a(motions_, runner_def(assets_.exe, world()), x, y);
    a.status |= 0x2201;
    a.health = kRunnerHealth;
    a.right = false;
    a.reset_trail();
    a.right = right;
    a.anim.select(motions_, right, false);
    if (!a.right) a.anim.left = 1;
    return a;
}

// Those who run into someone from the other side explode (0x436fde).
void Play::tend_runner(Actor& a)
{
    if (!is_runner(a.def().va)) return;
    const bool enemy = a.status & 0x200;
    if (!enemy) {
        a.set_definition(kRunner);
        if (!(a.floor & 0x40)) a.status &= ~0x2000u;  // solid things stop it, once it is out of them
    }
    Soldiers::iterator leader, who;
    if (a.status & 0x80) {  // a turned one that waits belongs to nobody and explodes at both sides, before anybody can pick it up
        if ((a.status & 0x201) && (first_enemy(a.body.rect(), leader, who) || first_at(squad(), a.body.rect()))) a.health = 0;
        return;
    }
    if (enemy ? first_at(squad(), a.body.rect()) : a.status & 1 ? first_enemy(a.body.rect(), leader, who) : nullptr) a.health = 0;
}

void Play::update_sent()
{
    for (auto at = sent_.begin(); at != sent_.end();) {
        const auto s = at++;
        Actor& a = s->actor;
        tend_runner(a);
        const Rect stood = a.body.rect();
        a.begin_tick();
        a.leave_trail(a.move(here_->scene.rock(), [&](uint8_t floor, uint32_t now) {
            const uint32_t action = s->control.decide(a, floor, now, {}, tick_, machine_);
            if (s->control.gives_up) a.health = 0;
            return action;
        }));
        after_move(a);
        a.status &= ~0x200u;
        if (!s->key_hole) a.status |= 0x101;
        if (s->control.arrived) turn_key(*s->key_hole);
        if (!a.health) {
            die(a);
            sent_.erase(s);
            continue;
        }
        finish_tick(a, stood, 1);
        if (s->control.leaves) {
            quiet(a);
            sent_.erase(s);
        }
    }
}

Wind Play::wind() const { return {here_->scene.conditions().wind, here_->scene.conditions().wind_dir == 1}; }

Play::Heard Play::hear(int x, int y, int volume, int pitch) const
{
    if (silent()) return {-10000, 0, pitch};
    const int dx = x - player_.body.x, dy = std::abs(y - player_.body.y);
    int pan = 0;
    if (std::abs(dx) > 160) pan = (dx < 0 ? dx + 160 : dx - 160) * 100 >> 4;
    if (std::abs(dx) > 320) volume += (320 - std::abs(dx)) * 100 >> 4;
    if (dy > 160) volume += (160 - dy) * 100 >> 3;
    if ((player_.result & 0x6000) == 0x2000) pitch -= pitch >> 2;  // under water
    return {volume, std::clamp(pan, -10000, 10000), pitch};
}

void Play::sound_at(int id, int x, int y, int volume, int pitch)
{
    if (id == 0xff) return;
    const Heard h = hear(x, y, volume, pitch);
    if (h.volume > -10000) sounds_.play(id, false, h.volume, h.pan, h.pitch);
}

void Play::flash(uint32_t sequence, int x, int y)
{
    if (!sequence) return;
    Effect e{x, y, {}, motions_.step(sequence, 0).frame};
    e.anim.sequence = sequence;
    e.anim.ticks = e.anim.left = motions_.step(sequence, 0).ticks;
    effects_.push_back(e);
}

// 0x447c2b. The balloon grows upwards and to both sides from its tail at x, y.
void Play::say(int x, int y, const std::string& text, uint32_t tiles, int ticks, int vx, int vy)
{
    Effect e{x, y, {}, 0};
    const TextSize size = speech_size(text);
    e.text = text;
    e.tiles = tiles;
    e.columns = std::max(size.width - 1, 0) / 16;
    e.rows = std::max(size.height - 1, 0) / 16;
    e.ticks = ticks + 1;
    e.rises = e.behind = true;
    e.vx = vx, e.vy = vy;
    effects_.push_back(std::move(e));
}

void Play::draw_balloon(Canvas& canvas, const Effect& e)  // 0x44824c
{
    const int dx = canvas.area().left - camera_x_, dy = canvas.area().top - camera_y_;
    const Rect box = e.balloon();
    for (int row = 0; row < e.rows + 2; ++row)
        for (int column = 0; column < e.columns + 2; ++column) {
            const auto part = [](int i, int inner) { return i == 0 ? 0 : i <= inner ? 1 : 2; };
            const int first = row == 0 ? 7 : row <= e.rows ? 4 : 1;
            assets_.draw_tile(canvas, e.tiles + uint32_t(first + part(column, e.columns)), box.left + column * 16 + dx, box.top + row * 16 + dy);
        }
    assets_.draw_tile(canvas, e.tiles, e.x + dx, e.y - 16 + dy);
    const int height = box.bottom - box.top;
    draw_speech(canvas, e.text, e.x + dx, e.y + (height - speech_size(e.text).height - 16) / 2 - height + 1 + dy, kSpeechColor);
}

// 0x44714c: the switch key uses what the player stands at, and shows its message,
// once until the player walks away.
void Play::stand_at(const Object* o)
{
    if (o != sign_) sign_ticks_ = 0, sign_read_ = false;
    sign_ = o;
    if (!o) return;
    if (!(player_.intent & 0x10)) {
        sign_ticks_ = std::min(sign_ticks_ + 1, 100);
        return;
    }
    const auto s = here_->scene.sign(*o);
    if (s) use_key(*o, *s);
    if (std::exchange(sign_read_, true) || !s || !s->message) return;
    say(s->balloon_x, s->balloon_y, assets_.exe.resource_string(s->message), s->balloon_tiles, 150, 0, -0x5555);
    sounds_.play(0x51);
}

void Play::use_key(const Object& o, const Scene::Sign& s)
{
    using Sign = Scene::Sign;
    if (s.hidden) return;
    if (s.kind == Sign::KeyHole) {
        const auto who = std::find_if(outside(squad_, aboard_), squad_.end(), [](const Soldier& f) { return f.actor.def().va == kKeyMan; });
        if (who == squad_.end()) return sound_at(0x3c, o.x, o.y);
        Post there;
        there.x = o.x, there.y = o.y;
        who->control = PostControl(PostControl::Errand, there);
        who->key_hole = &o;
        sent_.splice(sent_.end(), squad_, who);
        arm();
        return sound_at(0x3f, o.x, o.y);
    }
    if (s.kind != Sign::SaveBox && s.kind != Sign::Lamp) return;
    int& busy = here_->scene.busy()[&o];
    if (busy) return;
    if (money_ < s.cost) {
        if (s.kind != Sign::Lamp) return sound_at(0x3c, o.x, o.y);
        Shot burst;  // it goes on all the same, but not without a bang
        burst.weapon = armoury_.blast(kLampBlast);
        loose_blasts_.emplace_back(motions_, burst, (s.rect.left + s.rect.right) / 2, (s.rect.top + s.rect.bottom) / 2 + 16);
        turn_key(o);
        return sound_at(0x1c, o.x, o.y);
    }
    busy = 25;
    sign_ticks_ = 100;
    turn_key(o);
    if (s.cost) pay(s.cost, o.x, o.y, s.rect.top - 8);
    else sound_at(0x3f, o.x, o.y);
}

void Play::turn_key(const Object& o)  // 0x4477d6
{
    if (o.text.at("switch") == "NULL") return;
    sound_at(0x32, o.x, o.y);
    here_->scene.switches().operate(o.text.at("switch"), int8_t(o.num.at("value")));
}

void Play::pay(int cost, int x, int y, int top)
{
    money_ -= cost;
    count(Progress::Spent, cost);
    sound_at(0x38, x, y);
    show_price(cost, x, top);
}

void Play::show_price(int amount, int x, int top)
{
    Effect e{x + (machine_.random() >> 6), top, {}, 0};
    e.text = std::to_string(amount);
    e.price = e.behind = true;
    e.ticks = 13;
    effects_.push_back(std::move(e));
}

void Play::update_boxes()  // 0x446f48
{
    for (const Object* o : here_->scene.turned_doors()) sound_at(0x32, o->x, o->y);
    for (auto& [o, ticks] : here_->scene.busy())
        if (ticks && here_->scene.sign(*o)->kind == Scene::Sign::SaveBox && --ticks == 0) wants_to_save_ = true;
    if (here_->money_box) update_money_box();
}

// The end of the game is a box that takes money, which the player's bombs are made of there.
bool Play::strike_money_box(const Shot& s, int list)  // 0x447613
{
    const Object* const o = here_->money_box;
    if (!o || !(s.weapon->damage_kind & 0x80000000)) return false;
    const Rect box = here_->scene.sign(*o)->rect, r = s.body.rect();
    if (r.left >= box.right || box.left >= r.right || r.top >= box.bottom || box.top >= r.bottom) return false;
    sound_at(0x38, o->x, o->y);
    show_price(kCoin, o->x, box.top);
    here_->scene.switches().operate(o->text.at("switch"), int8_t(o->num.at("value")));
    box_money_ += kCoin;
    end_at_thing(s, list);
    return true;
}

void Play::update_money_box()  // 0x446f48
{
    const Object& o = *here_->money_box;
    const std::string& light = o.text.at("switch");
    if (player_.body.y >= o.y + 32) return;
    glide_to_ = {o.x, o.y};
    here_->scene.switches().set(light, 0);
    if (money_) return;
    const bool rich = box_money_ > 9999;
    if (!box_ticks_) {
        if (!box_money_) return;
        box_ticks_ = 200;
        transform(1);
    } else if (box_ticks_ < 0) {
        if (!rich) return;
        if (!(machine_.random() & 7)) butterfly(o.x, here_->scene.sign(o)->rect.top);
        here_->scene.switches().operate(light, int8_t(o.num.at("value")));
    } else if (--box_ticks_ == 125) {
        transform(2);
    } else if (!box_ticks_) {
        box_ticks_ = -1;
        caption_ = {0x8001, rich ? 0x8008u : 0x8111u, {}, 0, 250};
        end_game();
    }
}

void Play::transform(int state)  // message 0x13, 0x43a9bb
{
    transformation_ = state;
    if (state != 2) return;
    sound_at(0x50, player_.body.x, player_.body.y);
    flash(kTransforming, player_.body.x, player_.body.y);
    effects_.back().follows = kPlayerId;
    effects_.back().behind = true;
    const Rect r = player_.body.rect();
    butterfly((r.left + r.right) / 2, (r.top + r.bottom) / 2);
}

void Play::butterfly(int x, int y)  // 0x44c244
{
    constexpr int kSpeeds[8] = {-0x8000, -0x10000, -0x18000, -0x20000, 0x8000, 0x10000, 0x18000, 0x20000};
    flash(kButterfly, x, y);
    Effect& e = effects_.back();
    e.butterfly = e.behind = true;
    e.vx = kSpeeds[machine_.random() & 7];
    e.vy = -0x20000;
}

void Play::end_game()  // message 5, 0x4551bf
{
    ending_ = Waiting;
    ending_ticks_ = 0;
    if (music_handle_) sounds_.fade(std::exchange(music_handle_, 0), -400);
    play_music(kEndingMusic);
}

// Four things for each person: a picture of the task and its name, one of the person and theirs.
// True while the last of them is not out of the picture. All of it is in HDKWIN.exe.
bool Play::draw_credits(Canvas& canvas, uint32_t table, int& y) const  // 0x458693
{
    const Exe& exe = assets_.exe;
    const int x = 0x80, top = canvas.area().top, bottom = canvas.area().bottom;
    for (; exe.u32(table); table += 16, y += 0x80) {
        if (y >= bottom || y + 0x80 < top) continue;
        const auto put = [&](uint32_t tile, int at) {
            const auto size = assets_.tile_rect(tile);
            assets_.draw_tile(canvas, tile, x - size.w / 2, at);
            return at + size.h;
        };
        int at = put(exe.u32(table), y) + 6;
        draw_tile_text(canvas, assets_, exe.str(exe.u32(table + 4)), kSmallFont, x, at, Align::Centre);
        at = put(exe.u32(table + 8), at + 12 + assets_.tile_rect(kSmallFont + ' ').h) + 4;
        draw_tile_text(canvas, assets_, exe.str(exe.u32(table + 12)), kLargeFont, x, at, Align::Centre);
    }
    return y > top;
}

void Play::draw_ending(Canvas& canvas)  // 0x454908, 0x45888d
{
    const int bottom = canvas.area().bottom;
    if (ending_ == Waiting) {
        if (++ending_ticks_ > 250) ending_ = Credits, ending_ticks_ = 0;
    } else if (ending_ == Credits) {
        int y = bottom - ending_ticks_;
        draw_credits(canvas, kCredits, y);
        y += 0xa0;
        if (draw_credits(canvas, kLastCredit, y)) {
            ++ending_ticks_;
        } else {
            ending_ = Copyright;
            ending_ticks_ = 0;
            if (music_handle_) sounds_.finish(music_handle_);
        }
    } else if (ending_ == Copyright) {
        const auto emblem = assets_.tile_rect(0x8002);
        const int y = bottom - 32 - emblem.w, x = 40 + emblem.w;
        assets_.draw_tile(canvas, 0x8002, 32, y);
        assets_.draw_tile(canvas, 0x8130, x, y - 2);
        draw_tile_text(canvas, assets_, assets_.exe.resource_string(4), kSmallFont, x, y + emblem.h - 2 * assets_.tile_rect(kSmallFont + ' ').h, Align::Left);
        assets_.draw_tile(canvas, 0x8009, (Canvas::kWidth - assets_.tile_rect(0x8009).w) / 2, view_.top + view_.height / 2 - 64);
    }
}

void Play::update_effects()
{
    const Wind blow = wind();
    std::erase_if(effects_, [&](Effect& e) {
        if (e.price) {  // 0x417825
            e.y -= 2;
            return --e.ticks == 0;
        }
        if (e.bubble) {  // 0x416bed
            if (here_->scene.rock().at(e.x >> 2, (e.y - 24) >> 2) != kWater) return true;
            if (e.vy > -0x80000) e.vy -= 0x3333;
            e.fraction_y += e.vy;
            e.y += e.fraction_y >> 16;
            e.fraction_y &= 0xffff;
            e.frame = e.anim.advance(motions_, e.frame);
            return false;
        }
        if (e.butterfly) {  // 0x44c510
            if (e.y < 0) return true;
            int vx = machine_.random() & 1 ? 0 : e.vx;
            if (blow.strength && here_->scene.rock().open_sky(e.x, e.y)) vx += (blow.strength == 2 ? 0x40000 : 0x18000) * (blow.left ? -1 : 1);
            e.fraction_x += vx;
            e.x += e.fraction_x >> 16;
            e.fraction_x &= 0xffff;
            e.fraction_y += e.vy;
            e.y += e.fraction_y >> 16;
            e.fraction_y &= 0xffff;
            e.frame = e.anim.advance(motions_, e.frame);
            return false;
        }
        if (e.text.empty() && !e.ticks && e.anim.finished(motions_)) return true;
        if (e.follows >= 0) {
            const Actor* who = find_friend(e.follows);
            if (!who) return true;
            e.x = who->body.x, e.y = who->body.y;
        }
        if (e.text.empty()) e.frame = e.anim.advance(motions_, e.frame);
        if (!e.rises) return false;
        if (e.y < 0 && e.text.empty()) return true;
        int push = 0;  // 0x416566
        if (!e.text.empty()) {  // 0x4486b9
            const Rect r = e.balloon();
            if (blow.strength && here_->scene.rock().open_sky((r.left + r.right) / 2, (r.top + r.bottom) / 2)) push = (blow.strength == 2 ? 0x18000 : 0x10000) * (blow.left ? -1 : 1);
        } else if (blow.strength && here_->scene.rock().open_sky(e.x, e.y)) {
            push = (blow.strength == 2 ? 0x40000 : 0x18000) * (blow.left ? -1 : 1);
        }
        e.vx = push < e.vx ? std::max(e.vx - 0x4000, push) : std::min(e.vx + 0x4000, push);
        e.fraction_x += e.vx;
        e.x += e.fraction_x >> 16;
        e.fraction_x &= 0xffff;
        e.fraction_y += e.vy;
        e.y += e.fraction_y >> 16;
        e.fraction_y &= 0xffff;
        return e.ticks > 0 && --e.ticks == 0;
    });
}

// Tries what the player stands at. Gives the ground after going through an exit.
const Rock* Play::use()
{
    Scene& scene = here_->scene;
    pick_up();
    const Object* o = scene.usable(player_.body.rect(), player_.intent & 0x10, player_.right, player_.def().traits & kVehicle);
    stand_at(o && o->cls == "CMapKey" ? o : nullptr);
    if (!o) {
        if (player_.intent & 0x10) swap();
        return nullptr;
    }
    if (o->cls == "CExit" || o->cls == "CExitFlg") {
        go_through(*o);
        return &here_->scene.rock();
    }
    if (o->cls == "CMapKey") return nullptr;
    if (o->cls == "CVending") return buy(*o), nullptr;
    if (o->cls == "CGimkSW") return work(*o), nullptr;
    if (const uint32_t definition = scene.item_definition(*o)) {  // 0x445137
        if (rider_) return nullptr;  // 0x41e7bf: a vehicle cannot pick anything up
        const ItemDef item = load_item(assets_.exe, definition);
        take(item, item.amount);
        sound_at(item.take_sound, o->x, o->y, 0, any_pitch());
    }
    scene.take(*o);
    return nullptr;
}

void Play::go_through(const Object& exit)  // 0x42a917
{
    const std::string now = here_->scene.level().name, next = lower(resolve(exit.text.at("target"), now));
    const std::string arrival = exit.text.at("arrival");
    const int kind = exit.num.at("kind");
    int x = kind & 1 ? player_.body.x - exit.x : 0, y = kind & 2 ? std::min(player_.body.y - exit.y, 0) : 0;
    if (next != now) enter(next);
    const Object* out = nullptr;
    for (const Object& o : here_->scene.level().outs.children)
        if (!out && o.text.count("name") && o.text.at("name") == arrival) out = &o;
    x = out ? x + out->x : player_.body.x;
    y = out ? y + out->y : player_.body.y;
    if (next == now) {  // the followers come after, each when it gets to the door
        player_.body.x = x;
        player_.body.y = y;
        player_.hit |= kThroughDoor;
    } else {  // 0x41d239
        player_.place(x, y);
        for (Soldier& s : squad_) s.actor.place(x, y);
    }
    // Not closer than 16 pixels to the edge of the level (0x40ba51).
    const Rect r = player_.body.rect();
    if (r.right > here_->scene.width() - 16) player_.body.x += here_->scene.width() - 16 - r.right;
    else if (r.left < 16) player_.body.x += 16 - r.left;
    if (r.bottom > here_->scene.height() - 16) player_.body.y += here_->scene.height() - 16 - r.bottom;
    else if (r.top < 16) player_.body.y += 16 - r.top;
}

// 0x43ac97, 0x42f03d, 0x42e3f1. What the player has no use for goes to the
// followers in turn (0x41e7bf).
void Play::take(const ItemDef& item, int amount)
{
    const auto sparkle = [&](uint32_t sequence, int id) {
        const Body& b = find_friend(id)->body;
        flash(sequence, b.x, b.y);
        effects_.back().follows = id;
        effects_.back().behind = true;
    };
    const int x = player_.body.x, y = player_.body.y;
    const auto refill = [&](int& value, int most, int id) {
        const int used = std::min(amount, most - value);
        if (used <= 0) return;
        value += used;
        amount -= used;
        sparkle(kHealed, id);
        (id == kPlayerId ? player_ : *const_cast<Actor*>(find_friend(id))).hit |= 0x1000;  // 0x42e3f1
        const Body& b = find_friend(id)->body;
        sound_at(0x3e, b.x, b.y);
    };
    const auto heal = [&](Actor& a, int id) {
        refill(a.health, a.max_health, id);
        if (item.kind == ItemDef::Glucose) return;
        a.cold = 0;
        a.poison = std::clamp(a.poison + (item.kind == ItemDef::Heat ? 40 : -40), -200, 200);
    };
    switch (item.kind) {
    case ItemDef::Glucose:
    case ItemDef::Heat:
    case ItemDef::Cold:
        heal(player_, kPlayerId);
        for (Soldier& s : squad_)
            if (amount) {
                if (item.kind == ItemDef::Glucose && s.actor.def().va == kSupplier) refill(s.ammo, s.ammo_max, s.id);  // 0x4319a4
                if (amount) heal(s.actor, s.id);
            }
        break;
    case ItemDef::Grenades:
    case ItemDef::Bullets:
    case ItemDef::Laser:
    case ItemDef::Flames:
    case ItemDef::Rockets:
        for (Soldier& s : squad_)
            if (amount && arms_of(s.actor.def().va) == item.kind) refill(s.ammo, s.ammo_max, s.id);
        break;
    case ItemDef::Medal:  // 0x43aee7: only for the ordinary ones
        for (Soldier& s : squad_) {
            if (!arms_of(s.actor.def().va) || (s.actor.def().traits & kStrong)) continue;
            sparkle(kDecorated, s.id);
            s.actor.hit |= 0x1000;
            const int used = std::min(amount, kMostMedals - s.medals);
            s.medals += used;
            amount -= used;
            if (amount) continue;
            s.ammo_max += 16;
            break;
        }
        break;
    case ItemDef::Money:
        money_ += amount;
        count(Progress::Earned, amount);
        sparkle(kPaid, kPlayerId);
        player_.hit |= 0x1000;  // rejoices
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
        here_->scene.switches().set("nurse", 2);  // calls the ghosts in the first level
        hud_.react(Hud::Changed);
        sparkle(kMastered, kPlayerId);
        player_.hit |= 0x1000;
        sound_at(0x5b, x, y);
        break;
    default: break;
    }
}

// 0x44a3f1
void Play::buy(const Object& machine)
{
    const auto v = here_->scene.vending(machine);
    Scene::Sale& sale = here_->scene.sales()[&machine];
    if (!(player_.intent & 0x10)) {
        ++sale.shown;
        return;
    }
    const int world = std::tolower(level()[0]) - 'a';
    const int cost = v->price * int(assets_.exe.u32(kPriceByWorld + 4 * uint32_t(world)));
    if (cost) {
        if (money_ < cost) return sound_at(0x3c, machine.x, machine.y);
        sale.shown = kLabelTicks;
        pay(cost, machine.x, machine.y, v->rect.top);
    }
    ++sale.sold;
    if (!sale.lit) sale.lit = 12;
}

// Before anybody moves, like all scenery (0x4232e4).
void Play::update_covers()  // 0x42b755
{
    constexpr int kStaysOpen = 25;
    const auto inside = [&](const Rect& box) {  // 0x424edd: the leader and the row, not the soldiers sent out
        if (!player_.health || (player_.effects & 2)) return false;
        if (player_.touches(box)) return true;
        return std::any_of(outside(squad_, aboard_), squad_.end(), [&](const Soldier& s) { return s.actor.touches(box); });
    };
    for (auto& [o, cover] : here_->scene.covers()) {
        if (inside(cover.box))
            cover.open = kStaysOpen, cover.shut = false;
        else if (!(cover.shut = !cover.open))
            --cover.open;
    }
}

void Play::update_vending(const Object& machine, Scene::Sale& sale)  // 0x44a119
{
    const Exe& exe = assets_.exe;
    const auto random = [&] { return machine_.level_random(); };
    const bool later_world = std::tolower(level()[0]) - 'a' > 1;
    if (sale.lit && --sale.lit == 0) {
        const auto v = here_->scene.vending(machine);
        const int x = machine.x, top = v->rect.top;
        if (!v->item && v->kind == Scene::Vending::Switch) {
            if (sale.sold) {
                sound_at(0x3f, x, machine.y);
                --sale.sold;
                sale.lit = 12;
                for (const Object& child : machine.children) work(child);
            }
        } else {
            puff(kServed, x, top);
            sound_at(0x3d, x, machine.y);
            for (; sale.sold; --sale.sold) {
                uint32_t goods = v->item, extra = 0;
                const Weapon* extra_flight = &item_flight_;
                if (v->kind == Scene::Vending::Goods && later_world && !(random() & 7))
                    extra = kSkull, extra_flight = &skull_flight_;
                else if (v->kind == Scene::Vending::Lottery)
                    goods = exe.u32(kPrizes + 4 * uint32_t(random() & 7));
                else if (v->kind == Scene::Vending::Glucose && later_world && !(random() & 7))
                    extra = kGlucose + 0x18 * uint32_t(random() & 1);
                const auto drop = [&](uint32_t item, const Weapon& flight) {
                    const int dx = (random() & 7) - 4, dy = random() & 3;
                    items_.emplace_back(load_item(exe, item), flight, Body{x + dx, top - dy, 16, 16, -8, -8}, 0, 0x4b, machine.y, machine_);
                };
                drop(goods, item_flight_);
                if (extra) drop(extra, *extra_flight);
            }
        }
    }
    if (!sale.near) sale.shown = 0;
}

void Play::update_items()
{
    std::erase_if(items_, [&](Item& i) {
        if (!i.fly(here_->scene.rock(), wind())) return true;
        if (i.takeable() && !rider_ && player_.touches(i.ball.body.rect())) {  // 0x439af8; followers take nothing
            if (i.def.kind == ItemDef::Skull) {  // no pick-up sound
                Shot burst;
                burst.weapon = armoury_.blast(kSkullBlast);
                loose_blasts_.emplace_back(motions_, burst, i.ball.body.x, i.ball.body.y);
                loose_blasts_.back().side = machine_.level_random() & 1;
                return true;
            }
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

void Play::die(Actor& who)  // 0x42df5e, 0x43951a
{
    const bool ghost = who.def().va == kGhost;
    quiet(who);
    const bool enemy = who.status & 0x200, waiting = who.status & 0x80;
    count(enemy || waiting ? Progress::Kills : Progress::Losses);
    if (who.def().wreck_flash && (who.result & 0xc000000)) {  // it was shot
        const Rect r = who.body.rect();
        flash(who.def().wreck_flash, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
        effects_.back().rises = true;
        effects_.back().vy = -0x20000;
    }
    drop_items(assets_.exe, item_flight_, who, items_, machine_);
    flash(ghost ? kGhostSoul : kRisingSoul, who.body.x, who.body.y - (ghost ? 0 : 16));
    effects_.back().rises = effects_.back().behind = true;
    effects_.back().ticks = ghost ? -1 : 75;
    const int pitch = any_pitch();
    int voice = who.def().flags & 0x1000 ? 0x4b : 0x4c;  // 0x42ee30
    if (&who != &player_) voice = voice_of(who, 0);
    if (voice < 0) voice = 0x49 + (machine_.random() & 1);
    sound_at(voice, who.body.x, who.body.y, 0, pitch);
    if (is_runner(who.def().va)) blow_up(who, 4, waiting ? -1 : enemy ? 0 : 1, enemy ? kRunnerBlast : who.status & 1 ? kSentBlast : 0);  // 0x437149
}

// 0x41b85c: the end of a long sound.
void Play::hush(Actor& a)
{
    if (a.noise) sounds_.fade(std::exchange(a.noise, 0), -600);
}

// Message 1: all its sounds stop at once.
void Play::quiet(Actor& a)
{
    for (uint32_t* handle : {&a.noise, &a.suffering, &a.contact, &a.steps, &a.engine})
        if (*handle) sounds_.stop(std::exchange(*handle, 0));
}

void Play::quiet_scene()
{
    for (Scene::Pool& p : here_->scene.pools())
        for (uint32_t* handle : {&p.flow, &p.splash})
            if (*handle) sounds_.stop(std::exchange(*handle, 0));
    for (Carrier& c : here_->scene.carriers())  // 0x44c087
        if (c.noise) sounds_.stop(std::exchange(c.noise, 0));
}

// The rain, the wind and, when the player is under water, only that (the end of 0x4407a4).
void Play::sound_weather()
{
    if (silent()) return quiet_weather();
    constexpr int kFirst = 0x55, kLightRain = 0x55, kUnderWater = 0x57, kLightWind = 0x58, kFade = -400, kUnderRoof = -1200;
    for (int& ticks : weather_fading_) ticks = std::max(ticks - 1, 0);
    const auto end = [&](WeatherLoop& l) {
        if (!l.handle) return;
        sounds_.fade(std::exchange(l.handle, 0), kFade);
        weather_fading_[size_t(l.id - kFirst)] = 10000 / -kFade + 5;  // the mixer has its own clock
    };
    const auto begin = [&](WeatherLoop& l, int id) {
        if (!weather_fading_[size_t(id - kFirst)]) l = {sounds_.play(id, true), id};
    };
    if ((player_.result & 0x6000) == 0x2000) {
        end(rain_loop_);
        end(wind_loop_);
        if (!water_loop_.handle) begin(water_loop_, kUnderWater);
        return;
    }
    const int volume = player_.result & 0x10000000 ? 0 : kUnderRoof;
    const auto go_on = [&](WeatherLoop& l, bool turned, int strength, int light) {
        if (!turned && l.handle) return sounds_.place(l.handle, volume, 0, 0x1000);
        end(l);
        if (strength) begin(l, light + (strength != 1));
    };
    const Scene& scene = here_->scene;
    go_on(rain_loop_, scene.rain_turned(), scene.conditions().rain, kLightRain);
    go_on(wind_loop_, scene.wind_turned(), scene.conditions().wind, kLightWind);
    end(water_loop_);
}

void Play::quiet_weather()  // 0x440ffe
{
    for (WeatherLoop* l : {&rain_loop_, &wind_loop_, &water_loop_})
        if (l->handle) sounds_.stop(std::exchange(l->handle, 0));
}

void Play::silence()
{
    quiet_scene();
    quiet_weather();
    if (charge_handle_) sounds_.stop(std::exchange(charge_handle_, 0));
    if (shield_loop_) sounds_.stop(std::exchange(shield_loop_, 0));
    quiet(player_);
    for (Actor& a : here_->wrecks) quiet(a);
    for (Soldiers* all : {&here_->enemies, &here_->waiting, &squad_, &sent_})
        for (Soldier& s : *all) {
            quiet(s.actor);
            for (Soldier& f : s.followers) quiet(f.actor);
        }
}

// Too far away it does not start at all.
void Play::start_loop(uint32_t& handle, int id, const Body& at, int volume, int pitch)
{
    const Heard h = hear(at.x, at.y, volume, pitch);
    if (id != 0xff && h.volume > -10000 && sounds_.free(id)) handle = sounds_.play(id, true, h.volume, h.pan, h.pitch);
}

void Play::smoke(const Actor& a, int mask, uint32_t look, uint32_t wet_look, int vy)  // 0x41e820
{
    if (a.result & 0x2000) return;
    const int r = machine_.random(), rain = here_->scene.conditions().rain;
    if (r & mask) return;
    const Rect box = a.body.rect();
    puff(wet_look && (rain == 2 || (rain == 1 && (r & 8))) ? wet_look : look, a.body.x + (r >> 4), (box.top + box.bottom) / 2);
    effects_.back().vy = vy;
}

// The end of a character's tick: what the pond, poison and rain do to it, and how
// it sounds (the end of 0x418e47, 0x42dbc1). `stood`: where the tick began.
// `row`: how many walk in the group from this one on, 0 for an enemy's follower.
void Play::finish_tick(Actor& a, const Rect& stood, int row)
{
    const std::optional<Pond> pond = a.result & 0x2000 ? here_->scene.pond_at(stood) : std::nullopt;
    a.end_tick(pond ? &*pond : nullptr, here_->scene.shower(), !(tick_ & 3));
    if (a.def().traits & kVehicle) return;
    const int volume = a.status & 0x100 ? 0 : -200;
    if (a.fumes & (Actor::kFrost | Actor::kHeat)) smoke(a, 15, a.fumes & Actor::kFrost ? kFrostSmoke : kHeatSmoke, 0, -0x10000);
    if (a.fumes & Actor::kPoison) smoke(a, 7, kPoisonSmoke, kPoisonSmokeInRain, -0x20000);
    if (!a.cold && !a.poison) {
        if (a.suffering) sounds_.fade(std::exchange(a.suffering, 0), -600);
    } else {
        if (a.suffering && pond)
            sounds_.fade(std::exchange(a.suffering, 0), -600);
        else if (!a.suffering && !pond && !(a.effects & 0x2000))
            start_loop(a.suffering, 0x20, a.body, volume, 0x1000);
        a.effects |= 0x2000;
    }
    tread(a, row);
}

// The steps, the only part of it left for a leader who changes sides or gives somebody up in this tick.
void Play::tread(Actor& a, int row)
{
    const int x = a.body.x, y = a.body.y, volume = a.status & 0x100 ? 0 : -200, rain = here_->scene.conditions().rain;
    const bool enemy = a.status & 0x200;
    const bool walks = (a.result & 0x12) == 0x12;
    bool splashing = false;
    if (walks && (a.result & 0x10000000) && !(a.result & 0x2000) && rain == 2) {
        splashing = true;
        if (!(machine_.random() & 3)) flash(kSplash, x, y);
    }
    if (!walks || (a.effects & 0x400)) {
        if (a.steps) {
            sounds_.stop(std::exchange(a.steps, 0));
            a.effects |= 0x4000;
        }
    } else {
        if (a.steps) {
            const Heard h = hear(x, y, volume, 0x1000);
            if (h.volume > -10000)
                sounds_.place(a.steps, h.volume, h.pan, h.pitch);
            else
                sounds_.stop(std::exchange(a.steps, 0));
        } else if (!(a.effects & 0x4000) && row) {
            const int pitch = enemy ? (machine_.random() & 7) * 0x155 + 0x1000 : 0x1000;
            start_loop(a.steps, splashing ? 0x24 : 0x25, a.body, volume, pitch);
        }
        a.effects |= 0x4000;
    }
    if ((a.result & 0xc0000) && !(tick_ & 3) && !(a.effects & 0x8000)) {
        sound_at(0x22, x, y, volume);
        a.effects |= 0x8000;
    }
    if (a.result & 0x80) sound_at(0x23, x, y, volume);
}

void Play::fire(Actor& who, int list, int owner)
{
    if (!who.launched.empty()) launch(who, who.launched, *who.weapon, list, owner);
    if (!who.thrown.empty()) launch(who, who.thrown, *who.thrown_with, list, owner);
}

void Play::launch(Actor& who, const std::vector<Launch>& volley, const Weapon& w, int list, int owner)
{
    if (list) {
        const int many = int(volley.size());
        if (&volley == &who.launched) count(Progress::Shots, many == 1 ? std::max(volley[0].crew, 1) : many);
        else if (&w == who.turning_bombs[0] || &w == who.turning_bombs[1]) count(Progress::Turning);
        else count(Progress::Bombs, many);
    }
    for (Launch from : volley) {
        if (from.strays) from.x += machine_.level_random() >> 4;
        Shot s(motions_, w, from);
        s.owner = owner;
        shots_[list].push_back(s);
        if (!from.wet) flash(w.flash[from.right], from.x, from.y);
    }
    const bool enemy = who.status & 0x200;
    const int x = who.body.x, y = who.body.y, volume = who.status & 0x100 ? 0 : -200;
    if (who.noise) {
        if (!w.sound_loops) hush(who);
        return;
    }
    const int pitch = enemy ? (place_ & 3) * 0x155 + 0x1000 : 0x1000;
    if (!w.sound_loops) return sound_at(w.sound[enemy], x, y, volume, pitch);
    start_loop(who.noise, w.sound[enemy], who.body, volume, pitch);
}

// The smoke that a projectile leaves behind.
void Play::smoke_out(const Shot& s)  // 0x428cf6
{
    const Weapon& w = *s.weapon;
    if (w.smoke && !(s.wet && (w.flags & 0x1000))) {
        const int rain = here_->scene.conditions().rain;
        const bool wet = w.wet_smoke && here_->scene.rock().open_sky(s.body.x, s.body.y) && (rain == 2 || (rain == 1 && (machine_.random() & 1)));
        flash(wet ? w.wet_smoke : w.smoke, s.body.x, s.body.y);
        effects_.back().rises = w.flags & 0x800;
        effects_.back().behind = true;
    }
}

// The same with its explosion, at x, y (0x428e95).
void Play::burst(const Shot& s, int list, int x, int y)
{
    smoke_out(s);
    if (s.explodes()) blasts_of(list).emplace_back(motions_, s, x, y);
}

// The start of 0x428235: flames and smoke in flight.
void Play::leave_tail(const Shot& s)
{
    const Weapon& w = *s.weapon;
    if (s.wet && (w.flags & 0x400)) return;
    if (w.tail) {
        flash(w.tail, s.body.x, s.body.y);
        effects_.back().behind = true;
    }
    if (!w.trail) return;
    const bool now = w.flags & 0x80 ? !(machine_.random() & 3) : w.flags & 0x100 ? !(machine_.random() & 7) : true;
    if (now && (!(w.flags & 0x200) || s.anim.index > 3)) puff(w.trail, s.body.x, s.body.y);
}

void Play::finish(const Shot& s, int list, Shot::End end)
{
    const Weapon& w = *s.weapon;
    if (end == Shot::HitWall) {  // 0x428af4
        burst(s, list, s.body.x, s.body.y);
        if (!s.explodes() || !(w.flags & 0x10)) flash(w.wall_effect, s.body.x, s.body.y);
        sound_at(w.wall_sound, s.body.x, s.body.y, 0, any_pitch());
    } else if (end == Shot::TimedOut) {  // 0x428c5f
        if (w.ball_flags & 0xf00) flash(w.wall_effect, s.body.x, s.body.y);
    } else if (end == Shot::BurntOut) {  // 0x428e51
        if ((w.flags & 0x2000) && !((w.flags & 0x4000) && (machine_.random() & 3))) smoke_out(s);
    }
}

void Play::bounce(const Shot& s)  // 0x42845d
{
    if (s.weapon->bounce_effect) {
        flash(s.weapon->bounce_effect, s.body.x, s.body.y);
        effects_.back().behind = true;
    }
    sound_at(s.weapon->bounce_sound, s.body.x, s.body.y, 0, any_pitch());
}

void Play::update_shots(int list)
{
    std::vector<Shot> flying = std::exchange(shots_of(list), {});  // what is hit may throw new ones
    std::erase_if(flying, [&](Shot& s) {
        const Weapon& w = *s.weapon;
        leave_tail(s);
        if (!s.fly(here_->scene.rock(), wind())) return true;
        enum Strike { Missed, Passed, Ended };
        const auto strike = [&](Actor& target) {  // 0x428526
            if (!target.touches(s.body.rect())) return Missed;
            s.touches = true;
            const uint32_t effect = target.take_hit(w.damage_kind, s.damage, s.vx > 0, here_->scene.conditions().rain);
            if (effect & Actor::kNoEffect) return Missed;
            count_hit(w, list, effect);
            for (Soldier& e : here_->enemies)
                if (e.id == s.owner) e.control.on_target_hit();
            const bool vehicle = target.def().traits & kVehicle, right = s.vx >= 0;
            const bool armour = effect & Actor::kArmour;
            const int x = s.hit_x(target.body), y = s.hit_y(target.body);
            if (!s.touched) sound_at(armour ? w.wall_sound : w.hit_sound[vehicle], s.body.x, s.body.y, 0, any_pitch());
            const uint32_t mark = armour ? w.wall_effect : vehicle ? w.armour_effect[right] : w.hit_effect[right];
            const auto show = [&] {
                if (!mark) return;
                flash(mark, x, y);
                const Actor& taker = effect & Actor::kBorne ? *target.bearer : target;
                if (!(taker.def().flags & 0x40000000)) return;  // 0x4290c1: only bosses
                const int dx = (machine_.random() & 3) - 2, dy = (machine_.random() & 7) - 4;
                flash(right ? 0x4930f8 : 0x4930c8, x + dx, y + dy);
            };
            if ((w.damage_kind & 0x10000) && !(effect & Actor::kStopped)) {  // a laser goes on
                if (w.flags & 0x8000) show();
                return Passed;
            }
            const bool explodes = s.explodes() && !(effect & 0x10);
            if (!(effect & 0x20)) smoke_out(s);
            if (explodes) blasts_of(list).emplace_back(motions_, s, x, y);
            if (!explodes || !(w.flags & 0x10)) show();
            if (!(effect & 0x40)) finish(s, list, Shot::BurntOut);  // smokes once more
            return Ended;
        };
        if (list <= 0) {
            Soldiers::iterator leader, who;
            Actor* a = (w.ball_flags & 0x1f) == 10 ? first_enemy(s.body.rect(), leader, who) : nullptr;  // hits everybody
            if (!a) a = first_at(squad(), s.body.rect());
            if (!a && list < 0) a = first_enemy(s.body.rect(), leader, who);
            if (a && strike(*a) == Ended) return true;
        } else {
            Soldiers::iterator leader, who;
            if (Actor* a = first_enemy(s.body.rect(), leader, who); a && strike(*a) == Ended) {
                // A bomb that turns enemies: it joins at once if there is room.
                if ((w.damage_kind & 0x40) && player_.health && !rider_ && squad_.size() < size_t(kMostFollowers) &&
                    !(a->def().traits & kVehicle) && (a->hit & 0x100))
                    join(here_->waiting, turn(leader, who), true);
                return true;
            }
        }
        if (w.ball_flags & 0x20) {  // 0x4288ce: as with people
            const auto prop = std::find_if(here_->props.begin(), here_->props.end(), [&](const Actor& p) { return p.touches(s.body.rect()); });
            if (prop != here_->props.end() && strike(*prop) == Ended) return true;
        }
        if (strike_farce(s, list) || (list && strike_thing(s, list)) || strike_money_box(s, list)) return true;
        const Shot::End end = s.land(motions_, here_->scene.rock());
        if (s.bounced_now) bounce(s);
        finish(s, list, end);
        return end != Shot::Flying;
    });
    std::vector<Shot>& all = shots_of(list);
    all.insert(all.begin(), std::make_move_iterator(flying.begin()), std::make_move_iterator(flying.end()));
}

void Play::update_blasts(int list)
{
    std::erase_if(blasts_[list], [&](Blast& b) {
        burn(b, list, !list);
        return !b.update(motions_);
    });
}

void Play::burn(const Blast& b, bool enemies, bool friends)
{
    Soldiers::iterator leader, who;
    Actor* a = enemies ? first_enemy(b.area, leader, who) : nullptr;
    if (!a && friends) a = first_at(squad(), b.area);
    if (a && b.damage && a->touches(b.area)) a->take_hit(b.weapon->blast_kind, b.damage, b.side, here_->scene.conditions().rain);
}

// Who a shot or a blast there meets: the first in the original's lists, where the
// followers come right after their leader (0x412d97).
Actor* Play::first_enemy(const Rect& r, Soldiers::iterator& leader, Soldiers::iterator& who)
{
    for (leader = here_->enemies.begin(); leader != here_->enemies.end(); ++leader) {
        who = leader;
        if (leader->actor.touches(r)) return &leader->actor;
        if (!leader->actor.health || (leader->actor.effects & 2)) continue;
        for (who = outside(leader->followers, leader->aboard); who != leader->followers.end(); ++who)
            if (who->actor.touches(r)) return &who->actor;
    }
    return nullptr;
}

void Play::shout(const Actor& who, PostControl& control, int x, int y)  // message 0xb, 0x41d861
{
    if (control.voice() == PostControl::Silent || !who.health) return;
    const int pitch = any_pitch();
    if (who.def().traits & kVehicle) return;  // nobody is heard from inside a vehicle
    const bool alert = control.voice() == PostControl::Alert;
    int voice = voice_of(who, alert ? 1 : 2);
    if (voice < 0) voice = (machine_.random() & 1) + 0x44, voice = alert ? 0x43 : voice;
    sound_at(voice, x, y, 0, pitch);
}

void Play::press(Actor& a, Actor* target)
{
    if (target && a.press(*target)) {
        if (!a.contact) start_loop(a.contact, 0x18, a.body, 0, any_pitch());
    } else if (a.contact) {
        sounds_.fade(std::exchange(a.contact, 0), -600);
    }
}

// 0x4196af for an enemy's squad. `first_step`: whose steps the first one follows;
// none for the one tick in which its leader was busy giving somebody up.
void Play::update_followers(Soldiers::iterator leader, const Actor* first_step)
{
    const Actor* ahead = first_step;
    Soldiers& row = leader->followers;
    place_ = 0;
    for (auto at = outside(row, leader->aboard); at != row.end();) {
        const auto s = at++;
        Actor& a = s->actor;
        s->sent = false;
        tend_runner(a);
        const Rect stood = a.body.rect();
        a.begin_tick(ahead);
        bool boards = false;
        a.leave_trail(a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }, {}, ahead, [&] { return boards = climb_in(a, *ahead); }), ahead);
        if (boards) {
            ++leader->aboard;
            muster(*leader);
        }
        after_move(a);
        a.status |= 0x200;
        if (!boards) fire(a, 0, -1);
        // Whoever goes in the very tick of boarding does not sit inside. The original gets muddled there.
        const auto stay_out = [&] { leader->aboard -= std::exchange(boards, false); };
        if (!a.health) {
            stay_out();
            die(a);
            bury(std::move(a), 0);
            row.erase(s);
            if (leader->mark) --leader->mark->followers;
            muster(*leader);
            continue;
        }
        if ((a.hit & 0x300) && !is_boss(a)) {
            stay_out();
            --turn(leader, s)->ticks;
            continue;
        }
        Actor* near = first_at(squad(), a.body.rect());
        const bool meek = willing(a);
        press(a, meek || scene_runs() || is_runner(a.def().va) ? nullptr : near);
        finish_tick(a, stood, 0);
        if (welcome(a)) {
            stay_out();
            join(here_->waiting, turn(leader, s), true);
            continue;
        }
        ahead = &a;
        if (!boards) ++place_;
    }
}

// Only touching the leader counts, not the others in the row (0x424e7e).
bool Play::welcome(const Actor& a) const
{
    return willing(a) && a.health && !rider_ && squad_.size() < 15 && player_.touches(a.body.rect());
}

Hud::Goal Play::goal() const  // in 0x4357f9
{
    if (!here_->scene.billboards_gone()) return Hud::Goal::Fight;
    if (level()[1] == '2' && here_->scene.switches().value("clear") != 2) return Hud::Goal::Fight;
    return here_->scene.had_billboards() ? Hud::Goal::Done : Hud::Goal::None;
}

// Before a boss's vehicle moves (0x433ec6): it cannot be hurt at first, and where the
// last fight takes place it sends out small soldiers.
void Play::tend_boss(Soldier& s)
{
    Actor& a = s.actor;
    if (s.shielded) --s.shielded, a.health = a.max_health;
    if (a.result & 0xc000000) hud_.react(Hud::Struck);
    if (level()[1] != '2' || !a.health) return;
    if (!(tick_ & 7) && s.runners) {
        --s.runners;
        Actor r = runner(a.body.x, a.body.y, a.right);
        PostControl control(PostControl::Runs, no_post());
        control.start_run(r, 150, machine_);
        here_->enemies.push_back({next_id_++, std::move(r), control});
    }
    if (!(tick_ & 0x7f)) s.runners = std::min(world() + 1, 5);
}

// A boss is dead (0x42f418, 0x436d93). At the end of a world everyone else dies too.
bool Play::beat(const Actor& boss)
{
    const bool last = boss.def().va == kLastBoss;
    if (!last && level()[1] != '2') return false;
    glare_ = -1;
    if (last) return false;
    beat_world();
    for (Soldier& s : here_->enemies) {
        s.actor.health = 0;
        if (s.rider) s.rider->health = 0;
        for (Soldier& f : s.followers) f.actor.health = 0;
    }
    return true;
}

void Play::update_enemies()
{
    for (auto at = here_->enemies.begin(); at != here_->enemies.end();) {
        const auto e = at++;
        place_ = here_->slot(e);
        Actor& a = e->actor;
        const bool ghost = a.def().va == kGhost, meek = willing(a);
        tend_runner(a);
        const Squad targets = squad();
        const Rect stood = a.body.rect();
        const bool vehicle = a.def().traits & kVehicle;
        bool boards = false;
        if (is_boss_vehicle(a)) tend_boss(*e);
        if (is_boss(a) && (a.result & 0xc000000)) hud_.react(Hud::Struck);  // 0x42f3af
        if (vehicle) brake(a, bool(e->rider));
        a.begin_tick();
        a.leave_trail(a.move(here_->scene.rock(), [&](uint8_t floor, uint32_t now) {
            const int x = e->control.last_x, y = e->control.last_y;
            const uint32_t action = e->control.decide(a, floor, now, targets, tick_, machine_);
            if (e->control.gives_up) a.health = 0;
            shout(a, e->control, x, y);
            return direct(a, Role(e->role), action);
        }, {}, nullptr, [&] { return boards = vehicle_at(a) != here_->vehicles.end(); }, pusher(a)));
        if (boards) {
            board(e);
            at = e;
            continue;
        }
        after_move(a);
        if (a.hit & 0x80000000) {  // it has left for good
            quiet(a);
            if (e->mark) e->mark->spent = e->mark->on_foot = true;  // 0x446633
            here_->drop(e);
            if (at != here_->enemies.end()) ++at;  // the original skips the next one in this tick
            continue;
        }
        a.status |= 0x200;
        fire(a, 0, vehicle ? -1 : e->id);  // even if it was shot dead; a driver never learns of hits
        if (!a.health && vehicle) {
            if (e->rider) {  // 0x4252c3
                if (e->mark) e->mark->on_foot = true;
                const Actor lost = std::exchange(a, std::move(*e->rider));
                e->rider.reset();
                climb_out(lost, a, e->followers, std::exchange(e->aboard, 0));
                muster(*e);
                wreck(Actor(lost), 0);
            } else {
                wreck(std::move(a), 0);
                here_->drop(e);
            }
            continue;
        }
        if (!a.health && ghost) a.health = a.max_health;  // 0x43951a
        if (!a.health) {
            if (e->mark) e->mark->spent = true;  // 0x446464
            for (Soldier& f : e->followers) {  // 0x419926
                f.actor.health = 0;
                f.actor.bearer = nullptr;
                lay_down(std::move(f.actor), 0);
            }
            die(a);
            // The original tells them all with the counter of this very loop, which ends it.
            const bool over = is_boss(a) && beat(a);
            bury(std::move(a), 0);
            here_->drop(e);
            if (over) return;
            continue;
        }
        // Bosses cannot be driven out where the last fight takes place (0x43407f).
        if (vehicle && !(is_boss_vehicle(a) && level()[1] == '2') && leaves(a)) {
            step_out(e);
            continue;
        }
        if (is_boss(a) && (a.hit & 0x300)) {  // 0x42f475: only ever gives up its followers
            if (!e->followers.empty() && !is_boss(e->followers.back().actor)) {
                tread(a, int(e->followers.size()) + 1);
                turn(e, std::prev(e->followers.end()));
                a.turn_coat();
                update_followers(e, nullptr);
                continue;
            }
        } else if (!vehicle && (a.hit & 0x300)) {
            tread(a, int(e->followers.size()) + 1);
            if (turn(e, e) == e) {
                --e->ticks;  // its wait starts at once
                continue;
            }
            a.turn_coat();
            update_followers(e, nullptr);
            continue;
        }
        Actor* near = first_at(targets, a.body.rect());
        if (!vehicle) press(a, meek || scene_runs() || is_runner(a.def().va) ? nullptr : near);
        finish_tick(a, stood, int(e->followers.size()) + 1);
        if (vehicle) {
            if (e->rider) {
                update_followers(e, &a);
                drive(a);
            }
            continue;
        }
        if (!e->followers.empty()) update_followers(e, &a);
        if (!welcome(a)) continue;  // 0x42e548
        if (e->followers.empty()) {
            if (Mark* const mark = std::exchange(e->mark, nullptr)) mark->spent = true;
            here_->vacate(e);
            join(here_->enemies, e, true);
        } else {
            join(here_->waiting, turn(e, e), true);
        }
    }
}

// 0x411c60: move just enough to keep the player inside the free area, then stay
// inside the level.
void Play::follow()
{
    if (const auto place = std::exchange(look_at_, std::nullopt)) {  // 0x411d1b
        camera_x_ = std::clamp(place->first - Canvas::kWidth / 2, 0, here_->scene.width() - Canvas::kWidth);
        camera_y_ = std::clamp(place->second - (256 - view_.top), 0, here_->scene.height() - view_.height);
        return;
    }
    if (const auto place = std::exchange(glide_to_, std::nullopt)) {  // 0x411d9d
        const int dx = place->first - camera_x_ - (view_.free.left + view_.free.right) / 2, dy = place->second - camera_y_ - (view_.free.bottom - view_.top);
        camera_x_ = std::clamp(camera_x_ + std::clamp(dx, -8, 8), 0, here_->scene.width() - Canvas::kWidth);
        camera_y_ = std::clamp(camera_y_ + std::clamp(dy, -8, 8), 0, here_->scene.height() - view_.height);
        return;
    }
    const auto axis = [](int camera, int low, int high, int free_low, int free_high, int size, int view) {
        const int start = camera;
        if (low - start < free_low) camera = low - free_low;
        if (high - start > free_high) camera = high - free_high;
        return std::max(0, std::min(camera, size - view));
    };
    const Rect r = player_.body.rect();
    camera_x_ = axis(camera_x_, r.left, r.right, view_.free.left, view_.free.right, here_->scene.width(), Canvas::kWidth);
    camera_y_ = axis(camera_y_, r.top, r.bottom, view_.free.top - view_.top, view_.free.bottom - view_.top, here_->scene.height(), view_.height);
}

int Play::enemy_state() const
{
    int sum = 0;
    for (const Soldiers* all : {static_cast<const Soldiers*>(&here_->enemies), static_cast<const Soldiers*>(&here_->waiting), &squad_})
        for (const Soldier& e : *all) {
            sum = int(uint32_t(sum) * 31u + uint32_t(e.actor.body.x * 7 + e.actor.body.y + e.actor.health + e.ammo));
            for (const Soldier& f : e.followers) sum = int(uint32_t(sum) * 31u + uint32_t(f.actor.body.x * 7 + f.actor.body.y + f.actor.health));
        }
    for (const auto& list : shots_)
        for (const Shot& s : list) sum = int(uint32_t(sum) * 31u + uint32_t(s.body.x * 7 + s.body.y));
    for (const Item& i : items_) sum = int(uint32_t(sum) * 31u + uint32_t(i.ball.body.x * 7 + i.ball.body.y));
    return int(uint32_t(sum) * 31u + uint32_t(money_ + pause_));
}

void Play::step(Canvas& canvas, uint32_t buttons)
{
    const uint32_t input = with_pressed(buttons, held_);
    keys_.up_jumps = !(buttons & kUpOnlyClimbs), keys_.down_crouches = !(buttons & kDownOnlyClimbs);
    if (trade_) {
        step_trade(canvas, buttons & kConfirm & ~held_);
        held_ = buttons;
        return;
    }
    if (!pause_ && (buttons & kPause & ~held_)) {  // 0x454908
        paused_ = !paused_;
        paused_frames_ = 0;
    }
    held_ = buttons;
    if (pause_) {  // 0x454908
        if (jingle_ >= 0) sounds_.play(std::exchange(jingle_, -1));
        if (banner_.ticks) --banner_.ticks;
        if (--pause_ == 0) {
            fade_ = 0x100;
            banner_ = {};
            play_music(music_);
        }
        follow();
        canvas.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0);
        assets_.palette.clear_offsets();
        hud_.draw_banner(canvas, machine_, banner_);
        return;
    }

    if (paused_ && ending_ == None) {  // the picture goes on, without the game
        tint();
        draw(canvas);
        if (--paused_frames_ & 12) assets_.draw_tile(canvas, kPausedTile, Canvas::kWidth / 2 - assets_.tile_rect(kPausedTile).w / 2, view_.top + view_.height / 2 - 64);
        return;
    }

    tick(input);
    follow();
    apply_shake();
    tint();
    draw(canvas);
}

// 0x455d87 for the title screen, where the menu goes on top.
void Play::step_demo(Canvas& canvas)
{
    tick(0);
    follow();
    tint();
    draw(canvas);
}

void Play::tick(uint32_t input)  // 0x424c01
{
    ++tick_;
    if (caption_.ticks) --caption_.ticks;
    if (banner_.ticks) --banner_.ticks;
    count(Progress::Ticks);
    here_->scene.update();
    sound_weather();
    update_covers();
    spawn();  // before anything that could throw a switch
    rain_front_.update(here_->scene.conditions(), machine_);
    rain_back_.update(here_->scene.conditions(), machine_);
    update_ground();
    update_boxes();
    update_traps();
    // The scene stands last in every level that has one.
    for (Farce& f : here_->farces) update_farce(f);
    update_items();
    update_vehicles();
    update_waiting();
    update_props();
    update_wrecks();
    // Whatever all of these set off has its first tick at once (0x4232e4).
    update_effects();
    std::erase_if(loose_blasts_, [&](Blast& b) {  // 0x416f82
        burn(b, b.weapon->blast_at != 4, b.weapon->blast_at != 2);
        return !b.update(motions_);
    });
    update_shots(-1);
    splash_drops();
    for (int list : {0, 1}) {
        update_bodies(list);
        update_shots(list);
        update_blasts(list);
    }
    update_enemies();
    const bool rode = bool(rider_);
    update_player(input);
    if (!rode && !rider_) update_squad();  // otherwise the vehicle's tick has done it, or everybody has just got out
    update_sent();
    update_shake();
}

// Holding the bomb button moves health into the bomb (0x42eb46).
void Play::charge(const Actor& a)
{
    if (demo_) return;
    if (a.charge && !charge_handle_) charge_handle_ = sounds_.play(0x51, true);
    if (!a.charge && charge_handle_) sounds_.stop(std::exchange(charge_handle_, 0));
    if (a.charge) sounds_.set_pitch(charge_handle_, a.charge / 0x1aaaa * 0x155 + 0x1000);
}

void Play::drop_shield()
{
    shield_ = 0;
    if (shield_loop_) sounds_.stop(std::exchange(shield_loop_, 0));
}

void Play::update_player(uint32_t input)
{
    if (dead_ticks_) {
        // Only where there is music.
        if (++dead_ticks_ > 1 && std::exchange(music_handle_, 0)) {
            quiet_weather();
            world_silent_ = true;
            sounds_.stop_all();
            sounds_.play(0x5c);
        }
        player_.begin_tick();
        player_.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; });
        after_move(player_);
        player_.end_tick();
        return;
    }
    if (rider_) return ride(input);
    const Rect stood = player_.body.rect();
    player_.set_definition(master_ ? kPlayerMaster : kPlayerStart);
    if (transformation_ > 1) player_.hit |= 2;
    player_.charge_bomb();
    charge(player_);
    if (shield_) {  // 0x42ec3d
        player_.hit |= 1;
        const Body& b = player_.body;
        if (const Heard h = hear(b.x, b.y, 0, 0x1000); !--shield_)
            drop_shield();
        else if (!shield_loop_)
            start_loop(shield_loop_, 0x53, b, 0, 0x1000);
        else
            sounds_.place(shield_loop_, h.volume, h.pan, h.pitch);
    }
    const int followers = int(squad_.size());
    if (std::exchange(swapped_, false) || (followers == 1 && !followers_before_))
        name_ticks_ = 50;
    else if (name_ticks_)
        --name_ticks_;
    followers_before_ = followers;
    arm();
    player_.begin_tick();
    bool boards = false;
    player_.leave_trail(player_.move(
        here_->scene.rock(), [&](uint8_t, uint32_t) { return direct(player_, Player, demo_ ? demo_actions() : keys_.actions(input, player_.result)); },
        [&] { return use(); }, nullptr, [&] { return boards = vehicle_at(player_) != here_->vehicles.end(); }));
    if (boards) {
        player_.drop_charge();
        charge(player_);
        drop_shield();  // message 0xf (0x42ee30)
        Actor vehicle = take_vehicle(player_);
        rider_.emplace(std::exchange(player_, std::move(vehicle)));
        aboard_ = 0;  // the others follow
        return ride(input & kActionBits & ~(kActionBits << 16));  // it moves in this tick already
    }
    after_move(player_);
    if (player_.result & 0xc000000) hud_.react(Hud::Struck);
    fire(player_, 1, -1);
    if (!player_.health) {
        die(player_);
        hud_.react(Hud::Lost);
        for (Soldier& s : squad_) {
            s.actor.health = 0;
            s.actor.bearer = nullptr;
            lay_down(std::move(s.actor), 1);
        }
        squad_.clear();
        player_.bearer = nullptr;
        player_.turn_coat();
        player_.status |= 2;
        player_.charge = 0;
        charge(player_);
        dead_ticks_ = 1;
        return;
    }
    finish_tick(player_, stood, int(squad_.size()) + 1);
    const bool last = world() == kLastWorld;
    if (last && transformation_) player_.stunned = 1;
    if (!master_ || last) {  // 0x43a8b7: cannot charge bombs
        player_.status &= ~0x60u;
        player_.health += std::exchange(player_.charge, 0);
    }
}

// The player's tick inside a vehicle, which stands in for the player meanwhile.
void Play::ride(uint32_t input)
{
    Actor& a = player_;
    const Rect stood = a.body.rect();
    brake(a, true);
    arm();
    a.begin_tick();
    a.leave_trail(a.move(here_->scene.rock(), [&](uint8_t, uint32_t) { return direct(a, Player, demo_ ? demo_actions() : keys_.actions(input, a.result)); }, [&] { return use(); }, nullptr, {}, pusher(a)));
    after_move(a);
    if (a.result & 0xc000000) hud_.react(Hud::Struck);
    fire(a, 1, -1);
    const bool lost = !a.health;
    if (lost || leaves(a)) {
        Actor vehicle = std::exchange(player_, std::move(*rider_));
        rider_.reset();
        if (lost) {
            climb_out(vehicle, player_, squad_, aboard_);
            wreck(std::move(vehicle), 1);
        } else {
            park(std::move(vehicle), player_, squad_, aboard_);
            abandon(here_->vehicles.front());
        }
        aboard_ = 0;
        arm();
        return;
    }
    finish_tick(a, stood, 1);
    update_squad();
    drive(a);
}

// 0x42346c: heavy rain splashes on whatever is highest, in every second tick.
void Play::splash_drops()
{
    if (here_->scene.conditions().rain != 2 || (tick_ & 1)) return;
    const Rock& rock = here_->scene.rock();
    for (int i = 0; i < 4; ++i) {
        int column = machine_.level_random() + 0x80;
        for (int n = (rock.width() - 1) & 0xff; n > 0 && column < rock.width(); --n, column += 0x100) {
            const int y = rock.roof(column) * 4 - 8 - (machine_.level_random() & 7);
            if (y < 0 || y >= here_->scene.height() || rock.at(column, y >> 2)) continue;
            flash(kDropSplash, column * 4, y);
            effects_.back().rises = true;
            effects_.back().vy = -0x20000;
        }
    }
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
    if (glare_) {  // a boss is beaten
        const int v = glare_ < 0 ? 0x40 : glare_;
        if (glare_ < 0) {
            p.effect(Slot::Backdrop, Palette::Invert);
            p.offset(Slot::Backdrop, -0x80, -0x40, -0x80);
            p.offset(Slot::Scene, 0x40, 0x40, 0x20);
        } else {
            p.offset(Slot::Backdrop, -2 * v, -v, 0);
            p.offset(Slot::Scene, 0, 0, -2 * v);
        }
        glare_ = v - 4;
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
    canvas.set_area({0, view_.top, Canvas::kWidth, view_.top + view_.height});
    here_->scene.draw(canvas, camera_x_, camera_y_, kSky | kVista);
    rain_back_.draw(canvas, assets_, here_->scene.rock(), camera_x_, camera_y_);
    here_->scene.draw(canvas, camera_x_, camera_y_, kStage | kGimk);
    draw_farce(canvas);
    for (auto& [machine, sale] : here_->scene.sales())
        if (sale.shown > 0 && sale.shown < kLabelTicks) {  // 0x44a028
            const auto v = here_->scene.vending(*machine);
            draw_label(canvas, v->label, v->label_color, v->rect);
        }
    here_->scene.draw(canvas, camera_x_, camera_y_, kExit | kItem);
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    const auto person = [&](const Actor& a) { draw_person(canvas, a); };
    // The order of 0x42309e.
    int place = 0;
    for (const Actor& a : here_->wrecks) is_prop(a) ? draw_prop(canvas, a, place++) : draw_vehicle(canvas, a, false, place++);
    place = 0;
    for (const Actor& a : here_->vehicles) draw_vehicle(canvas, a, false, place++);
    for (const auto& side : here_->bodies)
        for (const Actor& a : side) person(a);
    for (const Soldier& s : here_->waiting) {
        if (s.actor.health) sprite(kWaitingMark, 0, s.actor.body.x, s.actor.body.rect().top);
        person(s.actor);
    }
    for (const Item& i : items_) sprite(i.frame, 0, i.ball.body.x, i.ball.body.y);
    place = 0;
    for (const Actor& a : here_->props) draw_prop(canvas, a, place++);
    if (sign_ && sign_ticks_ > 0 && sign_ticks_ < 100)
        if (const auto s = here_->scene.sign(*sign_); s && !s->hidden) draw_label(canvas, s->label, s->label_color, s->rect);
    for (const Effect& e : effects_)
        if (e.price) {  // 0x4091b2
            const auto tile = [](char c) { return kDigits + uint32_t(uint8_t(c)); };
            int x = 0;
            for (char c : e.text) x -= assets_.tile_rect(tile(c)).w;
            x = e.x - camera_x_ + x / 2;
            for (char c : e.text) {
                assets_.draw_tile(canvas, tile(c), x, e.y - camera_y_ + view_.top);
                x += assets_.tile_rect(tile(c)).w;
            }
        } else if (e.behind && !e.text.empty())
            draw_balloon(canvas, e);
        else if (e.behind)
            sprite(e.frame, 0, e.x, e.y);
    place = 0;
    for (const Soldier& e : here_->enemies) {
        const int nth = place++;
        if (e.actor.def().traits & kVehicle) {
            for (int out = int(e.followers.size()) - e.aboard; const Soldier& f : std::ranges::reverse_view(e.followers))
                if (out-- > 0) person(f.actor);
            draw_vehicle(canvas, e.actor, bool(e.rider), nth);
            continue;
        }
        if (!e.speech.empty() && (machine_.frame & 0x20)) sprite(kGhostMark, 0, e.actor.body.x, e.actor.body.y - 32);  // 0x431e3f
        for (auto f = e.followers.rbegin(); f != e.followers.rend(); ++f) person(f->actor);
        person(e.actor);
    }
    draw_player(canvas);
    for (const Soldier& s : sent_) person(s.actor);
    for (const auto& list : shots_)
        for (const Shot& s : list) sprite(s.frame, 0, s.body.x, s.body.y);
    for (const auto& list : blasts_)
        for (const Blast& b : list) sprite(b.frame, 0, b.x, b.y);
    for (const Blast& b : loose_blasts_) sprite(b.frame, 0, b.x, b.y);
    for (const Effect& e : effects_)
        if (e.bubble && e.vy < -0x60000) {  // 0x416b3d: it wobbles
            constexpr int kWobble[8][2] = {{0, 0}, {3, 0}, {1, 2}, {0, 2}, {-3, 0}, {-2, -1}, {-1, -2}, {0, -1}};
            sprite(e.frame, 0, e.x + kWobble[machine_.frame & 7][0], e.y + kWobble[machine_.frame & 7][1]);
        } else if (!e.behind) {
            sprite(e.frame, 0, e.x, e.y);
        }
    for (const Shot& s : debris_) sprite(s.frame, 0, s.body.x, s.body.y);
    rain_front_.draw(canvas, assets_, here_->scene.rock(), camera_x_, camera_y_);
    here_->scene.draw(canvas, camera_x_, camera_y_, kFront);
    draw_signs(canvas);
    canvas.set_area(whole);
    if (demo_) return;
    std::vector<Hud::Row> rows{{&player_}};
    rows[0].novice = !master_;
    rows[0].gone = transformation_ > 1;
    const auto row_of = [](const Soldier& s) {
        const bool heals = s.actor.def().va == kSupplier;
        const int arms = arms_of(s.actor.def().va);
        return Hud::Row{&s.actor, s.ammo >> (heals ? 16 : 0), s.ammo_max >> (heals ? 16 : 0), arms, heals, arms && (s.actor.def().traits & kStrong) ? 1 : s.medals};
    };
    if (aboard_) {  // 0x433bd6: the name and stock of the first one inside
        rows[0] = row_of(squad_.front());
        rows[0].aboard = std::exchange(rows[0].who, &player_);
        rows[0].medals = 0;
    }
    int inside = aboard_;
    for (const Soldier& s : squad_)
        if (inside-- <= 0) rows.push_back(row_of(s));
    const Soldier* const first = first_ally();
    hud_.draw(canvas, machine_, rows, weapon_kind(), first && (first->actor.def().traits & kStrong), money_, std::clamp(level()[0] - 'a', 0, 9), goal(), scene_runs());
}

// 0x43db3a, 0x435ef4
void Play::draw_signs(Canvas& canvas)
{
    const int x = Canvas::kWidth / 2, middle = view_.top + view_.height / 2, y = middle - 64;
    if (dead_ticks_) {
        draw_tile_text(canvas, assets_, "GAME OVER", kLargeFont, x, middle, Align::Centre);
    } else if (caption_.ticks) {
        const auto put = [&](uint32_t tile, int top) { assets_.draw_tile(canvas, tile, x - assets_.tile_rect(tile).w / 2, top); };
        if (caption_.lower) put(caption_.lower, y);
        if (!(machine_.frame & 12)) {
        } else if (caption_.upper) {
            put(caption_.upper, y - 6 - assets_.tile_rect(caption_.upper).h);
        } else {
            draw_tile_text(canvas, assets_, caption_.text, caption_.font, x, y - 6 - tile_text_height(assets_, caption_.font), Align::Centre);
        }
    }
    hud_.draw_banner(canvas, machine_, banner_);
    draw_ending(canvas);
}

// 0x433190: with somebody inside it hops or rattles. `place`: in its list.
void Play::draw_vehicle(Canvas& canvas, const Actor& a, bool manned, int place)
{
    constexpr int kHop[16] = {0, 0, -1, -2, -4, -6, -7, -8, -8, -8, -8, -7, -6, -4, -2, -1};
    if (!a.frame || (a.effects & 2)) return;
    const int top = a.body.rect().top, frame = int(machine_.frame);
    const auto sprite = [&](uint32_t look, uint32_t base, int x, int y) { here_->scene.draw_sprite(canvas, camera_x_, camera_y_, look, base, x, y); };
    int dx = a.result & 0xc000000 ? (frame & 1) + 2 : 0, dy = 0;
    if (a.result & 0x4000000) dx = -dx;
    if (manned && (a.result & 0x2012) && (a.def().flags & 0x40000))
        dy = kHop[frame & 15];
    else if (manned && a.def().walk_speed && (a.result & 0x2010) && !((place + frame) & 3))
        dy = 1;
    sprite(a.frame, a.tile_base, a.body.x + dx, a.body.y + dy);
    if (const int rain = here_->scene.conditions().rain; rain && (a.result & 0x10002000) == 0x10000000)
        if (const int r = machine_.random(); rain == 2 || (r & 0x80)) sprite(kRainMark, 0, a.body.x - 2 + (r & 3), top - 2 + (r >> 2 & 3));
    if ((a.status & 0x80) && a.health) sprite(kEmptyMark, 0, a.body.x, top);
    if (a.alarm > 25 || (a.alarm && (frame & 1))) sprite(kAlarmMark, 0, a.body.x, top);
}

void Play::draw_prop(Canvas& canvas, const Actor& a, int place)  // 0x434305
{
    constexpr uint32_t kRainOnProp = 0x46ee50;
    if (!a.frame) return;
    const auto sprite = [&](uint32_t look, uint32_t base, int x, int y) { here_->scene.draw_sprite(canvas, camera_x_, camera_y_, look, base, x, y); };
    sprite(a.frame, a.tile_base, a.body.x, a.body.y + ((a.result & 0x2000) && !((place + int(machine_.frame)) & 3)));
    const int rain = here_->scene.conditions().rain;
    if (!rain || (a.result & 0x10002000) != 0x10000000) return;
    const int r = machine_.random();
    if (rain != 2 && !(r & 0x80)) return;
    int x = a.body.x - 2 + (r & 3);
    const int y = a.body.rect().top - 2 + (r >> 2 & 3), w = a.body.w;
    if (w >= 64) {  // two of them side by side
        x += 8 - w / 2;
        sprite(kRainOnProp, 0, x, y);
        x += w - 16;
    }
    sprite(kRainOnProp, 0, x, y);
}

// Message 0x12 to the first follower: index into the list of weapon names.
int Play::weapon_kind() const
{
    const Soldier* const first = first_ally();
    if (!first || !first->ammo) return 0;
    return first->actor.def().va == kSupplier ? kHealing : arms_of(first->actor.def().va);
}

// A word and an arrow above something (0x446e4d).
void Play::draw_label(Canvas& canvas, const std::string& text, uint8_t color, const Rect& over)
{
    const int x = (over.left + over.right) / 2, y = over.top - 16;
    here_->scene.draw_sprite(canvas, camera_x_, camera_y_, kNameArrow, 0, x, y);
    draw_text_centered(canvas, text, x - camera_x_ + canvas.area().left, y - camera_y_ + canvas.area().top, 0, color, 0);
}

void Play::draw_player(Canvas& canvas)  // 0x42e95a
{
    if (rider_) {
        for (int out = int(squad_.size()) - aboard_; const Soldier& s : std::ranges::reverse_view(squad_))
            if (out-- > 0) draw_person(canvas, s.actor);
        return draw_vehicle(canvas, player_, true, 0);
    }
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    // From the back of the row, so that those ahead are on top (0x412cac).
    for (auto s = squad_.rbegin(); s != squad_.rend(); ++s) draw_person(canvas, s->actor);
    const Body& b = player_.body;
    if (player_.charge) sprite(player_.charge < kFullCharge ? kCharging : kCharged, kBlinking, b.x, b.y);
    if (shield_ && ((machine_.frame & 1) || shield_ > 25)) sprite(kShield, 0, b.x, b.y + (player_.result & 0x40000000 ? 12 : 0));
    if (name_ticks_ && !weapon_kind()) name_ticks_ = 0;
    if (name_ticks_) {
        const WeaponLabel label = weapon_label(assets_.exe, weapon_kind());
        draw_label(canvas, label.name, label.color, b.rect());
    }
    draw_person(canvas, player_);
}

// 0x418cec, 0x42da6d: with the marks of poison, acid, cold and heat, and the rain that hits the head.
void Play::draw_person(Canvas& canvas, const Actor& a)
{
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) { here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y); };
    const int x = a.body.x, y = a.body.y;
    if (a.effects & 2) return;
    if (a.frame) {
        const int low = a.result & 0x20000000 ? a.body.h >> 2 : 0;
        if (a.poison) sprite(a.poison < 0 ? 0x46e298 : 0x46e268, 0, x, y + low);
        if (a.cold) sprite(a.cold < 0 ? 0x46e288 : 0x46e278, 0, x, y + low);
        sprite(a.frame, a.tile_base, x, y);
    }
    const int rain = here_->scene.conditions().rain;
    if (!rain || (a.result & 0x10002000) != 0x10000000) return;
    const int r = machine_.random();
    if (rain == 2 || (r & 0x80)) sprite(kRainOnHead, 0, x - 2 + (r & 3), y - 2 + (r >> 2 & 3) + (a.result & 0x40000000 ? a.body.h / 2 : 0));
}

}  // namespace hdk
