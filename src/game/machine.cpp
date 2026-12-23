#include "game/machine.h"

#include <algorithm>

namespace hdk {

Machine::Machine(const Exe& exe)
{
    constexpr uint32_t kRandomTable = 0x47b148;
    for (uint32_t i = 0; i < random_.size(); i += 4) {
        const uint32_t v = exe.u32(kRandomTable + i);
        for (uint32_t b = 0; b < 4; ++b) random_[i + b] = int8_t(v >> (b * 8) & 0xff);
    }
}

int Machine::random() { return random_[++random_index]; }

void Machine::present()
{
    random_index = uint8_t(random_index + frame);
    ++frame;
    int* table = steps_.data();
    for (int speed = 0; speed < 4; ++speed) {
        if (frame & ((1u << speed) - 1)) continue;
        int* row = table + speed * 4;
        const int phase = int(frame >> speed & 3);
        row[0] = phase == 3 ? 1 : phase;
        for (int i = 1; i < 4; ++i) row[i] = row[i] >= i ? 0 : row[i] + 1;
    }
    table[0] = 0;
    // The wind switch sets the speed of the other three channels: 0 stops them,
    // 1 is normal, 2 is double speed. Channels 2 and 3 also need the matching
    // wind direction (0x440c08).
    for (int channel = 1; channel < 4; ++channel) {
        const int speed = channel == 1 || wind_dir == channel - 1 ? wind : 0;
        for (int i = 0; i < 16; ++i) table[channel * 16 + i] = speed == 0 ? 0 : table[speed == 2 && i >= 4 ? i - 4 : i];
    }
}

void Palette::clear_offsets() { offsets_ = {}; }

void Palette::offset(Slot slot, int r, int g, int b)
{
    static constexpr struct {
        size_t first, count;
    } kRange[] = {{0x0b, 0xcd}, {0xd7, 0x0f}, {0xe6, 0x10}};
    const auto range = kRange[int(slot)];
    for (size_t i = range.first; i < range.first + range.count; ++i) {
        offsets_[i][0] += r;
        offsets_[i][1] += g;
        offsets_[i][2] += b;
    }
}

std::array<Color, 256> Palette::shown() const
{
    std::array<Color, 256> out;
    const auto add = [](uint8_t c, int d) { return uint8_t(std::clamp(c + d, 0, 255)); };
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = {add(base[i].r, offsets_[i][0]), add(base[i].g, offsets_[i][1]), add(base[i].b, offsets_[i][2])};
    return out;
}

}  // namespace hdk
