// What every test program needs: the whole game with nothing private, and where the original's files are.
#pragma once
#ifdef HDK_WITH_SDL
#include <SDL3/SDL.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define private public
#include "game/game.h"
#include "game/import.h"
#include "game/play.h"
#include "game/snapshot.h"
#include "platform/mixer.h"
#ifdef HDK_WITH_SDL
#include "platform/platform.h"
#endif
#undef private

// HDK_DATA, as for the game itself; run.py always sets it.
inline std::string game_dir()
{
    const char* d = std::getenv("HDK_DATA");
    return d && *d ? d : "Handkerchief FULL/HDKWIN";
}
