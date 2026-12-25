#include "formats/save.h"

#include <algorithm>
#include <utility>

namespace hdk {

namespace {

const Object* find_id(const Object& o, uint32_t id)
{
    for (const Object& c : o.children) {
        if (c.id == id) return &c;
        if (const Object* found = find_id(c, id)) return found;
    }
    return nullptr;
}

// The classes whose own data is a plain list: their fields, then the class they are
// made from. i: four bytes, h: two, b: one (c: with a sign), s: a name, m: the animation, z: CZCast.
struct Layout {
    const char* cls;
    const char* fields;
    const char* base;
};
constexpr Layout kLayouts[] = {
    {"CHuman", "i:turned", "CCast"},                                    // 0x42da0c
    {"CBoss", "i:money i:charge i:shield", "CHuman"},                   // 0x42e8a6
    {"CZBoss", "i:no_master", "CBoss"},                                 // 0x43a856
    {"CGeneral", "", "CHuman"}, {"CChibi", "", "CHuman"}, {"CZChicken", "", "CHuman"},
    {"CABoss", "", "CGeneral"}, {"CBBoss", "", "CGeneral"}, {"CCBoss", "", "CGeneral"},
    {"CDBoss", "", "CGeneral"}, {"CEBoss", "", "CGeneral"}, {"CFBoss", "", "CGeneral"},
    {"CBomber", "i:ammo i:ammo_max", "CHuman"}, {"CGunner", "i:ammo i:ammo_max", "CHuman"},  // 0x42f770
    {"CLaser", "i:ammo i:ammo_max", "CHuman"}, {"CBlaze", "i:ammo i:ammo_max", "CHuman"},
    {"CBazooka", "i:ammo i:ammo_max", "CHuman"},
    {"CAPistol", "", "CGunner"}, {"CABomber", "", "CBomber"}, {"CAGunner", "", "CGunner"}, {"CALaser", "", "CLaser"},
    {"CABlaze", "", "CBlaze"}, {"CABazooka", "", "CBazooka"}, {"CBBomber", "", "CBomber"}, {"CBGunner", "", "CGunner"},
    {"CBLaser", "", "CLaser"}, {"CBBlaze", "", "CBlaze"}, {"CBBazooka", "", "CBazooka"},
    {"CZBomber", "z:", "CBomber"}, {"CZGunner", "z:", "CGunner"}, {"CZLaser", "z:", "CLaser"},   // 0x43b2b1
    {"CZBlaze", "z:", "CBlaze"}, {"CZBazooka", "z:", "CBazooka"},
    {"CZHBomber", "", "CBomber"}, {"CZHGunner", "", "CGunner"}, {"CZHLaser", "", "CLaser"},
    {"CZHBlaze", "", "CBlaze"}, {"CZHBazooka", "", "CBazooka"},
    {"CSuprier", "i:ammo i:ammo_max", "CHuman"}, {"CZSuprier", "", "CSuprier"},  // 0x431607
    {"CKeyMan", "i:speech_wait i:speech_tiles i:speech_ticks s:speech", "CHuman"},  // 0x431d4c
    {"CKeyMan0", "", "CKeyMan"}, {"CGhost", "i:ticks", "CKeyMan"},               // 0x43945c
    {"CCntner0", "", "CBlock"}, {"CCntner1", "", "CBlock"}, {"CStepLR", "", "CBlock"},
    {"CRobot0", "", "CVehicle"}, {"CLeap0", "", "CVehicle"}, {"CTank0", "", "CVehicle"}, {"CTire0", "", "CVehicle"},
    {"CFly0", "", "CVehicle"}, {"CSubMar0", "", "CVehicle"}, {"CDefence0", "", "CVehicle"}, {"CDefence1", "", "CVehicle"},
    {"CGeneralVehicle", "i:shielded i:runners", "CVehicle"},                    // 0x433e43
    {"CBossA", "", "CGeneralVehicle"}, {"CBossB", "", "CGeneralVehicle"}, {"CBossC", "", "CGeneralVehicle"},
    {"CBossD", "", "CGeneralVehicle"}, {"CBossE", "", "CGeneralVehicle"}, {"CBossEE", "", "CGeneralVehicle"},
    {"CBall", "i:fraction_x i:fraction_y i:vx i:vy i:life i:ball_status b:landing b:extra_stops i:floor_y", "CGame"},  // 0x427157
    {"CShot", "s:def i:shot_flags i:damage i:owner m:", "CBall"},               // 0x427f71
    {"CItem", "s:def", "CBall"},                                                // 0x4399d3
    {"CFlash", "m:", "CGame"}, {"CFlashPos", "", "CFlash"},                     // 0x416083
    {"CFlashMOVE", "i:fraction_x i:fraction_y i:vx i:vy", "CFlash"}, {"CFlSMOKE", "i:fraction_x i:fraction_y i:vx i:vy", "CFlash"},
    {"CFlBubble", "i:fraction_x i:fraction_y i:vx i:vy", "CFlash"}, {"CFlButterfly", "i:fraction_x i:fraction_y i:vx i:vy", "CFlash"},
    {"CFlSKY", "i:ticks", "CFlSMOKE"},                                          // 0x41697f
    {"CFlashHIT", "i:kind i:blast_flags i:damage i:damage_step i:side", "CFlash"},  // 0x4170f2
    {"CFlMovSTR", "", "CFlashSTR"}, {"CFStrSMOKE", "i:fraction_x i:fraction_y i:vx i:vy", "CFlashSTR"},
    {"CSpBalloon", "i:n54 i:n58 i:n5c i:n60 i:n64 i:n68 i:n6c i:n70 i:n74 i:n78 i:n7c s:string", "CGame"},  // 0x4480a1
    {"CSpBalSMOKE", "i:fraction_x i:fraction_y i:vx i:vy", "CSpBalloon"},       // 0x44890f
    {"CCtrl", "i:mark", ""},                                                    // 0x41ef7a
    {"CCtrlKey", "i:crouching i:keys", "CCtrl"},                                // 0x41f271
    {"CCtrlDEMO", "", "CCtrl"},
    {"CCtrlTaxi", "h:run_ticks", "CCtrl"},                                            // 0x4439b8
    {"CCtrlEarth", "i:last_x i:last_y i:heading i:turns", "CCtrl"},             // 0x41f56a
    {"CCtrlDefn", "", "CCtrlEarth"}, {"CCtrlChase", "", "CCtrlEarth"},
    {"CCtrlArea", "i:hold", "CCtrlEarth"}, {"CCtrlEscape", "", "CCtrlArea"}, {"CCtrlAreaEsc", "", "CCtrlArea"},
    {"CCtrlVA_HE", "", "CCtrlArea"}, {"CCtrlVE_HA", "", "CCtrlArea"},
    {"CCtrlPos", "i:to_x i:to_y", "CCtrlEarth"},                                // 0x442f0e
    {"CCtrlMapKey", "i:hole h:run_ticks", "CCtrlPos"},                              // 0x44313d
    {"CCtrlChibi", "h:seed h:run_ticks h:turn_ticks h:run_turns i:run_heading i:from_x i:from_y", "CCtrlEarth"},  // 0x44345f
};
constexpr uint32_t kCastDefinitions = 0x484010;

class Loader {
public:
    Loader(Reader& r, const Exe& exe) : r_(r), exe_(exe) {}

