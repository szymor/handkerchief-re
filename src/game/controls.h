// Which key or pad button does what, and the window to change it. The original has a
// Windows dialog for this (1492, 0x415242); the actions, both options and the reset are its own.
#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <set>

#include "game/input.h"
#include "game/panel.h"
#include "game/sound.h"

namespace hdk {

// Keys and pad buttons share one range of numbers. Keys are USB usage numbers, which
// stand for a place on the keyboard and are also SDL's scancodes.
constexpr int kPadCode = 256;       // + number of the button, as SDL's gamepads have it
constexpr int kPadExtra = 320;      // right stick up, down, left, right; left and right trigger
constexpr int kCodes = 326;
constexpr int kCodeShift = 23;      // where a newly pressed code travels in the buttons
using CodeName = std::function<std::string(int)>;

class Controls {
public:
    static constexpr int kActions = 9;  // bits 0 to 8 of Button
    std::array<int, kActions> keys{82, 81, 80, 79, 29, 27, 6, 4, 22};  // 0x47b548: arrows, Z X C A S
    // The original numbers pad buttons and knows nothing of their place, so this is our own.
    std::array<int, kActions> pad{kPadCode + 11, kPadCode + 12, kPadCode + 13, kPadCode + 14, kPadCode + 3, kPadCode + 2, kPadCode + 1, kPadCode + 0, kPadCode + 10};
    bool up_jumps = true, down_crouches = true;  // +0x94, +0x98
    bool operator==(const Controls&) const = default;

    // `menu`: arrows and direction pad work whatever the player has chosen for the game.
    uint32_t buttons(const std::set<int>& held, bool menu) const;
    // Another action that has this code gets the old one instead. False if it is not for the game.
    bool assign(int action, bool on_pad, int code);

    // What is missing or makes no sense keeps its default.
    static Controls load(const std::filesystem::path& file);
    void save(const std::filesystem::path& file) const;  // throws FormatError
};

class ControlsMenu {
public:
    enum Result { Open, Cancelled, Accepted };
    explicit ControlsMenu(const Controls& now) : controls_(now) {}
    // `code`: pressed in this tick, or 0. Only looked at while waiting() for one.
    Result step(const MenuInput& input, int code, SoundQueue& sounds);
    void draw(Canvas& canvas, const Assets& assets, const CodeName& name) const;
    bool waiting() const { return waiting_; }
    const Controls& controls() const { return controls_; }

private:
    enum Row { UpJumps = Controls::kActions, DownCrouches, Answers, kRows };
    Controls controls_;
    int row_ = 0, column_ = 0, answer_ = 0;
    bool waiting_ = false;
    unsigned ticks_ = 0;
};

}  // namespace hdk
