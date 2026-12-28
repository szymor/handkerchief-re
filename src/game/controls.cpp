#include "game/controls.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace hdk {

namespace {

constexpr int kEscape = 41, kPadBack = kPadCode + 4;
constexpr const char* kNames[Controls::kActions] = {"up", "down", "left", "right", "switch", "shoot", "turncoat", "jump", "crouch"};
constexpr const char* kLabels[] = {"Move Up", "Move Down", "Move Left", "Move Right", "Switch & Rotation", "Shoot & Bomb", "Turncoat Bomb", "Jump", "Crouch",
                                   "Move Up to Jump", "Move Down to Crouch"};

// What a key does in menus, or beside the game's own actions, whatever the player chooses (0x411690, 0x4114f9).
uint32_t fixed(int code)
{
    switch (code) {
    case 29: case 27: case 6:                    // Z X C
    case 40: case 88: case 44:                   // Enter, Space
    case 224: case 225: case 228: case 229:      // Ctrl, Shift
    case kPadCode + 0: return kConfirm;          // the lower button
    case kEscape: case 42:                       // Backspace
    case kPadCode + 1: return kCancel;           // the right one
    case 58: return kPause;                      // F1
    case 59: case kPadCode + 9: return kSave;    // F2, left shoulder
    case 60: return kChooseKeys;                   // F3
    case 61: case kPadBack: return kStop;        // F4
    case kPadCode + 6: return kConfirm | kPause;  // Start
    default: return 0;
    }
}

uint32_t direction(int code)
{
    switch (code) {
    case 82: case kPadCode + 11: return kUp;
    case 81: case kPadCode + 12: return kDown;
    case 80: case kPadCode + 13: return kLeft;
    case 79: case kPadCode + 14: return kRight;
    default: return 0;
    }
}

bool for_the_game(int code)
{
    if (code <= 0 || code >= kCodes) return false;
    if (code == 67 || code == 68 || code == kPadCode + 5) return false;  // F10, F11 and the Guide button belong to others
    return code != kEscape && !(fixed(code) & (kPause | kSave | kChooseKeys | kStop));
}

}  // namespace

uint32_t Controls::buttons(const std::set<int>& held, bool menu) const
{
    uint32_t out = (up_jumps ? 0u : uint32_t(kUpOnlyClimbs)) | (down_crouches ? 0u : uint32_t(kDownOnlyClimbs));
    for (const int code : held) {
        out |= fixed(code);
        if (menu && direction(code)) {
            out |= direction(code);
            continue;
        }
        for (size_t i = 0; i < size_t(kActions); ++i)
            if (code == keys[i] || code == pad[i]) out |= 1u << i;
    }
    return out;
}

bool Controls::assign(int action, bool on_pad, int code)
{
    if (!for_the_game(code) || (code >= kPadCode) != on_pad) return false;
    auto& codes = on_pad ? pad : keys;
    int& mine = codes[size_t(action)];
    if (const auto other = std::find(codes.begin(), codes.end(), code); other != codes.end()) *other = mine;
    mine = code;
    return true;
}

Controls Controls::load(const std::filesystem::path& file)
{
    Controls out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string what, name;
        int value = 0;
        if (!(words >> what >> name >> value)) continue;
        if (what == "option") {
            if (name == "up-jumps") out.up_jumps = value;
            if (name == "down-crouches") out.down_crouches = value;
            continue;
        }
        const auto action = std::find(std::begin(kNames), std::end(kNames), name);
        if ((what == "key" || what == "pad") && action != std::end(kNames)) out.assign(int(action - kNames), what == "pad", what == "pad" ? value + kPadCode : value);
    }
    return out;
}

void Controls::save(const std::filesystem::path& file) const
{
    std::error_code failed;
    std::filesystem::create_directories(file.parent_path(), failed);
    std::filesystem::path fresh = file;
    fresh += ".new";
    std::ofstream out(fresh);
    out << "# Keys are SDL scancodes, pad numbers are SDL gamepad buttons.\n";
    for (size_t i = 0; i < size_t(kActions); ++i) out << "key " << kNames[i] << ' ' << keys[i] << "\npad " << kNames[i] << ' ' << pad[i] - kPadCode << '\n';
    out << "option up-jumps " << up_jumps << "\noption down-crouches " << down_crouches << '\n';
    out.close();
    if (out) std::filesystem::rename(fresh, file, failed);
    if (!out || failed) throw FormatError("cannot write " + file.string());
}

