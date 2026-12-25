#include "game/saves.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>

#include "formats/save.h"

namespace hdk {

namespace {

constexpr char kMagic[] = "HDKSAVE1";
constexpr size_t kMagicSize = 8;
constexpr uint32_t kFrameTile = 0x8003, kMarkerTile = 0xd801e;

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
    std::string name;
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
    if (length > SaveStore::kLongestName) throw FormatError("damaged saved game");
    for (uint32_t i = 0; i < length; ++i) f.name += char(r.u8());
    f.name = printable(f.name);
    f.size = r.u32();
    f.sum = r.u32();
    f.sum |= uint64_t(r.u32()) << 32;
    f.start = r.pos();
    return f;
}

}  // namespace

SaveStore::SaveStore(std::filesystem::path dir, const std::filesystem::path& game_dir) : dir_(std::move(dir))
{
    for (int i = 1; i <= kSlots && !game_dir.empty(); ++i) {  // 0x452200
        try {
            char name[24];
            std::snprintf(name, sizeof name, "User/User%.2d.HDK", i);
            const std::filesystem::path file = find_nocase(game_dir, name);
            const auto label = save_label(file);
            if (label) originals_.push_back({label->empty() ? "Data " + std::to_string(i) : printable(*label).substr(0, kLongestName), file});
        } catch (const std::exception&) {  // not there
        }
    }
    if (dir_.empty()) return;
    for (int i = 0; i < kSlots; ++i) {
        std::error_code none;
        if (!std::filesystem::exists(file(i), none)) continue;
        try {
            names_[size_t(i)] = header(read_file(file(i))).name;
        } catch (const std::exception&) {
            names_[size_t(i)] = "(damaged)";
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

void SaveStore::write(int slot, const std::string& name, const Bytes& game)
{
    const std::string label = name.substr(0, kLongestName);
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
    names_[size_t(slot)] = label;
}

void SaveStore::remove(int slot)
{
    if (!dir_.empty()) {
        std::error_code failed;
        std::filesystem::remove(file(slot), failed);
        if (failed) throw FormatError("cannot delete " + file(slot).string());
    }
    names_[size_t(slot)].reset();
    memory_[size_t(slot)].clear();
}

std::string SaveStore::new_name(int slot)
{
    static constexpr const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    if (const std::tm* local = std::localtime(&now)) t = *local;
    char text[80];
    std::snprintf(text, sizeof text, "Data %d [%d/%d/%d %s %d:%.2d:%.2d]", slot + 1, t.tm_mon + 1, t.tm_mday, t.tm_year + 1900, kDays[t.tm_wday % 7], t.tm_hour,
                  t.tm_min, t.tm_sec);
    return text;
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
    const int lines = 1 + int(std::count(text_.begin(), text_.end(), '\n'));
    size_t longest = 0;
    for (size_t at = 0; at <= text_.size();) {
        const size_t end = std::min(text_.find('\n', at), text_.size());
        longest = std::max(longest, end - at);
        at = end + 1;
    }
    const int line = tile_text_height(assets, kSmallFont), letter = assets.tile_rect(kSmallFont + 'A').w;
    const int w = std::max(int(longest) * letter + 64, 200), h = lines * line + 80;
    const int middle = Canvas::kWidth / 2, x = middle - w / 2, y = (Canvas::kHeight - h) / 2;
    draw_frame(canvas, assets, kFrameTile, x, y, w, h, 0);
    draw_tile_text(canvas, assets, text_, kSmallFont, middle, y + 28, Align::Centre);
    const int answers = y + h - 36;
    const auto answer = [&](const char* text, int at, bool chosen) {
        draw_tile_text(canvas, assets, text, kLargeFont, at, answers, Align::Centre);
        if (chosen)
            for (int side : {-32, 24}) assets.draw_tile(canvas, kMarkerTile, at + side, answers + 4);
    };
    if (!asks_) return answer("OK", middle, true);
    answer("Yes", middle - 48, yes_);
    answer("No", middle + 48, !yes_);
}

// Up and down change the letter, left and right go to another one. True once the name is ready.
bool SaveMenu::edit(const MenuInput& input)
{
    if (input.side > 0 && cursor_ < name_.size() && cursor_ + 1 < SaveStore::kLongestName) ++cursor_;
    if (input.side < 0 && cursor_) --cursor_;
    if (input.move) {
        if (cursor_ == name_.size()) name_ += input.move < 0 ? '@' : 'B';
        char& c = name_[cursor_];
        c = char(c - input.move);
        c = c > '~' ? ' ' : c < ' ' ? '~' : c;
    }
    if (!input.confirm) return false;
    while (!name_.empty() && name_.back() == ' ') name_.pop_back();
    return true;
}

SaveMenu::Result SaveMenu::step(const MenuInput& input, SaveStore& store, SoundQueue& sounds)
{
    ++ticks_;
    if (question_) {
        const Question::Answer a = question_->step(input, sounds);
        if (a == Question::Open) return Open;
        question_.reset();
        if (a == Question::Yes) store.remove(slot_);
        return Open;
    }
    if (editing_) {
        if (input.cancel) {
            editing_ = false;
            return Open;
        }
        if (input.move || input.side) sounds.play(sound::kMenuMove);
        if (!edit(input)) return Open;
        sounds.play(sound::kMenuSelect);
        editing_ = false;
        if (action_ == Go) return Chosen;
        store.rename(slot_, name_);
        return Open;
    }
    if (input.cancel) return Cancelled;
    if (input.move) {
        const int places = SaveStore::kSlots + (saves_ ? 0 : int(store.originals().size()));
        slot_ = (slot_ + input.move + places) % places;
        sounds.play(sound::kMenuMove);
    }
    if (input.side) {
        action_ = (action_ + input.side + kActions) % kActions;
        sounds.play(sound::kMenuMove);
    }
    if (!input.confirm) return Open;
    if (slot_ >= SaveStore::kSlots) {
        if (action_ != Go && action_ != Cancel) return Open;  // not ours to change
        sounds.play(sound::kMenuSelect);
        return action_ == Go ? Chosen : Cancelled;
    }
    const auto& old = store.name(slot_);
    if (action_ != Cancel && !old && !(saves_ && action_ == Go)) return Open;  // nothing there
    sounds.play(sound::kMenuSelect);
    switch (action_) {
    case Go:
        if (!saves_) return Chosen;
        name_ = SaveStore::new_name(slot_);
        break;
    case Rename: name_ = *old; break;
    case Delete: question_.emplace(sure_, true, false); return Open;
    default: return Cancelled;
    }
    editing_ = true;
    cursor_ = 0;
    return Open;
}

void SaveMenu::draw(Canvas& canvas, const Assets& assets, const SaveStore& store) const
{
    constexpr int kW = 448, kH = 296, kX = (Canvas::kWidth - kW) / 2, kY = (Canvas::kHeight - kH) / 2, kLine = 19;
    const auto marker = [&](int x, int y) { assets.draw_tile(canvas, kMarkerTile, x, y + 4); };
    draw_frame(canvas, assets, kFrameTile, kX, kY, kW, kH, 0);
    const bool originals = slot_ >= SaveStore::kSlots;
    draw_tile_text(canvas, assets, saves_ ? "SAVE DATA" : originals ? "LOAD ORIGINAL DATA" : "LOAD DATA", kLargeFont, kX + kW / 2, kY + 14, Align::Centre);
    const Canvas::Area before = canvas.area();
    canvas.set_area({kX + 16, kY, kX + kW - 16, kY + kH});
    const int lines = originals ? int(store.originals().size()) : SaveStore::kSlots;
    for (int i = 0; i < lines; ++i) {
        const int x = kX + 48, y = kY + 40 + i * kLine;
        const bool here = i == slot_ % SaveStore::kSlots;
        if (here && !editing_) marker(x - 20, y);
        const std::string text = here && editing_ ? name_ : originals ? store.originals()[size_t(i)].name : store.name(i).value_or("Data " + std::to_string(i + 1) + "  - - -");
        draw_tile_text(canvas, assets, text, kLargeFont, x, y, Align::Left);
        if (!here || !editing_ || !(ticks_ & 8)) continue;
        int at = x;
        for (size_t c = 0; c < cursor_; ++c) at += assets.tile_rect(kLargeFont + uint8_t(text[c])).w;
        const int w = cursor_ < text.size() ? assets.tile_rect(kLargeFont + uint8_t(text[cursor_])).w : 10;
        canvas.fill(at, y + 16, w, 2, 0xd6);
    }
    canvas.set_area(before);
    const char* const actions[kActions] = {saves_ ? "Save" : "Load", "Rename", "Delete", "Cancel"};
    for (int i = 0; i < kActions; ++i) {
        if (originals && (i == Rename || i == Delete) && i != action_) continue;
        const int x = kX + 72 + i * 102, y = kY + kH - 58;
        draw_tile_text(canvas, assets, actions[i], kLargeFont, x, y, Align::Centre);
        if (i == action_) marker(x - 44, y), marker(x + 36, y);
    }
    const char* const hint = "Up/Down: letter   Left/Right: move   Button: OK";
    draw_tile_text(canvas, assets, editing_ ? hint : !saves_ && !originals && !store.originals().empty() ? "Further down: data saved by the original game" : note_, kSmallFont, kX + kW / 2, kY + kH - 30, Align::Centre);
    if (question_) question_->draw(canvas, assets);
}

}  // namespace hdk
