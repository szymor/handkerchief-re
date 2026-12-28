#include "game/scene.h"

#include <algorithm>
#include <map>
#include <utility>
#include <cstdio>

namespace hdk {

namespace {

// Name tables in HDKWIN.exe.
constexpr uint32_t kExitDefs = 0x47c360, kPondDefs = 0x47c658, kItemDefs = 0x47fcd8, kBillboardDefs = 0x485fc8,
                   kPlateDefs = 0x486040, kFarceDefs = 0x4862a0, kSwitchDefs = 0x4862d0, kMapKeyDefs = 0x4864c8,
                   kTrapDefs = 0x486f98, kVendingDefs = 0x487160, kZeppelinDefs = 0x487eb0,
                   kMessages = 0x486530, kBalloonColors = 0x486608;
constexpr uint32_t kNetBillboardFrames = 0x486020, kNumberPlates = 0x496480;
constexpr uint32_t kPoleTwoUnits = 0x491a88, kPoleOneUnit = 0x491ab0;

constexpr const char* kNoSwitch = "def";
constexpr uint32_t kStateMask = 0xc0000000, kState1 = 0x40000000, kState3 = 0xc0000000;

}  // namespace

Assets::Assets(const std::filesystem::path& game_dir) : root(game_dir), exe(find_nocase(game_dir, "HDKWIN.exe"))
{
    // Order and rectangle tables from 0x451968.
    static const struct {
        const char* file;
        uint32_t rects;
    } kSheets[11] = {{"SYS00", 0x48a3d8}, {"MPE00", 0x48aff8}, {"MAPa0", 0x48b7a8}, {"MAPb0", 0x48ce08},
                     {"EFF00", 0x48d120}, {"CHRa0", 0x48e070}, {"CHRb0", 0x48f700}, {"CHRc0", 0x490bb0},
                     {"CHRd0", 0x4911d0}, {"CHRd0", 0x4913b8}, {"CON00", 0x4915c0}};
    for (size_t i = 0; i < sheets.size(); ++i) {
        sheets[i] = load_bmp(find_nocase(root, std::string("Bitmap/Hdk") + kSheets[i].file + ".bmp"));
        rects[i] = exe.rects(kSheets[i].rects);
        if (i == 9)  // sheet 8 facing the other way (flag 0x10, set at 0x4518b8)
            for (int y = 0; y < sheets[i].height; ++y) {
                const auto row = sheets[i].pixels.begin() + y * sheets[i].width;
                std::reverse(row, row + sheets[i].width);
            }
    }
    sky_rects = exe.rects(0x491598);
    std::copy_n(sheets[0].palette.begin(), std::min<size_t>(256, sheets[0].palette.size()), palette.base.begin());
    constexpr int kMetalX = 80, kMetalY = 48, kMetalW = 288, kMetalH = 96;
    metal.width = kMetalW, metal.height = kMetalH;
    metal.pixels.resize(size_t(kMetalW * kMetalH));
    for (int y = 0; y < kMetalH; ++y)
        for (int x = 0; x < kMetalW; ++x) metal_colors_.push_back(palette.base[sheets[10].pixels[size_t((kMetalY + y) * sheets[10].width + kMetalX + x)]]);
    color_metal();
}

uint8_t Assets::nearest(Color c) const
{
    int best = 0, least = 1 << 30;
    for (int i = 0x0a; i < 0xe6; ++i) {  // the sky's colours come after these, the system's before
        const Color& o = palette.base[size_t(i)];
        const int r = c.r - o.r, g = c.g - o.g, b = c.b - o.b, far = r * r + g * g + b * b;
        if (far < least) best = i, least = far;
    }
    return uint8_t(best);
}

void Assets::color_metal()
{
    std::map<uint32_t, uint8_t> known;
    for (size_t i = 0; i < metal_colors_.size(); ++i) {
        const Color c = metal_colors_[i];
        const auto [at, fresh] = known.try_emplace(uint32_t(c.r << 16 | c.g << 8 | c.b));
        if (fresh) at->second = nearest(c);
        metal.pixels[i] = at->second;
    }
}

// Loading a sheet stores its size in rectangle 0 (0x412188).
static Rect16 whole(const Bitmap& b) { return {0, 0, int16_t(b.width), int16_t(b.height)}; }

void Assets::load_sky(int number)
{
    char name[32];
    std::snprintf(name, sizeof name, "Bitmap/HdkSKY%02d.bmp", number);
    sky = load_bmp(find_nocase(root, name));
    sky_rects.at(0) = whole(sky);  // only sky 0 is higher than the game's picture and can move with it
    if (number == 4) return set_colors(sky, 0xe6);
    for (uint8_t& p : sky.pixels) p = uint8_t(0xe6 + p);
    std::copy_n(sky.palette.begin(), std::min<size_t>(16, sky.palette.size()), palette.base.begin() + 0xe6);
}

// Title, logos and the special sky keep index 0 as the transparent colour and
// move 1-15 to `first` and up (0x40e294).
void Assets::set_colors(Bitmap& sheet, size_t first)
{
    for (uint8_t& p : sheet.pixels) p = uint8_t(p ? first - 1 + p : 0);
    for (size_t i = 1; i < std::min<size_t>(16, sheet.palette.size()); ++i) palette.base[first - 1 + i] = sheet.palette[i];
}

void Assets::load_hud()
{
    sheets[10] = load_bmp(find_nocase(root, "Bitmap/HdkCON00.bmp"));
    rects[10] = exe.rects(0x4915c0);
    std::copy_n(sheets[0].palette.begin(), std::min<size_t>(256, sheets[0].palette.size()), palette.base.begin());
    palette.clear_offsets();
    color_metal();
}

void Assets::load_title()
{
    sheets[10] = load_bmp(find_nocase(root, "Bitmap/HdkTITLE.bmp"));
    set_colors(sheets[10], 0xd7);
    rects[10].at(0) = whole(sheets[10]);
    color_metal();
}

void Assets::load_logo(const std::string& name)
{
    sky = load_bmp(find_nocase(root, "Bitmap/Hdk" + name + ".bmp"));
    set_colors(sky, 0xe6);
}

Rect16 Assets::tile_rect(uint32_t id) const
{
    const size_t sheet = id >> 26 & 15, index = id & 0x7fff;
    if (sheet >= sheets.size() || index >= rects[sheet].size()) return {};
    return rects[sheet][index];
}

void Assets::draw_tile(Canvas& canvas, uint32_t id, int x, int y) const
{
    const Rect16 r = tile_rect(id);
    if (r.w > 0) canvas.blit(sheets[id >> 26 & 15], r, x, y, id & 0x8000);
}

Conditions start_conditions(const Level& level)
{
    Conditions c;
    // The digit in the level name is the time of day.
    if (level.name.size() > 1 && level.name[1] >= '0' && level.name[1] <= '2') c.time = level.name[1] - '0';
    if (c.time == 2) c.weather = 1;
    if (level.stage_flags & 1) c.weather = level.stage_flags >> 1 & 1;
    if (level.stage_flags & 0x10) c.wind = level.stage_flags >> 5 & 1;
    return c;
}

Scene::Scene(Assets& assets, Machine& machine, Level level) : assets_(assets), machine_(machine), level_(std::move(level)), rock_(level_.rock), switches_(level_)
{
    for (const Object* o : {&level_.vista, &level_.stage, &level_.front, &level_.gimk, &level_.exits, &level_.items})
        prepare(*o);
    set_conditions(start_conditions(level_));
    if (level_.stage_flags & 0x10) {  // 0x440e9e
        wind_left_ = 800;
        wind_phase_ = conditions_.wind + (level_.stage_flags & 0x80 ? 0 : 4) + 1;
    }
    settle();
}

// Puts everything that is not part of the level's own grid into it.
void Scene::settle()
{
    rock_ = Rock(level_.rock);
    ground_.clear();
    lifts_.clear();
    pools_.clear();
    fill_rock(level_.stage);
    fill_rock(level_.gimk);
    fill_rock(level_.front);
    for (const Trap& t : traps_)
        if (t.health) block(t, true);
    for (const Carrier& c : carriers_)
        if (c.health) block(c, true);
}

void Scene::block(const Trap& t, bool there)
{
    if (!t.is(Trap::kStands)) return;
    const Rect r{t.box.left + 8, t.box.top + t.lift, t.box.right - 8, t.box.bottom + t.lift};
    if (there)
        rock_.set(r, kBody);
    else
        rock_.clear(r, kBody);
}

void Scene::block(const Carrier& c, bool there)
{
    if (!c.is(Carrier::kStands)) return;
    Rect r = c.box();
    r.left += 4, r.right -= 4;
    if (there)
        rock_.set(r, kBody);
    else
        rock_.clear(r, kBody);
}

Scene::Count Scene::count_billboards() const
{
    // A billboard for messages counts too, but cannot be shot.
    const auto nets = [](const auto& self, const Object& o) -> int {
        int n = o.cls == "CBillNet";
        for (const Object& c : o.children) n += self(self, c);
        return n;
    };
    Count n;
    n.left = n.all = nets(nets, level_.gimk);
    for (const Billboard& b : billboards_)
        if (b.flags & Billboard::kCounts) ++n.all, n.left += b.health != 0;
    return n;
}

const Trap* Scene::trap(const Object& o) const { return of(traps_, o); }

bool Scene::stripped(const Object& o) const
{
    return std::all_of(o.children.begin(), o.children.end(), [&](const Object& c) {
        const Trap* t = trap(c);
        return t && t->gone;
    });
}

const Object* Scene::target_at(const Rect& r, bool* vending_met)
{
    bool blocked = false;
    const auto search = [&](const auto& self, const Object& o) -> const Object* {
        const auto touches = [&](const Rect& box) { return box.left < r.right && r.left < box.right && box.top < r.bottom && r.top < box.bottom; };
        const Trap* t = o.cls == "CTrap" ? trap(o) : nullptr;
        if (t && t->health && touches(t->box)) return &o;
        // These stop the search even when they are in ruins; the shot then goes on.
        if (const Carrier* c = o.cls == "CZeppelin" ? of(carriers_, o) : nullptr; c && touches(c->box())) return &o;
        if (const Billboard* b = o.cls == "CBillboard" ? of(billboards_, o) : nullptr; b && touches(b->box)) return &o;
        if (o.cls == "CVending")  // shots pass it, but not on to what is behind it
            if (const auto v = vending(o); v && touches(v->rect)) {
                blocked = true;
                if (vending_met) *vending_met = true;
            }
        for (const Object& c : o.children) {
            if (blocked) return nullptr;
            if (const Object* found = self(self, c)) return found;
        }
        return nullptr;
    };
    return search(search, level_.gimk);
}

void Scene::update_ground()
{
    for (auto& [o, there] : ground_) {
        const bool now = condition(uint32_t(o->num.at("condition")), o->text.at("switch"));
        if (now == std::exchange(there, now)) continue;
        const int x = o->x + o->num.at("gridX"), y = o->y + o->num.at("gridY");  // 0x42bf48
        if (now)
            rock_.stamp(o->grid, x, y, 0xdf);
        else
            rock_.remove(o->grid, x, y);
    }
    for (auto& [o, y] : lifts_) {  // 0x42c5f1
        const int now = lift_y(*o), x = o->x + o->num.at("gridX"), dy = o->num.at("gridY");
        if (now == y) continue;
        if ((o->num.at("flags") & 1) && y) lift_shook_ = true;
        rock_.remove(o->grid, x, y + dy);
        rock_.stamp(o->grid, x, now + dy, 0xdf);
        y = now;
    }
    for (Pool& p : pools_) {  // 0x42d0d1
        p.depth_before = std::exchange(p.depth, pond_depth(*p.object));
        if (p.depth != p.depth_before) fill_pool(*p.object, p.depth_before, false);
        if (p.depth != p.depth_before || (p.object->num.at("flags") & 1)) fill_pool(*p.object, p.depth, true);
    }
}

bool Scene::continue_from(const Scene& from)
{
    switches_.settle();
    switches_.continue_from(from.switches_);
    Conditions c = start_conditions(level_);
    c.weather = from.conditions_.weather;
    c.rain = from.conditions_.rain;
    rain_left_ = from.rain_left_, rain_phase_ = from.rain_phase_;
    weather_left_ = from.weather_left_;
    if (switches_.value("clear")) c.time = 0;  // the boss of this world is beaten
    if (c.time == 2) {  // 0x440da9
        c.weather = 1;
        weather_left_ = c.rain = rain_left_ = rain_phase_ = 0;
    }
    const bool chosen = !weather_left_ || (level_.stage_flags & 1);
    if (weather_left_) {
        --weather_left_;
    } else {
        c.weather ^= 1;
        weather_left_ = machine_.level_random() & 7;
    }
    if (level_.stage_flags & 1) {  // 0x440e9e
        c.weather = level_.stage_flags >> 1 & 1;
        weather_left_ = machine_.level_random() & 3;
    }
    if (!(level_.stage_flags & 0x10)) {
        c.wind = from.conditions_.wind, c.wind_dir = from.conditions_.wind_dir;
        wind_left_ = from.wind_left_, wind_phase_ = from.wind_phase_;
    }
    sky_x_ = from.sky_x_, sky_speed_ = from.sky_speed_, sky_fraction_ = from.sky_fraction_;
    set_conditions(c);
    for (Trap& t : traps_) t.reset();
    for (Carrier& c : carriers_) c.reset();
    settle();
    return chosen;
}

const Object* Scene::usable(const Rect& who, bool switched, bool right, bool driving)
{
    const auto fits = [&](const Object& o) {
        const uint32_t flags = uint32_t(o.num.count("gimk") ? o.num.at("gimk") : 0);
        if (flags & 0x280000) return false;                     // off, or only for enemies
        if (driving && !(flags & 0x800000)) return false;       // most exits, but no machine, sign, switch or item
        if ((flags & 0x10000) && !switched) return false;       // a door
        if ((flags & 0x60000) && right == bool(flags & 0x20000)) return false;
        const std::optional<Sign> s = o.cls == "CMapKey" ? sign(o) : std::nullopt;
        const std::optional<Vending> v = o.cls == "CVending" ? vending(o) : std::nullopt;
        const Rect r = s            ? s->rect
                       : v          ? v->rect
                       : o.cls == "CGimkSW" ? picture_rect(definition(o, kSwitchDefs), o.x, o.y)
                       : o.has_rect ? Rect{o.x + o.rect[2], o.y + o.rect[3], o.x + o.rect[2] + o.rect[0], o.y + o.rect[3] + o.rect[1]}
                                    : Rect{o.x - 8, o.y - 8, o.x + 8, o.y + 8};
        return r.left < who.right && who.left < r.right && r.top < who.bottom && who.top < r.bottom;
    };
    const auto search = [&](const auto& self, const Object& o) -> const Object* {
        const auto sale = sales_.find(&o);
        if (sale != sales_.end()) sale->second.near = fits(o);
        if (sale != sales_.end() ? sale->second.near : false) return &o;
        if (Trap* t = o.cls == "CTrap" ? const_cast<Trap*>(trap(o)) : nullptr; t && t->health && !t->waiting && t->is(Trap::kSeesYou)) {  // 0x449430
            const Rect r = t->sight();
            if (r.left < who.right && who.left < r.right && r.top < who.bottom && who.top < r.bottom) t->trigger();
        }
        if ((o.cls == "CExit" || (o.cls == "CExitFlg" && open(o)) || (o.cls == "CGimkSW" && definition(o, kSwitchDefs)) || o.cls == "CMapKey" || (o.cls == "CGimkItem" && !taken_.count(&o))) && fits(o)) return &o;
        for (const Object& c : o.children)
            if (const Object* found = self(self, c)) return found;
        return nullptr;
    };
    const Object* found = search(search, level_.gimk);
    return found ? found : search(search, level_.exits);
}

std::optional<Scene::Vending> Scene::vending(const Object& o)
{
    const uint32_t def = definition(o, kVendingDefs);
    if (!def) return {};
    const Exe& exe = assets_.exe;
    Vending v;
    v.kind = int16_t(exe.u32(def));
    v.price = int16_t(exe.u32(def) >> 16);
    v.item = exe.u32(def + 4);
    const uint32_t label = exe.u32(def + 16);
    v.label = exe.str(exe.u32(label));
    v.label_color = uint8_t(exe.u32(label + 8));
    bool first = true;
    for (const Tile& t : frame_at(exe.u32(def + 8))) {  // 0x44a5e5: its picture less 8 pixels at every edge
        const Rect16 size = assets_.tile_rect(t.id);
        const Rect r{o.x + t.dx, o.y + t.dy, o.x + t.dx + size.w, o.y + t.dy + size.h};
        v.rect = first ? r : Rect{std::min(v.rect.left, r.left), std::min(v.rect.top, r.top), std::max(v.rect.right, r.right), std::max(v.rect.bottom, r.bottom)};
        first = false;
    }
    v.rect = {v.rect.left + 8, v.rect.top + 8, v.rect.right - 8, v.rect.bottom - 8};
    return v;
}

uint32_t Scene::item_definition(const Object& item) { return definition(item, kItemDefs); }

std::optional<Scene::Sign> Scene::sign(const Object& o)
{
    const uint32_t def = definition(o, kMapKeyDefs);
    if (!def) return {};
    const Exe& exe = assets_.exe;
    Sign s;
    s.kind = int(exe.u32(def));
    s.cost = int(exe.u32(def + 8));
    const uint32_t label = exe.u32(def + 12);
    s.label = exe.str(exe.u32(label));
    s.label_color = uint8_t(exe.u32(label + 8));
    if (o.has_rect) {
        s.rect = {o.x + o.rect[2], o.y + o.rect[3], o.x + o.rect[2] + o.rect[0], o.y + o.rect[3] + o.rect[1]};
    } else if (exe.u32(def) == 4) {  // 0x447813: only its coin slot
        s.rect = {o.x - 20, o.y - 48, o.x + 20, o.y - 44};
    } else {  // 8 pixels less than the picture on every side
        Rect all;
        for (const Tile& t : frame_at(exe.u32(def + 4))) {
            const Rect16 size = assets_.tile_rect(t.id);
            const Rect r{t.dx, t.dy, t.dx + size.w, t.dy + size.h};
            all = all.left == all.right ? r : Rect{std::min(all.left, r.left), std::min(all.top, r.top), std::max(all.right, r.right), std::max(all.bottom, r.bottom)};
        }
        s.rect = {o.x + all.left + 8, o.y + all.top + 8, o.x + all.right - 8, o.y + all.bottom - 8};
    }
    s.message = exe.lookup(kMessages, o.text.at("message")).value_or(0);
    s.balloon_tiles = exe.lookup(kBalloonColors, o.text.at("color")).value_or(0x8145);
    s.balloon_x = o.x + int(exe.u32(def + 16));
    s.balloon_y = o.y + int(exe.u32(def + 20));
    s.hidden = o.num.at("hideWhen") >> switch_value(o.text.at("switch")) & 1;
    return s;
}

void Scene::step_weather()
{
    rain_turned_ = wind_turned_ = false;
    static constexpr int kStrength[8] = {0, 1, 2, 1, 0, 1, 2, 1}, kDirection[8] = {0, 1, 1, 1, 0, 2, 2, 2};
    if (!conditions_.weather) {
        conditions_.rain = rain_left_ = rain_phase_ = 0;
    } else if (rain_left_) {
        --rain_left_;
    } else {
        rain_left_ = (machine_.level_random() & 15) * 25;
        conditions_.rain = kStrength[rain_phase_];
        rain_phase_ = (rain_phase_ + 1) & 3;
        rain_turned_ = true;
    }
    if (wind_left_) {
        --wind_left_;
    } else {
        wind_left_ = (machine_.level_random() & 31) * 25;
        machine_.wind = conditions_.wind = kStrength[wind_phase_];
        machine_.wind_dir = conditions_.wind_dir = kDirection[wind_phase_];
        wind_phase_ = (wind_phase_ + 1) & 7;
        wind_turned_ = true;
    }
    switches_.update(conditions_.rain, conditions_.wind, conditions_.wind_dir, wind_turned_);
}

void Scene::set_conditions(const Conditions& c)
{
    conditions_ = c;
    machine_.wind = c.wind;
    machine_.wind_dir = c.wind_dir;
    sky_ = sky_number();
    assets_.load_sky(sky_);
}

// 0x42610a with the world number from 0x4263ec.
int Scene::sky_number() const
{
    static const int kSky[8] = {0, 1, 2, 2, 3, 3, 4, 4};
    const char first = level_.name.empty() ? 'a' : level_.name[0];
    const int world = first < 'a' ? first - 'A' : first - 'a';
    const int time = world == 9 ? 3 : conditions_.time;
    return kSky[std::clamp(time * 2 + conditions_.weather, 0, 7)];
}

void Scene::step_sky()  // 0x4479b7, in 1/65536 pixels per drawn frame
{
    int target = conditions_.wind == 0 ? 0 : conditions_.wind == 2 ? 0x10000 : 0x8000;
    if (conditions_.wind_dir == 1) target = -target;
    sky_speed_ = sky_speed_ < target ? std::min(sky_speed_ + 0x28f, target) : std::max(sky_speed_ - 0x28f, target);
    const int moved = sky_fraction_ + sky_speed_;
    sky_x_ += moved >> 16;
    sky_fraction_ = moved & 0xffff;
    if (sky_x_ > 640) sky_x_ -= 640;
    if (sky_x_ < 0) sky_x_ += 640;
}

void Scene::update()  // the part of 0x424c01 that exists so far
{
    step_weather();
    update_ground();
    step_sky();
}

const Frame& Scene::frame_at(uint32_t va)
{
    auto it = frames_.find(va);
    if (it == frames_.end()) it = frames_.emplace(va, assets_.exe.frame(va)).first;
    return it->second;
}

uint32_t Scene::definition(const Object& o, uint32_t table)
{
    const std::string& name = o.text.at("def");
    if (name == "NULL") return 0;  // the default name at 0x47b390: nothing to show
    if (const auto value = assets_.exe.lookup(table, name)) return *value;
    const std::string text = o.cls + ": unknown name " + name;
    if (std::find(problems_.begin(), problems_.end(), text) == problems_.end()) problems_.push_back(text);
    return 0;
}

void Scene::prepare(const Object& o)
{
    const auto acting = [&] { return int(sales_.size() + traps_.size() + carriers_.size()); };
    look(o);
    if (o.cls == "CPond") definition(o, kPondDefs);
    if (o.cls == "CExitFlg" && definition(o, kExitDefs)) doors_[&o] = open(o);
    if (o.cls == "CVending" && vending(o)) {
        Sale& s = sales_[&o];
        s.order = acting();
    }
    if (o.cls == "CCover") covers_[&o].box = picture_rect(o.tiles, o.x, o.y);  // 0x42b439
    if (o.cls == "CTrap")
        if (const uint32_t def = definition(o, kTrapDefs)) {
            traps_.emplace_back(assets_.exe, def, o, picture_rect(assets_.exe.u32(def + 0x18), o.x, o.y));
            traps_.back().order = acting();
        }
    if (o.cls == "CZeppelin")
        if (const uint32_t def = definition(o, kZeppelinDefs)) {  // 0x44c0c0
            const uint32_t picture = assets_.exe.u32(def + 0x18);
            const Frame& f = frame_at(picture);
            Rect box = picture_rect(picture, o.x, o.y);
            if (!(assets_.exe.u32(def) & Carrier::kWholePicture) && !f.empty()) {
                const Rect16 size = assets_.tile_rect(f[0].id);
                box = {o.x + f[0].dx, o.y + f[0].dy, o.x + f[0].dx + size.w, o.y + f[0].dy + size.h};
            }
            carriers_.emplace_back(assets_.exe, def, o, box);
            carriers_.back().order = acting();
        }
    if (o.cls == "CBillboard")
        if (const uint32_t def = definition(o, kBillboardDefs)) billboards_.emplace_back(assets_.exe, def, o, picture_rect(assets_.exe.u32(def + 4), o.x, o.y));
    for (const Object& c : o.children) prepare(c);
}

int Scene::switch_value(const std::string& name) const
{
    if (name == "rain") return conditions_.rain;
    if (name == "wind") return conditions_.wind;
    if (name == "windLR") return conditions_.wind_dir;
    if (name == "time") return conditions_.time;
    if (name == "weather") return conditions_.weather;
    return switches_.value(name);
}

Rect Scene::picture_rect(uint32_t frame, int x, int y) { return picture_rect(frame_at(frame), x, y); }

Rect Scene::picture_rect(const Frame& frame, int x, int y)
{
    Rect all;
    bool first = true;
    for (const Tile& t : frame) {
        const Rect16 size = assets_.tile_rect(t.id);
        const Rect r{x + t.dx, y + t.dy, x + t.dx + size.w, y + t.dy + size.h};
        all = first ? r : Rect{std::min(all.left, r.left), std::min(all.top, r.top), std::max(all.right, r.right), std::max(all.bottom, r.bottom)};
        first = false;
    }
    return all;
}

// 0x42970e: every test named in the flags must pass. Bit 23 inverts.
bool Scene::condition(uint32_t flags, const std::string& name) const
{
    const bool invert = flags >> 23 & 1;
    const auto fails = [&](int shift, int value) {
        return (flags >> shift & 7) && (value < 3 && (flags >> shift >> value & 1)) == invert;
    };
    const bool failed = (name != kNoSwitch && fails(0, switch_value(name))) || fails(4, conditions_.rain) || fails(8, conditions_.wind) ||
                        ((flags & 0x700) && conditions_.wind && fails(12, conditions_.wind));
    return failed == invert;
}

bool Scene::open(const Object& exit) const { return condition(uint32_t(exit.num.at("condition")), exit.text.at("switch")); }  // 0x42b000

std::vector<const Object*> Scene::turned_doors()  // 0x42ace6
{
    std::vector<const Object*> out;
    for (auto& [o, was] : doors_)
        if (const bool now = open(*o); std::exchange(was, now) != now) out.push_back(o);
    return out;
}

Scene::Look Scene::look(const Object& o)
{
    Look l;
    l.base = o.base;
    l.frame = &o.tiles;
    const auto state = [&](uint32_t s) { l.base = (l.base & ~kStateMask) | s; };
    const auto indirect = [&](uint32_t table, uint32_t offset) {
        const uint32_t def = definition(o, table);
        l.frame = &frame_at(def ? assets_.exe.u32(def + offset) : 0);
    };
    if (o.cls == "CCover") {  // 0x42b755
        const auto cover = covers_.find(&o);
        state(cover == covers_.end() || cover->second.shut ? kState1 : 0x80000000u);
    } else if (o.cls == "CEarthFlug") {  // 0x42baba
        if (o.text.at("switch") != kNoSwitch) state(uint32_t(switch_value(o.text.at("switch")) + 1) << 30);
    } else if (o.cls == "CEarthRock") {
        state(condition(uint32_t(o.num.at("condition")), o.text.at("switch")) ? kState3 : kState1);
    } else if (o.cls == "CPlate") {
        l.frame = &frame_at(definition(o, kPlateDefs));
    } else if (o.cls == "CNumPlate") {  // 0x42642e
        const std::string& n = level_.name;
        const int number = n.size() < 4 ? 0 : n[3] < 'a' ? n[3] - 0x2f : n[3] - 0x60;
        l.frame = &frame_at(kNumberPlates + uint32_t(number) * 0x24);
    } else if (o.cls == "CExitFlg") {  // 0x42afaf
        l.frame = &frame_at(definition(o, kExitDefs));
        state(open(o) ? 0x80000000u : kState1);
    } else if (o.cls == "CBillboard") {  // 0x4424c9
        const Billboard* b = of(billboards_, o);
        l.frame = &frame_at(b ? b->look() : 0);
    } else if (o.cls == "CBillNet") {
        l.frame = &frame_at(assets_.exe.u32(kNetBillboardFrames));
    } else if (o.cls == "CFarce") {  // 0x444b00
        indirect(kFarceDefs, 0x1c);
    } else if (o.cls == "CGimkItem") {
        indirect(kItemDefs, 0);
        l.visible = !taken_.count(&o);
    } else if (o.cls == "CGimkSW") {  // 0x4455b0
        l.frame = &frame_at(definition(o, kSwitchDefs));
        const int v = switch_value(o.text.at("switch"));
        state(v == 2 ? kState3 : v ? 0x80000000u : kState1);
    } else if (o.cls == "CMapKey") {  // 0x4478ba
        indirect(kMapKeyDefs, 4);
        const int v = switch_value(o.text.at("switch"));
        state(o.num.at("hideWhen") >> v & 1 ? kState3 : kState1);
    } else if (o.cls == "CTrap") {  // 0x44968a
        const Trap* t = trap(o);
        l.frame = &frame_at(t ? t->look(machine_.frame & 1) : 0);
        state(t ? t->state(machine_.frame & 1) : kState1);
    } else if (o.cls == "CVending") {  // 0x44a635
        const auto sale = sales_.find(&o);
        const bool lit = sale != sales_.end() && sale->second.lit;
        indirect(kVendingDefs, lit ? 12 : 8);
        state(lit ? kState3 : kState1);
    } else if (o.cls == "CZeppelin") {  // 0x44c13e
        const Carrier* c = of(carriers_, o);
        l.frame = &frame_at(c ? c->look() : 0);
    }
    return l;
}

void Scene::draw_frame(const View& v, const Frame& frame, uint32_t base, int x, int y)  // 0x40953c
{
    for (const Tile& t : frame) {
        if ((t.id & kStateMask) && (t.id & kStateMask) != (base & kStateMask)) continue;
        const uint32_t id = t.id + base;
        assets_.draw_tile(v.canvas, id + uint32_t(machine_.tile_step(id)), v.x + x + t.dx, v.y + y + t.dy);
    }
}

void Scene::draw_pole(const View& v, const Object& o)  // 0x4421b8, 0x4428ca
{
    const Frame& two = frame_at(kPoleTwoUnits);
    if (two.empty()) return;
    const int step = assets_.rects[two[0].id >> 26 & 15].at(two[0].id & 0x7fff).h;
    int y = o.y;
    const int units = o.num.at("height");
    for (int n = units >> 1; n > 0; --n, y += step) draw_frame(v, two, 0, o.x, y);
    if (units & 1) draw_frame(v, frame_at(kPoleOneUnit), 0, o.x, y);
}

int Scene::pond_depth(const Object& o) const  // 0x42d4e0, in units of 4 pixels
{
    const auto level = water_line(o);
    return level ? std::max((pool_rect(o).bottom - *level) >> 2, 0) : 0;
}

Shower Scene::shower() const
{
    const int rain = conditions_.rain;
    return {rain, int(assets_.exe.u32(0x46e2a8 + 4 * uint32_t(rain * 3 + conditions_.wind)))};
}

std::optional<Pond> Scene::pond(const Object& o)
{
    const uint32_t def = definition(o, kPondDefs);
    if (!def) return {};
    const Exe& exe = assets_.exe;
    return Pond{exe.u32(def), int(exe.u32(def + 0x30)), int(exe.u32(def + 0x34)), uint8_t(exe.u32(def + 4)),
                exe.u32(def + 0x38), exe.u32(def + 0x3c), exe.u32(def + 0x40), exe.u32(def + 0x44)};
}

Rect Scene::pool_rect(const Object& o) const
{
    const int left = o.x + o.rect[0], top = o.y + o.rect[1];
    return {left, top, left + int(o.grid.width) * 40, top + int(o.grid.height) * 40};
}

std::optional<Pond> Scene::pond_at(const Rect& r)
{
    for (const Pool& p : pools_) {
        const Rect box = pool_rect(*p.object);
        if (p.depth && box.left < r.right && r.left < box.right && box.top < r.bottom && r.top < box.bottom) return pond(*p.object);
    }
    return {};
}

// Puts moving ground and water into the collision grid.
void Scene::fill_rock(const Object& o)
{
    const auto offset = [&](const char* name) { return o.num.count(name) ? o.num.at(name) : 0; };
    if (o.cls == "CEarthRock") {
        ground_.push_back({&o, condition(uint32_t(o.num.at("condition")), o.text.at("switch"))});
        if (ground_.back().second) rock_.stamp(o.grid, o.x + offset("gridX"), o.y + offset("gridY"), 0xdf);
    }
    if (o.cls == "CEarthFluct") {  // 0x42c531
        lifts_.push_back({&o, lift_y(o)});
        rock_.stamp(o.grid, o.x + offset("gridX"), lifts_.back().second + offset("gridY"), 0xdf);
    }
    if (o.cls == "CPond" && !o.grid.cells.empty() && definition(o, kPondDefs)) {
        const int depth = pond_depth(o);
        pools_.push_back({&o, depth, depth});
        fill_pool(o, depth, true);
    }
    for (const Object& c : o.children) fill_rock(c);
}

void Scene::fill_pool(const Object& o, int depth, bool there)  // 0x42d506
{
    const uint8_t bits = pond(o)->surface;
    const int w = int(o.grid.width), h = int(o.grid.height);
    depth = std::min(depth, h * 10 - 1);
    const int partial = h - depth / 10 - 1, left = o.x + o.rect[0], top = o.y + o.rect[1];
    const auto fill = [&](const Rect& r) { there ? rock_.set(r, bits) : rock_.clear(r, bits); };
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col) {
            const uint8_t c = o.grid.cells[size_t(row * w + col)];
            const Rect cell{left + col * 40, top + row * 40, left + col * 40 + 40, top + row * 40 + 40};
            if (c & 0x30) continue;
            if (row <= partial && (c & 4)) fill(cell);
            if (!depth) continue;
            if (row == partial && (c & 1)) fill({cell.left, cell.bottom - depth % 10 * 4 - 4, cell.right, cell.bottom});
            if (row > partial && (c & 5)) fill(cell);
        }
}