ControlsMenu::Result ControlsMenu::step(const MenuInput& input, int code, SoundQueue& sounds)
{
    ++ticks_;
    if (waiting_) {  // everything but the code is ignored, for it may well be a menu key
        if (code == kEscape || code == kPadBack) {
            waiting_ = false;
        } else if (controls_.assign(row_, column_, code)) {
            sounds.play(sound::kMenuSelect);
            waiting_ = false;
        }
        return Open;
    }
    if (input.cancel) return Cancelled;
    if (input.move) row_ = (row_ + input.move + kRows) % kRows;
    if (input.side && row_ < Controls::kActions) column_ ^= 1;
    if (input.side && row_ == Answers) answer_ = (answer_ + input.side + 3) % 3;
    if (input.move || input.side) sounds.play(sound::kMenuMove);
    if (!input.confirm) return Open;
    sounds.play(sound::kMenuSelect);
    if (row_ < Controls::kActions) waiting_ = true;
    else if (row_ == UpJumps) controls_.up_jumps = !controls_.up_jumps;
    else if (row_ == DownCrouches) controls_.down_crouches = !controls_.down_crouches;
    else if (answer_ == 0) return Accepted;
    else if (answer_ == 1) return Cancelled;
    else controls_ = {};  // 0x414d49
    return Open;
}

void ControlsMenu::draw(Canvas& canvas, const Assets& assets, const CodeName& name) const
{
    constexpr int kLine = 19;
    const Window win(canvas, assets, 520, 370, "CONTROLS");
    const int left = win.x + 20, width = win.w - 40, heads = win.y + Window::kBar + 8, top = heads + 20;
    const int columns[3] = {left + 226, left + 354, left + width};
    const int list = UpJumps * kLine + 6, options = top + list + 6;
    win.text("Keyboard", columns[0], heads);
    win.text("Gamepad", columns[1], heads);
    win.sunk(left, top, width, list);
    win.sunk(left, options, width, (Answers - UpJumps) * kLine + 6);
    const Canvas::Area before = canvas.area();
    for (int i = 0; i < Answers; ++i) {
        const bool option = i >= UpJumps, row = i == row_;
        const int y = option ? options + 3 + (i - UpJumps) * kLine : top + 3 + i * kLine, letters = y + (kLine - tile_text_height(assets, kLargeFont)) / 2;
        if (option) {
            if (row) win.picked(left + 2, y, width - 4, kLine);
            win.text(kLabels[i], left + 12, letters);
            win.text((i == UpJumps ? controls_.up_jumps : controls_.down_crouches) ? "On" : "Off", columns[0], letters);
            continue;
        }
        win.text(kLabels[i], left + 12, letters);
        for (int c = 0; c < 2; ++c) {
            const bool here = row && c == column_;
            if (here) win.picked(columns[c] - 8, y, columns[c + 1] - columns[c] - 2, kLine);
            if (here && waiting_) {
                if (ticks_ & 8) win.text("...", columns[c], letters);
                continue;
            }
            canvas.set_area({columns[c], before.top, columns[c + 1] - 10, before.bottom});
            win.text(name((c ? controls_.pad : controls_.keys)[size_t(i)]), columns[c], letters);
            canvas.set_area(before);
        }
    }
    constexpr const char* kAnswers[3] = {"OK", "Cancel", "Reset"};
    const int buttons = options + (Answers - UpJumps) * kLine + 6 + 8;
    for (int i = 0; i < 3; ++i) win.button(kAnswers[i], win.x + win.w / 2 + (i - 1) * 130, buttons, 116, row_ == Answers && i == answer_);
    win.hint(!waiting_ ? "Menus: arrows, Enter and Escape always work"
             : column_ ? "Press a gamepad button   (Escape, Back: leave)"
                       : "Press a key   (Escape, Back: leave)",
             buttons + Window::kButtonHeight + 8);
}

}  // namespace hdk
