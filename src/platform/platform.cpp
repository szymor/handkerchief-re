#include "platform/platform.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <sstream>


namespace hdk {

namespace {

[[noreturn]] void fail(const char* what) { throw FormatError(std::string(what) + ": " + SDL_GetError()); }

// The game knows keys and buttons by SDL's numbers.
static_assert(SDL_SCANCODE_Z == 29 && SDL_SCANCODE_UP == 82 && SDL_SCANCODE_F1 == 58 && SDL_SCANCODE_LCTRL == 224 && SDL_SCANCODE_ESCAPE == 41);
static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_BACK == 4 && SDL_GAMEPAD_BUTTON_START == 6 && SDL_GAMEPAD_BUTTON_LEFT_SHOULDER == 9 &&
              SDL_GAMEPAD_BUTTON_DPAD_UP == 11 && SDL_GAMEPAD_BUTTON_COUNT <= kPadExtra - kPadCode);

constexpr uint32_t kPadSource = 1u << 16, kAxisSource = 1u << 17;

// On a bare console SDL reads /dev/input itself. Without access to it there
// would be no way to control or leave the game.
bool any_input_device()
{
    for (int i = 0; i < 64; ++i) {
        const std::string path = "/dev/input/event" + std::to_string(i);
        const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        close(fd);
        return true;
    }
    return false;
}

}  // namespace

void show_message(const std::string& text)
{
    SDL_SetAppMetadata("Handkerchief", nullptr, "handkerchief");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) && !SDL_Init(SDL_INIT_VIDEO)) return;
    constexpr int kLetter = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE, kLine = kLetter + 6, kBorder = 24;
    std::vector<std::string> lines;  // cut to the width of the window
    constexpr size_t kLongest = size_t(Canvas::kWidth - 2 * kBorder) / kLetter;
    std::istringstream in(text + "\n\nPress any key.");
    for (std::string line; std::getline(in, line);) {
        while (line.size() > kLongest) {
            size_t at = line.rfind(' ', kLongest);
            if (at == std::string::npos || at == 0) at = kLongest;
            lines.push_back(line.substr(0, at));
            line.erase(0, at + (line[at] == ' '));
        }
        lines.push_back(line);
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (SDL_CreateWindowAndRenderer("Handkerchief", Canvas::kWidth, Canvas::kHeight, SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        SDL_SetRenderLogicalPresentation(renderer, Canvas::kWidth, Canvas::kHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        for (bool open = true; open;) {
            SDL_SetRenderDrawColor(renderer, 24, 28, 48, 255);
            SDL_RenderClear(renderer);
            SDL_SetRenderDrawColor(renderer, 240, 240, 230, 255);
            float y = kBorder;
            for (const std::string& line : lines) SDL_RenderDebugText(renderer, kBorder, y, line.c_str()), y += kLine;
            SDL_RenderPresent(renderer);
            SDL_Event e;
            if (!SDL_WaitEventTimeout(&e, 500)) continue;
            do {
                if (e.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(e.gdevice.which);
                if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) open = false;
            } while (SDL_PollEvent(&e));
        }
    }
    SDL_Quit();
}

Platform::Platform(const Options& options) : scaling_(options.scaling)
{
    SDL_SetAppMetadata("Handkerchief", nullptr, "handkerchief");
    if (!SDL_Init(SDL_INIT_VIDEO)) fail("no video");
    try {
        const char* driver = SDL_GetCurrentVideoDriver();
        const bool console = driver && std::strcmp(driver, "kmsdrm") == 0;
        if (console && !any_input_device())
            throw FormatError(
                "no permission to read /dev/input, so neither keyboard nor gamepad would work.\n"
                "Add your user to the 'input' group and log in again.");
        if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) std::fprintf(stderr, "no gamepad support: %s\n", SDL_GetError());

        // Largest whole multiple of the picture that leaves room on the desktop.
        int factor = 1;
        SDL_Rect area;
        if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area))
            factor = std::max(1, std::min(area.w * 9 / 10 / Canvas::kWidth, area.h * 9 / 10 / Canvas::kHeight));
        SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (options.fullscreen || console) flags |= SDL_WINDOW_FULLSCREEN;
        window_ = SDL_CreateWindow("Handkerchief", Canvas::kWidth * factor, Canvas::kHeight * factor, flags);
        if (!window_) fail("no window");
        renderer_ = SDL_CreateRenderer(window_, nullptr);
        if (!renderer_) fail("no renderer");
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, Canvas::kWidth,
                                     Canvas::kHeight);
        if (!texture_) fail("no texture");
        SDL_HideCursor();
        apply_scaling();
    } catch (...) {
        SDL_Quit();
        throw;
    }
    next_tick_ = SDL_GetTicksNS();
}

