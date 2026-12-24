#include "formats/level.h"

namespace hdk {

std::vector<uint8_t> decode_rle(Reader& r, size_t count)
{
    if (r.u8() != 0) throw FormatError("unknown grid compression");
    std::vector<uint8_t> out;
    out.reserve(count);
    uint8_t slot[7] = {1, 1, 2, 4, 8, 16, 0};
    size_t multiplier = 32;
    while (out.size() < count) {
        const uint8_t code = r.u8();
        size_t run = size_t(code & 31) + 1;
        const int kind = code >> 5;
        if (kind == 7) {  // long run of the current value
            run *= multiplier;
            multiplier <<= 5;
        } else {
            multiplier = 32;
            if (kind == 0) {  // literal value, remembered in the recent list
                const uint8_t v = r.u8();
                for (int i = 5; i > 1; --i) slot[i] = slot[i - 1];
                slot[0] = slot[1] = v;
            } else {
                slot[0] = slot[kind];
            }
        }
        if (run > count - out.size()) throw FormatError("grid run too long");
        out.insert(out.end(), run, slot[0]);
    }
    return out;
}

namespace {

constexpr size_t kMaxCells = 1 << 24;

std::vector<uint8_t> read_cells(Reader& r, uint32_t w, uint32_t h)
{
    if (w && h > kMaxCells / w) throw FormatError("grid too large");
    return decode_rle(r, size_t(w) * h);
}

class Loader {
public:
    explicit Loader(Reader& r) : r_(r) {}

    Object object(const std::string& cls, int depth = 0)
    {
        if (depth > 32) throw FormatError("objects nested too deeply");
        Object o;
        o.cls = cls;
        depth_ = depth;
        if (cls == "CGame") game(o);
        else if (cls == "CGameRoot") { flags(); game(o); }                  // 0x4130fd
        else if (cls == "CGimkRoot") { flags(); gimk(o); }                  // 0x42a4c7
        else if (cls == "CMarkRoot") { flags(); mark(o); }                  // 0x429dc2
        else if (cls == "CEarth" ) earth(o);
        else if (cls == "CCover") { flags(); earth(o); }                    // 0x42b6f7
        else if (cls == "CEarthFlug") earth_flug(o);
        else if (cls == "CEarthRock") {                                     // 0x42be6c
            flags();
            num(o, "gridX"); num(o, "gridY"); num(o, "condition");
            o.grid = rock();
            earth_flug(o);
        } else if (cls == "CEarthFluct") {                                  // 0x42c403
            flags();
            num(o, "flags"); num(o, "gridX"); num(o, "gridY");
            o.grid = rock();
            earth_flug(o);
        } else if (cls == "CPond") pond(o);
        else if (cls == "CPlate") { flags(); text(o, "def"); earth(o); }    // 0x443d60
        else if (cls == "CNumPlate") { flags(); earth(o); }                 // 0x444042
        else if (cls == "CExit") exit(o);
        else if (cls == "CExitFlg") {                                       // 0x42ae7f
            flags(); num(o, "condition"); text(o, "switch"); text(o, "def"); exit(o);
        } else if (cls == "CBillboard") {                                   // 0x44207e
            flags(); text(o, "def"); o.num["height"] = r_.i16(); gimk(o);
        } else if (cls == "CBillNet") {                                     // 0x4427dc
            flags(); o.num["height"] = r_.i16(); gimk(o);
        } else if (cls == "CFarce" || cls == "CGimkItem" || cls == "CVending") {
            flags(); text(o, "def"); gimk(o);                               // 0x44434f 0x44538f 0x449e94
        } else if (cls == "CVendNet") { flags(); gimk(o); }                 // 0x44a8d6
        else if (cls == "CGimkSW") {                                        // 0x4457f0
            flags(); o.num["value"] = int8_t(r_.u8()); text(o, "switch"); text(o, "def"); gimk(o);
        } else if (cls == "CMapKey") {                                      // 0x446ca0
            flags(); text(o, "def"); text(o, "message"); text(o, "color");
            o.num["value"] = int8_t(r_.u8()); num(o, "hideWhen"); text(o, "switch"); gimk(o);
        } else if (cls == "CTrap") {                                        // 0x448cd2
            flags(); text(o, "def"); o.num["a"] = r_.u16(); o.num["b"] = r_.i16();
            o.num["value"] = int8_t(r_.u8()); text(o, "switch"); gimk(o);
        } else if (cls == "CZeppelin") {                                    // 0x44b3d4
            flags(); text(o, "def"); o.num["value"] = int8_t(r_.u8()); text(o, "switch"); gimk(o);
        } else if (cls == "COut") { flags(); mark(o); }                     // 0x445afe
        else if (cls == "CCastMK") cast(o);
        else if (cls == "CCastMKsp") {                                      // 0x446823
            flags(); text(o, "message"); text(o, "color"); text(o, "special"); cast(o);
        } else throw FormatError("unknown class " + cls);
        return o;
    }

    Grid rock()  // 0x40b925
    {
        flags();
        Grid g;
        g.width = r_.u32();
        g.height = r_.u32();
        // An empty grid has no cell data at all, not even the compression byte.
        if (g.width && g.height) g.cells = read_cells(r_, g.width, g.height);
        return g;
    }

    void switches(Level& level)  // CFListStage 0x44183d
    {
        flags();
        for (int i = 0; i < 4; ++i) {  // CFListStagePos 0x4410a6
            flags();
            HeightBase h;
            h.name = r_.str();
            h.x = r_.i32();
            h.y = r_.i32();
            level.heights.push_back(h);
        }
        level.stage_flags = r_.u32();
        flags();  // CFList 0x429570
        const std::string first = r_.str();
        if (first != "EOF") throw FormatError("stored switch values are not supported: " + first);
    }

private:
    uint8_t flags() { return r_.u8(); }
    void num(Object& o, const char* key) { o.num[key] = r_.i32(); }
    void text(Object& o, const char* key) { o.text[key] = r_.str(); }