    SavedObject object()  // 0x40a2da
    {
        if (++depth_ > 16) throw FormatError("objects nested too deeply");
        SavedObject o;
        o.cls = r_.str();
        if (o.cls == "CGameRoot" || o.cls == "CCastRoot") {  // 0x4130fd, 0x41eeb1
            r_.u8();
            if (o.cls == "CCastRoot") r_.u8();
            game(o);
        } else {
            part(o, o.cls);
        }
        --depth_;
        return o;
    }

private:
    // One class of an object, down to the one everything is made from.
    void part(SavedObject& o, const std::string& cls)
    {
        if (cls == "CGame") return game(o);
        if (cls == "CCast") return cast(o, false);
        const uint8_t flags = r_.u8();
        (void)flags;
        if (cls == "CBlock") return cast(o, true);  // 0x43426b
        if (cls == "CVehicle") {                    // 0x43385c
            o.num["alarm"] = r_.i32();
            reference(o.rider);
            return cast(o, false);
        }
        if (cls == "CFlashSTR") {                   // 0x417719
            for (const char* name : {"font", "vy", "ticks"}) o.num[name] = r_.i32();
            if (r_.i16()) o.text["string"] = r_.str();
            return game(o);
        }
        const auto layout = std::find_if(std::begin(kLayouts), std::end(kLayouts), [&](const Layout& l) { return cls == l.cls; });
        if (layout == std::end(kLayouts)) throw FormatError("unknown class " + cls);
        const std::string fields = layout->fields;
        for (size_t at = 0; at < fields.size();) {
            const size_t end = std::min(fields.find(' ', at), fields.size());
            field(o, fields[at], fields.substr(at + 2, end - at - 2));
            at = end + 1;
        }
        if (*layout->base) part(o, layout->base);
    }

