// Level viewer. Draws any level and scrolls around in it.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/scene.h"

using namespace hdk;

namespace {

const char* kUsage =
    "usage: hdkview GAME_DIR [LEVEL] [options]\n"
    "  --at X,Y       top left corner of the view, in level pixels\n"
    "  --wind N --rain N --time N --weather N   override the level's start\n"
    "  --tall         use the whole 640x480 picture, not just the game's 640x320 view\n"
    "  --shot FILE    write one 640x480 picture as BMP and exit, without a window\n"
    "  --check        prepare every level, list unknown names and exit\n"
    "Keys: arrows scroll (Shift faster), Page Up/Down change level, 1-7 layers,\n"
    "      G terrain, W wind, D wind direction, R rain, T time, E weather, V tall view, F fullscreen, Esc quit\n";

std::vector<std::filesystem::path> list_levels(const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(find_nocase(root, "System")))
        if (SDL_strcasecmp(e.path().extension().string().c_str(), ".hdk") == 0) files.push_back(e.path());
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return SDL_strcasecmp(a.stem().string().c_str(), b.stem().string().c_str()) < 0;
    });
    return files;
}

std::vector<uint32_t> to_rgb(const Canvas& canvas, const Assets& assets)
{
    const auto palette = assets.palette.shown();
    std::vector<uint32_t> out(canvas.pixels.size());
    for (size_t i = 0; i < out.size(); ++i) {
        const Color c = palette[canvas.pixels[i]];
        out[i] = 0xff000000u | uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b;
    }
    return out;
}

// Colours each terrain value: solid, thin floors, ladder.
void overlay_terrain(std::vector<uint32_t>& rgb, const Grid& g, int cx, int cy, int top, int bottom)
{
    for (int y = top; y < bottom; ++y)
        for (int x = 0; x < Canvas::kWidth; ++x) {
            const int col = (x - cx) >> 2, row = (y - cy) >> 2;
            if (col < 0 || row < 0 || col >= int(g.width) || row >= int(g.height)) continue;
            uint32_t c = 0;
            switch (g.cells[size_t(row) * g.width + size_t(col)]) {
            case 0: continue;
            case 1: c = 0xff0000; break;
            case 2: c = 0x00ff00; break;
            case 4: c = 0x00ffff; break;
            case 8: c = 0xffff00; break;
            case 16: c = 0xff00ff; break;
            default: c = 0xffffff;
            }
            uint32_t& p = rgb[size_t(y * Canvas::kWidth + x)];
            p = 0xff000000u | (((p & 0xfefefe) >> 1) + ((c & 0xfefefe) >> 1));
        }
}

int next3(int v) { return (v + 1) % 3; }

