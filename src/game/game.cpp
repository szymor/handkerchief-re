#include "game/game.h"

#include "game/import.h"
#include "game/snapshot.h"

namespace hdk {

namespace {

class Hash {  // FNV-1a
public:
    void add(uint32_t v)
    {
        for (int i = 0; i < 4; ++i) byte(uint8_t(v >> (i * 8)));
    }
    void byte(uint8_t b) { value = (value ^ b) * 0x100000001b3u; }
    uint64_t value = 0xcbf29ce484222325u;
};

// Texts in HDKWIN.exe.
constexpr uint32_t kStopText = 0x76, kDeleteText = 0x78, kNobodyText = 0x88, kAloneText = 0x9c;

}  // namespace

Game::Game(const std::filesystem::path& game_dir, const std::filesystem::path& saves) : assets_(game_dir), machine_(assets_.exe), store_(saves, game_dir)
{
    if (!saves.empty()) controls_ = Controls::load(controls_file_ = saves / "controls.cfg");
    start_logos();
}

void Game::show_black() { canvas_.fill(0, 0, Canvas::kWidth, Canvas::kHeight, 0); }

void Game::start_logo(int number)
{
    logo_number_ = number;
    logo_ = std::make_unique<Logo>(assets_, sounds_, Logo::Which(number));
}

void Game::start_title()
{
    title_ = std::make_unique<Title>(assets_, machine_, sounds_, selected_);
}

void Game::start_play() { play_ = std::make_unique<Play>(assets_, machine_, sounds_, "a0"); }

void Game::start_loaded()
{
    try {
        if (const auto original = std::exchange(original_, {}))
            play_ = Import::load(*original, assets_, machine_, sounds_);
        else
            play_ = Snapshot::load(std::exchange(loaded_, {}), assets_, machine_, sounds_);
        play_->fade_in();
        play_->hold(last_buttons_);
    } catch (const std::exception& e) {
        sounds_.stop_all();
        start_title();
        ask(e.what(), false);
    }
}

void Game::open_menu(bool saves, bool alone)
{
    leaves_followers_ = alone;
    behind_ = canvas_;
    menu_.emplace(saves, slot_, alone ? assets_.exe.resource_string(kAloneText) : "", assets_.exe.resource_string(kDeleteText));
}

void Game::ask(const std::string& text, bool asks)
{
    if (!window_open()) behind_ = canvas_;
    question_.emplace(text, asks);
}

void Game::open_controls()
{
    behind_ = canvas_;
    controls_menu_.emplace(controls_);
}

void Game::step_controls(uint32_t buttons)
{
    const ControlsMenu::Result r = controls_menu_->step(input_, int(buttons >> kCodeShift), sounds_);
    if (r == ControlsMenu::Open) return;
    const bool changed = r == ControlsMenu::Accepted && controls_ != controls_menu_->controls();
    if (changed) controls_ = controls_menu_->controls();
    controls_menu_.reset();
    try {
        if (changed && !controls_file_.empty()) controls_.save(controls_file_);
    } catch (const std::exception& e) {
        ask(e.what(), false);
    }
}

void Game::step_window(uint32_t buttons)
{
    if (question_) {
        const Question::Answer a = question_->step(input_, sounds_);
        if (a != Question::Open) question_.reset();
        if (std::exchange(asks_to_stop_, asks_to_stop_ && a == Question::Open) && a == Question::Yes) return stop_play();
    } else if (controls_menu_) {
        step_controls(buttons);
    } else {
        try {
            const SaveMenu::Result r = menu_->step(input_, store_, sounds_);
            const int slot = menu_->slot();
            if (slot < SaveStore::kSlots) slot_ = slot;
            if (r == SaveMenu::Chosen) {
                if (play_) {
                    save_game();
                } else {
                    if (slot >= SaveStore::kSlots) {
                        original_ = read_save(store_.originals()[size_t(slot - SaveStore::kSlots)].file, assets_.root);
                        if (!original_->errors.empty()) throw FormatError("damaged saved game");
                    } else {
                        loaded_ = store_.read(slot_);
                    }
                    title_->load();
                }
            }
            if (r != SaveMenu::Open) menu_.reset();
        } catch (const std::exception& e) {
            original_.reset();
            ask(e.what(), false);
        }
    }
    canvas_ = behind_;
    if (window_open()) {
        assets_.palette.clear_offsets();
        if (menu_) menu_->draw(canvas_, assets_, store_);
        if (controls_menu_) controls_menu_->draw(canvas_, assets_, code_name_);
        if (question_) question_->draw(canvas_, assets_);
    } else if (play_) {
        play_->hold(buttons);
    }
}

// If it cannot be written, the game goes on as if the player had not tried.
void Game::save_game()
{
    const Bytes before = Snapshot::save(*play_);
    play_->count_save(leaves_followers_);
    try {
        store_.write(slot_, menu_->name(), Snapshot::save(*play_));
    } catch (...) {
        play_ = Snapshot::load(before, assets_, machine_, sounds_);
        throw;
    }
}

void Game::stop_play()
{
    menu_.reset();
    play_.reset();
    sounds_.stop_all();
    show_black();
    wait(1, &Game::start_logos);
}

// A pause with a black screen (0x451209).
void Game::wait(int seconds, void (Game::*next)())
{
    wait_ticks_ = seconds * kTicksPerSecond;
    after_wait_ = next;
}

// The original lets loops such as engines go on under its windows. Here they
// pause during a game, on purpose.
void Game::tick(uint32_t buttons)
{
    if (finished_) return;
    step(buttons);
    const bool pause = play_ && window_open();
    if (pause != std::exchange(loops_paused_, pause)) sounds_.pause_loops(pause);
}

// Follows 0x451399: logos, title, game, and round again.
void Game::step(uint32_t buttons)
{
    ++ticks_;
    last_buttons_ = buttons;
    input_.update(buttons);

    if (wait_ticks_ > 0) {
        show_black();
        if (--wait_ticks_ == 0) (this->*after_wait_)();
        return;
    }
    if (window_open()) return step_window(buttons);
    if (logo_) {  // 0x4540c2
        const bool running = logo_->step(canvas_);
        if (running && !input_.confirm) {
            machine_.present();
            return;
        }
        logo_.reset();
        show_black();
        if (running || logo_number_ + 1 == Logo::Count) {  // any button skips all logos
            sounds_.stop_all();
            start_title();
        } else {
            start_logo(logo_number_ + 1);
        }
        return;
    }
    if (play_) {
        if (input_.stop) {
            asks_to_stop_ = true;
            return ask(assets_.exe.resource_string(kStopText), true);
        }
        if (input_.save && !play_->trades()) {  // the menu follows by itself then
            if (play_->followers()) return open_menu(true, true);
            return ask(assets_.exe.resource_string(kNobodyText), false);
        }
        if (input_.controls) return open_controls();
        play_->step(canvas_, buttons);
        if (play_->over(input_.confirm)) return stop_play();
        machine_.present();
        if (play_->take_save_request()) open_menu(true, false);
        return;
    }
    const Title::Result result = title_->step(canvas_, input_, sounds_);
    if (result == Title::Running) {
        machine_.present();
        return;
    }
    if (result == Title::AskControls) return open_controls();
    if (result == Title::AskLoad) return open_menu(false, false);
    selected_ = title_->selected();
    title_.reset();
    show_black();
    if (result == Title::Exit) {
        finished_ = true;
    } else {
        wait(result == Title::DemoEnded ? 2 : 1, result == Title::NewGame ? &Game::start_play : result == Title::Continue ? &Game::start_loaded : &Game::start_logos);
    }
}

uint64_t Game::state_checksum() const
{
    Hash h;
    h.add(ticks_);
    h.add(last_buttons_);
    h.add(machine_.frame);
    h.add(machine_.random_index);
    for (size_t i = 0; i < 64; ++i) h.add(uint32_t(machine_.step(i)));
    h.add(uint32_t(input_.ticks_held()));
    h.add(uint32_t(wait_ticks_));
    h.add(uint32_t(selected_ << 8 | finished_));
    if (window_open()) h.add(uint32_t(slot_ << 3 | (controls_menu_ ? 4 : 0) | (question_ ? 2 : 0) | (menu_ ? 1 : 0)));
    if (logo_) h.add(uint32_t(logo_number_)), h.add(logo_->state());
    if (title_)
        for (uint32_t v : title_->state()) h.add(v);
    if (play_) {
        const Actor& p = play_->player();
        for (int v : {p.body.x, p.body.y, p.fall_speed, p.fraction_x, p.fraction_y, int(p.state), int(p.right), p.anim.index}) h.add(uint32_t(v));
        h.add(p.result);
        h.add(uint32_t(p.health));
        h.add(uint32_t(play_->enemy_state()));
        h.add(p.frame);
    }
    return h.value;
}

uint64_t Game::picture_checksum() const
{
    Hash h;
    for (uint8_t p : canvas_.pixels) h.byte(p);
    for (Color c : palette()) h.byte(c.r), h.byte(c.g), h.byte(c.b);
    return h.value;
}

}  // namespace hdk
