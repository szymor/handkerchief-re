#include "game/play.h"

#include <algorithm>
#include <cstdlib>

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
};
constexpr uint32_t kBomber = 0x47eb48, kGhost = 0x47f9d0, kFriendGunner = 0x4807f8, kFriendBomber = 0x480700;
constexpr Kind kKinds[] = {
    {"CAPistol", 0x47ea50, kFriendGunner, 64}, {"CAGunner", 0x47ec40, kFriendGunner, 96}, {"CABomber", kBomber, kFriendBomber, 96}, {"CGhost", kGhost, 0, 0}};
// What a follower brings: 1 grenades, 2 bullets, 3 laser, 4 flames, 5 rockets. Five
// ordinary ones are followed by five stronger ones.
int arms_of(uint32_t friend_def)
{
    const uint32_t n = (friend_def - kFriendBomber) / 0xf8;
    return friend_def >= kFriendBomber && n < 10 ? int(n % 5) + 1 : 0;
}
constexpr uint32_t kTurningBomb = 0x482590, kTurningBombFull = 0x48260c;
constexpr uint32_t kGhostSoul = 0x4932e0, kArrival = 0x494160, kCharging = 0x492e48, kCharged = 0x492e18, kShield = 0x46ee20;
constexpr uint32_t kWaitingMark = 0x46edf0, kNameArrow = 0x498e10, kBlinking = 0x50000;
constexpr uint32_t kBossTruck = 0x483a40, kBossOnFoot = 0x47de90, kEmptyMark = 0x46ee00;
constexpr uint32_t kGhostMark = 0x493340, kPausedTile = 0x8019;
constexpr uint8_t kSpeechColor = 0xd6;
constexpr int kFullCharge = 0x140000, kMostFollowers = 5, kGhostLife = 749, kWait = 125;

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

