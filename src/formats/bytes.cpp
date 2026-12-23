#include "formats/bytes.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace hdk {

Bytes read_file(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FormatError("cannot open " + path.string());
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

std::filesystem::path find_nocase(const std::filesystem::path& root, const std::string& relative)
{
    std::filesystem::path at = root;
    std::stringstream parts(relative);
    for (std::string part; std::getline(parts, part, '/');) {
        bool found = false;
        if (std::filesystem::is_directory(at))
            for (const auto& e : std::filesystem::directory_iterator(at))
                if (lower(e.path().filename().string()) == lower(part)) {
                    at = e.path();
                    found = true;
                    break;
                }
        if (!found) throw FormatError("missing " + relative + " below " + root.string());
    }
    return at;
}

}  // namespace hdk
