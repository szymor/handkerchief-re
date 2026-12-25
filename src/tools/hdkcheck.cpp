// Parses every level and reports anything the reader does not understand.
#include <algorithm>
#include <cstdio>
#include <map>

#include "formats/save.h"

using namespace hdk;

static void count(const Object& o, std::map<std::string, int>& classes)
{
    ++classes[o.cls];
    for (const Object& c : o.children) count(c, classes);
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: hdkcheck GAME_DIR [SAVE_FILE]\n");
        return 2;
    }
    try {
        if (argc > 2) {
            const SavedGame save = read_save(argv[2], argv[1]);
            std::printf("%s, level %s\n%d records decoded\n", save.label.c_str(), save.level.c_str(), save.records);
            for (const auto& [name, l] : save.levels)
                std::printf("  %-6s %2zu and %2zu dead, %zu empty vehicles, %zu wrecks, %zu props\n", name.c_str(), l.dead[0].size(), l.dead[1].size(),
                            l.vehicles.size(), l.wrecks.size(), l.props.size());
            std::printf("  now: %zu enemies, %zu friends, %zu waiting, %zu and %zu shots, %zu items, %zu effects\n", save.sides[0].size(), save.sides[1].size(),
                        save.waiting.size(), save.shots[0].size(), save.shots[1].size(), save.items.size(), save.behind.size() + save.effects.size() + save.front.size());
            for (const std::string& e : save.errors) std::printf("FAIL %s\n", e.c_str());
            return save.errors.empty() ? 0 : 1;
        }
        std::vector<std::filesystem::path> files;
        for (const auto& e : std::filesystem::directory_iterator(find_nocase(argv[1], "System")))
            if (e.path().extension() == ".HDK") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        int ok = 0;
        std::map<std::string, int> classes, cells;
        for (const auto& f : files) try {
                const Level l = load_level(f);
                for (const Object* o : {&l.vista, &l.stage, &l.front, &l.gimk, &l.exits, &l.items, &l.enemies, &l.outs})
                    count(*o, classes);
                for (uint8_t c : l.rock.cells) ++cells[std::to_string(c)];
                ++ok;
            } catch (const FormatError& e) {
                std::printf("FAIL %s\n", e.what());
            }
        std::printf("%d of %zu levels parsed with no bytes left over\n", ok, files.size());
        for (const auto& [name, n] : classes) std::printf("  %-12s %d\n", name.c_str(), n);
        for (const auto& [v, n] : cells) std::printf("  cell %-7s %d\n", v.c_str(), n);
        return ok == int(files.size()) && ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