    void field(SavedObject& o, char type, const std::string& name)
    {
        switch (type) {
        case 'i': o.num[name] = r_.i32(); break;
        case 'h': o.num[name] = r_.i16(); break;
        case 'b': o.num[name] = r_.u8(); break;
        case 's': o.text[name] = r_.str(); break;
        case 'm': animation(o, false); break;
        case 'z': r_.u8(), o.num["medals"] = r_.i32(); break;  // 0x43ae68
        }
    }

    // CAnima (0x4156f5) or CMove (0x4159c5), which leaves out where it stopped for the dead.
    void animation(SavedObject& o, bool of_character)
    {
        const uint8_t flags = r_.u8();
        if (!of_character) {
            o.text["sequence"] = r_.str();
            o.num["anim_ticks"] = r_.u8();
            o.num["anim_left"] = r_.u8();
            o.num["anim_flags"] = r_.u16();
            o.num["anim_index"] = r_.i32();
            return;
        }
        if (!(flags & 1)) {
            o.num["anim_ticks"] = r_.u8();
            o.num["anim_left"] = r_.u8();
            o.num["anim_index"] = r_.i32();
            o.num["anim_flags"] = r_.u16();
            o.num["pose"] = r_.i32();
            o.num["variant"] = r_.i32();
        }
        o.num["right"] = r_.u8();
        o.num["slope"] = r_.i32();
        o.text["moves"] = r_.str();
    }

    void cast(SavedObject& o, bool block)  // 0x4186b9
    {
        r_.u8();
        o.text["def"] = r_.str();
        const auto def = exe_.lookup(kCastDefinitions, o.text["def"]);
        if (!def) throw FormatError("unknown definition " + o.text["def"]);
        const auto ints = [&](std::initializer_list<const char*> names) {
            for (const char* n : names) o.num[n] = r_.i32();
        };
        const auto bytes = [&](std::initializer_list<const char*> names) {
            for (const char* n : names) o.num[n] = r_.u8();
        };
        ints({"status", "max_health"});
        bytes({"floor"});
        ints({"result", "tile_flags"});
        if (o.get("status") & 2) {
            // Dead: nothing more is known.
        } else if (block) {
            ints({"health"});
        } else {
            ints({"cold", "poison", "health"});
            bytes({"shoot_ticks", "throw_ticks", "stunned"});
            ints({"fall_speed", "fraction_x", "fraction_y", "trail_lag", "trail_write", "trail_read", "trail_back", "trail_hold"});
            bytes({"floor_before"});
            ints({"floor_y", "state", "hit", "effects"});
            r_.u8();  // COrder 0x417ef5
            ints({"history_at"});
            for (int i = 0; i < 8; ++i) o.history.push_back(r_.u32());
            if (const uint32_t steps = exe_.u32(*def + 0x10)) {
                const std::vector<uint32_t> v = numbers(steps * 5);
                for (size_t i = 0; i < v.size(); i += 5) o.trail.push_back({int32_t(v[i]), int32_t(v[i + 1]), int32_t(v[i + 2]), int32_t(v[i + 3]), int32_t(v[i + 4])});
            }
            reference(o.control);
        }
        animation(o, true);
        game(o);
    }

