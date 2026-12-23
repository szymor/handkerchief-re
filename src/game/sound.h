// What the game asks the sound system to do. Playing is the platform's job.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "formats/exe.h"

namespace hdk {

struct SoundEvent {
    enum Kind { Play, Stop, StopAll, Fade } kind = Play;
    uint32_t handle = 0;  // names the playing sound in later events
    int id = 0;           // Play: index into the sound list
    bool loop = false;    // Play
    int step = 0;         // Fade: volume change per 40 ms, in 1/100 dB
};

class SoundQueue {
public:
    uint32_t play(int id, bool loop = false)
    {
        events_.push_back({SoundEvent::Play, ++last_, id, loop, 0});
        return last_;
    }
    void stop(uint32_t handle) { events_.push_back({SoundEvent::Stop, handle, 0, false, 0}); }
    void stop_all() { events_.push_back({SoundEvent::StopAll, 0, 0, false, 0}); }
    void fade(uint32_t handle, int step) { events_.push_back({SoundEvent::Fade, handle, 0, false, step}); }
    std::vector<SoundEvent> take() { return std::exchange(events_, {}); }

private:
    std::vector<SoundEvent> events_;
    uint32_t last_ = 0;
};

// Entry of the sound list at 0x4a5ba8: a file in `Wav` and how many copies of
// it may play at once.
struct SoundInfo {
    std::string file;
    int copies = 1;
};
std::vector<SoundInfo> sound_list(const Exe& exe);

namespace sound {
constexpr int kLogoOpus = 0x5e, kLogoAsk = 0x60, kLogoXsiv = 0x61, kTitleMusic = 0x63, kMenuMove = 0x3f, kMenuSelect = 0x4e;
}

}  // namespace hdk
