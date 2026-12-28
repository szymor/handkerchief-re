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

    // An empty path: keeps them in memory.
    explicit SaveStore(std::filesystem::path dir);
    // When it was saved. Nothing if the place is empty. A damaged file has a label too, but read() throws.
    const std::optional<std::string>& label(int slot) const { return labels_[size_t(slot)]; }
    Bytes read(int slot) const;  // these throw FormatError
    void write(int slot, const Bytes& game);
    void remove(int slot);

private:
    std::filesystem::path file(int slot) const;
    std::filesystem::path dir_;
    std::array<std::optional<std::string>, kSlots> labels_;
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
    // `sure`: asked before one is deleted. Another question comes before one is replaced.
    SaveMenu(bool saves, int slot, std::string note, std::string sure) : saves_(saves), slot_(slot), note_(std::move(note)), sure_(std::move(sure)) {}
    Result step(const MenuInput& input, SaveStore& store, SoundQueue& sounds);
    void draw(Canvas& canvas, const Assets& assets, const SaveStore& store) const;
    int slot() const { return slot_; }

private:
    enum Action { Go, Delete, Cancel, kActions };
    bool allowed(const SaveStore& store, Action a) const;
    bool saves_;
    int slot_, action_ = Go;
    std::string note_, sure_;
    std::optional<Question> question_;
};

}  // namespace hdk
