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

namespace {
constexpr struct {
    size_t first, count;
} kRange[] = {{0x0b, 0xcd}, {0xd7, 0x0f}, {0xe6, 0x10}};  // by Slot
}  // namespace

void Palette::clear_offsets()
{
    offsets_ = {};
    effects_ = {};
}

void Palette::offset(Slot slot, int r, int g, int b)
{
    const auto range = kRange[size_t(slot)];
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
    for (size_t slot = 0; slot < effects_.size(); ++slot)
        for (size_t i = kRange[slot].first; i < kRange[slot].first + kRange[slot].count; ++i) {
            Color& c = out[i];
            const auto solar = [](uint8_t v) { return v > 0x7f ? uint8_t(255 - v) : v; };
            const uint8_t mean = uint8_t((c.r + c.g + c.b) / 3);
            if (effects_[slot] == Invert) c = {uint8_t(255 - c.r), uint8_t(255 - c.g), uint8_t(255 - c.b)};
            if (effects_[slot] == Solarize) c = {solar(c.r), solar(c.g), solar(c.b)};
            if (effects_[slot] == Grey) c = {mean, mean, mean};
        }
    return out;
}

}  // namespace hdk
