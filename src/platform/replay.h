// Recorded input: one line per change, "tick buttons" with the buttons in hex.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace hdk {

class InputRecorder {
public:
    explicit InputRecorder(const std::filesystem::path& path);
    void add(uint32_t buttons);  // once per tick
    void finish();               // writes the total number of ticks

private:
    std::ofstream file_;
    uint64_t tick_ = 0;
    uint32_t last_ = 0;
};

// Buttons for every tick. Throws FormatError for a malformed file.
std::vector<uint32_t> load_replay(const std::filesystem::path& path);

}  // namespace hdk