    // 0x40a94c: a digit says how many numbers back the same one was; 0: a new one
    // follows, and the next digit tells which of its bytes are not 0.
    std::vector<uint32_t> numbers(uint32_t count)
    {
        if (r_.u8() != 0) throw FormatError("unknown compression");
        if (count > 4096) throw FormatError("too many numbers");
        std::vector<uint32_t> out;
        int pending = -1;
        const auto digit = [&] {
            if (pending >= 0) return uint32_t(std::exchange(pending, -1));
            const uint8_t two = r_.u8();
            pending = two >> 4;
            return uint32_t(two & 15);
        };
        while (out.size() < count) {
            if (const uint32_t back = digit()) {
                if (back > out.size()) throw FormatError("bad reference in packed numbers");
                out.push_back(out[out.size() - back]);
                continue;
            }
            const uint32_t there = digit();
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i)
                if (there >> i & 1) v |= uint32_t(r_.u8()) << (i * 8);
            out.push_back(v);
        }
        return out;
    }

    void reference(std::vector<SavedObject>& to)  // 0x40a54b
    {
        const int16_t n = r_.i16();
        if (n > 0) throw FormatError("object that is used twice");
        if (n < 0) to.push_back(object());
    }

    void game(SavedObject& o)  // 0x4125e2
    {
        const uint8_t f = r_.u8();
        if (f & 0xf8) throw FormatError("unknown CGame flags");
        o.id = r_.u32();
        if (f & 2) o.x = r_.i32(), o.y = r_.i32();
        if (f & 4)
            for (int32_t& v : o.rect) v = r_.i32();
        if (f & 1)
            for (int n = r_.u16(); n > 0; --n) reference(o.children);
    }

