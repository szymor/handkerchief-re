#include "game/saves.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>

#include "formats/save.h"

namespace hdk {

namespace {

constexpr char kMagic[] = "HDKSAVE1";
constexpr size_t kMagicSize = 8, kLongestLabel = 33;

uint64_t checksum(const uint8_t* data, size_t size)  // FNV-1a
{
    uint64_t h = 0xcbf29ce484222325u;
    for (size_t i = 0; i < size; ++i) h = (h ^ data[i]) * 0x100000001b3u;
    return h;
}

void add(Bytes& to, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i) to.push_back(uint8_t(v >> (i * 8)));
}

struct File {
    std::string label;
    size_t start = 0, size = 0;
    uint64_t sum = 0;
};

std::string printable(std::string s)
{
    for (char& c : s)
        if (c < ' ' || c > '~') c = '?';
    return s;
}

File header(const Bytes& data)
{
    Reader r(data.data(), data.size());
    for (size_t i = 0; i < kMagicSize; ++i)
        if (r.u8() != uint8_t(kMagic[i])) throw FormatError("not a saved game");
    File f;
    const uint32_t length = r.u32();
    if (length > kLongestLabel) throw FormatError("damaged saved game");
    for (uint32_t i = 0; i < length; ++i) f.label += char(r.u8());
    f.label = printable(f.label);
    // Older files have the original's names: Data 1 [12/24/2026 Thu 10:05:33].
    if (const size_t from = f.label.find(" ["); f.label.starts_with("Data ") && from != std::string::npos && f.label.back() == ']')
        f.label = f.label.substr(from + 2, f.label.size() - from - 3);
    f.size = r.u32();
    f.sum = r.u32();
    f.sum |= uint64_t(r.u32()) << 32;
    f.start = r.pos();
    return f;
}

std::string present_time()  // as the original writes it
{
    static constexpr const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    if (const std::tm* local = std::localtime(&now)) t = *local;
    char text[80];
    std::snprintf(text, sizeof text, "%d/%d/%d %s %d:%.2d:%.2d", t.tm_mon + 1, t.tm_mday, t.tm_year + 1900, kDays[t.tm_wday % 7], t.tm_hour, t.tm_min, t.tm_sec);
    return text;
}

}  // namespace

SaveStore::SaveStore(std::filesystem::path dir) : dir_(std::move(dir))
{
    if (dir_.empty()) return;
    for (int i = 0; i < kSlots; ++i) {
        std::error_code none;
        if (!std::filesystem::exists(file(i), none)) continue;
        try {
            labels_[size_t(i)] = header(read_file(file(i))).label;
        } catch (const std::exception&) {
            labels_[size_t(i)] = "(damaged)";
        }
    }
}

std::filesystem::path SaveStore::file(int slot) const { return dir_ / ("save" + std::to_string(slot + 1) + ".sav"); }

Bytes SaveStore::read(int slot) const
{
    if (dir_.empty()) return memory_[size_t(slot)];
    const Bytes data = read_file(file(slot));
    const File f = header(data);
    if (data.size() - f.start != f.size || checksum(data.data() + f.start, f.size) != f.sum) throw FormatError("damaged saved game");
    return Bytes(data.begin() + long(f.start), data.end());
}

void SaveStore::write(int slot, const Bytes& game)
{
    const std::string label = present_time();
    if (dir_.empty()) {
        memory_[size_t(slot)] = game;
    } else {
        Bytes data(kMagic, kMagic + kMagicSize);
        add(data, label.size(), 4);
        data.insert(data.end(), label.begin(), label.end());
        add(data, game.size(), 4);
        add(data, checksum(game.data(), game.size()), 8);
        data.insert(data.end(), game.begin(), game.end());
        // First beside the old one, so that a full disk does not cost both.
        std::error_code failed;
        std::filesystem::create_directories(dir_, failed);
        std::filesystem::path fresh = file(slot);
        fresh += ".new";
        std::ofstream out(fresh, std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(fresh, failed);
            throw FormatError("cannot write " + file(slot).string());
        }
        std::filesystem::rename(fresh, file(slot), failed);
        if (failed) throw FormatError("cannot write " + file(slot).string());
    }
    labels_[size_t(slot)] = label;
}

void SaveStore::remove(int slot)
{
    if (!dir_.empty()) {
        std::error_code failed;
        std::filesystem::remove(file(slot), failed);
        if (failed) throw FormatError("cannot delete " + file(slot).string());
    }
    labels_[size_t(slot)].reset();
    memory_[size_t(slot)].clear();
}

