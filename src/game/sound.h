// What the game asks the sound system to do. Playing is the platform's job.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "formats/exe.h"

namespace hdk {

struct SoundEvent {
    enum Kind { Play, Stop, StopAll, Fade, Pitch, Place } kind = Play;
    uint32_t handle = 0;  // names the playing sound in later events
    int id = 0;           // Play: index into the sound list
    bool loop = false;    // Play
    int step = 0;         // Fade: volume change per 40 ms, in 1/100 dB
    int volume = 0;       // Play, Place: 1/100 dB, 0 is full
    int pan = 0;          // Play, Place: 1/100 dB; positive quietens the left side
    int pitch = 0x1000;   // Play, Pitch, Place: speed, 0x1000 is normal
};

class SoundQueue {
public:
    uint32_t play(int id, bool loop = false, int volume = 0, int pan = 0, int pitch = 0x1000)
    {
        events_.push_back({SoundEvent::Play, ++last_, id, loop, 0, volume, pan, pitch});
        return last_;
    }
    void stop(uint32_t handle) { events_.push_back({SoundEvent::Stop, handle}); }
    void stop_all() { events_.push_back({SoundEvent::StopAll}); }
    void fade(uint32_t handle, int step) { events_.push_back({SoundEvent::Fade, handle, 0, false, step}); }
    void set_pitch(uint32_t handle, int pitch) { events_.push_back({SoundEvent::Pitch, handle, 0, false, 0, 0, 0, pitch}); }
    // For a sound whose source moves.
    void place(uint32_t handle, int volume, int pan, int pitch) { events_.push_back({SoundEvent::Place, handle, 0, false, 0, volume, pan, pitch}); }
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
