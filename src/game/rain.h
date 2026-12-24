// Falling rain: two layers of drops, one behind the level and one in front of it.
#pragma once
#include <array>
#include <cstdint>

#include "game/machine.h"
#include "game/scene.h"

namespace hdk {

class RainLayer {  // 0x421aab
public:
    RainLayer(const Exe& exe, uint32_t table);
    void update(const Conditions& now, Machine& machine);  // 0x421bcc
    // `x`, `y`: the camera's place in the level.
    void draw(Canvas& canvas, const Assets& assets, const Rock& rock, int x, int y) const;  // 0x41334f

private:
    friend struct Snapshot;
    void scatter(Machine& machine);  // 0x421d01

    std::array<uint32_t, 3> looks_;  // straight down, to the left, to the right
    std::array<int, 3> drift_;       // pixels per tick sideways, by the strength of the wind
    int fall_;
    int x_ = 0, y_ = 0;
    int rain_ = 0, wind_ = 0, wind_dir_ = 0;
    std::array<uint32_t, 512> tiles_{};
};

}  // namespace hdk
