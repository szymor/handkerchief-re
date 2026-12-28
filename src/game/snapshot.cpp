#include "game/snapshot.h"

#include <algorithm>
#include <cctype>
#include <type_traits>

namespace hdk {

namespace {
constexpr uint32_t kVersion = 4, kEnd = 0x21444e45;
constexpr uint32_t kNoLink = ~0u;
}  // namespace

// What both directions share. Everything is written field by field, so that one
// description serves for saving and loading.
class SaveArchive {
public:
    explicit SaveArchive(Play& play) : play_(play) {}
    Play& play_;
    std::vector<const Object*> objects;  // of the level that is being saved or loaded
    uint32_t version = kVersion;         // 1 has no covers; before 3 everybody sat in a vehicle at once; before 4 no gaps
};

class SaveWriter : public SaveArchive {
public:
    static constexpr bool kLoading = false;
    using SaveArchive::SaveArchive;
    Bytes data;
    void byte(uint8_t v) { data.push_back(v); }
    void word(uint32_t v)
    {
        for (int i = 0; i < 4; ++i) byte(uint8_t(v >> (i * 8)));
    }
    size_t size(size_t n) { return word(uint32_t(n)), n; }
    void weapon(const Weapon*& w);
};

class SaveReader : public SaveArchive {
public:
    static constexpr bool kLoading = true;
    SaveReader(Play& play, Reader& in) : SaveArchive(play), in_(in) {}
    uint8_t byte() { return in_.u8(); }
    uint32_t word() { return in_.u32(); }
    size_t size()  // of things that take at least a byte each
    {
        const uint32_t n = in_.u32();
        if (n > in_.left()) throw FormatError("damaged saved game");
        return n;
    }
    void weapon(const Weapon*& w);

private:
    Reader& in_;
};

namespace {

template <typename A, typename T, size_t N>
void describe(A& a, T (&v)[N]);
template <typename A, typename T, size_t N>
void describe(A& a, std::array<T, N>& v);
template <typename A, typename T>
void describe(A& a, std::vector<T>& v);
template <typename A>
void describe(A& a, std::string& v);
template <typename A>
void describe(A& a, Rect& v);
template <typename A>
void describe(A& a, Body& v);
template <typename A>
void describe(A& a, Animation& v);
template <typename A>
void describe(A& a, Footstep& v);
template <typename A>
void describe(A& a, Launch& v);
template <typename A>
void describe(A& a, ItemDef& v);
template <typename A>
void describe(A& a, Conditions& v);
template <typename A>
void describe(A& a, Progress& v);
template <typename A>
void describe(A& a, Hud::Banner& v);
template <typename A>
void describe(A& a, Blast& v);
template <typename A>
void describe(A& a, Actor& v);

template <typename A, typename T>
void one(A& a, T& v)
{
    if constexpr (std::is_same_v<T, bool>) {
        if constexpr (A::kLoading) v = a.byte() != 0;
        else a.byte(v);
    } else if constexpr (std::is_integral_v<T> && sizeof(T) == 1) {
        if constexpr (A::kLoading) v = T(a.byte());
        else a.byte(uint8_t(v));
    } else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>) {
        static_assert(sizeof(T) <= 4);
        if constexpr (A::kLoading) v = T(a.word());
        else a.word(uint32_t(v));
    } else {
        describe(a, v);
    }
}

template <typename A, typename... T>
void all(A& a, T&... v)
{
    (one(a, v), ...);
}

template <typename A, typename T, size_t N>
void describe(A& a, T (&v)[N])
{
    for (T& i : v) one(a, i);
}

template <typename A, typename T, size_t N>
void describe(A& a, std::array<T, N>& v)
{
    for (T& i : v) one(a, i);
}

template <typename A>
void describe(A& a, std::string& s)
{
    if constexpr (A::kLoading) s.resize(a.size());
    else a.size(s.size());
    for (char& c : s) one(a, c);
}

template <typename A, typename T>
void describe(A& a, std::vector<T>& v)
{
    if constexpr (A::kLoading) v.assign(a.size(), T{});
    else a.size(v.size());
    for (T& i : v) one(a, i);
}

template <typename A>
void describe(A& a, Rect& r) { all(a, r.left, r.top, r.right, r.bottom); }
template <typename A>
void describe(A& a, Body& b) { all(a, b.x, b.y, b.w, b.h, b.left, b.top); }
template <typename A>
void describe(A& a, Animation& m) { all(a, m.sequence, m.ticks, m.left, m.flags, m.index, m.set, m.pose, m.variant, m.slope); }
template <typename A>
void describe(A& a, Footstep& f) { all(a, f.x, f.y, f.jumped, f.pose, f.right, f.door); }
template <typename A>
void describe(A& a, Launch& l) { all(a, l.x, l.y, l.right, l.slope, l.vx, l.vy, l.floor, l.floor_y, l.wet, l.aimed, l.debris, l.crew, l.strays); }
template <typename A>
void describe(A& a, ItemDef& d) { all(a, d.look, d.look_landed, d.kind, d.amount, d.bounce_sound, d.take_sound); }
template <typename A>
void describe(A& a, Conditions& c) { all(a, c.time, c.weather, c.rain, c.wind, c.wind_dir); }
template <typename A>
void describe(A& a, Progress& p) { all(a, p.clear, p.keys, p.parts, p.traded, p.counts); }
template <typename A>
void describe(A& a, Hud::Banner& b) { all(a, b.above, b.middle, b.below, b.blinks, b.ticks, b.dy); }
template <typename A>
void describe(A& a, Blast& b)
{
    a.weapon(b.weapon);
    all(a, b.x, b.y, b.area, b.damage, b.side, b.anim, b.frame);
}

// All but the pointers and the sounds.
template <typename A>
void describe(A& a, Actor& v)
{
    all(a, v.fumes, v.body, v.right, v.health, v.max_health, v.status, v.cold, v.poison, v.shoot_ticks, v.throw_ticks, v.stunned, v.fall_speed,
        v.fraction_x, v.fraction_y, v.floor, v.floor_before, v.floor_y, v.state, v.result, v.hit, v.alarm, v.crew, v.dip.water, v.dip.again,
        v.dip.plunges, v.dip.x, v.dip.y, v.dip.box, v.intent, v.effects, v.anim, v.frame, v.tile_base, v.reach, v.launched, v.thrown, v.bomb_price,
        v.charge, v.history, v.history_at, v.trail, v.trail_lag, v.trail_write, v.trail_read, v.trail_back, v.trail_hold);
    for (const Weapon** w : {&v.weapon, &v.bombs, &v.thrown_with, &v.turning_bombs[0], &v.turning_bombs[1]}) a.weapon(*w);
    if constexpr (A::kLoading) {
        const int n = int(v.trail.size());
        for (int at : {v.trail_write, v.trail_read})
            if (n && (at < 0 || at >= n)) throw FormatError("damaged saved game");
        if (v.history_at < 0 || v.history_at >= int(std::size(v.history))) throw FormatError("damaged saved game");
    }
}

void number(const Object& o, std::vector<const Object*>& to)
{
    to.push_back(&o);
    for (const Object& c : o.children) number(c, to);
}

std::vector<const Object*> objects_of(const Level& l)
{
    std::vector<const Object*> to;
    for (const Object* o : {&l.vista, &l.stage, &l.front, &l.gimk, &l.exits, &l.items, &l.enemies, &l.outs}) number(*o, to);
    return to;
}

template <typename A>
void object(A& a, const Object*& o)
{
    if constexpr (A::kLoading) {
        const uint32_t n = a.word();
        if (n != kNoLink && n >= a.objects.size()) throw FormatError("damaged saved game");
        o = n == kNoLink ? nullptr : a.objects[n];
    } else {
        const auto at = std::find(a.objects.begin(), a.objects.end(), o);
        a.word(at == a.objects.end() ? kNoLink : uint32_t(at - a.objects.begin()));
    }
}

// Characters need their definition before anything else.
template <typename A>
Actor actor(A& a, const Motions& motions, Actor* from)
{
    uint32_t def = from ? from->def().va : 0;
    one(a, def);
    if constexpr (A::kLoading) {
        Actor fresh(motions, def, 0, 0);
        one(a, fresh);
        return fresh;
    } else {
        one(a, *from);
        return *from;
    }
}

template <typename A>
void actors(A& a, const Motions& motions, std::list<Actor>& v)
{
    if constexpr (A::kLoading) {
        v.clear();
        for (size_t n = a.size(); n; --n) v.push_back(actor(a, motions, nullptr));
    } else {
        a.size(v.size());
        for (Actor& i : v) actor(a, motions, &i);
    }
}

template <typename A>
void maybe_actor(A& a, const Motions& motions, std::optional<Actor>& v)
{
    bool there = v.has_value();
    one(a, there);
    if constexpr (A::kLoading) {
        v.reset();
        if (there) v.emplace(actor(a, motions, nullptr));
    } else if (there) {
        actor(a, motions, &*v);
    }
}

// A map whose keys are objects of the level.
template <typename A, typename M, typename F>
void by_object(A& a, M& map, F each)
{
    if constexpr (A::kLoading) {
        map.clear();
        for (size_t n = a.size(); n; --n) {
            const Object* o = nullptr;
            object(a, o);
            if (!o) throw FormatError("damaged saved game");
            each(map[o]);
        }
    } else {
        a.size(map.size());
        for (auto& [o, v] : map) {
            const Object* key = o;
            object(a, key);
            each(v);
        }
    }
}

// Lists that loading the level has made already.
template <typename A, typename T, typename F>
void same_size(A& a, T& list, F each)
{
    if constexpr (A::kLoading) {
        if (a.size() != list.size()) throw FormatError("saved game of another version of the level");
    } else {
        a.size(list.size());
    }
    for (auto& i : list) each(i);
}

}  // namespace