int run(int argc, char** argv)
{
    if (argc < 2) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    std::string wanted = "a0", shot;
    int x = 0, y = -1;
    bool check = false, terrain = false, game_view = true;
    unsigned layers = kAllLayers;
    Conditions cond, forced{-1, -1, -1, -1, -1};
    const auto start = [&](const Level& level) {
        cond = start_conditions(level);
        for (int Conditions::*m : {&Conditions::time, &Conditions::weather, &Conditions::rain, &Conditions::wind})
            if (forced.*m >= 0) cond.*m = forced.*m;
    };
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const auto value = [&]() -> const char* {
            if (i + 1 >= argc) throw FormatError("missing value after " + a);
            return argv[++i];
        };
        if (a == "--at") {
            if (std::sscanf(value(), "%d,%d", &x, &y) != 2) throw FormatError("--at needs X,Y");
        } else if (a == "--wind") forced.wind = std::clamp(std::atoi(value()), 0, 2);
        else if (a == "--rain") forced.rain = std::clamp(std::atoi(value()), 0, 2);
        else if (a == "--time") forced.time = std::clamp(std::atoi(value()), 0, 3);
        else if (a == "--weather") forced.weather = std::clamp(std::atoi(value()), 0, 1);
        else if (a == "--layers") layers = unsigned(std::atoi(value()));
        else if (a == "--terrain") terrain = true;
        else if (a == "--tall") game_view = false;
        else if (a == "--shot") shot = value();
        else if (a == "--check") check = true;
        else if (a[0] != '-') wanted = a;
        else throw FormatError("unknown option " + a);
    }

    Assets assets(argv[1]);
    Machine machine(assets.exe);
    const auto files = list_levels(argv[1]);
    if (check) {
        int bad = 0;
        for (const auto& f : files) {
            Scene s(assets, machine, load_level(f));
            for (const std::string& p : s.problems()) {
                std::printf("%s: %s\n", f.stem().string().c_str(), p.c_str());
                ++bad;
            }
        }
        std::printf("%zu levels prepared, %d unknown names\n", files.size(), bad);
        return bad ? 1 : 0;
    }
    size_t current = files.size();
    for (size_t i = 0; i < files.size(); ++i)
        if (SDL_strcasecmp(files[i].stem().string().c_str(), wanted.c_str()) == 0) current = i;
    if (current == files.size()) throw FormatError("no level called " + wanted);

    auto scene = std::make_unique<Scene>(assets, machine, load_level(files[current]));
    start(scene->level());
    scene->set_conditions(cond);
    Canvas canvas;
    const auto clamp_view = [&] {
        canvas.top = game_view ? 32 : 0;  // the game's own view is 640x320 at 0,32
        canvas.bottom = game_view ? 352 : Canvas::kHeight;
        x = std::clamp(x, 0, std::max(0, scene->width() - Canvas::kWidth));
        y = std::clamp(y, 0, std::max(0, scene->height() - (canvas.bottom - canvas.top)));
    };
    if (y < 0) y = scene->height();
    clamp_view();

    const auto render = [&] {
        std::fill(canvas.pixels.begin(), canvas.pixels.end(), uint8_t(0));
        scene->draw(canvas, x, y, layers);
        auto rgb = to_rgb(canvas, assets);
        if (terrain) overlay_terrain(rgb, scene->level().rock, -x, canvas.top - y, canvas.top, canvas.bottom);
        return rgb;
    };
    if (!shot.empty()) {
        scene->update();
        machine.present();
        auto rgb = render();
        SDL_Surface* s = SDL_CreateSurfaceFrom(Canvas::kWidth, Canvas::kHeight, SDL_PIXELFORMAT_XRGB8888, rgb.data(),
                                               Canvas::kWidth * 4);
        const bool ok = s && SDL_SaveBMP(s, shot.c_str());
        SDL_DestroySurface(s);
        if (!ok) throw FormatError(SDL_GetError());
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) throw FormatError(SDL_GetError());
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Handkerchief level viewer", Canvas::kWidth, Canvas::kHeight, SDL_WINDOW_RESIZABLE,
                                     &window, &renderer))
        throw FormatError(SDL_GetError());
    SDL_SetRenderVSync(renderer, 1);
    SDL_SetRenderLogicalPresentation(renderer, Canvas::kWidth, Canvas::kHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                             Canvas::kWidth, Canvas::kHeight);
    if (!texture) throw FormatError(SDL_GetError());
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

    const auto title = [&] {
        const std::string t = scene->level().name + "  " + std::to_string(scene->width()) + "x" +
                              std::to_string(scene->height()) + "  at " + std::to_string(x) + "," + std::to_string(y);
        SDL_SetWindowTitle(window, t.c_str());
    };
    const auto open = [&](size_t index) {
        current = index;
        scene = std::make_unique<Scene>(assets, machine, load_level(files[current]));
        start(scene->level());
        scene->set_conditions(cond);
        x = 0;
        y = scene->height();
        clamp_view();
    };

    uint64_t next_tick = SDL_GetTicks();
    for (bool running = true; running;) {
        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type != SDL_EVENT_KEY_DOWN || e.key.repeat) continue;
            switch (e.key.key) {
            case SDLK_ESCAPE: running = false; break;
            case SDLK_PAGEUP: open((current + files.size() - 1) % files.size()); break;
            case SDLK_PAGEDOWN: open((current + 1) % files.size()); break;
            case SDLK_G: terrain = !terrain; break;
            case SDLK_W: cond.wind = next3(cond.wind); scene->set_conditions(cond); break;
            case SDLK_D: cond.wind_dir = next3(cond.wind_dir); scene->set_conditions(cond); break;
            case SDLK_R: cond.rain = next3(cond.rain); scene->set_conditions(cond); break;
            case SDLK_T: cond.time = (cond.time + 1) % 4; scene->set_conditions(cond); break;
            case SDLK_E: cond.weather = !cond.weather; scene->set_conditions(cond); break;
            case SDLK_V: game_view = !game_view; break;
            case SDLK_F: SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)); break;
            default:
                if (e.key.key >= SDLK_1 && e.key.key <= SDLK_7) layers ^= 1u << (e.key.key - SDLK_1);
            }
        }
        const uint64_t now = SDL_GetTicks();
        if (now >= next_tick) {  // 25 steps per second, like the original
            next_tick = std::max(next_tick + 40, now);
            const bool* keys = SDL_GetKeyboardState(nullptr);
            const int step = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT] ? 64 : 16;
            x += (keys[SDL_SCANCODE_RIGHT] - keys[SDL_SCANCODE_LEFT]) * step;
            y += (keys[SDL_SCANCODE_DOWN] - keys[SDL_SCANCODE_UP]) * step;
            clamp_view();
            scene->update();
            machine.present();
            title();
            const auto rgb = render();
            SDL_UpdateTexture(texture, nullptr, rgb.data(), Canvas::kWidth * 4);
        }
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
        SDL_Delay(5);
    }
    SDL_Quit();
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "hdkview: %s\n", e.what());
        return 1;
    }
}