Platform::~Platform()
{
    if (audio_) SDL_DestroyAudioStream(audio_);  // stops the callback first
    for (auto& [id, pad] : pads_) SDL_CloseGamepad(pad);
    SDL_Quit();
}

void Platform::open_sound(std::unique_ptr<Mixer> mixer)
{
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "no sound: %s\n", SDL_GetError());
        return;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, Mixer::kRate};
    const auto feed = [](void* user, SDL_AudioStream* stream, int needed, int) {
        int16_t buffer[1024];
        while (needed > 0) {
            const int bytes = std::min(needed, int(sizeof buffer));
            const size_t frames = size_t(bytes + 3) / 4;
            static_cast<Mixer*>(user)->mix(buffer, frames);
            SDL_PutAudioStreamData(stream, buffer, int(frames * 4));
            needed -= bytes;
        }
    };
    mixer_ = std::move(mixer);
    audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, mixer_.get());
    if (!audio_) {
        std::fprintf(stderr, "no sound: %s\n", SDL_GetError());
        mixer_.reset();
        return;
    }
    SDL_ResumeAudioStreamDevice(audio_);
}

void Platform::play(const std::vector<SoundEvent>& events)
{
    if (!audio_ || events.empty()) return;
    // prepare() only fills entries that no playing sound uses yet, so the
    // callback cannot be reading them.
    mixer_->prepare(events);
    SDL_LockAudioStream(audio_);  // the callback runs with this lock held
    mixer_->apply(events);
    SDL_UnlockAudioStream(audio_);
}

void Platform::press(uint32_t source, int code, bool down)
{
    if (code <= 0 || code >= kCodes) return;
    if (!down) {
        sources_.erase(source);
    } else if (sources_.emplace(source, code).second) {
        pressed_.insert(code);
        last_ = code;
    }
}

uint32_t Platform::take_buttons(const Controls& controls, bool menu, bool wants_code)
{
    std::set<int> held = std::exchange(pressed_, {});
    for (const auto& [source, code] : sources_) held.insert(code);
    const int code = std::exchange(last_, 0);
    return controls.buttons(held, menu) | (wants_code ? uint32_t(code) << kCodeShift : 0u);
}

std::string Platform::code_name(int code) const
{
    if (code >= kPadExtra) {
        constexpr const char* kExtra[] = {"Right stick up", "Right stick down", "Right stick left", "Right stick right", "Left trigger", "Right trigger"};
        return kExtra[code - kPadExtra];
    }
    if (code >= kPadCode) {
        const auto button = SDL_GamepadButton(code - kPadCode);
        switch (pads_.empty() ? SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN : SDL_GetGamepadButtonLabel(pads_.begin()->second, button)) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
        case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
        case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
        case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "Cross";
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "Circle";
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "Square";
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
        default: break;
        }
        constexpr const char* kPlaces[] = {"Lower", "Right", "Left", "Upper", "Back", "Guide", "Start", "Left stick", "Right stick", "Left shoulder", "Right shoulder", "Pad up", "Pad down", "Pad left", "Pad right"};
        return size_t(button) < std::size(kPlaces) ? kPlaces[button] : "Button " + std::to_string(button);
    }
    // The label on the player's keyboard, if the game's font has its letters.
    const auto plain = [](const char* s) { return s && *s && std::all_of(s, s + std::strlen(s), [](char c) { return c >= ' ' && c <= '~'; }); };
    const char* const label = SDL_GetKeyName(SDL_GetKeyFromScancode(SDL_Scancode(code), SDL_KMOD_NONE, false));
    const char* const place = SDL_GetScancodeName(SDL_Scancode(code));
    return plain(label) ? label : plain(place) ? place : "Key " + std::to_string(code);
}