void SaveWriter::weapon(const Weapon*& w)
{
    const int kind = !w ? 0 : w == &play_.item_flight_ ? 3 : w == &play_.medal_flight_ ? 4 : w->only_blast ? 2 : 1;
    if (kind && kind < 3 && !w->va) throw FormatError("a weapon that cannot be saved");
    byte(uint8_t(kind));
    if (kind == 1 || kind == 2) word(w->va);
}

void SaveReader::weapon(const Weapon*& w)
{
    switch (byte()) {
    case 0: w = nullptr; break;
    case 1: w = play_.armoury_.get(word()); break;
    case 2: w = play_.armoury_.blast(word()); break;
    case 3: w = &play_.item_flight_; break;
    case 4: w = &play_.medal_flight_; break;
    default: throw FormatError("damaged saved game");
    }
}

template <typename A>
void Snapshot::fields(A& a, Switches::Switch& s)
{
    all(a, s.kind, s.moves, s.plain, s.now, s.target, s.fraction, s.levels, s.place, s.shown);
}

template <typename A>
void Snapshot::fields(A& a, Play::Effect& e)
{
    all(a, e.x, e.y, e.anim, e.frame, e.rises, e.ticks, e.fraction_x, e.fraction_y, e.vx, e.vy, e.follows, e.behind, e.bubble, e.butterfly, e.text, e.tiles,
        e.columns, e.rows, e.price);
}