    void game(Object& o)  // CGame 0x4125e2
    {
        const uint8_t f = flags();
        if (f & 0xf0) throw FormatError("unknown CGame flags");
        o.id = r_.u32();
        if (f & 2) {
            o.has_pos = true;
            o.x = r_.i32();
            o.y = r_.i32();
        }
        if (f & 4) {
            o.has_rect = true;
            for (int32_t& v : o.rect) v = r_.i32();
        }
        if (f & 8) {
            o.base = r_.u32();
            for (int n = r_.u16(); n > 0; --n) {
                Tile t;
                t.id = r_.u32();
                t.dx = r_.i32();
                t.dy = r_.i32();
                o.tiles.push_back(t);
            }
        }
        if (f & 1) {
            const int depth = depth_;
            for (int n = r_.u16(); n > 0; --n) {
                // A negative index introduces a new object (0x40a48d). References
                // to earlier objects never occur in level files.
                if (r_.i16() >= 0) throw FormatError("object reference in level file");
                Object child = object(r_.str(), depth + 1);
                if (!(child.id & 0x80000000u)) o.children.push_back(std::move(child));
            }
            depth_ = depth;
        }
    }
    void gimk(Object& o)  // CGimk 0x42a147
    {
        if (!(flags() & 0x10)) num(o, "gimk");
        game(o);
    }
    void mark(Object& o)  // CMark 0x429ba0
    {
        if (!(flags() & 0x10)) text(o, "name");
        game(o);
    }
    void earth(Object& o)  // CEarth 0x42b439
    {
        flags();
        game(o);
    }
    void earth_flug(Object& o)  // CEarthFlug 0x42ba23
    {
        flags();
        text(o, "switch");
        earth(o);
    }
    void exit(Object& o)  // CExit 0x42a847
    {
        flags();
        num(o, "kind");
        text(o, "target");
        text(o, "arrival");
        gimk(o);
    }
    void pond(Object& o)  // CPond 0x42ca0d
    {
        flags();
        num(o, "flags");
        text(o, "def");
        o.grid.width = r_.u32();
        if (o.grid.width) {
            o.grid.height = r_.u32();
            o.grid.cells = read_cells(r_, o.grid.width, o.grid.height);
        }
        text(o, "switch");
        earth(o);
    }
    void cast(Object& o)  // CCastMK 0x44611f
    {
        flags();
        num(o, "a");
        num(o, "flags");
        o.num["count"] = int8_t(r_.u8());
        o.num["c"] = r_.i16();
        o.num["d"] = r_.i16();
        text(o, "leader");
        text(o, "follower");
        text(o, "vehicle");
        text(o, "controller");
        mark(o);
    }

    Reader& r_;
    int depth_ = 0;
};

}  // namespace

std::vector<RawRecord> split_records(const Bytes& data)
{
    std::vector<RawRecord> out;
    for (size_t pos = 0; pos < data.size();) {
        Reader r(data.data(), data.size());
        r.seek(pos);
        const uint32_t size = r.u32();  // includes these four bytes
        if (size < 5 || size > data.size() - pos) throw FormatError("bad record size");
        RawRecord rec;
        rec.name = r.str();
        rec.offset = r.pos();
        if (rec.offset > pos + size) throw FormatError("bad record name");
        rec.size = pos + size - rec.offset;
        out.push_back(rec);
        pos += size;
    }
    return out;
}

Level load_level(const std::filesystem::path& path)
{
    const Bytes data = read_file(path);
    Level level;
    level.name = path.stem().string();
    int seen = 0;
    for (const RawRecord& rec : split_records(data)) {
        Reader r(data.data() + rec.offset, rec.size);
        Loader loader(r);
        const std::string cls = r.str();
        const std::string where = level.name + "/" + rec.name;
        try {
            const std::pair<const char*, Object*> trees[] = {
                {"VISTA_0", &level.vista}, {"STAGE_0", &level.stage}, {"FRONT_0", &level.front},
                {"GIMK_0", &level.gimk},   {"EXIT_0", &level.exits},  {"ITEM_0", &level.items},
                {"ENEMY_0", &level.enemies}, {"OUT_0", &level.outs}};
            bool known = true;
            if (rec.name == "ROCK_0" && cls == "CRock") level.rock = loader.rock();
            else if (rec.name == "FLUG_0" && cls == "CFListStage") loader.switches(level);
            else {
                known = false;
                for (const auto& [name, tree] : trees)
                    if (rec.name == name) {
                        *tree = loader.object(cls);
                        known = true;
                    }
            }
            if (!known) throw FormatError("unknown record");
            if (r.left()) throw FormatError(std::to_string(r.left()) + " bytes left over");
        } catch (const FormatError& e) {
            throw FormatError(where + " at byte " + std::to_string(r.pos()) + ": " + e.what());
        }
        ++seen;
    }
    int serial = 0;
    const auto number = [&](const auto& self, Object& o) -> void {
        o.serial = ++serial;
        for (Object& c : o.children) self(self, c);
    };
    for (Object* o : {&level.vista, &level.stage, &level.front, &level.gimk, &level.exits, &level.items, &level.enemies, &level.outs}) number(number, *o);
    if (seen != 10) throw FormatError(level.name + ": expected 10 records, found " + std::to_string(seen));
    return level;
}

}  // namespace hdk
