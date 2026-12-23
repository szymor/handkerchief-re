// Reads the static tables (sprite rectangles, frames, object definitions) that
// the original keeps inside HDKWIN.exe. Nothing from that file is stored in
// this repository; only the addresses are. All addresses are virtual addresses
// in the build whose SHA-256 is given in docs/findings.md.
#pragma once
#include <map>
#include <optional>

#include "formats/bytes.h"

namespace hdk {

struct Rect16 {
    int16_t x = 0, y = 0, w = 0, h = 0;
};

// One tile of a frame. See docs/findings.md, "Sprites" and "Animated tiles".
struct Tile {
    uint32_t id = 0;
    int32_t dx = 0, dy = 0;
};
using Frame = std::vector<Tile>;

class Exe {
public:
    explicit Exe(const std::filesystem::path& path);

    uint32_t u32(uint32_t va) const { return at(va, 4).u32(); }
    std::string str(uint32_t va) const;
    std::vector<Rect16> rects(uint32_t va) const;  // ends at x == -1
    Frame frame(uint32_t va) const;                // ends at id 0; empty for va 0

    // Looks a name up in a {value, name pointer} table, as 0x40a3a8 does.
    // Gives nothing for an unknown name.
    std::optional<uint32_t> lookup(uint32_t table, const std::string& name) const;

private:
    struct Section {
        uint32_t va, size, offset;
    };
    Reader at(uint32_t va, uint32_t bytes) const;
    Bytes data_;
    std::vector<Section> sections_;
};

}  // namespace hdk
