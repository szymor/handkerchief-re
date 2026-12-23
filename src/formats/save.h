// Checks the structure of a save file (User/UserNN.HDK).
// Layouts follow the state loaders in HDKWIN.exe; see docs/findings.md.
#pragma once
#include "formats/level.h"

namespace hdk {

struct SaveSummary {
    std::string label;       // date text shown in the original's menu
    std::string level;       // level the player is in
    int decoded = 0;         // records read completely
    int runtime_objects = 0; // "objects" records: live actors, not decoded yet
    std::vector<std::string> errors;
};

SaveSummary read_save(const std::filesystem::path& save, const std::filesystem::path& game_dir);

}  // namespace hdk
