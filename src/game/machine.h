// State the original keeps for the whole program, not per level or screen.
#pragma once
#include <array>

#include "formats/bmp.h"
#include "formats/exe.h"

namespace hdk {

class Machine {
public:
    explicit Machine(const Exe& exe);

    // Runs once per shown frame (0x40da89): moves the animated tiles on and
    // disturbs the random sequence.
    void present();
    int random();  // 0x40f512; -128 to 127
    // The same table with a separate position, for choices that change the game (0x424881).
    int level_random() { return random_[level_random_index++]; }

    // Value added to a tile number, chosen by its bits 16-21 (0x4095e1).
    int tile_step(uint32_t tile) const { return steps_[tile >> 16 & 63]; }
    int step(size_t index) const { return steps_[index & 63]; }

    int wind = 0, wind_dir = 0;  // set the speed of the wind-driven tiles
    uint32_t frame = 0;
    uint8_t random_index = 0, level_random_index = 0;

private:
    friend struct Snapshot;
    std::array<int, 64> steps_{};
    std::array<int8_t, 256> random_{};
};

// Palette entries are grouped into slots that fade separately (0x451629).
enum class Slot { Scene, Panel, Backdrop };

class Palette {
public:
    std::array<Color, 256> base{};

    void clear_offsets();                        // 0x40ff95
    void offset(Slot slot, int r, int g, int b);  // 0x40ffce, adds up
    enum Effect { None, Invert, Solarize, Grey };
    void effect(Slot slot, Effect e) { effects_[size_t(slot)] = e; }  // until clear_offsets()
    std::array<Color, 256> shown() const;        // 0x40faf2

private:
    std::array<std::array<int, 3>, 256> offsets_{};
    std::array<Effect, 3> effects_{};
};

}  // namespace hdk
