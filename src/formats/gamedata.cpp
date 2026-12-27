#include "formats/gamedata.h"

#include <algorithm>
#include <set>
#include <sstream>

namespace hdk {

namespace {

// The program holds tables that are read at fixed addresses, so it must be exactly this one:
// version 1.0.0.1, English, SHA-256 in docs/original-files.sha256.
constexpr size_t kSize = 803328;
constexpr uint64_t kSum = 0xebeb3a7ecde52054u;  // FNV-1a

constexpr const char* kPictures = "sys00 mpe00 mapa0 mapb0 eff00 chra0 chrb0 chrc0 chrd0 con00 title xsiv opus ask sky00 sky01 sky02 sky03 sky04";
constexpr const char* kLevels =  // those for the network are not needed
    "a0 a0_a a0_b a0_c a0_d a0_e a1 a1_a a2 b0 b0_a b0_b b0_c b0_d b0_e b0_f b0_g b0_h "
    "b1 b1_a b2 c0 c0_a c0_b c0_c c0_d c0_e c0_f c0_g c0_h c1 c1_a c2 d0 d0_a d0_b "
    "d0_c d0_d d0_e d0_f d0_g d0_h d0_i d0_j d0_k d1 d1_a d2 e0 e0_a e1 e1_a e2 f0 "
    "f0_a f1 f1_a f2 g0 g0_a g1 g1_a g2 h0 h0_a h1 h1_a h2 i0 i0_a i1 i1_a "
    "i1_b i1_c i2 j0 j0_a t0";

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
    return s;
}

std::set<std::string> files_in(const std::filesystem::path& root, const std::string& folder)
{
    std::set<std::string> out;
    try {
        for (const auto& e : std::filesystem::directory_iterator(find_nocase(root, folder))) out.insert(lower(e.path().filename().string()));
    } catch (const std::exception&) {  // no such folder
    }
    return out;
}

}  // namespace

GameData check_game(const std::filesystem::path& dir, bool any_version)
{
    GameData out;
    Bytes exe;
    try {
        exe = read_file(find_nocase(dir, "HDKWIN.exe"));
    } catch (const std::exception&) {
        out.problem = "HDKWIN.exe is missing or cannot be read in\n" + dir.string();
        return out;
    }
    uint64_t sum = 0xcbf29ce484222325u;
    for (const uint8_t b : exe) sum = (sum ^ b) * 0x100000001b3u;
    if (!any_version && (exe.size() != kSize || sum != kSum)) {
        out.problem = "This is another version of the game, or HDKWIN.exe has been changed:\n" + dir.string() +
                      "\n\nOnly the English version 1.0.0.1 is supported. Its HDKWIN.exe has " + std::to_string(kSize) + " bytes,\nthis one has " +
                      std::to_string(exe.size()) + ". The option --any-version tries it all the same.";
        return out;
    }
    const auto need = [&](const std::string& folder, const std::string& before, const char* names, const std::string& after) {
        const auto there = files_in(dir, folder);
        std::istringstream all(names);
        for (std::string n; all >> n;)
            if (!there.count(before + n + after)) out.missing.push_back(folder + "/" + before + n + after);
    };
    need("Bitmap", "hdk", kPictures, ".bmp");
    need("System", "", kLevels, ".hdk");
    if (!out.missing.empty()) {
        out.problem = "The copy of the game is not complete:\n" + dir.string() + "\n\nMissing:";
        constexpr size_t kShown = 8;
        for (size_t i = 0; i < std::min(kShown, out.missing.size()); ++i) out.problem += "\n  " + out.missing[i];
        if (out.missing.size() > kShown) out.problem += "\n  and " + std::to_string(out.missing.size() - kShown) + " more";
        return out;
    }
    if (files_in(dir, "Wav").empty()) out.missing.push_back("Wav");
    return out;
}

}  // namespace hdk