Question::Answer Question::step(const MenuInput& input, SoundQueue& sounds)
{
    if (input.cancel) return No;
    if (asks_ && (input.side || input.move)) {
        yes_ = !yes_;
        sounds.play(sound::kMenuMove);
    }
    if (!input.confirm) return Open;
    sounds.play(sound::kMenuSelect);
    return yes_ ? Yes : No;
}

void Question::draw(Canvas& canvas, const Assets& assets) const
{
    const bool large = tile_text_width(assets, text_, kLargeFont) <= 560;
    const uint32_t font = large ? kLargeFont : kSmallFont;
    const int lines = 1 + int(std::count(text_.begin(), text_.end(), '\n'));
    const Window win(canvas, assets, std::max(tile_text_width(assets, text_, font) + 64, 260), lines * tile_text_height(assets, font) + 84);
    const int middle = win.x + win.w / 2, y = win.y + win.h - Window::kEdge - Window::kButtonHeight - 6;
    draw_tile_text(canvas, assets, text_, font, middle, win.y + 26, Align::Centre);
    if (!asks_) return win.button("OK", middle, y, 90, true);
    win.button("Yes", middle - 54, y, 90, yes_);
    win.button("No", middle + 54, y, 90, !yes_);
}

// In an empty place there is nothing to load or delete.
bool SaveMenu::allowed(const SaveStore& store, Action a) const { return a == Cancel || store.label(slot_) || (saves_ && a == Go); }

SaveMenu::Result SaveMenu::step(const MenuInput& input, SaveStore& store, SoundQueue& sounds)
{
    if (question_) {
        const Question::Answer a = question_->step(input, sounds);
        if (a == Question::Open) return Open;
        question_.reset();
        if (a != Question::Yes) return Open;
        if (action_ == Go) return Chosen;
        store.remove(slot_);
        return Open;
    }
    if (input.cancel) return Cancelled;
    if (input.move) {
        slot_ = (slot_ + input.move + SaveStore::kSlots) % SaveStore::kSlots;
        sounds.play(sound::kMenuMove);
    }
    if (input.side) {
        action_ = (action_ + input.side + kActions) % kActions;
        sounds.play(sound::kMenuMove);
    }
    if (!input.confirm) return Open;
    if (!allowed(store, Action(action_))) return Open;
    sounds.play(sound::kMenuSelect);
    switch (action_) {
    case Go:
        if (!saves_ || !store.label(slot_)) return Chosen;
        question_.emplace("Replace this saved game?", true);
        return Open;
    case Delete: question_.emplace(sure_, true, false); return Open;
    default: return Cancelled;
    }
}

void SaveMenu::draw(Canvas& canvas, const Assets& assets, const SaveStore& store) const
{
    constexpr int kLine = 20, kNumber = 34, kList = SaveStore::kSlots * kLine + 6;
    const Window win(canvas, assets, 480, 324, saves_ ? "SAVE DATA" : "LOAD DATA");
    const int left = win.x + 20, width = win.w - 40, top = win.y + Window::kBar + 10;
    win.sunk(left, top, width, kList);
    const Canvas::Area before = canvas.area();
    for (int i = 0; i < SaveStore::kSlots; ++i) {
        const int x = left + kNumber + 14, y = top + 3 + i * kLine, letters = y + (kLine - tile_text_height(assets, kLargeFont)) / 2;
        const bool here = i == slot_;
        const auto& label = store.label(i);
        if (here) win.picked(left + 2, y, width - 4, kLine);
        win.text(std::to_string(i + 1), left + kNumber, letters, Align::Right, !here);
        if (!label) {
            win.text("empty", x, letters, Align::Left, !here);
            continue;
        }
        canvas.set_area({x, before.top, left + width - 4, before.bottom});
        win.text(*label, x, letters);
        canvas.set_area(before);
    }
    const char* const actions[kActions] = {saves_ ? "Save" : "Load", "Delete", "Cancel"};
    const int step = width / kActions, buttons = top + kList + 8;
    for (int i = 0; i < kActions; ++i)
        win.button(actions[i], left + step / 2 + i * step, buttons, step - 6, i == action_, !allowed(store, Action(i)));
    win.hint(note_.empty() ? "Up/Down: place   Left/Right: action" : note_, buttons + Window::kButtonHeight + 8);
    if (question_) question_->draw(canvas, assets);
}

}  // namespace hdk