template <typename A>
void Snapshot::fields(A& a, Play::Mark& m)
{
    all(a, m.placed, m.spent, m.on_foot, m.scenery, m.looked, m.followers);
}

template <typename A>
void Snapshot::fields(A& a, Play::Caption& c)
{
    all(a, c.lower, c.upper, c.text, c.font, c.ticks);
}

template <typename A>
void Snapshot::fields(A& a, PostControl& c)
{
    all(a, c.kind_, c.post_.x, c.post_.y, c.post_.sight, c.post_.before, c.post_.after, c.post_.flags, c.voice_, c.run_ticks_, c.seed_, c.turns_, c.turn_ticks_,
        c.heading_, c.gives_up, c.arrived, c.leaves, c.last_x, c.last_y, c.hold);
}

template <typename A>
void Snapshot::fields(A& a, RainLayer& r)
{
    all(a, r.x_, r.y_, r.rain_, r.wind_, r.wind_dir_, r.tiles_);
}

template <typename A>
void Snapshot::fields(A& a, Machine& m)
{
    all(a, m.wind, m.wind_dir, m.frame, m.random_index, m.level_random_index, m.steps_);
}

template <typename A>
void Snapshot::fields(A& a, Shot& s)
{
    a.weapon(s.weapon);
    all(a, s.bounced_now, s.body, s.fraction_x, s.fraction_y, s.vx, s.vy, s.life, s.wet, s.rolling, s.bounced, s.touches, s.touched, s.extra_stops,
        s.floor_y, s.damage, s.owner, s.anim, s.frame, s.stops_);
    if constexpr (A::kLoading)
        if (!s.weapon) throw FormatError("damaged saved game");
}

