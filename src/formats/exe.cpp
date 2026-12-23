#include "formats/exe.h"

namespace hdk {

Exe::Exe(const std::filesystem::path& path) : data_(read_file(path))
{
    Reader r(data_.data(), data_.size());
    if (r.u16() != 0x5a4d) throw FormatError("not an executable: " + path.string());
    r.seek(0x3c);
    const uint32_t pe = r.u32();
    r.seek(pe);
    if (r.u32() != 0x4550) throw FormatError("not a PE file: " + path.string());
    r.u16();
    const int count = r.u16();
    r.seek(pe + 20);
    const uint32_t optional_size = r.u16();
    r.seek(pe + 24 + 28);
    const uint32_t base = r.u32();
    for (int i = 0; i < count; ++i) {
        r.seek(pe + 24 + optional_size + uint32_t(i) * 40 + 12);
        const uint32_t rva = r.u32(), raw_size = r.u32(), raw = r.u32();
        sections_.push_back({base + rva, raw_size, raw});
    }
    // The class record of CGame doubles as a check that this is the known build.
    if (str(u32(0x46e060)) != "CGame") throw FormatError("unknown HDKWIN.exe version: " + path.string());
}

Reader Exe::at(uint32_t va, uint32_t bytes) const
{
    for (const Section& s : sections_)
        if (va >= s.va && va - s.va < s.size) {
            Reader r(data_.data(), data_.size());
            r.seek(size_t(s.offset) + (va - s.va));
            if (r.left() < bytes) break;
            return r;
        }
    throw FormatError("address outside HDKWIN.exe: " + std::to_string(va));
}

std::string Exe::str(uint32_t va) const { return at(va, 1).str(); }

std::vector<Rect16> Exe::rects(uint32_t va) const
{
    std::vector<Rect16> out;
    for (Reader r = at(va, 8);;) {
        Rect16 q;
        q.x = r.i16();
        q.y = r.i16();
        q.w = r.i16();
        q.h = r.i16();
        if (q.x == -1) return out;
        out.push_back(q);
    }
}

Frame Exe::frame(uint32_t va) const
{
    Frame out;
    if (!va) return out;
    for (Reader r = at(va, 4);;) {
        Tile t;
        t.id = r.u32();
        if (!t.id) return out;
        t.dx = r.i32();
        t.dy = r.i32();
        out.push_back(t);
    }
}

std::optional<uint32_t> Exe::lookup(uint32_t table, const std::string& name) const
{
    for (Reader r = at(table, 8);;) {
        const uint32_t value = r.u32(), text = r.u32();
        if (!text) return {};
        if (str(text) == name) return value;
    }
}

}  // namespace hdk
