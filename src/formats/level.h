// Reader for System/*.HDK. The layout follows the loaders in HDKWIN.exe; the
// address of each one is given next to its code in level.cpp.
#pragma once
#include <map>
#include <memory>

#include "formats/exe.h"

namespace hdk {

// CRock: collision grid, one byte per 4x4 pixels.
struct Grid {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> cells;
};

struct Object {
    std::string cls;
    uint32_t id = 0;              // CGame +0x14
    bool has_pos = false, has_rect = false;
    int32_t x = 0, y = 0;         // CGame +0x18
    int32_t rect[4] = {};         // CGame +0x20: width, height, offset from the position
    uint32_t base = 0;            // CGame +0x40, added to every tile number
    Frame tiles;                  // CGame +0x44
    std::map<std::string, std::string> text;  // class-specific names
    std::map<std::string, int32_t> num;       // class-specific numbers
    Grid grid;                    // CEarthRock, CEarthFluct, CPond
    std::vector<Object> children;
    int serial = 0;               // place in the level, parents first
};
// For maps that are gone through in the order of the level.
struct LevelOrder {
    bool operator()(const Object* a, const Object* b) const { return a->serial < b->serial; }
};

// A named moving height used by water and moving ground (CFListStagePos).
struct HeightBase {
    std::string name;
    int32_t x = 0, y = 0;
};

struct Level {
    std::string name;
    Grid rock;
    std::vector<HeightBase> heights;
    uint32_t stage_flags = 0;
    Object vista, stage, front, gimk, exits, items, enemies, outs;
};

std::vector<uint8_t> decode_rle(Reader& r, size_t count);  // 0x40a73e, 0x40a775
Level load_level(const std::filesystem::path& path);       // throws FormatError

// Save files (User/*.HDK) use the same outer records.
struct RawRecord {
    std::string name;
    size_t offset = 0, size = 0;  // payload, after the name
};
std::vector<RawRecord> split_records(const Bytes& data);

}  // namespace hdk
