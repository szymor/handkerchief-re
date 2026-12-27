// Looks whether a folder holds the game that this program was made for.
#pragma once
#include "formats/bytes.h"

namespace hdk {

struct GameData {
    // Why the game cannot run, in words for the player; empty if it can.
    std::string problem;
    std::vector<std::string> missing;  // files; without a problem these are only sounds
};

// `any_version`: does not mind another HDKWIN.exe, which will hardly work.
GameData check_game(const std::filesystem::path& dir, bool any_version);

}  // namespace hdk