Play::Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level, bool demo)
    : demo_(demo), view_(demo ? kTitleView : kGameView), assets_(assets), machine_(machine), sounds_(sounds), here_(&load(lower(level))), motions_(assets.exe), armoury_(assets.exe),
      player_(motions_, kPlayerStart, entrance(here_->scene.level(), "0").x, entrance(here_->scene.level(), "0").y), hud_(assets)
{
    machine_.level_random_index = 0;
    player_.turning_bombs[0] = armoury_.get(kTurningBomb);
    player_.turning_bombs[1] = armoury_.get(kTurningBombFull);
    player_.status |= 1;
    player_.health = player_.max_health / 2;  // 0x43a647
    item_flight_ = item_flight(assets.exe);
    if (demo) {
        start_demo();
        return;
    }
    assets.load_hud();
    assets.load_sky(here_->scene.sky_number());  // the palette was just reset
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
        a.anim.left = 1;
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

Play::Place& Play::load(const std::string& level)
{
    auto& place = places_[level];
    if (!place) {
        Level l = load_level(find_nocase(assets_.root, "System/" + level + ".hdk"));
        l.name = level;
        place = std::make_unique<Place>(Place{Scene(assets_, machine_, std::move(l)), {}, {}, {}, {}, {}, {}});
        place->farce = load_farce(place->scene.level());
    }
    return *place;
}

void Play::enter(const std::string& level)  // 0x425fc3
{
    const Scene& from = here_->scene;
    Place& next = load(level);
    next.scene.continue_from(from);
    here_ = &next;
    for (auto& list : shots_) list.clear();
    for (auto& list : blasts_) list.clear();
    for (Soldier& s : here_->enemies) hush(s.actor);
    effects_.clear();
    items_.clear();
    debris_.clear();
    if (here_->farce) here_->farce->met = false;
    sign_ = nullptr;
    sign_ticks_ = 0;
    sign_read_ = false;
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

void Play::play_music(int id)  // 0x452439
{
    if (music_handle_ && music_id_ == id) return;
    if (music_handle_) sounds_.stop(music_handle_);
    music_id_ = id;
    music_handle_ = sounds_.play(id, true);
}

void Play::Place::bury(Actor&& who, int side)
{
    if (who.def().va == kGhost) return;  // 0x4394bd
    who.turn_coat();
    who.bearer = nullptr;
    who.status |= 2;
    who.health = 0;
    const size_t most = side ? 15 : 31;
    if (bodies[side].size() >= most) bodies[side].pop_back();
    bodies[side].push_front(std::move(who));
}

// 0x445df3, 0x43dd53: every tick, since a switch may call more enemies later.
void Play::spawn()
{
    for (const Object& m : here_->scene.level().enemies.children) {
        if (here_->spawned.count(&m) || !here_->scene.condition(uint32_t(m.num.at("a")), m.text.at("name"))) continue;
        here_->spawned.insert(&m);
        if (m.text.at("leader") == "CABoss" && m.text.at("vehicle") == "CBossA") {
            spawn_vehicle(m);
            continue;
        }
        const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& k) { return m.text.at("leader") == k.name; });
        const auto control = std::find_if(std::begin(kControls), std::end(kControls),
                                          [&](const auto& c) { return m.text.at("controller") == c.first; });
        if (kind == std::end(kKinds) || control == std::end(kControls)) continue;
        Actor a(motions_, kind->def, m.x, m.y);
        a.status |= 0x201;
        a.right = m.num.at("flags") & 1;
        a.anim.select(motions_, a.right, false);
        a.anim.left = 1;  // the first picture is only a glimpse
        if (kind->def == kBomber) {  // 0x42f8d2; its pistol is for the player only (0x42f98c)
            a.bombs = armoury_.get(a.def().weapon);
            a.reach = 0xb4;
        } else if (kind->def != kGhost) {  // 0x4320af
            a.weapon = armoury_.get(a.def().weapon);
        }
        PostControl c(control->second, post_of(m));
        here_->enemies.push_back({next_id_++, std::move(a), c, kind->ammo, kind->ammo});
        if (kind->def == kGhost && m.text.count("message")) {  // CCastMKsp, 0x44691e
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

// The boss in its vehicle, who does nothing but what the opening scene says.
void Play::spawn_vehicle(const Object& m)
{
    const auto crew = [&](uint32_t def) {
        Actor a(motions_, def, m.x, m.y);
        a.status |= 0x201;
        a.right = m.num.at("flags") & 1;
        a.anim.select(motions_, a.right, false);
        a.anim.left = 1;
        return a;
    };
    here_->enemies.push_back({next_id_++, crew(kBossTruck), PostControl(PostControl::Area, post_of(m))});
    Soldier& s = here_->enemies.back();
    s.rider.emplace(crew(kBossOnFoot));
    s.rider->weapon = armoury_.get(s.rider->def().weapon);
    s.scripted = true;
    s.role = m.num.at("flags") >> 24 & 15;
}

// 0x43343a: the rider gets out and the vehicle stays behind.
void Play::step_out(Soldiers::iterator v)
{
    Actor& a = v->actor;
    v->rider->right = a.right;
    v->rider->place(a.body.x, a.body.y - 4);
    v->rider->floor = a.floor;
    v->rider->status |= 1;
    here_->enemies.insert(v, {next_id_++, std::move(*v->rider), v->control, v->ammo, v->ammo_max, 0, {}, 0, {}, v->scripted, v->role});
    for (uint32_t& e : v->engine)
        if (e) sounds_.fade(std::exchange(e, 0), -400);
    sound_at(0x52, a.body.x, a.body.y);
    a.reset_trail();
    a.turn_coat();
    a.status |= 0x80;
    here_->vehicles.push_front(std::move(a));
    here_->enemies.erase(v);
}

// 0x432c96: gets into the empty vehicle it stands at. Gives its new entry, which
// still moves in the same tick, or the end if there is no vehicle.
Play::Soldiers::iterator Play::board(Soldiers::iterator who)
{
    const Rect r = who->actor.body.rect();
    for (auto v = here_->vehicles.begin(); v != here_->vehicles.end(); ++v) {
        const Rect o = v->body.rect();
        if (!v->health || r.left >= o.right || o.left >= r.right || r.top >= o.bottom || o.top >= r.bottom) continue;
        v->reset_trail();
        v->status = (v->status & ~0x80u) | 0xc001;
        const auto at = here_->enemies.insert(who, {who->id, std::move(*v), who->control, who->ammo, who->ammo_max, 0, {}, 0, {}, who->scripted, who->role});
        at->rider.emplace(std::move(who->actor));
        here_->vehicles.erase(v);
        here_->enemies.erase(who);
        return at;
    }
    return here_->enemies.end();
}

void Play::update_vehicles()
{
    for (Actor& a : here_->vehicles) {
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; });
        a.anim.pose = 1;  // 0x432db6
        a.anim.select(motions_, a.right, false);
        a.frame = a.anim.hold(motions_, a.frame);
        a.end_tick();
    }
}

void Play::update_engine(Soldier& s)  // 0x432db6
{
    const Actor& a = s.actor;
    const int x = a.body.x, y = a.body.y;
    for (size_t i = 0; i < 2; ++i) {
        uint32_t& handle = s.engine[i];
        if (i && (a.result & 0x12) != 0x12) {
            if (handle) sounds_.stop(std::exchange(handle, 0));
            continue;
        }
        const Heard h = hear(x, y, -200, 0x1000);
        if (!handle) handle = sounds_.play(0x36, true, std::max(h.volume, -9999), h.pan, h.pitch);
        else sounds_.place(handle, h.volume, h.pan, h.pitch);
    }
    if (a.result & 0x80) sound_at(0x2a, x, y, -200);
    if (a.result & 0x80000000) sound_at(0x2f, x, y, -200);
}

Squad Play::squad()
{
    Squad all;
    if (!player_.health) return all;
    all.push_back(&player_);
    for (Soldier& s : squad_) all.push_back(&s.actor);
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
    if (turned) {
        a.hit |= 0x800;
        a.stunned = 12;
    }
    a.hit &= ~0x300u;
    for (const Kind& k : kKinds)
        if (k.def == a.def().va && k.friend_def) {
            a.set_definition(k.friend_def);
            a.max_health = a.def().health;
        }
    who->ticks = 0;
    sound_at(0x4e, a.body.x, a.body.y);
    squad_.splice(squad_.end(), from, who);
    arm();
}

void Play::pick_up()  // 0x4251a2
{
    if (squad_.size() >= size_t(kMostFollowers)) return;
    for (auto w = here_->waiting.begin(); w != here_->waiting.end(); ++w)
        if (w->actor.touches(player_.body.rect())) return join(here_->waiting, w, false);
}

void Play::swap()  // 0x41d7d2: the first follower goes to the end
{
    if (squad_.size() < 2 || (player_.result & 0x20000003) != 3) return;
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
    player_.weapon = armoury_.get(player_.def().weapon);
    player_.bombs = nullptr;
    player_.rounds = player_.bomb_rounds = nullptr;
    player_.bearer = nullptr;
    if (squad_.empty()) return;
    Actor* const last = &squad_.back().actor;
    player_.bearer = last;
    for (Soldier& s : squad_) {
        Actor& a = s.actor;
        a.bearer = &a == last ? nullptr : last;
        // The stronger ones use their weapon themselves too (0x42fe43).
        const int own = (a.def().traits & 0x20000) && s.ammo ? arms_of(a.def().va) : 0;
        a.weapon = own > 1 ? armoury_.get(a.def().weapon) : nullptr;
        a.bombs = own == 1 ? armoury_.get(a.def().weapon) : nullptr;
        a.rounds = a.bomb_rounds = &s.ammo;
    }
    Soldier& first = squad_.front();
    if (!first.ammo) return;
    const int arms = arms_of(first.actor.def().va);
    if (arms > 1) {
        player_.weapon = armoury_.get(first.actor.def().weapon);
        player_.rounds = &first.ammo;
    } else if (arms) {
        if (!(first.actor.result & 0x20000000)) player_.weapon = nullptr;
        player_.bombs = armoury_.get(first.actor.def().weapon);
        player_.bomb_rounds = &first.ammo;
    }
}

// 0x42e0ab, 0x42dbc1: it stops fighting and waits for the player.
void Play::turn(Soldiers::iterator enemy)
{
    Actor& a = enemy->actor;
    hush(a);
    a.reset_trail();
    a.turn_coat();
    a.status |= 0xc080;
    enemy->ticks = kWait;
    here_->waiting.splice(here_->waiting.begin(), here_->enemies, enemy);
}

void Play::update_waiting()  // the end of 0x42dbc1
{
    for (auto at = here_->waiting.begin(); at != here_->waiting.end();) {
        const auto s = at++;
        Actor& a = s->actor;
        a.begin_tick();
        a.leave_trail(a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; }));
        a.status &= ~0x200u;
        a.end_tick();
        a.status |= 0xc000;
        if (--s->ticks) continue;
        a.status = (a.status & ~0x80u) | 0x201;
        s->control = PostControl(tick_ & 1 ? PostControl::Chase : PostControl::Earth, no_post());
        here_->enemies.splice(here_->enemies.end(), here_->waiting, s);
    }
}

