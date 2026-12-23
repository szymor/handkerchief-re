// A running level: the player, the camera and the scenery.
//
// Still missing (docs/porting-plan.md, milestone 4): the opening scene, the
// other enemies, harm from rain, items, HUD, level exits, music.
#pragma once
#include <list>

#include "game/control.h"
#include "game/scene.h"
#include "game/shot.h"
#include "game/sound.h"

namespace hdk {

class Play {
public:
    Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level);

    void step(Canvas& canvas, uint32_t buttons);  // one tick
    const Actor& player() const { return player_; }
    bool over() const { return dead_ticks_ > kDeadTicks; }  // the player died a while ago
    int enemy_state() const;  // for checksums
    size_t enemies() const { return enemies_.size(); }
    size_t shots() const { return shots_[0].size() + shots_[1].size(); }
    int camera_x() const { return camera_x_; }  // the level position at the top left of the picture
    int camera_y() const { return camera_y_; }

private:
    struct Enemy {
        int id;
        Actor actor;
        PostControl control;
    };
    struct Effect {  // CFlash 0x415da2, CFlSMOKE, CFlSKY
        int x, y;
        Animation anim;
        uint32_t frame;
        bool rises = false;
        int ticks = 0;  // 0: gone after one round
        int fraction_x = 0, fraction_y = 0, vx = 0;
    };

    void follow();
    void spawn();
    void update_effects();
    void update_shots(int list);
    void update_blasts(int list);
    void burst(const Shot& s, int list, int x, int y);
    void update_enemies();
    void fire(const Actor& who, int list, int owner);
    void launch(const Actor& who, const Launch& from, const Weapon& weapon, int list, int owner);
    void flash(uint32_t sequence, int x, int y);
    void die(const Actor& who);
    // A sound from a place in the level, as the player hears it (0x426a11).
    void sound_at(int id, int x, int y, int volume = 0, int pitch = 0x1000);
    int any_pitch() { return (machine_.random() & 3) * 0x155 + 0x1000; }
    Wind wind() const;

    // The picture's place on the screen; HUD bars are above and below (0x40efa7).
    static constexpr int kTop = 32, kViewHeight = 320;

    // Not from the original: what follows the player's death is not ported.
    static constexpr int kDeadTicks = 50;

    Machine& machine_;
    SoundQueue& sounds_;
    Scene scene_;
    Motions motions_;
    Armoury armoury_;
    Actor player_;
    KeyControl keys_;
    std::list<Enemy> enemies_;
    std::vector<Shot> shots_[2];  // the enemies', the player's
    std::vector<Blast> blasts_[2];
    std::vector<Effect> effects_;
    uint32_t tick_ = 0;
    int dead_ticks_ = 0;
    uint32_t held_ = 0;
    int camera_x_ = 0, camera_y_ = 0;
};

}  // namespace hdk