void Scene::draw_pond(const View& v, const Object& o)  // 0x42cb76
{
    const uint32_t def = definition(o, kPondDefs);
    const int w = int(o.grid.width), h = int(o.grid.height);
    if (!def || o.grid.cells.empty()) return;
    const Exe& exe = assets_.exe;
    const int left = v.x + o.x + o.rect[0], top = v.y + o.y + o.rect[1];

    const int depth = std::min(pond_depth(o), h * 10 - 1);

    const uint32_t colors = def + (conditions_.wind ? 0x20 : 0x10);
    const uint32_t surface_id = exe.u32(colors), full_id = exe.u32(def + 8);
    const size_t sheet = surface_id >> 26 & 15;
    const auto rect = [&](uint32_t id) {
        Rect16 r = assets_.rects[id >> 26 & 15].at(id & 0x7fff);
        r.w = r.h = 40;
        return r;
    };
    Rect16 surface = rect(surface_id);
    const uint32_t step = exe.u32(colors + 4) * 16 + exe.u32(colors + 8) * 4 + exe.u32(colors + 12);
    surface.x = int16_t(surface.x + machine_.step(step) * 40);
    const Rect16 full = rect(full_id);
    const auto put = [&](int col, int y, Rect16 r) { v.canvas.blit(assets_.sheets[sheet], r, left + col * 40, y, true); };
    const uint32_t drops = conditions_.rain == 2 ? exe.u32(def + 0xc) : 0;
    const auto rain = [&](int col, int y) {  // 0x42d00a: heavy rain on the open surface
        const int x = left + col * 40;
        if (!drops || !rock_.open_sky(x - v.x, y - v.y)) return;
        const int r = machine_.random();
        if (r & 12) assets_.draw_tile(v.canvas, drops + uint32_t(machine_.tile_step(drops)), x + (r >> 5), y + (r & 3) + 4 - 20);
    };
    const Rect view{v.canvas.left, v.canvas.top, v.canvas.right, v.canvas.bottom};
    if (left >= view.right || left + w * 40 <= view.left || top >= view.bottom || top + h * 40 <= view.top) return;

    const int partial = h - depth / 10 - 1;  // row that holds the water surface
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col) {
            const uint8_t c = o.grid.cells[size_t(row * w + col)];
            if (c & 0x40) continue;
            const int y = top + row * 40;
            if (row <= partial && (c & 4)) {  // always filled
                put(col, y, c & 8 ? surface : full);
                if (c & 8) rain(col, y);
            }
            if (!depth) continue;
            if (row == partial && (c & 1)) {
                Rect16 r = surface;
                r.h = int16_t(depth % 10 * 4 + 4);
                put(col, y + 40 - r.h, r);
                rain(col, y + 40 - r.h);
            } else if (row > partial && (c & 5)) {
                put(col, y, c & 2 ? surface : full);
                if (c & 2) rain(col, y);
            }
        }
}

