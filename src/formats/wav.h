// PCM WAV reader (8-bit and 16-bit, mono or stereo).
#pragma once
#include "formats/bytes.h"

namespace hdk {

struct Wave {
    int rate = 0, channels = 0;
    std::vector<int16_t> samples;  // interleaved
    size_t frames() const { return channels ? samples.size() / size_t(channels) : 0; }
};

Wave load_wav(const std::filesystem::path& path);

}  // namespace hdk
