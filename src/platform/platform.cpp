#include "platform/platform.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "game/input.h"

namespace hdk {

namespace {

[[noreturn]] void fail(const char* what) { throw FormatError(std::string(what) + ": " + SDL_GetError()); }

// Default keys from 0x47b548. In menus the original also accepts Shift, Ctrl,
// Z, X, C, Enter and Space (0x411690).
uint32_t key_buttons(SDL_Scancode key)
{
    switch (key) {
    case SDL_SCANCODE_UP: return kUp;
    case SDL_SCANCODE_DOWN: return kDown;
    case SDL_SCANCODE_LEFT: return kLeft;
    case SDL_SCANCODE_RIGHT: return kRight;
    case SDL_SCANCODE_Z: return kSwitch | kConfirm;
    case SDL_SCANCODE_X: return kShoot | kConfirm;
    case SDL_SCANCODE_C: return kTurncoat | kConfirm;
    case SDL_SCANCODE_A: return kJump;
    case SDL_SCANCODE_S: return kCrouch;
    case SDL_SCANCODE_F1: return kPause;
    case SDL_SCANCODE_F2: return kSave;
    case SDL_SCANCODE_F4: return kStop;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: return kCancel;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL: return kConfirm;
    default: return 0;
    }
}

// The original numbers pad buttons 1-5 and knows nothing of their position, so
// this layout is our own.
uint32_t pad_buttons(int button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return kUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return kDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return kLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return kRight;
    case SDL_GAMEPAD_BUTTON_SOUTH: return kJump | kConfirm;
    case SDL_GAMEPAD_BUTTON_WEST: return kShoot;
    case SDL_GAMEPAD_BUTTON_EAST: return kTurncoat | kCancel;
    case SDL_GAMEPAD_BUTTON_NORTH: return kSwitch;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return kCrouch;
    case SDL_GAMEPAD_BUTTON_START: return kConfirm | kPause;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return kSave;
    case SDL_GAMEPAD_BUTTON_BACK: return kStop;
    default: return 0;
    }
}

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

void Platform::press(uint32_t source, uint32_t buttons, bool down)
{
    if (!buttons) return;
    if (down) {
        pressed_ |= buttons & ~held();
        sources_[source] = buttons;
    } else {
        sources_.erase(source);
    }
}

uint32_t Platform::held() const
{
    uint32_t all = 0;
    for (const auto& [source, buttons] : sources_) all |= buttons;
    return all;
}

uint32_t Platform::take_buttons() { return held() | std::exchange(pressed_, 0); }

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
                press(e.key.scancode, key_buttons(e.key.scancode), true);
            }
            break;
        case SDL_EVENT_KEY_UP: press(e.key.scancode, key_buttons(e.key.scancode), false); break;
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
            press(kPadSource | e.gbutton.button, pad_buttons(e.gbutton.button), e.gbutton.down);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            // A direction counts from half way out, as in 0x4115a3.
            const bool x = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX, y = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY;
            if (!x && !y) break;
            press(kAxisSource | (x ? 0 : 1), x ? kLeft : kUp, e.gaxis.value < -16384);
            press(kAxisSource | (x ? 2 : 3), x ? kRight : kDown, e.gaxis.value > 16384);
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
    SDL_SetTextureScaleMode(texture_, whole     ? SDL_SCALEMODE_NEAREST
                                      : smaller ? SDL_SCALEMODE_LINEAR
                                                : SDL_SCALEMODE_PIXELART);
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