    Reader& r_;
    const Exe& exe_;
    int depth_ = 0;
};

SavedHeight height(Reader& r, bool map)
{
    if (map) r.u8();  // 0x444f67
    r.u8(), r.u8();   // 0x444e79, 0x444c9d
    SavedHeight h;
    h.target = r.i32();
    h.fraction = r.i32();
    r.u8();           // 0x4292c5
    h.now = r.i32();
    return h;
}

void object_state(Reader& r, const Object& o, std::vector<SavedState>& to);

// u32 count, then the id and state of each child.
void child_states(Reader& r, const Object& parent, uint32_t count, std::vector<SavedState>& to)
{
    while (count--) {
        const uint32_t id = r.u32();
        const Object* child = find_id(parent, id);
        if (!child) throw FormatError("state for an object that is not in the level");
        object_state(r, *child, to);
    }
}

void object_state(Reader& r, const Object& o, std::vector<SavedState>& to)
{
    const std::string& c = o.cls;
    const uint8_t flag = r.u8();
    const size_t at = to.size();
    to.push_back({o.id, {{"full", flag & 1}}});
    const auto ints = [&](std::initializer_list<const char*> names) {
        for (const char* n : names) to[at].num[n] = r.i32();
    };
    const auto shorts = [&](std::initializer_list<const char*> names) {
        for (const char* n : names) to[at].num[n] = r.i16();
    };
    if (c == "CTrap") {  // 0x448de3
        const uint32_t count = r.u32();
        if (!(o.num.at("a") & 1)) ints({"health"});
        if (flag & 1) {
            shorts({"waiting", "timer"});
            to[at].num["reload"] = r.u8();
            to[at].num["ruin_ticks"] = r.u8();
        }
        r.u8();
        return child_states(r, o, count, to);
    }
    if (c == "CVending") {  // 0x449f05
        const uint32_t count = r.u32();
        shorts({"lit", "sold"});
        r.u8();
        return child_states(r, o, count, to);
    }
    if (c == "CCastMK" || c == "CCastMKsp") {  // 0x446340, 0x4468e6
        if (c == "CCastMKsp") r.u8();
        ints({"flags"});
        to[at].num["followers"] = int8_t(r.u8());
        r.u8();
    } else if (c == "CBillboard") ints({"health"});  // 0x44212e
    else if (c == "CFarce") {                        // 0x4443b8
        ints({"health", "shift_x", "shift_y"});  // the last two are never set
        shorts({"sunk", "phase"});
        ints({"ticks", "mark", "shows"});
    } else if (c == "CGimkItem") to[at].num["taken"] = r.u8();  // 0x445431
    else if (c == "CMapKey") ints({"busy", "money"});           // 0x446dcd
    else if (c == "CZeppelin") {                                // 0x44b48e
        ints({"health", "sway", "lift"});
        shorts({"sunk"});
    } else if (c == "CExitFlg") r.u8();                         // 0x42af47
    else if (c != "CGimkSW" && c != "CBillNet" && c != "CVendNet" && c != "CExit" && c != "COut") throw FormatError("no state layout for " + c);
    r.u8();  // CGame
}

bool is_height(const std::string& n)
{
    return (n.size() > 1 && n[0] == 'w' && n[1] >= '0' && n[1] <= '9') || n.rfind("wind_", 0) == 0 ||
           n.rfind("windLR_", 0) == 0 || n.rfind("f_key", 0) == 0 || n.rfind("f_clear", 0) == 0 || n == "water0";
}

// The lists of a level come as the children of one object, in a fixed order.
std::vector<SavedObject> lists(Reader& r, const Exe& exe, size_t count)
{
    SavedObject root = Loader(r, exe).object();
    if (root.children.size() != count) throw FormatError("unexpected number of lists");
    return std::move(root.children);
}

void take_pair(std::vector<SavedObject> (&to)[2], SavedObject& from)
{
    if (from.children.size() != 2) throw FormatError("unexpected number of sides");
    for (size_t i = 0; i < 2; ++i) to[i] = std::move(from.children[i].children);
}

}  // namespace

