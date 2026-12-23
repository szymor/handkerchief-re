// A running level: the player, the camera and the scenery.
//
// Still missing (docs/porting-plan.md, milestone 4): the opening scene, the
// other enemies, weapon changes and followers, harm from rain.
#pragma once
#include <list>
#include <map>
#include <memory>

#include "game/control.h"
#include "game/hud.h"
#include "game/item.h"
#include "game/scene.h"
#include "game/shot.h"
#include "game/sound.h"

namespace hdk {

class Play {
public:
    Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level);

    void step(Canvas& canvas, uint32_t buttons);  // one tick
    const Actor& player() const { return player_; }
    // The game ends some time after the player's death, sooner with a button.
    bool over(bool button) const { return dead_ticks_ > (button ? 25 : 250); }
    int money() const { return money_; }
    const std::string& level() const { return here_->scene.level().name; }
    const Conditions& conditions() const { return here_->scene.conditions(); }
    size_t items() const { return items_.size(); }
    int enemy_state() const;  // for checksums
    size_t enemies() const { return here_->enemies.size(); }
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
        bool follows = false;  // the player (CFlashPos)
    };
    struct Place {  // a level, kept as it was left
        Scene scene;
        std::list<Enemy> enemies;
    };

    Place& load(const std::string& level);
    void announce();
    void enter(const std::string& level);
    const Rock* use();
    void go_through(const Object& exit);
    void take(ItemDef item, int amount);
    void update_items();
    void draw(Canvas& canvas);
    void tint();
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

    Assets& assets_;
    Machine& machine_;
    SoundQueue& sounds_;
    std::map<std::string, std::unique_ptr<Place>> places_;
    Place* here_;
    Motions motions_;
    Armoury armoury_;
    Actor player_;
    KeyControl keys_;
    Hud hud_;
    Weapon item_flight_;
    std::vector<Item> items_;
    std::vector<Shot> shots_[2];  // the enemies', the player's
    std::vector<Blast> blasts_[2];
    std::vector<Effect> effects_;
    uint32_t tick_ = 0;
    int dead_ticks_ = 0;
    uint32_t held_ = 0;
    int camera_x_ = 0, camera_y_ = 0;
    int money_ = 1000;
    int shield_ = 0;       // ticks
    bool master_ = false;  // has the first Master item
    std::array<int, 10> progress_{};  // by world: parts of the day already announced
    int pause_ = 0, banner_ = 0;      // ticks before the level starts, and of its announcement
    int jingle_ = -1, music_ = -1;    // sounds waiting for the above
    uint32_t music_handle_ = 0;
    int fade_ = 0;                    // from black
    int invert_ = 0, solarize_ = 0;   // ticks of coloured sky after some items
};

}  // namespace hdk
