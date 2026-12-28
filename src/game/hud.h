// The bars above and below the picture (0x454261) and the level announcement.
#pragma once
#include "game/actor.h"
#include "game/scene.h"

namespace hdk {

// A weapon as the player sees it (table 0x487f58).
struct WeaponLabel {
    std::string name;
    uint8_t color = 0;
    uint32_t icon = 0;
};
WeaponLabel weapon_label(const Exe& exe, int kind);

class Hud {
public:
    explicit Hud(const Assets& assets) : assets_(assets) {}

    // The screen in the corner reacts to what happens (message 7, 0x435b9c).
    enum Mood { Calm = 0, Struck = 1, Disturbed = 2, Lost = 3, Changed = 5 };
    void react(Mood mood);
    struct Row {  // the player, then the followers
        const Actor* who = nullptr;
        int ammo = 0, ammo_max = 0;
        int arms = 0;  // the kind of weapon, from 1
        bool heals = false;  // `ammo` is what a supplier has left
        int medals = 0;
        bool novice = false;  // the player without a Master
        bool gone = false;    // the player has turned into a butterfly
        const Actor* aboard = nullptr;  // the first one inside the player's vehicle
    };
    // What the screen says there is to do: an enemy to beat, nothing, or nothing any more.
    enum class Goal { Fight, None, Done };
    void draw(Canvas& canvas, const Machine& machine, const std::vector<Row>& rows, int weapon, bool strong, int money, int world, Goal goal, bool off = false);  // `off`: during a scene

    // Three signs one above the other, for a while (0x435e7d).
    struct Banner {
        uint32_t above = 0, middle = 0, below = 0;
        bool blinks = false;  // the middle one
        int ticks = 0, dy = 0;
    };
    void draw_banner(Canvas& canvas, const Machine& machine, const Banner& banner) const;
    static Banner announcement(int world, int part);
    static Banner beaten(int world);
    static Banner cleared();
    static uint32_t emblem(int world), world_sign(int world), place_sign(int world);  // above, middle, below

private:
    struct Bar {  // blinks for a while where it just grew
        int shown = 0, ticks = 0;
    };
    struct Bars {
        const Actor* who = nullptr;
        uint32_t kind = 0;  // a vehicle, a stronger soldier or neither: another one is somebody else
        Bar health, ammo;
    };
    void draw_row(Canvas& canvas, const Machine& machine, const Row& row, Bars& bars, int place, bool alone);
    void draw_bar(Canvas& canvas, const Machine& machine, Bar& bar, int x, int y, int full, int now, int height, int color, int empty, int blink);
    void draw_weapon(Canvas& canvas, uint32_t icon, bool strong);
    void draw_screen(Canvas& canvas, const Machine& machine, int money, int world, Goal goal, bool off);

    const Assets& assets_;
    Bars bars_[6];
    uint32_t icon_ = 0;
    int slide_ = 8;                                    // the weapon icon slides in
    int mood_ticks_ = 0, noise_ticks_ = 12;
    Mood mood_ = Calm;
    uint32_t emblem_ = 0;
};

}  // namespace hdk