template <typename A>
void Snapshot::scene(A& a, Scene& s)
{
    all(a, s.conditions_, s.sky_, s.lift_shook_, s.weather_left_, s.rain_left_, s.rain_phase_, s.wind_left_, s.wind_phase_, s.sky_x_, s.sky_speed_, s.sky_fraction_);
    same_size(a, s.switches_.all_, [&](auto& i) { fields(a, i.second); });
    std::map<const Object*, bool, LevelOrder> taken;
    for (const Object* o : s.taken_) taken[o] = true;
    by_object(a, taken, [&](bool& v) { one(a, v); });
    if constexpr (A::kLoading)
        for (const auto& [o, v] : taken) s.taken_.insert(o);
    const auto machines = s.sales_;  // the order is the level's and not saved
    by_object(a, s.sales_, [&](Scene::Sale& v) { all(a, v.lit, v.sold, v.shown, v.near); });
    if constexpr (A::kLoading)
        for (auto& [o, v] : s.sales_)
            if (const auto m = machines.find(o); m != machines.end()) v.order = m->second.order;
    by_object(a, s.doors_, [&](bool& v) { one(a, v); });
    by_object(a, s.busy_, [&](int& v) { one(a, v); });
    if (a.version > 1) same_size(a, s.covers_, [&](auto& c) { all(a, c.second.open, c.second.shut); });
    same_size(a, s.ground_, [&](auto& g) { one(a, g.second); });
    same_size(a, s.lifts_, [&](auto& l) { one(a, l.second); });
    same_size(a, s.pools_, [&](Scene::Pool& p) { all(a, p.depth, p.depth_before, p.moving); });
    same_size(a, s.traps_, [&](Trap& t) { all(a, t.health, t.waiting, t.timer, t.reload, t.ruin_ticks, t.struck, t.lift, t.gone); });
    same_size(a, s.carriers_, [&](Carrier& c) { all(a, c.health, c.sway, c.lift, c.sunk, c.struck, c.shown_x, c.shown_y); });
    same_size(a, s.billboards_, [&](Billboard& b) { all(a, b.health, b.struck); });

    // The grid, as runs of equal cells.
    std::vector<uint8_t>& cells = s.rock_.cells_;
    for (size_t at = 0; at < cells.size();) {
        uint8_t cell = cells[at];
        uint32_t n = 0;
        if constexpr (!A::kLoading)
            while (at + n < cells.size() && cells[at + n] == cell) ++n;
        all(a, cell, n);
        if (!n || n > cells.size() - at) throw FormatError("damaged saved game");
        if constexpr (A::kLoading) std::fill_n(cells.begin() + long(at), n, cell);
        at += n;
    }
}

template <typename A>
void Snapshot::gaps(A& a, int& n)
{
    if (a.version > 3) one(a, n);
    if (n < 0 || n > 0xffff) throw FormatError("damaged saved game");
}

// How many of a row sit in the vehicle.
template <typename A>
void Snapshot::crew(A& a, int& aboard, const std::optional<Actor>& rider, const Play::Soldiers& row)
{
    if (a.version > 2) one(a, aboard);
    else if constexpr (A::kLoading) aboard = rider ? int(row.size()) : 0;
    if (aboard < 0 || aboard > int(rider ? row.size() : 0)) throw FormatError("damaged saved game");
}

template <typename A>
void Snapshot::soldier(A& a, Play::Soldier& s, Play::Place& at)
{
    const Motions& motions = a.play_.motions_;
    fields(a, s.control);
    all(a, s.ammo, s.ammo_max, s.ticks, s.speech, s.speech_wait, s.speech_tiles, s.role, s.shielded, s.runners, s.sent, s.medals);
    maybe_actor(a, motions, s.rider);
    object(a, s.key_hole);
    const Object* mark = nullptr;
    for (auto& [o, m] : at.marks)
        if (&m == s.mark) mark = o;
    object(a, mark);
    if constexpr (A::kLoading) s.mark = mark ? &at.marks[mark] : nullptr;
    soldiers(a, s.followers, at);
    crew(a, s.aboard, s.rider, s.followers);
    gaps(a, s.gaps_after);
}