void Play::update_bodies(int side)
{
    for (Actor& a : here_->bodies[side]) {
        a.begin_tick();
        a.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; });
        a.end_tick();
    }
}

void Play::update_squad()  // 0x4196af
{
    for (auto at = squad_.begin(); at != squad_.end();) {
        const auto s = at++;
        Actor& a = s->actor;
        const bool ghost = a.def().va == kGhost;
        if (ghost && !(a.status & 0x200) && ++s->ticks > kGhostLife) a.health = 0;  // 0x4394bd
        // Each walks in the steps of the one before it.
        const Actor& leader = s == squad_.begin() ? player_ : std::prev(s)->actor;
        const Rect stood = a.body.rect();
        a.begin_tick(&leader);
        a.leave_trail(a.move(here_->scene.rock(), {}, {}, &leader));
        a.status &= ~0x200u;
        fire(a, 1, -1);
        if (!a.health) {
            die(a);
            here_->bury(std::move(a), 1);
            squad_.erase(s);
            arm();
            continue;
        }
        const std::optional<Pond> pond = a.result & 0x2000 ? here_->scene.pond_at(stood) : std::nullopt;
        a.end_tick(pond ? &*pond : nullptr, here_->scene.shower());
        if (!s->speech.empty() && a.health && (a.result & 0x2003) == 3) {  // 0x431eb8
            sound_at(0x43, a.body.x, a.body.y, 0, any_pitch());
            say(a.body.x, a.body.y - 32, std::exchange(s->speech, {}), s->speech_tiles, 400, 0, -0x5555);
        }
    }
}

