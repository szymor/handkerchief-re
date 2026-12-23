#include "formats/wav.h"

#include <algorithm>

namespace hdk {

Wave load_wav(const std::filesystem::path& path)
{
    const Bytes data = read_file(path);
    const auto fail = [&](const char* why) { return FormatError(path.string() + ": " + why); };
    constexpr uint32_t kRiff = 0x46464952, kWave = 0x45564157, kFmt = 0x20746d66, kData = 0x61746164;
    Reader r(data.data(), data.size());
    if (r.u32() != kRiff) throw fail("not a WAV file");
    r.u32();
    if (r.u32() != kWave) throw fail("not a WAV file");

    Wave w;
    int bits = 0;
    while (r.left() >= 8) {
        const uint32_t id = r.u32();
        const size_t size = std::min<size_t>(r.u32(), r.left());
        const size_t next = std::min(r.pos() + size + (size & 1), data.size());
        if (id == kFmt) {
            if (r.u16() != 1) throw fail("not PCM");
            w.channels = r.u16();
            w.rate = r.i32();
            r.u32();
            r.u16();
            bits = r.u16();
            if (w.channels < 1 || w.channels > 2 || w.rate < 1000 || w.rate > 192000 || (bits != 8 && bits != 16))
                throw fail("unsupported sample format");
        } else if (id == kData) {
            if (!bits) throw fail("no format before the samples");
            size_t count = size / size_t(bits / 8);
            count -= count % size_t(w.channels);
            w.samples.reserve(count);
            for (size_t i = 0; i < count; ++i)
                w.samples.push_back(bits == 16 ? r.i16() : int16_t((r.u8() - 128) * 256));
            return w;
        }
        r.seek(next);
    }
    throw fail("no samples");
}

}  // namespace hdk
