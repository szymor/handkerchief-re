// Saved games: ten numbered places on disk, and the windows to choose one. The
// original uses Windows dialogs for these (0x452200, dialog 1500), so their look and
// the way they work with a few buttons are our own.
#pragma once
#include <optional>

#include "game/input.h"
#include "game/panel.h"
#include "game/sound.h"

namespace hdk {

class SaveStore {
public:
    static constexpr int kSlots = 10;
    static constexpr size_t kLongestName = 33;

    // An empty path: keeps them in memory.
    explicit SaveStore(std::filesystem::path dir);
    // Nothing if the place is empty. A damaged file has a name too, but read() throws.
    const std::optional<std::string>& name(int slot) const { return names_[size_t(slot)]; }
    Bytes read(int slot) const;  // these throw FormatError
    void write(int slot, const std::string& name, const Bytes& game);
    void rename(int slot, const std::string& name) { write(slot, name, read(slot)); }
    void remove(int slot);
    static std::string new_name(int slot);  // with the present date and time

private:
    std::filesystem::path file(int slot) const;
    std::filesystem::path dir_;
    std::array<std::optional<std::string>, kSlots> names_;
    std::array<Bytes, kSlots> memory_;
};

// A text with one or two answers.
class Question {
public:
    enum Answer { Open, No, Yes };
    Question(std::string text, bool asks, bool yes = true) : text_(std::move(text)), asks_(asks), yes_(yes) {}
    Answer step(const MenuInput& input, SoundQueue& sounds);
    void draw(Canvas& canvas, const Assets& assets) const;

private:
    std::string text_;
    bool asks_, yes_;
};

class SaveMenu {
public:
    enum Result { Open, Cancelled, Chosen };
    // `sure`: asked before one is deleted.
    SaveMenu(bool saves, int slot, std::string note, std::string sure) : saves_(saves), slot_(slot), note_(std::move(note)), sure_(std::move(sure)) {}
    Result step(const MenuInput& input, SaveStore& store, SoundQueue& sounds);
    void draw(Canvas& canvas, const Assets& assets, const SaveStore& store) const;
    int slot() const { return slot_; }
    const std::string& name() const { return name_; }  // that the player gave to a new saved game

private:
    enum Action { Go, Rename, Delete, Cancel, kActions };
    bool edit(const MenuInput& input);
    bool allowed(const SaveStore& store, Action a) const;
    bool saves_;
    int slot_, action_ = Go;
    std::string note_, sure_, name_;
    bool editing_ = false;
    size_t cursor_ = 0;
    std::optional<Question> question_;
    unsigned ticks_ = 0;  // time stands still in the game meanwhile
};

}  // namespace hdk
