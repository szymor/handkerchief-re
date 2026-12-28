#include "game/import.h"

#include <algorithm>
#include <cctype>

namespace hdk {

namespace {

// Lists of names in HDKWIN.exe.
constexpr uint32_t kDefinitions = 0x484010, kSequences = 0x47c6e8, kWeapons = 0x482ed0, kItems = 0x47fcd8;
constexpr uint32_t kSkull = 0x47fcc0;
constexpr uint32_t kLooseBlasts[] = {0x486500, 0x486668, 0x486690};  // of lamps, small soldiers and skulls
constexpr int kLongestSequence = 256;

[[noreturn]] void damaged(const std::string& what) { throw FormatError("damaged saved game: " + what); }

uint32_t address(const Exe& exe, uint32_t table, const std::string& name)
{
    const auto at = exe.lookup(table, name);
    if (!at) damaged("unknown name " + name);
    return *at;
}

const Object* object_with(const Object& in, uint32_t id)
{
    for (const Object& c : in.children) {
        if (c.id == id) return &c;
        if (const Object* found = object_with(c, id)) return found;
    }
    return nullptr;
}

constexpr std::pair<const char*, PostControl::Kind> kControls[] = {
    {"CCtrlArea", PostControl::Area}, {"CCtrlEarth", PostControl::Earth}, {"CCtrlChase", PostControl::Chase},
    {"CCtrlDefn", PostControl::Guard}, {"CCtrlEscape", PostControl::Escape}, {"CCtrlAreaEsc", PostControl::AreaEscape},
    {"CCtrlVA_HE", PostControl::VehicleArea}, {"CCtrlChibi", PostControl::Runs}, {"CCtrlTaxi", PostControl::Sent}, {"CCtrlMapKey", PostControl::Errand}};

const SavedObject* control_of(const SavedObject& o) { return o.control.empty() ? nullptr : &o.control.front(); }

}  // namespace

std::unique_ptr<Play> Import::load(const SavedGame& saved, Assets& assets, Machine& machine, SoundQueue& sounds)
{
    if (!saved.errors.empty()) damaged(saved.errors.front());
    if (saved.level.empty() || std::any_of(saved.level.begin(), saved.level.end(), [](char c) { return c != '_' && !std::isalnum(static_cast<unsigned char>(c)); }))
        damaged("no level");
    if (saved.sides[1].empty()) damaged("no player");
    auto p = std::make_unique<Play>(assets, machine, sounds, saved.level);
    Import(*p, saved).whole();
    return p;
}

void Import::whole()
{
    // Nothing of what the new game has begun with stays.
    p_.trade_.reset();
    p_.sounds_.stop_all();
    p_.music_handle_ = 0;
    p_.music_id_ = p_.music_ = p_.jingle_ = -1;
    p_.pause_ = 0;
    p_.banner_ = {};
    p_.caption_ = {};
    p_.squad_.clear();
    p_.aboard_ = 0;
    p_.sent_.clear();
    p_.here_->enemies.clear();

    Progress& to = p_.progress_;
    std::copy(saved_.clear.begin(), saved_.clear.end(), to.clear.begin());
    std::copy(saved_.keys.begin(), saved_.keys.end(), to.keys.begin());
    std::copy(saved_.counts.begin(), saved_.counts.end(), to.counts.begin());
    std::copy_n(saved_.traded.begin(), to.traded.size(), to.traded.begin());
    to.parts.fill(0);  // as in the original, the level is announced again

    for (const auto& [name, l] : saved_.levels) level(name, l);
    weather();

    player(saved_.sides[1].front());
    for (size_t i = 1; i < saved_.sides[1].size(); ++i) sent(saved_.sides[1][i]);
    for (const SavedObject& o : saved_.sides[0]) enemy(o);
    for (const SavedObject& o : saved_.waiting) {
        Play::Soldier s = soldier(o);
        s.ticks = o.get("turned");
        p_.here_->waiting.push_back(std::move(s));
    }
    p_.arm();

    for (int side = 0; side < 2; ++side)
        for (const SavedObject& o : saved_.shots[side]) effect(o, false, side);
    for (const SavedObject& o : saved_.behind) effect(o, true, -1);
    for (const SavedObject& o : saved_.effects) effect(o, true, -1);
    for (const SavedObject& o : saved_.front) effect(o, false, -1);
    for (const SavedObject& o : saved_.items) item(o);

    const auto num = [&](const char* name) {
        const auto n = saved_.num.find(name);
        return n == saved_.num.end() ? 0 : n->second;
    };
    p_.tick_ = uint32_t(num("tick"));
    p_.here_->scene.turned_doors();
    p_.followers_before_ = int(p_.squad_.size());
    p_.follow();
    p_.announce();
    p_.machine_.level_random_index = uint8_t(num("level_random"));  // last: making things uses it
    // Some levels have their own weather, which starts anew (0x440e9e).
    Scene& scene = p_.here_->scene;
    const uint32_t flags = uint32_t(scene.level_.stage_flags);
    Conditions c = scene.conditions_;
    if (flags & 1) {
        c.weather = flags >> 1 & 1;
        scene.weather_left_ = p_.machine_.level_random() & 3;
    }
    if (flags & 0x10) {
        c.wind = flags >> 5 & 1;
        scene.wind_left_ = 800;
        scene.wind_phase_ = c.wind + (flags & 0x80 ? 0 : 4) + 1;
    }
    scene.set_conditions(c);
}

// --- Levels ---

void Import::switches(Switches& to, const SavedLevel& from)
{
    if (!from.switches) return;
    static constexpr const char* kPlain[] = {"skey", "nurse", "mkey0", "mkey1", "mkey2", "tmp0", "tmp1", "tmp2"};
    static constexpr const char* kHeights[] = {"skey80a", "skey80z", "skey120a", "skey120z", "skey160a", "skey160z",
                                               "tmp80l", "tmp80m", "tmp80h", "tmp80ll", "tmp80mm", "tmp80hh"};
    for (size_t i = 0; i < std::size(kPlain); ++i) to.set(kPlain[i], from.plain[i]);
    if (from.heights.size() == std::size(kHeights)) {
        for (size_t i = 0; i < std::size(kHeights); ++i) {
            Switches::Switch& s = to.all_.at(kHeights[i]);
            s.now = from.heights[i].now, s.target = from.heights[i].target, s.fraction = from.heights[i].fraction;
            s.shown = s.now + s.place;
        }
        return;
    }
    // The switch keys tell where the others were going.
    for (const char* name : {"skey80a", "skey80z", "skey120a", "skey120z", "skey160a", "skey160z"}) to.set(name, from.plain[0]);
    to.settle();
}

// What is the same in all levels, and the sky of this one.
void Import::weather()
{
    Scene& scene = p_.here_->scene;
    Switches& to = scene.switches_;
    Conditions c = scene.conditions_;
    for (const auto& [name, v] : saved_.plain) {
        if (name == "time") c.time = v;
        else if (name == "weather") c.weather = v;
        else if (name == "rain") c.rain = v;
        else if (name == "wind") c.wind = v;
        else if (name == "windLR") c.wind_dir = v;
        else to.set(name, v);
    }
    for (int* v : {&c.time, &c.weather, &c.rain, &c.wind, &c.wind_dir})
        if (*v < 0 || *v > 2) damaged("weather");
    for (const auto& [name, h] : saved_.heights) {
        const auto s = to.all_.find(name);
        if (s == to.all_.end()) continue;
        s->second.now = h.now, s->second.target = h.target, s->second.fraction = h.fraction;
        s->second.shown = h.now + s->second.place;
    }
    p_.show_progress(to, p_.world());
    const auto num = [&](const char* name) { return saved_.num.count(name) ? saved_.num.at(name) : 0; };
    scene.weather_left_ = num("weather_left");
    scene.rain_left_ = num("rain_left"), scene.rain_phase_ = num("rain_phase") & 3;
    scene.wind_left_ = num("wind_left"), scene.wind_phase_ = num("wind_phase") & 7;
    scene.set_conditions(c);
    scene.settle();
}

void Import::state(Play::Place& at, const Object& o, const SavedState& s)
{
    Scene& scene = at.scene;
    const auto get = [&](const char* name) { return s.num.count(name) ? s.num.at(name) : 0; };
    const bool full = get("full");
    if (o.cls == "CTrap") {
        Trap* const t = Scene::of(scene.traps_, o);
        if (!t) return;
        if (s.num.count("health")) t->health = get("health");
        t->waiting = get("waiting"), t->timer = get("timer"), t->reload = get("reload"), t->ruin_ticks = get("ruin_ticks");
        t->gone = !t->health;
    } else if (o.cls == "CZeppelin") {
        Carrier* const c = Scene::of(scene.carriers_, o);
        if (!c) return;
        c->health = get("health"), c->sway = get("sway"), c->lift = get("lift"), c->sunk = get("sunk");
        if (!full) c->reset();
        c->settle();
    } else if (o.cls == "CBillboard") {
        if (Billboard* const b = Scene::of(scene.billboards_, o)) b->health = get("health");
    } else if (o.cls == "CVending") {
        if (full && get("lit")) scene.sales_[&o].lit = get("lit");
        if (full && get("sold")) scene.sales_[&o].sold = get("sold");
    } else if (o.cls == "CGimkItem") {
        if (get("taken")) scene.take(o);
    } else if (o.cls == "CMapKey") {
        if (&o == at.money_box) {
            if (&at != p_.here_) return;
            p_.box_ticks_ = get("busy"), p_.box_money_ = get("money");
        } else if (get("busy")) {
            scene.busy_[&o] = get("busy");
        }
    } else if (o.cls == "CFarce") {
        size_t n = 0;  // they are in the order of the level's own list
        for (const Object& other : scene.level().gimk.children) {
            if (&other == &o) break;
            n += other.cls == "CFarce";
        }
        if (n >= at.farces.size()) return;
        Farce& f = at.farces[n];
        f.health = get("health");
        f.sunk = full || f.health ? get("sunk") : 64;
        f.phase = Farce::Phase(get("phase"));
        f.ticks = get("ticks");
        f.mark = get("mark");
        const int shows = get("shows");
        f.shows_player = shows & 1, f.shows_boss = shows & 2, f.frees_hen = f.kind == 4 && (f.phase > 11 || f.phase == Farce::Over);
        if (f.kind == 4 && (f.mark < 0 || f.mark > 16)) damaged("scene");
    }
}

void Import::level(const std::string& name, const SavedLevel& from)
{
    if (std::any_of(name.begin(), name.end(), [](char c) { return c != '_' && !std::isalnum(static_cast<unsigned char>(c)); })) damaged("level");
    Play::Place& at = p_.load(name);
    const Level& level = at.scene.level();
    const bool here = &at == p_.here_;
    switches(at.scene.switches_, from);
    for (const SavedState& s : from.gimk)
        if (const Object* const o = object_with(level.gimk, s.id)) state(at, *o, s);
    for (const SavedState& s : from.marks) {
        const Object* const o = object_with(level.enemies, s.id);
        if (!o) continue;
        const uint32_t flags = uint32_t(s.num.at("flags"));
        Play::Mark& m = at.marks[o];
        m.placed = flags & 1, m.spent = flags & 2, m.on_foot = flags & 4, m.scenery = flags & 8, m.looked = flags >> 31;
        m.followers = std::clamp(s.num.at("followers"), 0, 16);
        if (here && s.num.at("full")) continue;
        m.looked = false;
        m.placed = m.placed && (m.spent || m.scenery);
    }
    add(at.vehicles, from.vehicles);
    for (int side = 0; side < 2; ++side) add(at.bodies[side], from.dead[side]);
    add(at.wrecks, from.wrecks);
    add(at.props, from.props);
    at.scene.settle();
}

// --- Characters ---

void Import::animation(const SavedObject& o, Animation& to) const
{
    to.ticks = uint8_t(o.get("anim_ticks")), to.left = uint8_t(o.get("anim_left"));
    to.flags = uint16_t(o.get("anim_flags"));
    to.index = o.get("anim_index");
    if (to.index < 0 || to.index > kLongestSequence) damaged("animation of " + o.cls + " " + std::to_string(to.index));
}

Actor Import::actor(const SavedObject& o) const
{
    const Exe& exe = p_.assets_.exe;
    Actor a(p_.motions_, address(exe, kDefinitions, o.str("def")), o.x, o.y);
    a.status = uint32_t(o.get("status"));
    a.max_health = o.get("max_health");
    a.health = o.get("health");  // none for the dead
    a.floor = uint8_t(o.get("floor"));
    a.result = uint32_t(o.get("result"));
    a.tile_base = uint32_t(o.get("tile_flags"));
    a.cold = o.get("cold"), a.poison = o.get("poison");
    a.shoot_ticks = uint8_t(o.get("shoot_ticks")), a.throw_ticks = uint8_t(o.get("throw_ticks")), a.stunned = uint8_t(o.get("stunned"));
    a.fall_speed = o.get("fall_speed");
    a.fraction_x = o.get("fraction_x"), a.fraction_y = o.get("fraction_y");
    a.floor_before = uint8_t(o.get("floor_before"));
    a.floor_y = o.get("floor_y");
    a.state = Move(o.get("state"));
    a.hit = uint32_t(o.get("hit")), a.effects = uint32_t(o.get("effects"));
    a.alarm = o.get("alarm");
    a.right = o.get("right");
    a.anim.set = address(exe, kSequences, o.str("moves"));
    if (o.history.size() == std::size(a.history)) {
        std::copy(o.history.begin(), o.history.end(), a.history);
        a.history_at = o.get("history_at") & 7;
        a.anim.pose = o.get("pose"), a.anim.variant = o.get("variant");
    } else if (!(a.status & 2)) {  // scenery
        a.anim.pose = o.get("pose"), a.anim.variant = o.get("variant");
    } else {
        a.turn_coat();
        a.floor_before = a.floor;
        a.anim.pose = kFalling;
    }
    a.anim.slope = o.get("slope");
    if (a.anim.pose < 0 || a.anim.pose > kOnLadder || a.anim.variant < 0 || a.anim.variant > 8 || a.anim.slope < 0 || a.anim.slope > 11) damaged("animation of " + o.str("def") + " " + std::to_string(a.anim.pose) + " " + std::to_string(a.anim.variant) + " " + std::to_string(a.anim.slope));
    a.anim.sequence = p_.motions_.sequence(a.anim.set, a.anim.pose, a.anim.variant, a.anim.slope, a.right);
    animation(o, a.anim);
    if (a.status & 2) a.anim.index = 1;  // 0x415d7a
    // The picture's time starts anew, unlike that of effects, unless the character
    // does what a fresh one does: it stands and looks to the left (0x415b50).
    if (a.anim.sequence != p_.motions_.sequence(a.def().moves[0], kStanding, 0, 0, false)) {
        const AnimStep now = p_.motions_.step(a.anim.sequence, a.anim.index);
        a.anim.ticks = a.anim.left = now.ticks;
        a.anim.flags = now.flags;
    }
    a.frame = a.anim.hold(p_.motions_, 0);

    if (!o.trail.empty()) {
        a.trail.clear();
        for (const SavedObject::Step& s : o.trail) {
            if (s.pose < 0 || s.pose > kOnLadder) damaged("footsteps");
            a.trail.push_back({s.x, s.y, bool(s.jumped & 1), s.pose, bool(s.right & 0xff), bool(s.jumped & 2)});
        }
        a.trail_lag = o.get("trail_lag"), a.trail_write = o.get("trail_write"), a.trail_read = o.get("trail_read");
        a.trail_back = o.get("trail_back"), a.trail_hold = o.get("trail_hold");
        const int n = int(a.trail.size());
        for (const int at : {a.trail_write, a.trail_read})
            if (at < 0 || at >= n) damaged("footsteps");
        if (a.trail_lag < 0 || a.trail_lag > n || a.trail_back < 0 || a.trail_back > n || a.trail_hold < 0 || a.trail_hold > n) damaged("footsteps");
    }
    return a;
}

void Import::add(std::list<Actor>& to, const std::vector<SavedObject>& from) const
{
    to.clear();
    for (const SavedObject& o : from) to.push_back(actor(o));
}

PostControl Import::control(const SavedObject* c, const Object* mark) const
{
    const Post post = mark ? post_of(*mark) : no_post();
    if (!c) return PostControl(PostControl::None, post);
    const auto kind = std::find_if(std::begin(kControls), std::end(kControls), [&](const auto& k) { return c->cls == k.first; });
    PostControl to(kind == std::end(kControls) ? PostControl::None : kind->second, post);
    to.last_x = c->get("last_x"), to.last_y = c->get("last_y");
    to.hold = c->get("hold");
    to.run_ticks_ = c->get("run_ticks");
    if (to.kind_ == PostControl::Runs) {
        to.seed_ = c->get("seed"), to.turns_ = c->get("run_turns"), to.turn_ticks_ = c->get("turn_ticks");
        to.heading_ = uint32_t(c->get("run_heading"));
    }
    if (to.kind_ == PostControl::Errand) to.post_.x = c->get("to_x"), to.post_.y = c->get("to_y");
    return to;
}

Play::Soldier Import::soldier(const SavedObject& o)
{
    Play::Soldier s{p_.next_id_++, actor(o), PostControl(PostControl::None, no_post())};
    s.actor.reach = Play::reach_of(s.actor.def().va);
    s.ammo = o.get("ammo"), s.ammo_max = o.get("ammo_max");
    s.ticks = o.get("ticks");
    s.speech = o.str("speech");
    s.speech_wait = o.get("speech_wait");
    s.speech_tiles = uint32_t(o.get("speech_tiles"));
    s.medals = o.get("medals");
    return s;
}

Play::Soldier Import::squad(const SavedObject& o)
{
    const SavedObject& head = o.rider.empty() ? o : o.rider.front();
    const SavedObject* const c = control_of(head) ? control_of(head) : control_of(o);
    const uint32_t id = c ? uint32_t(c->get("mark")) : 0;
    const Object* const mark = id ? object_with(p_.here_->scene.level().enemies, id) : nullptr;
    const PostControl mind = control(c, mark);
    Play::Soldier s = soldier(head);
    s.control = mind;
    p_.equip(s.actor);
    if (!o.rider.empty()) {
        s.rider.emplace(std::exchange(s.actor, actor(o)));
        s.shielded = o.get("shielded"), s.runners = o.get("runners");
    }
    for (const std::vector<SavedObject>* row : {&head.children, &o.children}) {
        for (const SavedObject& f : *row) {
            s.followers.push_back(soldier(f));
            s.followers.back().control = mind;
            p_.equip(s.followers.back().actor);
        }
        if (&head == &o) break;
        if (row == &head.children) s.aboard = int(row->size());
    }
    if (!mark) return s;
    leaders_[id] = s.id;
    s.role = int(uint32_t(mark->num.at("flags")) >> 24 & 15);
    if (const auto m = p_.here_->marks.find(mark); m != p_.here_->marks.end()) s.mark = &m->second;
    return s;
}

void Import::enemy(const SavedObject& o)
{
    auto& all = p_.here_->enemies;
    all.push_back(squad(o));
    p_.muster(all.back());
}

void Import::player(const SavedObject& o)
{
    const SavedObject& me = o.rider.empty() ? o : o.rider.front();
    const auto put = [&](const SavedObject& from) {
        Actor a = actor(from);
        for (size_t i = 0; i < 2; ++i) a.turning_bombs[i] = p_.player_.turning_bombs[i];
        return a;
    };
    Actor self = put(me);
    if (self.health <= 0) damaged("no player");
    self.charge = me.get("charge");
    p_.rider_.reset();
    if (o.rider.empty()) {
        p_.player_ = std::move(self);
    } else {
        p_.player_ = actor(o);
        p_.rider_.emplace(std::move(self));
    }
    p_.money_ = me.get("money");
    p_.shield_ = me.get("shield");
    p_.master_ = !me.get("no_master");
    if (const SavedObject* const c = control_of(me)) p_.keys_ = KeyControl(c->get("crouching"));
    for (const std::vector<SavedObject>* row : {&me.children, &o.children}) {
        for (const SavedObject& f : *row) {
            if (p_.squad_.size() >= 5) damaged("too many followers");
            p_.squad_.push_back(soldier(f));
            p_.squad_.back().actor.reach = 80;
        }
        if (&me == &o) break;
        if (row == &me.children) p_.aboard_ = int(row->size());
    }
}

// Small soldiers on their way to the enemy and key men to a key hole.
void Import::sent(const SavedObject& o)
{
    Play::Soldier s = soldier(o);
    const SavedObject* const c = control_of(o);
    s.control = control(c, nullptr);
    if (s.control.kind_ == PostControl::Errand) {
        s.key_hole = object_with(p_.here_->scene.level().gimk, uint32_t(c->get("hole")));
        if (!s.key_hole || !s.key_hole->text.count("switch")) damaged("key hole");
    }
    p_.sent_.push_back(std::move(s));
}

// --- Things in the air ---

Shot Import::shot(const SavedObject& o) const
{
    const Exe& exe = p_.assets_.exe;
    Shot s;
    s.weapon = p_.armoury_.get(address(exe, kWeapons, o.str("def")));
    const Weapon& w = *s.weapon;
    s.body = {o.x, o.y, w.w, w.h, w.w / -2, w.h / -2};
    s.fraction_x = o.get("fraction_x"), s.fraction_y = o.get("fraction_y");
    s.vx = o.get("vx"), s.vy = o.get("vy");
    s.life = o.get("life");
    const int flags = o.get("ball_status");
    s.wet = flags & 1, s.rolling = flags & 2, s.bounced = flags & 8, s.touches = flags & 0x100, s.touched = flags & 0x200;
    s.stops_ = uint8_t(o.get("landing")), s.extra_stops = uint8_t(o.get("extra_stops"));
    s.floor_y = o.get("floor_y");
    s.damage = o.get("damage");
    const auto who = leaders_.find(uint32_t(o.get("owner")));
    s.owner = who == leaders_.end() ? -1 : who->second;
    s.anim.sequence = address(exe, kSequences, o.str("sequence"));
    animation(o, s.anim);
    s.frame = s.anim.hold(p_.motions_, 0);
    return s;
}

void Import::item(const SavedObject& o)
{
    if (o.cls != "CItem") damaged("item");
    const uint32_t def = address(p_.assets_.exe, kItems, o.str("def"));
    Item i(load_item(p_.assets_.exe, def), def == kSkull ? p_.skull_flight_ : p_.item_flight_, Body{o.x, o.y, 16, 16, -8, -8}, 1, 0, 0, p_.machine_);
    Shot& b = i.ball;
    b.fraction_x = o.get("fraction_x"), b.fraction_y = o.get("fraction_y");
    b.vx = o.get("vx"), b.vy = o.get("vy");
    b.life = o.get("life");
    const int flags = o.get("ball_status");
    b.wet = flags & 1, b.rolling = flags & 2, b.bounced = flags & 8;
    b.stops_ = uint8_t(o.get("landing")), b.extra_stops = uint8_t(o.get("extra_stops"));
    b.floor_y = o.get("floor_y");
    i.landed = flags & 0x80;
    i.frame = b.rolling ? i.def.look_landed : i.def.look;
    p_.items_.push_back(i);
}

// The file does not say which explosion it is, only what it does.
const Weapon* Import::blast(const SavedObject& o) const
{
    const Exe& exe = p_.assets_.exe;
    const uint32_t look = address(exe, kSequences, o.str("sequence"));
    const auto fits = [&](const Weapon* w) { return w && w->blast_look == look && w->blast_kind == uint32_t(o.get("kind")) && w->blast_step == o.get("damage_step"); };
    for (uint32_t at = kWeapons; exe.u32(at + 4); at += 8)
        if (const Weapon* const w = p_.armoury_.get(exe.u32(at)); w && w->explodes && fits(w)) return w;
    for (const uint32_t at : kLooseBlasts)
        if (const Weapon* const w = p_.armoury_.blast(at); fits(w)) return w;
    for (const Trap& t : p_.here_->scene.traps_)
        if (const Weapon* const w = p_.armoury_.blast(t.blast); fits(w)) return w;
    return nullptr;
}

// `list`: whose shots it was among, or -1.
void Import::effect(const SavedObject& o, bool behind, int list)
{
    if (o.cls == "CShot") return p_.shots_of(list).push_back(shot(o));
    if (o.cls == "CFlashPos") return;  // these vanish in the original too, for they do not know whom to follow
    if (o.cls == "CFlashHIT") {
        Blast b;
        b.weapon = blast(o);
        if (!b.weapon) return;
        const Rect& r = b.weapon->blast_area;
        b.x = o.x, b.y = o.y;
        b.area = {b.x + r.left, b.y + r.top, b.x + r.right, b.y + r.bottom};
        b.damage = o.get("damage"), b.side = o.get("side");
        b.anim.sequence = b.weapon->blast_look;
        animation(o, b.anim);
        b.frame = b.anim.hold(p_.motions_, 0);
        return p_.blasts_of(list).push_back(b);
    }
    Play::Effect e{o.x, o.y, {}, 0};
    e.behind = behind;
    e.fraction_x = o.get("fraction_x"), e.fraction_y = o.get("fraction_y");
    e.vx = o.get("vx"), e.vy = o.get("vy");
    if (o.cls == "CSpBalSMOKE") {
        e.text = o.str("string");
        if (e.text.empty()) return;
        e.rises = true;
        e.columns = std::clamp(o.get("n68"), 0, 40), e.rows = std::clamp(o.get("n6c"), 0, 30);
        e.ticks = o.get("n78") + 1;
        e.tiles = uint32_t(o.get("n7c"));
        return p_.effects_.push_back(std::move(e));
    }
    if (o.cls == "CFlMovSTR") {
        e.text = o.str("string");
        e.price = true;
        e.ticks = o.get("ticks");
        if (e.ticks > 0) p_.effects_.push_back(std::move(e));
        return;
    }
    if (o.cls != "CFlash" && o.cls != "CFlashMOVE" && o.cls != "CFlSMOKE" && o.cls != "CFlSKY" && o.cls != "CFlBubble" && o.cls != "CFlButterfly") return;
    e.anim.sequence = address(p_.assets_.exe, kSequences, o.str("sequence"));
    animation(o, e.anim);
    e.frame = e.anim.hold(p_.motions_, 0);
    e.rises = o.cls == "CFlSMOKE" || o.cls == "CFlSKY";
    e.ticks = o.cls == "CFlSKY" ? o.get("ticks") : 0;
    e.bubble = o.cls == "CFlBubble";
    e.butterfly = o.cls == "CFlButterfly";
    p_.effects_.push_back(std::move(e));
}

}  // namespace hdk