bool Platform::poll()
{
    for (SDL_Event e; SDL_PollEvent(&e);) {
        switch (e.type) {
        case SDL_EVENT_QUIT: return false;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) break;
            if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                toggle_fullscreen();
            } else if (e.key.scancode == SDL_SCANCODE_F10) {
                scaling_ = scaling_ == Scaling::Integer ? Scaling::Fit : Scaling::Integer;
                apply_scaling();
            } else {
                press(e.key.scancode, int(e.key.scancode) < kPadCode ? int(e.key.scancode) : 0, true);
            }
            break;
        case SDL_EVENT_KEY_UP: press(e.key.scancode, int(e.key.scancode) < kPadCode ? int(e.key.scancode) : 0, false); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: sources_.clear(); break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: apply_scaling(); break;
        case SDL_EVENT_WINDOW_EXPOSED: redraw(); break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* pad = SDL_OpenGamepad(e.gdevice.which)) pads_[e.gdevice.which] = pad;
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (const auto it = pads_.find(e.gdevice.which); it != pads_.end()) {
                SDL_CloseGamepad(it->second);
                pads_.erase(it);
            }
            std::erase_if(sources_, [](const auto& s) { return s.first >= kPadSource; });
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            press(kPadSource | e.gbutton.button, kPadCode + e.gbutton.button, e.gbutton.down);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            // A direction counts from half way out, as in 0x4115a3. The left stick is another direction pad.
            constexpr int kPad = kPadCode + SDL_GAMEPAD_BUTTON_DPAD_UP;
            const int axis = e.gaxis.axis;
            int low = 0, high = 0;
            if (axis == SDL_GAMEPAD_AXIS_LEFTX) low = kPad + 2, high = kPad + 3;
            if (axis == SDL_GAMEPAD_AXIS_LEFTY) low = kPad, high = kPad + 1;
            if (axis == SDL_GAMEPAD_AXIS_RIGHTX) low = kPadExtra + 2, high = kPadExtra + 3;
            if (axis == SDL_GAMEPAD_AXIS_RIGHTY) low = kPadExtra, high = kPadExtra + 1;
            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) high = kPadExtra + 4;
            if (axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) high = kPadExtra + 5;
            press(kAxisSource | uint32_t(axis * 2), low, e.gaxis.value < -16384);
            press(kAxisSource | uint32_t(axis * 2 + 1), high, e.gaxis.value > 16384);
            break;
        }
        default: break;
        }
    }
    return true;
}

void Platform::toggle_fullscreen()
{
    SDL_SetWindowFullscreen(window_, !(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN));
}

void Platform::apply_scaling()
{
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(renderer_, &w, &h);
    // Whole multiples need a screen of at least 640x480.
    const bool whole = scaling_ == Scaling::Integer && w >= Canvas::kWidth && h >= Canvas::kHeight;
    SDL_SetRenderLogicalPresentation(renderer_, Canvas::kWidth, Canvas::kHeight,
                                     whole ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    const bool smaller = w < Canvas::kWidth || h < Canvas::kHeight;
    if (whole) {
        SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
        return;
    }
    // SDL_SCALEMODE_PIXELART came with SDL 3.4. A package built with 3.2 has no name for it, but may run with a newer one.
    if (smaller || SDL_GetVersion() < SDL_VERSIONNUM(3, 4, 0) || !SDL_SetTextureScaleMode(texture_, std::bit_cast<SDL_ScaleMode>(2)))
        SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_LINEAR);
}

void Platform::show(const Canvas& canvas, const std::array<Color, 256>& palette)
{
    uint32_t rgb[256];
    for (size_t i = 0; i < 256; ++i)
        rgb[i] = 0xff000000u | uint32_t(palette[i].r) << 16 | uint32_t(palette[i].g) << 8 | palette[i].b;
    void* pixels = nullptr;
    int pitch = 0;
    if (!SDL_LockTexture(texture_, nullptr, &pixels, &pitch)) return;
    for (int y = 0; y < Canvas::kHeight; ++y) {
        auto* to = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pixels) + y * pitch);
        const uint8_t* from = canvas.pixels.data() + y * Canvas::kWidth;
        for (int x = 0; x < Canvas::kWidth; ++x) to[x] = rgb[from[x]];
    }
    SDL_UnlockTexture(texture_);
    redraw();
}

void Platform::redraw()
{
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);
    SDL_RenderPresent(renderer_);
}

void Platform::wait_for_tick(int ticks_per_second)
{
    const uint64_t interval = SDL_NS_PER_SECOND / uint64_t(ticks_per_second);
    next_tick_ += interval;
    const uint64_t now = SDL_GetTicksNS();
    if (now < next_tick_) SDL_DelayPrecise(next_tick_ - now);
    else if (now - next_tick_ > interval * 5) next_tick_ = now;  // too late to catch up
}

}  // namespace hdk
