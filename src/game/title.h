// Start-up logos and the title screen with its menu.
#pragma once
#include "game/input.h"
#include "game/play.h"
#include "game/sound.h"

namespace hdk {

// One start-up logo: fades in, stays, fades out (0x453c7b).
class Logo {
public:
    enum Which { Xsiv, Opus, Ask, Count };
    Logo(Assets& assets, SoundQueue& sounds, Which which);
    // Draws one frame. False once the logo is finished; nothing is drawn then.
    bool step(Canvas& canvas);
    uint32_t state() const { return uint32_t(phase_ << 16 | timer_); }

private:
    bool step_plain();  // 0x453f49
    bool step_opus();   // 0x453d70: turns yellow, flashes, then fades

    Assets& assets_;
    Which which_;
    int phase_ = 0, timer_ = 0;
    int r_ = -256, g_ = -256, b_ = -256;
};

// The list of choices in its frame (0x4142aa, 0x413824, 0x4139d0).
class Menu {
public:
    explicit Menu(int selected) : selected_(selected) {}
    // Returns the choice confirmed in this frame, or -1.
    int update(const MenuInput& input, SoundQueue& sounds);
    void draw(Canvas& canvas, const Assets& assets, const Machine& machine);
    int selected() const { return selected_; }

private:
    int selected_, drawn_ = -1;
};

class Title {
public:
    // AskLoad, AskControls: the player wants to choose a saved game or keys; time stands still until then.
    enum Result { Running, DemoEnded, NewGame, Continue, Controls, Exit, AskLoad, AskControls };
    // `selected` is the entry that was chosen last time.
    Title(Assets& assets, Machine& machine, SoundQueue& sounds, int selected);
    Result step(Canvas& canvas, const MenuInput& input, SoundQueue& sounds);
    void load() { chosen_ = Continue - NewGame; }  // one was chosen
    int selected() const { return menu_.selected(); }
    std::array<uint32_t, 6> state() const;

private:
    bool step_scene(Canvas& canvas, SoundQueue& sounds);  // 0x455d87

    Assets& assets_;
    Machine& machine_;
    Play play_;
    Menu menu_;
    uint32_t music_;
    int chosen_ = -1;
    Result result_ = Running;
    int fade_ = 1, level_ = -256;  // direction and palette offset
};

}  // namespace hdk
