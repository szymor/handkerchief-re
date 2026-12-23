// The bars above and below the picture (0x454261) and the level announcement.
#pragma once
#include "game/actor.h"
#include "game/scene.h"

namespace hdk {

class Hud {
public:
    explicit Hud(const Assets& assets) : assets_(assets) {}

    // The screen in the corner reacts to what happens (message 7, 0x435b9c).
    enum Mood { Calm = 0, Struck = 1, Changed = 5 };
    void react(Mood mood);
    void draw(Canvas& canvas, const Machine& machine, const Actor& player, int money, int world);

    // What 0x45525d and 0x435ef4 show before a level starts.
    void draw_announcement(Canvas& canvas, const Machine& machine, int world, int part) const;

private:
    void draw_health(Canvas& canvas, int x, int y, const Actor& player);
    void draw_weapon(Canvas& canvas);
    void draw_screen(Canvas& canvas, const Machine& machine, int money, int world);

    const Assets& assets_;
    int max_shown_ = 0, risen_ = 0, risen_ticks_ = 0;  // health bar that just grew
    int slide_ = 8;                                    // the weapon icon slides in
    int mood_ticks_ = 0, noise_ticks_ = 12;
    Mood mood_ = Calm;
};

}  // namespace hdk