void Scene::draw_children(const View& v, const Object& o)
{
    for (const Object& c : o.children) draw_tree(v, c);
}

void Scene::draw_tree(const View& v, const Object& o)
{
    if (o.cls == "CEarthFluct") {  // 0x42c4dd
        draw_children(v, o);
        draw_frame(v, o.tiles, o.base, o.x, lift_y(o));
        return;
    }
    if (o.cls == "CPond") draw_pond(v, o);
    if (o.cls == "CBillboard" || o.cls == "CBillNet") draw_pole(v, o);
    const Look l = look(o);
    if (Trap* t = o.cls == "CTrap" ? const_cast<Trap*>(trap(o)) : nullptr) {  // 0x449389
        int jolt = t->struck ? 1 + int(machine_.frame & 1) : 0;
        if (t->is(Trap::kHeavyJolt)) jolt *= 2;
        draw_frame(v, *l.frame, l.base, o.x + (t->struck == 1 ? -jolt : jolt), o.y + t->lift);
        t->struck = 0;
        t->gone = !t->health;
    } else if (Carrier* c = o.cls == "CZeppelin" ? of(carriers_, o) : nullptr) {  // 0x44bf2a
        const int jolt = c->struck ? 2 + int(machine_.frame & 1) : 0;
        const bool up = c->health && c->is(Carrier::kTrembles) && !((uint32_t(c->x >> 2) + machine_.frame) & 3);
        draw_frame(v, *l.frame, l.base, o.x + c->dx() + (c->struck == 1 ? -jolt : jolt), o.y + c->dy() + up);
        c->struck = 0;
    } else if (Billboard* b = o.cls == "CBillboard" ? of(billboards_, o) : nullptr) {  // 0x4421b8
        const int jolt = b->struck ? 2 + int(machine_.frame & 1) : 0;
        draw_frame(v, *l.frame, l.base, o.x + (b->struck == 1 ? -jolt : jolt), o.y);
        b->struck = 0;
    } else if (l.visible) {
        draw_frame(v, *l.frame, l.base, o.x, o.y);
    }
    draw_children(v, o);
}

