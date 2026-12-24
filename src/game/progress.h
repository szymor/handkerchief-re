// What lasts from world to world (CFListSolo, and the numbers at +0x70 of CMainSolo).
#pragma once
#include <array>

namespace hdk {

struct Progress {
    static constexpr int kWorlds = 10;
    std::array<int, kWorlds> clear{};     // +0x45c: 2 once the boss is beaten
    std::array<int, kWorlds> keys{};      // +0x484: levels whose billboards still stand
    std::array<int, kWorlds> parts{};     // parts of the day already announced; 4, 5: the world is over
    std::array<bool, kWorlds> traded{true};  // the followers have been sold here; never in the first world

    // +0x4ac, shown on the Trade In screen.
    enum Count { Ticks, Saves, Shots, Hits, Bombs, BombHits, Turning, TurningHits, Earned, Spent, Kills, Wrecks, Losses, kCounts };
    std::array<int, kCounts> counts{};
};

}  // namespace hdk
