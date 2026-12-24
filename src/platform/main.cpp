#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "game/game.h"
#include "platform/platform.h"
#include "platform/replay.h"

using namespace hdk;

namespace {

const char* kUsage =
    "usage: hdk [GAME_DIR] [options]\n"
    "GAME_DIR holds HDKWIN.exe and the original data. Without it hdk looks at\n"
    "$HDK_DATA, the current directory and ~/.local/share/handkerchief.\n"
    "  --fullscreen      start in full screen (F11 or Alt+Enter switches)\n"
    "  --scale MODE      integer (default) or fit (F10 switches)\n"
    "  --no-sound\n"
    "  --saves DIR       keep saved games in DIR instead of ~/.local/share/handkerchief;\n"
    "                    without it a headless run keeps them only in memory\n"
    "  --record FILE     write the player's input to FILE\n"
    "  --replay FILE     play recorded input\n"
    "  --headless        no window or sound; print checksums at the end\n"
    "  --ticks N         stop after N ticks (25 per second)\n"
    "  --trace N         headless: also print checksums every N ticks\n"
    "  --shot FILE       headless: save the last picture as BMP\n"
    "  --wav FILE        headless: save the sound as WAV\n"
    "Keys besides the game's own: F1 pause, F2 save, F4 stop the game, Escape back.\n";

struct Args {
    std::filesystem::path data, saves, record, replay, shot, wav;
    bool headless = false;
    Platform::Options platform;
    std::optional<uint64_t> ticks;
    uint64_t trace = 0;
};

uint64_t number(const std::string& option, const char* text)
{
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text, &end, 10);
    if (end == text || *end || *text == '-') throw FormatError(option + " needs a number");
    return v;
}

bool has_game(const std::filesystem::path& dir)
{
    try {
        find_nocase(dir, "HDKWIN.exe");
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::filesystem::path data_home()
{
    const char* share = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    if (share && *share) return std::filesystem::path(share) / "handkerchief";
    if (home && *home) return std::filesystem::path(home) / ".local/share/handkerchief";
    return {};
}

std::filesystem::path find_game()
{
    std::vector<std::filesystem::path> places;
    const char* own = std::getenv("HDK_DATA");
    if (own) places.push_back(own);
    places.insert(places.end(), {".", "HDKWIN", "Handkerchief FULL/HDKWIN"});
    if (const auto dir = data_home(); !dir.empty()) places.push_back(dir);
    for (const auto& p : places)
        if (has_game(p)) return p;
    throw FormatError("the original game was not found; give its folder as the first argument");
}

Args parse(int argc, char** argv)
{
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string o = argv[i];
        const auto value = [&] {
            if (i + 1 >= argc) throw FormatError("missing value after " + o);
            return argv[++i];
        };
        if (o == "--fullscreen") a.platform.fullscreen = true;
        else if (o == "--no-sound") a.platform.sound = false;
        else if (o == "--headless") a.headless = true;
        else if (o == "--saves") a.saves = value();
        else if (o == "--record") a.record = value();
        else if (o == "--replay") a.replay = value();
        else if (o == "--shot") a.shot = value();
        else if (o == "--wav") a.wav = value();
        else if (o == "--ticks") a.ticks = number(o, value());
        else if (o == "--trace") a.trace = number(o, value());
        else if (o == "--scale") {
            const std::string mode = value();
            if (mode != "integer" && mode != "fit") throw FormatError("--scale needs integer or fit");
            a.platform.scaling = mode == "fit" ? Scaling::Fit : Scaling::Integer;
        } else if (o == "--help" || o == "-h") {
            std::fputs(kUsage, stdout);
            std::exit(0);
        } else if (o[0] != '-' && a.data.empty()) a.data = o;
        else throw FormatError("unknown option " + o + "\n" + kUsage);
    }
    if (a.headless && !a.ticks && a.replay.empty()) throw FormatError("--headless needs --ticks or --replay");
    if (!a.headless && (!a.shot.empty() || !a.wav.empty() || a.trace))
        throw FormatError("--shot, --wav and --trace need --headless");
    if (!a.record.empty() && !a.replay.empty()) throw FormatError("--record and --replay exclude each other");
    if (a.data.empty()) a.data = find_game();
    if (a.saves.empty() && !a.headless) a.saves = data_home();
    return a;
}

void save_picture(const Game& game, const std::filesystem::path& path)
{
    SDL_Surface* s = SDL_CreateSurface(Canvas::kWidth, Canvas::kHeight, SDL_PIXELFORMAT_INDEX8);
    SDL_Palette* p = s ? SDL_CreateSurfacePalette(s) : nullptr;
    if (!p) throw FormatError(SDL_GetError());
    SDL_Color colors[256];
    const auto palette = game.palette();
    for (size_t i = 0; i < 256; ++i) colors[i] = {palette[i].r, palette[i].g, palette[i].b, 255};
    SDL_SetPaletteColors(p, colors, 0, 256);
    for (int y = 0; y < Canvas::kHeight; ++y)
        std::copy_n(game.canvas().pixels.data() + y * Canvas::kWidth, Canvas::kWidth,
                    static_cast<uint8_t*>(s->pixels) + y * s->pitch);
    const bool ok = SDL_SaveBMP(s, path.c_str());
    SDL_DestroySurface(s);
    if (!ok) throw FormatError(SDL_GetError());
}

void save_sound(const std::vector<int16_t>& samples, const std::filesystem::path& path)
{
    std::ofstream f(path, std::ios::binary);
    const auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) f.put(char(v >> (i * 8))); };
    const uint32_t bytes = uint32_t(samples.size() * 2);
    f << "RIFF", u32(36 + bytes), f << "WAVEfmt ", u32(16), u32(2 << 16 | 1), u32(Mixer::kRate), u32(Mixer::kRate * 4),
        u32(16 << 16 | 4), f << "data", u32(bytes);
    for (int16_t s : samples) f.put(char(s)), f.put(char(s >> 8));
    if (!f) throw FormatError("cannot write " + path.string());
}

