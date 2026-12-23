#include "game/game.h"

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

}  // namespace

Game::Game(const std::filesystem::path& game_dir) : assets_(game_dir), machine_(assets_.exe) { start_logos(); }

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

// A pause with a black screen (0x451209).
void Game::wait(int seconds, void (Game::*next)())
{
    wait_ticks_ = seconds * kTicksPerSecond;
    after_wait_ = next;
}

// Follows 0x451399: logos, title, game, and round again.
void Game::tick(uint32_t buttons)
{
    if (finished_) return;
    ++ticks_;
    last_buttons_ = buttons;
    input_.update(buttons);

    if (wait_ticks_ > 0) {
        show_black();
        if (--wait_ticks_ == 0) (this->*after_wait_)();
        return;
    }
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
    const Title::Result result = title_->step(canvas_, input_, sounds_);
    if (result == Title::Running) {
        machine_.present();
        return;
    }
    selected_ = title_->selected();
    title_.reset();
    show_black();
    if (result == Title::Exit) {
        finished_ = true;
    } else {
        // The game itself starts here from milestone 4 on. Until then a new
        // game ends at once, which leads back to the logos.
        wait(result == Title::DemoEnded ? 2 : 1, &Game::start_logos);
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
    if (logo_) h.add(uint32_t(logo_number_)), h.add(logo_->state());
    if (title_)
        for (uint32_t v : title_->state()) h.add(v);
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
