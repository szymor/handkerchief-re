// The whole game behind one call: buttons in; picture, palette and sounds out.
#pragma once
#include "formats/save.h"
#include "game/controls.h"
#include "game/play.h"
#include "game/saves.h"
#include "game/title.h"

namespace hdk {

class Game {
public:
    static constexpr int kTicksPerSecond = 25;

    // `saves`: where saved games are kept; empty: only in memory.
    explicit Game(const std::filesystem::path& game_dir, const std::filesystem::path& saves = {});

    void tick(uint32_t buttons);
    bool finished() const { return finished_; }  // the player chose Exit

    const Canvas& canvas() const { return canvas_; }
    std::array<Color, 256> palette() const { return assets_.palette.shown(); }
    std::vector<SoundEvent> take_sounds() { return sounds_.take(); }
    const Exe& exe() const { return assets_.exe; }

    const Controls& controls() const { return controls_; }
    bool in_menu() const { return !play_ || window_open(); }
    bool wants_code() const { return controls_menu_ && controls_menu_->waiting(); }  // see kCodeShift
    void set_code_name(CodeName name) { code_name_ = std::move(name); }

    uint64_t state_checksum() const;    // simulation only
    uint64_t picture_checksum() const;  // what is on the screen

private:
    void step(uint32_t buttons);
    void show_black();
    void start_logo(int number);
    void wait(int seconds, void (Game::*next)());
    void start_logos() { start_logo(0); }
    void start_title();
    void start_play();
    void start_loaded();
    // Windows over the picture, which stands still meanwhile.
    bool window_open() const { return menu_ || question_ || controls_menu_; }
    void step_window(uint32_t buttons);
    void open_menu(bool saves, bool alone);
    void open_controls();
    void step_controls(uint32_t buttons);
    void ask(const std::string& text, bool asks);
    void save_game();
    void stop_play();

    Assets assets_;
    Machine machine_;
    Canvas canvas_;
    SoundQueue sounds_;
    MenuInput input_;
    std::unique_ptr<Logo> logo_;
    std::unique_ptr<Title> title_;
    std::unique_ptr<Play> play_;
    SaveStore store_;
    std::optional<SaveMenu> menu_;
    bool leaves_followers_ = false;  // when the game is saved now
    std::optional<Question> question_;
    std::optional<ControlsMenu> controls_menu_;
    Controls controls_;
    std::filesystem::path controls_file_;  // empty: only in memory
    CodeName code_name_ = [](int code) { return (code < kPadCode ? "Key " : "Button ") + std::to_string(code % kPadCode); };
    bool asks_to_stop_ = false;
    bool loops_paused_ = false;
    Canvas behind_;  // the picture under a window
    Bytes loaded_;   // starts after the title screen
    std::optional<SavedGame> original_;  // instead: saved by the original
    int slot_ = 0;   // last chosen; not one of the original's, as nothing is saved there
    int logo_number_ = 0;
    int selected_ = 0;  // last choice in the title menu
    int wait_ticks_ = 0;
    void (Game::*after_wait_)() = nullptr;
    bool finished_ = false;
    uint32_t ticks_ = 0, last_buttons_ = 0;
};

}  // namespace hdk
