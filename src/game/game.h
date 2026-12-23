// The whole game behind one call: buttons in; picture, palette and sounds out.
#pragma once
#include "game/play.h"
#include "game/title.h"

namespace hdk {

class Game {
public:
    static constexpr int kTicksPerSecond = 25;

    explicit Game(const std::filesystem::path& game_dir);

    void tick(uint32_t buttons);
    bool finished() const { return finished_; }  // the player chose Exit

    const Canvas& canvas() const { return canvas_; }
    std::array<Color, 256> palette() const { return assets_.palette.shown(); }
    std::vector<SoundEvent> take_sounds() { return sounds_.take(); }
    const Exe& exe() const { return assets_.exe; }

    uint64_t state_checksum() const;    // simulation only
    uint64_t picture_checksum() const;  // what is on the screen

private:
    void show_black();
    void start_logo(int number);
    void wait(int seconds, void (Game::*next)());
    void start_logos() { start_logo(0); }
    void start_title();
    void start_play();

    Assets assets_;
    Machine machine_;
    Canvas canvas_;
    SoundQueue sounds_;
    MenuInput input_;
    std::unique_ptr<Logo> logo_;
    std::unique_ptr<Title> title_;
    std::unique_ptr<Play> play_;
    int logo_number_ = 0;
    int selected_ = 0;  // last choice in the title menu
    int wait_ticks_ = 0;
    void (Game::*after_wait_)() = nullptr;
    bool finished_ = false;
    uint32_t ticks_ = 0, last_buttons_ = 0;
};

}  // namespace hdk
