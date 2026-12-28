// What the game asks the sound system to do. Playing is the platform's job.
#pragma once
#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "formats/exe.h"

namespace hdk {

struct SoundEvent {
    enum Kind { Play, Stop, StopAll, Fade, Pitch, Place, Finish, PauseLoops, ResumeLoops } kind = Play;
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
        if (loop) loops_[last_] = {id};
        return last_;
    }
    // Whether another loop of it may start. The original runs out of copies (0x45cc88)
    // and then tries again in every tick, which also takes a random number each time.
    // One that fades keeps its copy until it is silent (0x45c70b).
    void set_list(const std::vector<struct SoundInfo>& list);
    bool free(int id) const
    {
        const auto busy = std::count_if(loops_.begin(), loops_.end(), [&](const auto& l) { return l.second.id == id; });
        return size_t(id) >= copies_.size() || busy < copies_[size_t(id)];
    }
    void stop(uint32_t handle) { loops_.erase(handle), events_.push_back({SoundEvent::Stop, handle}); }
    void stop_all() { loops_.clear(), events_.push_back({SoundEvent::StopAll}); }
    void fade(uint32_t handle, int step)
    {
        if (const auto l = loops_.find(handle); l != loops_.end()) l->second.fading = (10000 - step - 1) / -step;
        events_.push_back({SoundEvent::Fade, handle, 0, false, step});
    }
    void finish(uint32_t handle) { loops_.erase(handle), events_.push_back({SoundEvent::Finish, handle}); }  // plays to its end, once
    void set_pitch(uint32_t handle, int pitch) { events_.push_back({SoundEvent::Pitch, handle, 0, false, 0, 0, 0, pitch}); }
    // Those playing now fall silent and later go on from the same place.
    void pause_loops(bool pause) { events_.push_back({pause ? SoundEvent::PauseLoops : SoundEvent::ResumeLoops}); }
    // For a sound whose source moves.
    void place(uint32_t handle, int volume, int pan, int pitch) { events_.push_back({SoundEvent::Place, handle, 0, false, 0, volume, pan, pitch}); }
    // Once in 40 ms, which is also a step of the fades.
    std::vector<SoundEvent> take()
    {
        std::erase_if(loops_, [](auto& l) { return l.second.fading && !--l.second.fading; });
        return std::exchange(events_, {});
    }

private:
    struct Loop {
        int id = 0;
        int fading = 0;  // steps until it is silent, 0: it does not fade
    };
    std::vector<SoundEvent> events_;
    uint32_t last_ = 0;
    std::map<uint32_t, Loop> loops_;  // by handle
    std::vector<int> copies_;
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
