#include "platform/mixer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hdk {

Mixer::Mixer(std::filesystem::path game_dir, std::vector<SoundInfo> list)
    : root_(std::move(game_dir)), list_(std::move(list)), waves_(list_.size())
{
}

void Mixer::prepare(const std::vector<SoundEvent>& events)
{
    for (const SoundEvent& e : events) {
        if (e.kind != SoundEvent::Play || e.id < 0 || size_t(e.id) >= waves_.size() || waves_[size_t(e.id)]) continue;
        const std::string& name = list_[size_t(e.id)].file;
        // Some sounds exist only in the 8-bit folder (0x45c406).
        for (const char* folder : {"Wav/", "Wav/8bit/"}) {
            try {
                waves_[size_t(e.id)] = std::make_shared<Wave>(load_wav(find_nocase(root_, folder + name + ".wav")));
                break;
            } catch (const std::exception&) {
            }
        }
        if (!waves_[size_t(e.id)]) {
            std::fprintf(stderr, "sound %s could not be loaded\n", name.c_str());
            waves_[size_t(e.id)] = std::make_shared<Wave>();
        }
    }
}

void Mixer::apply(const std::vector<SoundEvent>& events)
{
    for (const SoundEvent& e : events) {
        const auto is_it = [&](const Voice& v) { return v.handle == e.handle; };
        switch (e.kind) {
        case SoundEvent::Play: {
            if (e.id < 0 || size_t(e.id) >= waves_.size() || !waves_[size_t(e.id)] || !waves_[size_t(e.id)]->frames()) break;
            // When all copies of a sound are busy, the new one is dropped (0x45cc88).
            const auto busy = std::count_if(voices_.begin(), voices_.end(), [&](const Voice& v) { return v.id == e.id; });
            if (busy >= std::max(1, list_[size_t(e.id)].copies)) break;
            voices_.push_back({e.handle, e.id, waves_[size_t(e.id)], e.loop, 0, e.volume, 0, e.pan, e.pitch / 4096.0});
            break;
        }
        case SoundEvent::Stop: std::erase_if(voices_, is_it); break;
        case SoundEvent::StopAll: voices_.clear(); break;
        case SoundEvent::Fade:
            for (Voice& v : voices_)
                if (is_it(v)) v.fade = e.step;
            break;
        case SoundEvent::Finish:
            for (Voice& v : voices_)
                if (is_it(v)) v.loop = false;
            break;
        case SoundEvent::PauseLoops:
            for (Voice& v : voices_) v.paused = v.loop;
            break;
        case SoundEvent::ResumeLoops:
            for (Voice& v : voices_) v.paused = false;
            break;
        case SoundEvent::Pitch:
            for (Voice& v : voices_)
                if (is_it(v)) v.speed = e.pitch / 4096.0;
            break;
        case SoundEvent::Place:
            for (Voice& v : voices_)
                if (is_it(v)) v.volume = std::clamp(e.volume, -9999, 0), v.pan = e.pan, v.speed = e.pitch / 4096.0;
            break;
        }
    }
}

void Mixer::step_fades()  // 0x45c70b
{
    for (Voice& v : voices_) {
        if (!v.fade || v.paused) continue;
        v.volume = std::min(v.volume + v.fade, 0);
        if (v.volume == 0) v.fade = 0;
    }
    std::erase_if(voices_, [](const Voice& v) { return v.volume <= -10000; });
}

void Mixer::mix(int16_t* out, size_t frames)
{
    while (frames) {
        const size_t n = std::min(frames, until_fade_);
        sum_.assign(n * 2, 0.0f);
        for (Voice& v : voices_) {
            if (v.paused) continue;
            const Wave& w = *v.wave;
            const size_t length = w.frames(), channels = size_t(w.channels);
            const double step = double(w.rate) / kRate * v.speed;
            const auto gain = [](int volume) { return std::pow(10.0f, float(volume) / 2000.0f); };
            const float gains[2] = {gain(v.volume - std::max(v.pan, 0)), gain(v.volume + std::min(v.pan, 0))};
            for (size_t i = 0; i < n; ++i) {
                if (v.position >= double(length)) {
                    if (!v.loop) break;
                    v.position = std::fmod(v.position, double(length));
                }
                const size_t a = size_t(v.position);
                const size_t b = a + 1 < length ? a + 1 : v.loop ? 0 : a;
                const float t = float(v.position - double(a));
                for (size_t side = 0; side < 2; ++side) {
                    const size_t c = channels == 2 ? side : 0;
                    const float s0 = w.samples[a * channels + c], s1 = w.samples[b * channels + c];
                    sum_[i * 2 + side] += (s0 + (s1 - s0) * t) * gains[side];
                }
                v.position += step;
            }
        }
        std::erase_if(voices_, [](const Voice& v) { return !v.loop && v.position >= double(v.wave->frames()); });
        for (size_t i = 0; i < n * 2; ++i) out[i] = int16_t(std::lrint(std::clamp(sum_[i], -32768.0f, 32767.0f)));
        out += n * 2;
        frames -= n;
        until_fade_ -= n;
        if (!until_fade_) {
            until_fade_ = kFadeFrames;
            step_fades();
        }
    }
}

}  // namespace hdk