Wind Play::wind() const { return {here_->scene.conditions().wind, here_->scene.conditions().wind_dir == 1}; }

Play::Heard Play::hear(int x, int y, int volume, int pitch) const
{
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

// 0x44714c: pressing the switch key at a sign shows its message, once until the
// player walks away. Not included: what else such things do (saving, keys).
void Play::stand_at(const Object* o)
{
    if (o != sign_) sign_ticks_ = 0, sign_read_ = false;
    sign_ = o;
    if (!o) return;
    if (!(player_.intent & 0x10)) {
        sign_ticks_ = std::min(sign_ticks_ + 1, 100);
        return;
    }
    if (std::exchange(sign_read_, true)) return;
    const auto s = here_->scene.sign(*o);
    if (!s || !s->message) return;
    say(s->balloon_x, s->balloon_y, assets_.exe.resource_string(s->message), s->balloon_tiles, 150, 0, -0x5555);
    sounds_.play(0x51);
}

void Play::update_effects()
{
    const Wind blow = wind();
    std::erase_if(effects_, [&](Effect& e) {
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
    const Object* o = scene.usable(player_.body.rect(), player_.intent & 0x10, player_.right);
    stand_at(o && o->cls == "CMapKey" ? o : nullptr);
    if (!o) {
        if (player_.intent & 0x10) swap();
        return nullptr;
    }
    if (o->cls == "CExit") {
        go_through(*o);
        return &here_->scene.rock();
    }
    if (o->cls == "CMapKey") return nullptr;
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
    player_.place(x, y);  // 0x41d239
    for (Soldier& s : squad_) s.actor.place(x, y);
    // Not closer than 16 pixels to the edge of the level (0x40ba51).
    const Rect r = player_.body.rect();
    if (r.right > here_->scene.width() - 16) player_.body.x += here_->scene.width() - 16 - r.right;
    else if (r.left < 16) player_.body.x += 16 - r.left;
    if (r.bottom > here_->scene.height() - 16) player_.body.y += here_->scene.height() - 16 - r.bottom;
    else if (r.top < 16) player_.body.y += 16 - r.top;
}

// 0x43ac97, 0x42f03d, 0x42e3f1. What the player has no use for goes to the
// followers in turn (0x41e7bf). Medals (kind 6) do nothing, as in the original.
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
            if (amount) heal(s.actor, s.id);
        break;
    case ItemDef::Grenades:
    case ItemDef::Bullets:
    case ItemDef::Laser:
    case ItemDef::Flames:
    case ItemDef::Rockets:
        for (Soldier& s : squad_)
            if (amount && arms_of(s.actor.def().va) == item.kind) refill(s.ammo, s.ammo_max, s.id);
        break;
    case ItemDef::Money:
        money_ += amount;
        sparkle(kPaid, kPlayerId);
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
        here_->scene.set_switch("nurse", 2);  // calls the ghosts in the first level
        hud_.react(Hud::Changed);
        sparkle(kMastered, kPlayerId);
        sound_at(0x5b, x, y);
        break;
    default: break;
    }
}

void Play::update_items()
{
    std::erase_if(items_, [&](Item& i) {
        if (!i.fly(here_->scene.rock(), wind())) return true;
        if (i.takeable() && player_.touches(i.ball.body.rect())) {  // 0x439af8; followers take nothing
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
    hush(who);
    drop_items(assets_.exe, item_flight_, who, items_, machine_);
    flash(ghost ? kGhostSoul : kRisingSoul, who.body.x, who.body.y - (ghost ? 0 : 16));
    effects_.back().rises = effects_.back().behind = true;
    effects_.back().ticks = ghost ? -1 : 75;
    const int voice = machine_.random() & 1;
    sound_at(ghost ? (voice ? 0xff : 0x4b) : 0x49 + voice, who.body.x, who.body.y);
}

// 0x41b85c: the end of a long sound.
void Play::hush(Actor& a)
{
    if (a.noise) sounds_.fade(std::exchange(a.noise, 0), -600);
}

void Play::silence()
{
    const auto stop = [&](uint32_t& handle) {
        if (handle) sounds_.stop(std::exchange(handle, 0));
    };
    stop(charge_handle_);
    stop(player_.noise);
    for (Soldiers* all : {&here_->enemies, &squad_})
        for (Soldier& s : *all) stop(s.actor.noise), stop(s.engine[0]), stop(s.engine[1]);
}

void Play::fire(Actor& who, int list, int owner)
{
    if (!who.shoot_ticks) hush(who);
    if (who.launched) launch(who, *who.launched, *who.weapon, list, owner);
    if (who.thrown) launch(who, *who.thrown, *who.thrown_with, list, owner);
}

void Play::launch(Actor& who, const Launch& from, const Weapon& w, int list, int owner)
{
    Shot s(motions_, w, from);
    s.owner = owner;
    shots_[list].push_back(s);
    if (!from.wet) flash(w.flash[from.right], from.x, from.y);
    const bool enemy = who.status & 0x200;
    const int x = who.body.x, y = who.body.y, volume = who.status & 0x100 ? 0 : -200;
    if (who.noise) {
        if (!w.sound_loops) hush(who);
        return;
    }
    const int pitch = enemy ? any_pitch() : 0x1000;
    if (!w.sound_loops) return sound_at(w.sound[enemy], x, y, volume, pitch);
    const Heard h = hear(x, y, volume, pitch);
    if (w.sound[enemy] != 0xff) who.noise = sounds_.play(w.sound[enemy], true, std::max(h.volume, -9999), h.pan, h.pitch);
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
        if (w.tail && !(s.wet && (w.flags & 0x400))) {  // 0x428235
            flash(w.tail, s.body.x, s.body.y);
            effects_.back().behind = true;
        }
        if (w.trail && !(s.wet && (w.flags & 0x400))) {
            const bool now = w.flags & 0x80 ? !(machine_.random() & 3) : w.flags & 0x100 ? !(machine_.random() & 7) : true;
            if (now && (!(w.flags & 0x200) || s.anim.index > 3)) puff(w.trail, s.body.x, s.body.y);
        }
        if (!s.fly(here_->scene.rock(), wind())) return true;
        enum Strike { Missed, Passed, Ended };
        const auto strike = [&](Actor& target) {  // 0x428526
            if (!target.touches(s.body.rect())) return Missed;
            const uint32_t effect = target.take_hit(w.damage_kind, s.damage, s.vx > 0, here_->scene.conditions().rain);
            if (effect & Actor::kNoEffect) return Missed;
            for (Soldier& e : here_->enemies)
                if (e.id == s.owner) e.control.on_target_hit();
            const bool vehicle = target.def().traits & kVehicle, right = s.vx >= 0;
            const bool armour = effect & Actor::kArmour;
            const int x = s.hit_x(target.body), y = s.hit_y(target.body);
            sound_at(armour ? w.wall_sound : w.hit_sound[vehicle], s.body.x, s.body.y, 0, any_pitch());
            const uint32_t mark = armour ? w.wall_effect : vehicle ? w.armour_effect[right] : w.hit_effect[right];
            if ((w.damage_kind & 0x10000) && !(effect & Actor::kStopped)) {  // a laser goes on
                if ((w.flags & 0x8000) && mark) flash(mark, x, y);
                return Passed;
            }
            const bool explodes = s.explodes() && !(effect & 0x10);
            if (!(effect & 0x20)) burst(s, list, x, y);
            if (!explodes || !(w.flags & 0x10)) flash(mark, x, y);
            return Ended;
        };
        if (list == 0) {
            if (Actor* a = first_at(squad(), s.body.rect()); a && strike(*a) == Ended) return true;
        } else {
            for (auto e = here_->enemies.begin(); e != here_->enemies.end(); ++e) {
                const Strike result = strike(e->actor);
                if (result == Passed) break;
                if (result == Missed) continue;
                // A bomb that turns enemies: it joins at once if there is room.
                if ((w.damage_kind & 0x40) && player_.health && squad_.size() < size_t(kMostFollowers) &&
                    !(e->actor.def().traits & kVehicle) && (e->actor.hit & 0x100))
                    join(here_->enemies, e, true);
                return true;
            }
        }
        if (strike_farce(s, list)) return true;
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
            who.take_hit(b.weapon->blast_kind, b.damage, b.right, here_->scene.conditions().rain);
            return true;
        };
        if (list == 0) {
            if (Actor* a = first_at(squad(), b.area)) burn(*a);
        } else {
            for (Soldier& e : here_->enemies)
                if (burn(e.actor)) break;  // only the first one, as in the original
        }
        return !b.update(motions_);
    });
}

void Play::update_enemies()
{
    for (auto at = here_->enemies.begin(); at != here_->enemies.end();) {
        const auto e = at++;
        Actor& a = e->actor;
        const bool ghost = a.def().va == kGhost;
        const Squad targets = squad();
        const Rect stood = a.body.rect();
        bool boards = false;
        a.begin_tick();
        a.leave_trail(a.move(here_->scene.rock(), [&](uint8_t floor, uint32_t now) {
            const uint32_t action = e->scripted ? 0 : e->control.decide(a, floor, now, targets, tick_, machine_);
            const uint32_t told = direct(a, Role(e->role), action);
            boards = told & 0x2000000;
            return told;
        }));
        if (boards && !e->rider)
            if (const auto vehicle = board(e); vehicle != here_->enemies.end()) {
                at = vehicle;
                continue;
            }
        if (a.hit & 0x80000000) {  // it has left for good
            for (uint32_t engine : e->engine)
                if (engine) sounds_.stop(engine);
            here_->enemies.erase(e);
            if (at != here_->enemies.end()) ++at;  // the original skips the next one in this tick
            continue;
        }
        if (e->rider) update_engine(*e);
        a.status |= 0x200;
        fire(a, 0, e->id);  // even if it was shot dead this tick
        if (!a.health && ghost) a.health = a.max_health;  // 0x43951a
        if (!a.health) {
            die(a);
            here_->bury(std::move(a), 0);
            here_->enemies.erase(e);
            continue;
        }
        if ((a.hit & 0x200) && e->rider) {
            step_out(e);
            continue;
        }
        if (a.hit & 0x300) {
            turn(e);
            continue;
        }
        Actor* near = first_at(targets, a.body.rect());
        if (near && !ghost && !e->rider && !scene_runs()) a.press(*near);
        const std::optional<Pond> pond = a.result & 0x2000 ? here_->scene.pond_at(stood) : std::nullopt;
        a.end_tick(pond ? &*pond : nullptr, here_->scene.shower());
        if (ghost && near && squad_.size() < 15) join(here_->enemies, e, true);  // 0x42e548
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
        for (const Soldier& e : *all) sum = int(uint32_t(sum) * 31u + uint32_t(e.actor.body.x * 7 + e.actor.body.y + e.actor.health + e.ammo));
    for (const auto& list : shots_)
        for (const Shot& s : list) sum = int(uint32_t(sum) * 31u + uint32_t(s.body.x * 7 + s.body.y));
    for (const Item& i : items_) sum = int(uint32_t(sum) * 31u + uint32_t(i.ball.body.x * 7 + i.ball.body.y));
    return int(uint32_t(sum) * 31u + uint32_t(money_ + pause_));
}

void Play::step(Canvas& canvas, uint32_t buttons)
{
    const uint32_t input = with_pressed(buttons, held_);
    if (!pause_ && (buttons & kPause & ~held_)) {  // 0x454908
        paused_ = !paused_;
        paused_frames_ = 0;
    }
    held_ = buttons & (kActionBits | kPause);
    if (pause_) {  // 0x454908
        if (jingle_ >= 0) sounds_.play(std::exchange(jingle_, -1));
        if (banner_) --banner_;
        if (--pause_ == 0) {
            fade_ = 0x100;
            if (music_ >= 0) play_music(music_);
        }
        canvas.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0);
        assets_.palette.clear_offsets();
        const std::string& name = here_->scene.level().name;
        if (banner_) hud_.draw_announcement(canvas, machine_, name[0] - 'a', name[1] - '0');
        return;
    }

    if (paused_) {  // the picture goes on, without the game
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
    if (caption_ticks_) --caption_ticks_;
    here_->scene.update();
    update_farce();
    update_effects();
    update_debris();
    update_items();
    update_vehicles();
    update_waiting();
    spawn();
    for (int list : {0, 1}) {
        update_bodies(list);
        update_shots(list);
        update_blasts(list);
    }
    update_enemies();
    update_player(input);
    update_squad();
    update_shake();
}

// Holding the bomb button moves health into the bomb (0x42eb46).
void Play::charge(const Actor& a)
{
    if (a.charge && !charge_handle_) charge_handle_ = sounds_.play(0x51, true);
    if (!a.charge && charge_handle_) sounds_.stop(std::exchange(charge_handle_, 0));
    if (a.charge) sounds_.set_pitch(charge_handle_, a.charge / 0x1aaaa * 0x155 + 0x1000);
}

void Play::update_player(uint32_t input)
{
    if (dead_ticks_) {
        // Only where there is music.
        if (++dead_ticks_ > 1 && std::exchange(music_handle_, 0)) {
            sounds_.stop_all();
            sounds_.play(0x5c);
        }
        player_.begin_tick();
        player_.move(here_->scene.rock(), [](uint8_t, uint32_t) { return 0u; });
        player_.end_tick();
        return;
    }
    const Rect stood = player_.body.rect();
    player_.set_definition(master_ ? kPlayerMaster : kPlayerStart);
    player_.charge_bomb();
    charge(player_);
    if (shield_) {  // 0x42ec3d
        player_.hit |= 1;
        --shield_;
    }
    const int followers = int(squad_.size());
    if (std::exchange(swapped_, false) || (followers == 1 && !followers_before_))
        name_ticks_ = 50;
    else if (name_ticks_)
        --name_ticks_;
    followers_before_ = followers;
    arm();
    player_.begin_tick();
    player_.leave_trail(player_.move(here_->scene.rock(), [&](uint8_t, uint32_t) { return direct(player_, Player, demo_ ? demo_actions() : keys_.actions(input, player_.result)); }, [&] { return use(); }));
    if (player_.result & 0xc000000) hud_.react(Hud::Struck);
    fire(player_, 1, -1);
    if (!player_.health) {
        die(player_);
        hud_.react(Hud::Lost);
        for (Soldier& s : squad_) here_->bury(std::move(s.actor), 1);
        squad_.clear();
        player_.bearer = nullptr;
        player_.turn_coat();
        player_.status |= 2;
        player_.charge = 0;
        charge(player_);
        dead_ticks_ = 1;
        return;
    }
    const std::optional<Pond> pond = player_.result & 0x2000 ? here_->scene.pond_at(stood) : std::nullopt;
    player_.end_tick(pond ? &*pond : nullptr, here_->scene.shower());
    if (!master_) {  // 0x43a8b7: this form cannot charge bombs
        player_.status &= ~0x60u;
        player_.health += std::exchange(player_.charge, 0);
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
    here_->scene.draw(canvas, camera_x_, camera_y_, kSky | kVista | kStage | kGimk);
    draw_farce(canvas);
    here_->scene.draw(canvas, camera_x_, camera_y_, kExit | kItem);
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    const auto person = [&](const Actor& a) { sprite(a.frame, a.tile_base, a.body.x, a.body.y); };
    // The order of 0x42309e.
    for (const Actor& a : here_->vehicles) {
        person(a);
        sprite(kEmptyMark, 0, a.body.x, a.body.rect().top);
    }
    for (const auto& side : here_->bodies)
        for (const Actor& a : side) person(a);
    for (const Soldier& s : here_->waiting) {
        sprite(kWaitingMark, 0, s.actor.body.x, s.actor.body.rect().top);
        person(s.actor);
    }
    for (const Item& i : items_) sprite(i.frame, 0, i.ball.body.x, i.ball.body.y);
    if (sign_ && sign_ticks_ > 0 && sign_ticks_ < 100)
        if (const auto s = here_->scene.sign(*sign_); s && !s->hidden) draw_label(canvas, s->label, s->label_color, s->rect);
    for (const Effect& e : effects_)
        if (e.behind && !e.text.empty())
            draw_balloon(canvas, e);
        else if (e.behind)
            sprite(e.frame, 0, e.x, e.y);
    for (const Soldier& e : here_->enemies) {
        if (!e.speech.empty() && (machine_.frame & 0x20)) sprite(kGhostMark, 0, e.actor.body.x, e.actor.body.y - 32);  // 0x431e3f
        if (e.rider)
            draw_vehicle(canvas, e);
        else
            person(e.actor);
    }
    draw_player(canvas);
    for (const auto& list : shots_)
        for (const Shot& s : list) sprite(s.frame, 0, s.body.x, s.body.y);
    for (const auto& list : blasts_)
        for (const Blast& b : list) sprite(b.frame, 0, b.x, b.y);
    for (const Effect& e : effects_)
        if (!e.behind) sprite(e.frame, 0, e.x, e.y);
    for (const Shot& s : debris_) sprite(s.frame, 0, s.body.x, s.body.y);
    here_->scene.draw(canvas, camera_x_, camera_y_, kFront);
    if (caption_ticks_ && (machine_.frame & 12)) {  // 0x43db3a
        const Rect16 r = assets_.tile_rect(caption_);
        assets_.draw_tile(canvas, caption_, Canvas::kWidth / 2 - r.w / 2, view_.top + view_.height / 2 - 70 - r.h);
    }
    canvas.set_area(whole);
    if (demo_) return;
    std::vector<Hud::Row> rows{{&player_}};
    for (const Soldier& s : squad_) rows.push_back({&s.actor, s.ammo, s.ammo_max, arms_of(s.actor.def().va)});
    hud_.draw(canvas, machine_, rows, weapon_kind(), money_, std::clamp(level()[0] - 'a', 0, 9), scene_runs());
}

// 0x433190: it hops while it stands on the ground or drives.
void Play::draw_vehicle(Canvas& canvas, const Soldier& s)
{
    constexpr int kHop[16] = {0, 0, -1, -2, -4, -6, -7, -8, -8, -8, -8, -7, -6, -4, -2, -1};
    const Actor& a = s.actor;
    const bool hops = (a.def().traits & 0x40000) && (a.result & 0x2012);
    if (a.frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, a.frame, a.tile_base, a.body.x, a.body.y + (hops ? kHop[machine_.frame & 15] : 0));
}

// Message 0x12 to the first follower: index into the list of weapon names.
int Play::weapon_kind() const
{
    if (squad_.empty() || !squad_.front().ammo) return 0;
    return arms_of(squad_.front().actor.def().va);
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
    const auto sprite = [&](uint32_t frame, uint32_t base, int x, int y) {
        if (frame) here_->scene.draw_sprite(canvas, camera_x_, camera_y_, frame, base, x, y);
    };
    // From the back of the row, so that those ahead are on top (0x412cac).
    for (auto s = squad_.rbegin(); s != squad_.rend(); ++s) sprite(s->actor.frame, s->actor.tile_base, s->actor.body.x, s->actor.body.y);
    const Body& b = player_.body;
    if (player_.charge) sprite(player_.charge < kFullCharge ? kCharging : kCharged, kBlinking, b.x, b.y);
    if (shield_ && ((machine_.frame & 1) || shield_ > 25)) sprite(kShield, 0, b.x, b.y + (player_.result & 0x40000000 ? 12 : 0));
    if (name_ticks_ && !weapon_kind()) name_ticks_ = 0;
    if (name_ticks_) {
        const WeaponLabel label = weapon_label(assets_.exe, weapon_kind());
        draw_label(canvas, label.name, label.color, b.rect());
    }
    sprite(player_.frame, player_.tile_base, b.x, b.y);
}

}  // namespace hdk