void Scene::draw_sky(Canvas& canvas, int level_y)  // 0x424af8, 0x447929, 0x447a89
{
    step_sky();  // drawing moves the sky once more, on top of update()
    const auto& r = assets_.sky_rects;
    const int x = canvas.left;
    const int y = canvas.top + std::max(-level_y / 8, canvas.bottom - canvas.top - r.at(0).h);
    if (sky_number() != 4) {
        canvas.blit(assets_.sky, r.at(0), x + sky_x_, y, false);
        canvas.blit(assets_.sky, r.at(0), x + sky_x_ - 640, y, false);
        return;
    }
    canvas.fill(x, y, Canvas::kWidth, r.at(1).h, 0);
    canvas.blit(assets_.sky, r.at(1), x + 400, y, false);
    for (int left : {x + sky_x_, x + sky_x_ - 640}) {
        canvas.blit(assets_.sky, r.at(2), left, y, true);
        canvas.blit(assets_.sky, r.at(3), left, y + r.at(2).h, false);
    }
}

// Order from Stage__draw (0x42309e).
void Scene::draw_sprite(Canvas& canvas, int camera_x, int camera_y, uint32_t frame, uint32_t base, int x, int y)
{
    draw_frame({canvas, canvas.left - camera_x, canvas.top - camera_y}, frame_at(frame), base, x, y);
}

void Scene::draw(Canvas& canvas, int x, int y, unsigned layers)
{
    if (layers & kSky) canvas.fill(canvas.left, canvas.top, canvas.right - canvas.left, canvas.bottom - canvas.top, 0);
    const View v{canvas, canvas.left - x, canvas.top - y};
    if (layers & kSky) draw_sky(canvas, y);
    // The background moves at two thirds of the camera's speed.
    if (layers & kVista) draw_tree({canvas, canvas.left - (x - x / 3), v.y}, level_.vista);
    if (layers & kStage) draw_tree(v, level_.stage);
    if (layers & kGimk) draw_tree(v, level_.gimk);
    if (layers & kExit) draw_tree(v, level_.exits);
    if (layers & kItem) draw_tree(v, level_.items);
    if (layers & kFront) draw_tree(v, level_.front);
}

}  // namespace hdk
