// Reader for the original's save files (User/UserNN.HDK). Layouts follow the
// loaders in HDKWIN.exe; see docs/findings.md.
#pragma once
#include <array>
#include <optional>

#include "formats/level.h"

namespace hdk {

// A living or dead character, vehicle, projectile, item or effect. Numbers are kept
// under the names that the comments in game/actor.h and game/shot.h give the offsets.
struct SavedObject {
    std::string cls;
    uint32_t id = 0;
    int32_t x = 0, y = 0;
    std::array<int32_t, 4> rect{};
    std::map<std::string, int32_t> num;
    std::map<std::string, std::string> text;
    struct Step {
        int32_t x, y, jumped, pose, right;
    };
    std::vector<Step> trail;
    std::vector<uint32_t> history;
    std::vector<SavedObject> children;  // a leader's followers
    std::vector<SavedObject> control;   // none or one: CCtrl...
    std::vector<SavedObject> rider;     // none or one: of a vehicle

    int32_t get(const char* name) const
    {
        const auto n = num.find(name);
        return n == num.end() ? 0 : n->second;
    }
    std::string str(const char* name) const
    {
        const auto t = text.find(name);
        return t == text.end() ? "" : t->second;
    }
};

// What has become of an object that belongs to the level.
struct SavedState {
    uint32_t id = 0;
    std::map<std::string, int32_t> num;
};

struct SavedHeight {
    int32_t now = 0, target = 0, fraction = 0;
};

struct SavedLevel {
    bool switches = false, enemies = false, things = false, objects = false;  // which records there are
    std::array<int32_t, 8> plain{};    // skey, nurse, mkey0-2, tmp0-2
    std::vector<SavedHeight> heights;  // skey80a to skey160z, tmp80l to tmp80hh: all 12, or none
    std::vector<SavedState> marks, gimk;
    std::vector<SavedObject> vehicles, dead[2], wrecks, props;
};

struct SavedGame {
    std::string label;  // date text shown in the original's menu
    std::string level;  // the player is in
    std::map<std::string, SavedLevel> levels;
    std::map<std::string, int32_t> num;  // of the game as a whole
    std::map<std::string, int32_t> plain;       // switches
    std::map<std::string, SavedHeight> heights;
    std::array<int32_t, 10> clear{}, keys{};
    std::array<int32_t, 13> counts{}, counts_before{};
    std::array<bool, 11> traded{};
    // Lists of the running level: effects behind and in front of the characters, items,
    // shots of both sides, those waiting, and the two sides themselves.
    std::vector<SavedObject> behind, effects, front, items, shots[2], waiting, sides[2];
    int records = 0;
    std::vector<std::string> errors;  // records that are not understood
};

SavedGame read_save(const std::filesystem::path& save, const std::filesystem::path& game_dir);
// The label alone, which may be missing; nothing if the file is no saved game.
std::optional<std::string> save_label(const std::filesystem::path& save);

}  // namespace hdk
