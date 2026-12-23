#include "platform/replay.h"

#include <sstream>
#include <string>

#include "formats/bytes.h"

namespace hdk {

static const char kHeader[] = "hdk-input 1";

InputRecorder::InputRecorder(const std::filesystem::path& path) : file_(path)
{
    if (!file_) throw FormatError("cannot write " + path.string());
    file_ << kHeader << '\n' << std::hex;
}

void InputRecorder::add(uint32_t buttons)
{
    if (buttons != last_) file_ << std::dec << tick_ << ' ' << std::hex << buttons << '\n' << std::flush;
    last_ = buttons;
    ++tick_;
}

void InputRecorder::finish() { file_ << std::dec << tick_ << " end\n" << std::flush; }

std::vector<uint32_t> load_replay(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file) throw FormatError("cannot read " + path.string());
    std::string line;
    const auto bad = [&] { return FormatError(path.string() + ": bad line: " + line); };
    if (!std::getline(file, line) || line != kHeader) throw bad();
    constexpr uint64_t kLimit = 25 * 3600 * 24;
    std::vector<uint32_t> out;
    uint32_t held = 0;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        uint64_t tick = 0;
        std::string value;
        if (!(in >> tick >> value) || tick < out.size() || tick > kLimit) throw bad();
        out.resize(size_t(tick), held);
        if (value == "end") return out;
        size_t used = 0;
        try {
            held = uint32_t(std::stoul(value, &used, 16));
        } catch (const std::exception&) {
            throw bad();
        }
        if (used != value.size()) throw bad();
    }
    out.push_back(held);  // the recording was cut short
    return out;
}

}  // namespace hdk
