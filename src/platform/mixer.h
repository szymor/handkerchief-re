// Mixes the game's sounds into 16-bit stereo. Does not use SDL, so it can also
// run without a sound device.
#pragma once
#include <memory>

#include "formats/wav.h"
#include "game/sound.h"

namespace hdk {

class Mixer {
public:
    static constexpr int kRate = 44100;

    Mixer(std::filesystem::path game_dir, std::vector<SoundInfo> list);

    // Loads files, so call it outside any lock shared with mix().
    void prepare(const std::vector<SoundEvent>& events);
    void apply(const std::vector<SoundEvent>& events);
    void mix(int16_t* out, size_t frames);  // overwrites `out`

private:
    struct Voice {
        uint32_t handle;
        int id;
        std::shared_ptr<const Wave> wave;
        bool loop;
        double position = 0;  // in source frames
        int volume = 0;       // 1/100 dB, 0 is full, -10000 is silent
        int fade = 0;         // change of volume per 40 ms
        int pan = 0;          // 1/100 dB, positive quietens the left side
        double speed = 1;
        bool paused = false;
    };
    void step_fades();

    std::filesystem::path root_;
    std::vector<SoundInfo> list_;
    std::vector<std::shared_ptr<const Wave>> waves_;
    std::vector<Voice> voices_;
    std::vector<float> sum_;
    size_t until_fade_ = kFadeFrames;
    static constexpr size_t kFadeFrames = kRate / 25;  // timer of 40 ms (0x45cf0f)
};

}  // namespace hdk