template <typename A>
void Snapshot::soldiers(A& a, Play::Soldiers& list, Play::Place& at)
{
    const Motions& motions = a.play_.motions_;
    if constexpr (A::kLoading) {
        list.clear();
        for (size_t n = a.size(); n; --n) {
            const int id = int(a.word());
            list.push_back({id, actor(a, motions, nullptr), PostControl(PostControl::None, no_post())});
            soldier(a, list.back(), at);
        }
    } else {
        a.size(list.size());
        for (Play::Soldier& s : list) {
            one(a, s.id);
            actor(a, motions, &s.actor);
            soldier(a, s, at);
        }
    }
}

template <typename A>
void Snapshot::place(A& a, Play::Place& p)
{
    a.objects = objects_of(p.scene.level());
    scene(a, p.scene);
    by_object(a, p.marks, [&](Play::Mark& m) { fields(a, m); });
    soldiers(a, p.enemies, p);
    soldiers(a, p.waiting, p);
    gaps(a, p.gaps);
    const Motions& motions = a.play_.motions_;
    for (std::list<Actor>* l : {&p.bodies[0], &p.bodies[1], &p.vehicles, &p.wrecks, &p.props}) actors(a, motions, *l);
    same_size(a, p.farces, [&](Farce& f) {
        all(a, f.x, f.y, f.box, f.health, f.sunk, f.phase, f.ticks, f.mark, f.shows_player, f.shows_boss, f.frees_hen, f.climbed, f.met, f.struck);
    });
}

// Who takes the harm for whom, and whose ammunition is used.
template <typename A>
void Snapshot::links(A& a, Play& p)
{
    std::vector<Actor*> actors;
    std::vector<Play::Soldier*> soldiers;
    const auto add = [&](const auto& self, Play::Soldiers& list) -> void {
        for (Play::Soldier& s : list) {
            soldiers.push_back(&s);
            actors.push_back(&s.actor);
            if (s.rider) actors.push_back(&*s.rider);
            self(self, s.followers);
        }
    };
    actors.push_back(&p.player_);
    if (p.rider_) actors.push_back(&*p.rider_);
    for (Play::Soldiers* l : {&p.squad_, &p.sent_, &p.here_->enemies, &p.here_->waiting}) add(add, *l);
    for (std::list<Actor>* l : {&p.here_->bodies[0], &p.here_->bodies[1], &p.here_->vehicles, &p.here_->wrecks, &p.here_->props})
        for (Actor& i : *l) actors.push_back(&i);

    const auto link = [&](auto*& to, const auto& list, auto field) {
        uint32_t n = kNoLink;
        if constexpr (!A::kLoading)
            for (size_t i = 0; i < list.size() && to; ++i)
                if (field(*list[i]) == to) n = uint32_t(i);
        one(a, n);
        if constexpr (A::kLoading) {
            if (n != kNoLink && n >= list.size()) throw FormatError("damaged saved game");
            to = n == kNoLink ? nullptr : field(*list[n]);
        }
    };
    const auto rounds = [&](int*& to) {
        bool money = to == &p.money_;
        one(a, money);
        if (!money) link(to, soldiers, [](Play::Soldier& s) { return &s.ammo; });
        else if constexpr (A::kLoading) to = &p.money_;
    };
    for (Actor* i : actors) {
        link(i->bearer, actors, [](Actor& o) { return &o; });
        link(i->sends, soldiers, [](Play::Soldier& s) { return &s.sent; });
        rounds(i->rounds);
        rounds(i->bomb_rounds);
    }
}