SavedGame read_save(const std::filesystem::path& save, const std::filesystem::path& game_dir)
{
    const Bytes data = read_file(save);
    const Exe exe(find_nocase(game_dir, "HDKWIN.exe"));
    SavedGame out;
    std::map<std::string, Level> levels;
    const auto level = [&](const std::string& name) -> const Level& {
        if (!levels.count(name)) levels[name] = load_level(find_nocase(game_dir, "System/" + name + ".HDK"));
        return levels[name];
    };
    for (const RawRecord& rec : split_records(data)) {
        Reader r(data.data() + rec.offset, rec.size);
        const auto stage = [&](const char* suffix) {
            const std::string s = suffix;
            if (rec.name.size() <= s.size() || rec.name.compare(rec.name.size() - s.size(), s.size(), s) != 0) return std::string();
            std::string name = rec.name.substr(0, rec.name.size() - s.size());
            for (char& c : name)
                if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
            return name;
        };
        try {
            if (rec.name == "info") {
                out.label = r.str();
            } else if (rec.name == "_objects_0") {  // 0x423f34, order 0x4244b3
                auto all = lists(r, exe, 7);
                out.behind = std::move(all[0].children);
                out.effects = std::move(all[1].children);
                out.front = std::move(all[2].children);
                out.items = std::move(all[3].children);
                take_pair(out.shots, all[4]);
                out.waiting = std::move(all[5].children);
                take_pair(out.sides, all[6]);
            } else if (const auto d = stage("_objects_0"); !d.empty()) {  // 0x4240f8, order 0x424501
                SavedLevel& l = out.levels[d];
                auto all = lists(r, exe, 4);
                l.vehicles = std::move(all[0].children);
                take_pair(l.dead, all[1]);
                l.wrecks = std::move(all[2].children);
                l.props = std::move(all[3].children);
                l.objects = true;
            } else if (const auto a = stage("_FLUG_STAGE_0"); !a.empty()) {  // 0x4418ca
                SavedLevel& l = out.levels[a];
                const uint8_t flag = r.u8();
                for (int32_t& v : l.plain) v = r.i32();
                if (flag & 1)
                    for (int i = 0; i < 12; ++i) l.heights.push_back(height(r, false));
                else
                    for (int i = 0; i < 4; ++i) r.u32();  // where they were going, which `plain` tells too
                r.u8();
                l.switches = true;
            } else if (const auto b = stage("_MARK_ENEMY_0"); !b.empty()) {  // 0x429df6
                SavedLevel& l = out.levels[b];
                r.u8();
                child_states(r, level(b).enemies, r.u32(), l.marks);
                l.enemies = true;
            } else if (const auto c = stage("_GIMK_STAGE_0"); !c.empty()) {  // 0x42a4fb
                SavedLevel& l = out.levels[c];
                r.u8();
                child_states(r, level(c).gimk, r.u32(), l.gimk);
                r.u8();
                l.things = true;
            } else if (rec.name == "_CGG_0") {  // 0x42478f
                r.u8();
                for (const char* n : {"flags", "n60", "stage10", "stage14"}) out.num[n] = r.i32();
                out.level = r.str();
                r.u8();
                out.num["tick"] = r.i32();
                out.num["level_random"] = r.u8();
            } else if (rec.name == "_MAIN_0") {  // 0x4548ae, then CConfig 0x414d79, which is of no use here
                r.u8();
                for (bool& t : out.traded) t = r.u8();
                for (int i = 0; i < 3; ++i) r.u8();
                const uint8_t flag = r.u8();
                for (int i = 36 + (flag == 1 ? 4 : 0) + 0x70; i; --i) r.u8();
            } else if (rec.name == "_FLUG_0") {  // 0x44cdfb, 0x44067a, 0x429570
                if (r.str() != "CFListSolo") throw FormatError("unknown switch list");
                r.u8();
                for (int32_t& v : out.clear) v = r.i32();
                for (int32_t& v : out.keys) v = r.i32();
                for (int32_t& v : out.counts) v = r.i32();
                r.u8();
                for (const char* n : {"n24", "weather_left", "rain_left", "rain_phase", "wind_left", "wind_phase"}) out.num[n] = r.i32();
                for (int32_t& v : out.counts_before) v = r.i32();
                r.u8();
                for (std::string n = r.str(); n != "EOF"; n = r.str()) {
                    if (n == "key" || n == "clear") continue;  // follow from the above
                    if (is_height(n)) {
                        out.heights[n] = height(r, true);
                    } else {
                        r.u8();
                        out.plain[n] = r.i32();
                    }
                }
            } else {
                throw FormatError("unknown record");
            }
            if (r.left()) throw FormatError(std::to_string(r.left()) + " bytes left over");
            ++out.records;
        } catch (const FormatError& e) {
            out.errors.push_back(rec.name + " at byte " + std::to_string(r.pos()) + ": " + e.what());
        }
    }
    if (out.level.empty()) out.errors.push_back("no level");
    return out;
}

std::optional<std::string> save_label(const std::filesystem::path& save)
{
    try {
        const Bytes data = read_file(save);
        if (data.empty()) return {};
        for (const RawRecord& rec : split_records(data))
            if (rec.name == "info") return Reader(data.data() + rec.offset, rec.size).str();
        return "";
    } catch (const FormatError&) {
    }
    return {};
}

}  // namespace hdk