int run_headless(const Args& args)
{
    Game game(args.data, args.saves);
    const auto replay = args.replay.empty() ? std::vector<uint32_t>{} : load_replay(args.replay);
    const uint64_t ticks = args.ticks.value_or(replay.size());
    Mixer mixer(args.data, sound_list(game.exe()));
    std::vector<int16_t> samples;
    const auto report = [&](uint64_t t) {
        std::printf("tick %llu state %016llx picture %016llx\n", (unsigned long long)t,
                    (unsigned long long)game.state_checksum(), (unsigned long long)game.picture_checksum());
    };
    uint64_t t = 0;
    while (t < ticks && !game.finished()) {
        game.tick(t < replay.size() ? replay[size_t(t)] : 0);
        ++t;
        const auto events = game.take_sounds();
        if (!args.wav.empty()) {
            constexpr size_t kFrames = Mixer::kRate / Game::kTicksPerSecond;
            mixer.prepare(events);
            mixer.apply(events);
            samples.resize(samples.size() + kFrames * 2);
            mixer.mix(samples.data() + samples.size() - kFrames * 2, kFrames);
        }
        if (args.trace && t % args.trace == 0) report(t);
    }
    report(t);
    if (!args.shot.empty()) save_picture(game, args.shot);
    if (!args.wav.empty()) save_sound(samples, args.wav);
    return 0;
}

int run_window(const Args& args)
{
    Game game(args.data, args.saves);
    const auto replay = args.replay.empty() ? std::vector<uint32_t>{} : load_replay(args.replay);
    std::optional<InputRecorder> recorder;
    if (!args.record.empty()) recorder.emplace(args.record);
    Platform platform(args.platform);
    if (args.platform.sound) platform.open_sound(std::make_unique<Mixer>(args.data, sound_list(game.exe())));
    const uint64_t ticks = args.ticks.value_or(args.replay.empty() ? UINT64_MAX : replay.size());
    for (uint64_t t = 0; t < ticks && !game.finished() && platform.poll(); ++t) {
        uint32_t buttons = platform.take_buttons();
        if (!args.replay.empty()) buttons = t < replay.size() ? replay[size_t(t)] : 0;
        if (recorder) recorder->add(buttons);
        game.tick(buttons);
        platform.play(game.take_sounds());
        platform.show(game.canvas(), game.palette());
        platform.wait_for_tick(Game::kTicksPerSecond);
    }
    if (recorder) recorder->finish();
    std::printf("state %016llx\n", (unsigned long long)game.state_checksum());
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    try {
        const Args args = parse(argc, argv);
        return args.headless ? run_headless(args) : run_window(args);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "hdk: %s\n", e.what());
        return 1;
    }
}
