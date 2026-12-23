#include "formats/save.h"

namespace hdk {

namespace {

void skip(Reader& r, size_t n)
{
    if (r.left() < n) throw FormatError("unexpected end of data");
    r.seek(r.pos() + n);
}

const Object* find_id(const Object& o, uint32_t id)
{
    for (const Object& c : o.children) {
        if (c.id == id) return &c;
        if (const Object* found = find_id(c, id)) return found;
    }
    return nullptr;
}

void object_state(Reader& r, const Object& o);

// u32 count, then the id and state of each child.
void child_states(Reader& r, const Object& parent, uint32_t count)
{
    while (count--) {
        const uint32_t id = r.u32();
        const Object* child = find_id(parent, id);
        if (!child) throw FormatError("state for an object that is not in the level");
        object_state(r, *child);
    }
}

void object_state(Reader& r, const Object& o)
{
    const std::string& c = o.cls;
    const uint8_t flag = r.u8();
    if (c == "CTrap") {  // 0x448de3
        const uint32_t count = r.u32();
        if (!(o.num.at("a") & 1)) skip(r, 4);
        if (flag & 1) skip(r, 6);
        skip(r, 1);
        child_states(r, o, count);
    } else if (c == "CVending") {  // 0x449f05
        const uint32_t count = r.u32();
        skip(r, 4 + 1);
        child_states(r, o, count);
    } else if (c == "CCastMK") skip(r, 5 + 2);     // 0x446340: flags, count, CMark, CGame
    else if (c == "CCastMKsp") skip(r, 1 + 5 + 2); // 0x4468e6
    else if (c == "CBillboard") skip(r, 4 + 1);    // 0x44212e
    else if (c == "CFarce") skip(r, 28 + 1);       // 0x4443b8
    else if (c == "CGimkItem") skip(r, 1 + 1);     // 0x445431: taken
    else if (c == "CMapKey") skip(r, 8 + 1);       // 0x446dcd
    else if (c == "CZeppelin") skip(r, 14 + 1);    // 0x44b48e
    else if (c == "CExitFlg") skip(r, 2);          // 0x42af47
    else if (c == "CGimkSW" || c == "CBillNet" || c == "CVendNet" || c == "CExit" || c == "COut") skip(r, 1);
    else throw FormatError("no state layout for " + c);
}

bool is_height(const std::string& n)
{
    return (n.size() > 1 && n[0] == 'w' && n[1] >= '0' && n[1] <= '9') || n.rfind("wind_", 0) == 0 ||
           n.rfind("windLR_", 0) == 0 || n.rfind("f_key", 0) == 0 || n.rfind("f_clear", 0) == 0;
}

}  // namespace

SaveSummary read_save(const std::filesystem::path& save, const std::filesystem::path& game_dir)
{
    const Bytes data = read_file(save);
    SaveSummary out;
    std::map<std::string, Level> levels;
    const auto level = [&](const std::string& name) -> const Level& {
        if (!levels.count(name)) levels[name] = load_level(find_nocase(game_dir, "System/" + name + ".HDK"));
        return levels[name];
    };
    for (const RawRecord& rec : split_records(data)) {
        Reader r(data.data() + rec.offset, rec.size);
        const auto stage = [&](const char* suffix) {
            const std::string s = suffix;
            return rec.name.size() > s.size() && rec.name.compare(rec.name.size() - s.size(), s.size(), s) == 0
                       ? rec.name.substr(0, rec.name.size() - s.size())
                       : std::string();
        };
        try {
            if (rec.name == "info") {
                out.label = r.str();
            } else if (rec.name == "_objects_0" || !stage("_objects_0").empty()) {
                ++out.runtime_objects;
                continue;
            } else if (const auto a = stage("_FLUG_STAGE_0"); !a.empty()) {  // 0x4418ca
                const uint8_t flag = r.u8();
                skip(r, 32);                       // plain switches
                skip(r, flag & 1 ? 12 * 15 : 16);  // heights: complete, or targets only
                skip(r, 1);
            } else if (const auto b = stage("_MARK_ENEMY_0"); !b.empty()) {  // 0x429df6
                skip(r, 1);
                child_states(r, level(b).enemies, r.u32());
            } else if (const auto c = stage("_GIMK_STAGE_0"); !c.empty()) {  // 0x42a4fb
                skip(r, 1);
                child_states(r, level(c).gimk, r.u32());
                skip(r, 1);
            } else if (rec.name == "_CGG_0") {  // 0x42478f
                skip(r, 1 + 16);
                out.level = r.str();
                skip(r, 1 + 4 + 1);
            } else if (rec.name == "_MAIN_0") {  // 0x4548ae: progress bytes, then CConfig 0x414d79
                skip(r, 1 + 11 + 3);
                const uint8_t flag = r.u8();
                skip(r, 36 + (flag == 1 ? 4 : 0) + 0x70);
            } else if (rec.name == "_FLUG_0") {  // 0x44cdfb, 0x44067a, 0x429570
                if (r.str() != "CFListSolo") throw FormatError("unknown switch list");
                skip(r, 1 + 0x28 + 0x28 + 0x34);
                skip(r, 1 + 24 + 0x34);
                skip(r, 1);
                for (std::string n = r.str(); n != "EOF"; n = r.str())
                    if (n != "key" && n != "clear") skip(r, is_height(n) ? 16 : 5);
            } else {
                throw FormatError("unknown record");
            }
            if (r.left()) throw FormatError(std::to_string(r.left()) + " bytes left over");
            ++out.decoded;
        } catch (const FormatError& e) {
            out.errors.push_back(rec.name + " at byte " + std::to_string(r.pos()) + ": " + e.what());
        }
    }
    return out;
}

}  // namespace hdk
