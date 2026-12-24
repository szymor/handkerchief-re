#include "game/sound.h"

namespace hdk {

void SoundQueue::set_list(const std::vector<SoundInfo>& list)
{
    copies_.clear();
    for (const SoundInfo& s : list) copies_.push_back(std::max(1, s.copies));
}

std::vector<SoundInfo> sound_list(const Exe& exe)
{
    std::vector<SoundInfo> out;
    for (uint32_t va = 0x4a5ba8;; va += 16) {  // {id, copies, name, flags}
        const uint32_t name = exe.u32(va + 8);
        if (!name) return out;
        if (exe.u32(va) != out.size()) throw FormatError("unexpected order in the sound list");
        out.push_back({exe.str(name), int(exe.u32(va + 4))});
    }
}

}  // namespace hdk