template <typename A>
void Snapshot::whole(A& a, Play& p)
{
    // Every level the player has been to, then the rest of the game.
    size_t n = p.places_.size();
    if constexpr (A::kLoading) n = a.size();
    else a.size(n);
    auto next = p.places_.begin();
    for (; n; --n) {
        std::string name = A::kLoading ? "" : (next++)->first;
        one(a, name);
        if (std::any_of(name.begin(), name.end(), [](char c) { return c != '_' && !std::isalnum(static_cast<unsigned char>(c)); }))
            throw FormatError("damaged saved game");
        place(a, p.load(name));
    }
    a.objects = objects_of(p.here_->scene.level());

    uint32_t def = p.player_.def().va;
    one(a, def);
    if constexpr (A::kLoading) p.player_ = Actor(p.motions_, def, 0, 0);
    one(a, p.player_);
    maybe_actor(a, p.motions_, p.rider_);
    soldiers(a, p.squad_, *p.here_);
    crew(a, p.aboard_, p.rider_, p.squad_);
    soldiers(a, p.sent_, *p.here_);
    object(a, p.sign_);
    all(a, p.next_id_, p.followers_before_, p.sign_ticks_, p.sign_read_, p.swapped_, p.place_, p.name_ticks_, p.keys_.crouching_, p.tick_, p.dead_ticks_, p.held_,
        p.camera_x_, p.camera_y_, p.shake_ticks_, p.shake_x_, p.shake_y_, p.shake_, p.money_, p.shield_, p.master_, p.transformation_, p.box_ticks_, p.box_money_, p.ending_, p.ending_ticks_,
        p.progress_, p.pause_, p.banner_, p.jingle_, p.music_, p.music_id_, p.fade_, p.glare_, p.invert_, p.solarize_);
    fields(a, p.caption_);
    fields(a, p.rain_front_);
    fields(a, p.rain_back_);
    if constexpr (A::kLoading) p.effects_.assign(a.size(), Play::Effect{});
    else a.size(p.effects_.size());
    for (Play::Effect& e : p.effects_) fields(a, e);
    for (std::vector<Shot>* l : {&p.shots_[0], &p.shots_[1], &p.debris_}) {
        if constexpr (A::kLoading) l->assign(a.size(), Shot{});
        else a.size(l->size());
        for (Shot& s : *l) fields(a, s);
    }
    all(a, p.blasts_[0], p.blasts_[1], p.loose_blasts_);
    if constexpr (A::kLoading) p.items_.assign(a.size(), Item(ItemDef{}, p.item_flight_, Body{}, 1, 0, 0, p.machine_));
    else a.size(p.items_.size());
    for (Item& i : p.items_) {
        all(a, i.def, i.landed, i.frame);
        fields(a, i.ball);
    }
    links(a, p);
    fields(a, p.machine_);  // last, since loading levels changes it
    uint32_t end = kEnd;
    one(a, end);
    if (end != kEnd) throw FormatError("damaged saved game");
}

Bytes Snapshot::save(Play& p)
{
    p.silence();
    if (p.shake_handle_) p.sounds_.stop(std::exchange(p.shake_handle_, 0));
    SaveWriter a(p);
    uint32_t version = kVersion;
    std::string here = p.level();
    bool music = p.music_handle_ != 0;
    all(a, version, here, music);
    whole(a, p);
    return std::move(a.data);
}

std::unique_ptr<Play> Snapshot::load(const Bytes& data, Assets& assets, Machine& machine, SoundQueue& sounds)
{
    Reader in(data.data(), data.size());
    const uint32_t version = in.u32();
    if (version < 1 || version > kVersion) throw FormatError("saved by another version of the program");
    std::string here;
    for (uint32_t n = in.u32(); n; --n) here += char(in.u8());
    if (here.empty() || std::any_of(here.begin(), here.end(), [](char c) { return c != '_' && !std::isalnum(static_cast<unsigned char>(c)); }))
        throw FormatError("damaged saved game");
    const bool music = in.u8();
    auto p = std::make_unique<Play>(assets, machine, sounds, here);
    p->trade_.reset();
    SaveReader a(*p, in);
    a.version = version;
    whole(a, *p);
    if (in.left()) throw FormatError("damaged saved game");
    assets.load_sky(p->here_->scene.sky_);
    sounds.stop_all();
    p->music_handle_ = 0;
    if (music && !p->pause_)  // older saves still had the Trade In's while a world was announced
        p->play_music(p->music_id_);
    return p;
}

}  // namespace hdk
