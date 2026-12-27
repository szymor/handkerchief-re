// Button state for one tick. The first bits match the original's (0x47b548).
#pragma once
#include <cstdint>

namespace hdk {

enum Button : uint32_t {
    kUp = 1 << 0,
    kDown = 1 << 1,
    kLeft = 1 << 2,
    kRight = 1 << 3,
    kSwitch = 1 << 4,
    kShoot = 1 << 5,
    kTurncoat = 1 << 6,
    kJump = 1 << 7,
    kCrouch = 1 << 8,
    kChooseKeys = 1 << 15,  // F3: opens the window to choose keys
    // Only for menus. The original reads these keys apart from the game's own.
    kConfirm = 1 << 16,
    kPause = 1 << 17,  // F1
    kCancel = 1 << 18,
    kSave = 1 << 19,   // F2
    kStop = 1 << 20,   // F4
    // Options of the player's, set as long as they are on.
    kUpOnlyClimbs = 1 << 21,    // up does not jump
    kDownOnlyClimbs = 1 << 22,  // down does not crouch
    // From bit 23 on: a key that was just pressed, while the controls window waits for one.
};

// Turns held buttons into menu steps (0x411690, 0x4114f9).
class MenuInput {
public:
    void update(uint32_t held)
    {
        const uint32_t pressed = held & ~before_;
        move = pressed & kUp ? -1 : pressed & kDown ? 1 : 0;
        side = pressed & kLeft ? -1 : pressed & kRight ? 1 : 0;
        confirm = pressed & kConfirm;
        cancel = pressed & kCancel;
        save = pressed & kSave;
        stop = pressed & kStop;
        controls = pressed & kChooseKeys;
        // Windows repeats held keys; its rate is a user setting, so these
        // two numbers do not come from the game.
        constexpr int kDelay = 12, kInterval = 3;
        constexpr uint32_t kAll = kUp | kDown | kLeft | kRight;
        const uint32_t direction = held & kAll;
        ticks_held_ = direction && direction == (before_ & kAll) ? ticks_held_ + 1 : 0;
        if (ticks_held_ >= kDelay && (ticks_held_ - kDelay) % kInterval == 0) {
            move = direction & kUp ? -1 : direction & kDown ? 1 : 0;
            side = direction & kLeft ? -1 : direction & kRight ? 1 : 0;
        }
        before_ = held;
    }
    int move = 0, side = 0;  // -1: up, left
    bool confirm = false, cancel = false, save = false, stop = false, controls = false;
    uint32_t before() const { return before_; }
    int ticks_held() const { return ticks_held_; }

private:
    uint32_t before_ = 0;
    int ticks_held_ = 0;
};

}  // namespace hdk
