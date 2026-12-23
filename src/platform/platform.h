// Everything that touches SDL: window, input devices, sound output, clock.
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <memory>

#include "game/canvas.h"
#include "platform/mixer.h"

namespace hdk {

enum class Scaling { Integer, Fit };

class Platform {
public:
    struct Options {
        bool fullscreen = false, sound = true;
        Scaling scaling = Scaling::Integer;
    };
    explicit Platform(const Options& options);  // throws FormatError
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    void open_sound(std::unique_ptr<Mixer> mixer);  // keeps going without sound if it fails
    void play(const std::vector<SoundEvent>& events);

    bool poll();  // false when the player wants to leave
    // Buttons held now or pressed since the last call, so short presses count.
    uint32_t take_buttons();
    void show(const Canvas& canvas, const std::array<Color, 256>& palette);
    void wait_for_tick(int ticks_per_second);

private:
    void redraw();
    void toggle_fullscreen();
    void apply_scaling();
    uint32_t held() const;
    void press(uint32_t source, uint32_t buttons, bool down);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    SDL_AudioStream* audio_ = nullptr;
    std::unique_ptr<Mixer> mixer_;
    std::map<SDL_JoystickID, SDL_Gamepad*> pads_;
    std::map<uint32_t, uint32_t> sources_;  // key or pad button -> buttons it holds down
    uint32_t pressed_ = 0;
    Scaling scaling_;
    uint64_t next_tick_ = 0;
};

}  // namespace hdk
