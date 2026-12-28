// A running level: the player, the camera and the scenery.
//
// Also plays the title screen: a squad that finds its own way through a level.
#pragma once
#include <array>
#include <list>
#include <map>
#include <memory>
#include <set>

#include "game/control.h"
#include "game/farce.h"
#include "game/hud.h"
#include "game/item.h"
#include "game/progress.h"
#include "game/rain.h"
#include "game/scene.h"
#include "game/shot.h"
#include "game/sound.h"
#include "game/trade.h"

namespace hdk {

class Play {
public:
    Play(Assets& assets, Machine& machine, SoundQueue& sounds, const std::string& level, bool demo = false);

    void step(Canvas& canvas, uint32_t buttons);  // one tick
    void step_demo(Canvas& canvas);
    void silence();  // stops the long sounds of everyone in the level
    const Actor& player() const { return player_; }
    // The game ends some time after the player's death, sooner with a button.
    // Or once everybody's name was shown, with a button.
    bool over(bool button) const { return dead_ticks_ > (button ? 25 : 250) || (ending_ == Copyright && button); }
    int money() const { return money_; }
    // The player has paid at a save box or sold the followers, and may save now.
    bool take_save_request() { return std::exchange(wants_to_save_, false); }
    const std::string& level() const { return here_->scene.level().name; }
    const Conditions& conditions() const { return here_->scene.conditions(); }
    size_t items() const { return items_.size(); }
    int enemy_state() const;  // for checksums
    size_t enemies() const { return here_->enemies.size(); }
    size_t followers() const { return squad_.size(); }
    bool trades() const { return bool(trade_); }
    void count_save(bool alone);  // before the game is saved; `alone`: the followers are left behind
    void fade_in() { fade_ = 0x100; }  // from black
    void hold(uint32_t buttons) { held_ = buttons; }  // pressed outside the game; no action begins with them
    size_t shots() const { return shots_[0].size() + shots_[1].size(); }
    int camera_x() const { return camera_x_; }  // the level position at the top left of the picture
    int camera_y() const { return camera_y_; }

private:
    friend struct Snapshot;
    friend struct Import;
    friend class SaveWriter;
    friend class SaveReader;
    // What a mark in the level knows about those it has placed (CCastMK +0x84). All
    // that is kept of the living when the player leaves: the mark places them anew.
    struct Mark {
        bool placed = false;
        bool spent = false;       // the leader is gone for good
        bool on_foot = false;     // the vehicle is
        bool scenery = false;     // kept as it is
        bool looked = false;      // since the player came: see Play::spawn
        int followers = 0;        // left
    };

    // An enemy, a soldier who changes sides or one of the player's followers.
    struct Soldier {
        int id;
        Actor actor;
        PostControl control;    // of an enemy
        int ammo = 0, ammo_max = 0;  // +0x118, +0x11c; only counted for followers
        int ticks = 0;          // until a waiting one is an enemy again; how long a ghost has followed
        std::string speech = {};  // of a ghost or key man: what it says once it has joined
        int speech_wait = 0;    // +0x11c: only the first in the row speaks
        uint32_t speech_tiles = 0;
        std::optional<Actor> rider = {};  // +0x114: of a vehicle
        int role = 0;           // in a scene: bits 24-27 of the mark's flags
        std::list<Soldier> followers = {};  // of an enemy, in the order they walk
        int shielded = 0, runners = 0;  // +0x124, +0x128: of a boss's vehicle
        bool sent = false;      // a small soldier: goes off alone now (+0x118)
        const Object* key_hole = nullptr;  // where a key man goes
        Mark* mark = nullptr;   // of an enemy that leads others or is alone
        int medals = 0;         // +0x124: a follower with five becomes a stronger one
        int aboard = 0;         // how many followers, from the first, sit in the vehicle; the others walk behind it
        int gaps_after = 0;     // of an enemy: see Place::gaps
    };
    using Soldiers = std::list<Soldier>;
    struct Effect {  // CFlash 0x415da2, CFlSMOKE, CFlSKY
        int x, y;
        Animation anim;
        uint32_t frame;
        bool rises = false;
        int ticks = 0;  // 0: gone after one round
        int fraction_x = 0, fraction_y = 0, vx = 0, vy = -0x10000;
        int follows = -1;     // id of a character (CFlashPos)
        bool behind = false;  // the characters
        bool bubble = false;  // rises to the surface (CFlBubble)
        bool butterfly = false;  // 0x44c244
        std::string text = {};  // a speech balloon (CSpBalSMOKE 0x447c2b)
        uint32_t tiles = 0;   // its picture
        int columns = 0, rows = 0;
        bool price = false;   // `text` is a number that goes up (CFlMovSTR)
        Rect balloon() const { return {x - (columns + 2) * 8, y - rows * 16 - 51, x + (columns + 2) * 8, y}; }
    };
    struct Place {  // a level, kept as it was left
        Scene scene;
        Soldiers enemies;
        Soldiers waiting;              // turned, but not yet in the player's squad
        int& gaps_before(Soldiers::iterator e) { return e == enemies.begin() ? gaps : std::prev(e)->gaps_after; }
        int slot(Soldiers::const_iterator e) const;
        void vacate(Soldiers::iterator e);  // it is about to leave the list, but not its slot
        void drop(Soldiers::iterator e);  // its slot goes too
        std::list<Actor> bodies[2];    // the enemies', the player's; newest first
        std::map<const Object*, Mark, LevelOrder> marks;
        std::list<Actor> vehicles;        // empty ones, newest first
        std::list<Actor> wrecks;          // newest first
        std::list<Actor> props;           // scenery that falls and rests on the ground
        std::vector<Farce> farces;  // one of them at most has a script
        const Object* money_box = nullptr;  // CMapKey of kind 4, in J0_A
        // An enemy without followers that turns leaves an empty slot in the original's
        // list (0x412a48), which is never filled. These are the ones before the first enemy.
        int gaps = 0;
    };

    struct View {  // where the picture is on the screen, and where the player can walk without moving it
        int top, height;
        Rect free;
    };
    static constexpr View kGameView{32, 320, {270, 168, 370, 256}};   // HUD bars are above and below (0x40efa7)
    static constexpr View kTitleView{0, 480, {300, 246, 400, 338}};  // 0x4565aa

    Place& load(const std::string& level);
    void start_demo();
    uint32_t demo_actions();
    void tick(uint32_t input);
    void press(Actor& enemy, Actor* target);  // hurts whom it touches
    void hush(Actor& a);
    void bury(Actor&& who, int side);
    void lay_down(Actor&& who, int side);  // 0x4254d2: `who` may still have to die
    void quiet(Actor& a);
    void quiet_scene();
    void sound_weather();
    void quiet_weather();
    void finish_tick(Actor& a, const Rect& stood, int row);
    void tread(Actor& a, int row);
    uint32_t play_plain(int id, bool loop = false) { return silent() ? 0 : sounds_.play(id, loop); }  // 0x426855: without a place
    void start_loop(uint32_t& handle, int id, const Body& at, int volume, int pitch);
    void announce();
    void show_progress(Switches& switches, int world) const;  // 0x44d16b
    void count_billboard();
    void beat_world();
    void count(Progress::Count what, int by = 1) { progress_.counts[size_t(what)] += by; }
    void count_hit(const Weapon& w, int list, uint32_t effect);
    void promote(Soldier& s);
    void draw_signs(Canvas& canvas);
    void start_trade();
    void step_trade(Canvas& canvas, bool button);
    void play_music(int id);
    std::vector<Farce> load_farces(const Level& level) const;
    void start_stage();
    void update_farce(Farce& f);
    void draw_farce(Canvas& canvas);
    void draw_farce(Canvas& canvas, Farce& f);
    bool strike_farce(Shot& s, int list);
    bool strike_farce(Farce& f, Shot& s, int list);
    void destroy(Farce& f);
    void tell(Farce& f);
    void speak(const Actor& who, uint32_t text, int sound, bool long_one = false, uint32_t tiles = 0x8131, bool in_front = false);
    bool strike_thing(Shot& s, int list);
    bool strike_trap(Trap& t, const Shot& s, int list);
    bool strike_carrier(Carrier& c, const Shot& s, int list);
    bool strike_billboard(Billboard& b, const Shot& s, int list);
    void update_carrier(Carrier& c);
    void run_carrier(Carrier& c, int x, int y);
    void wreck_bang(int x, int y, int from_x, int from_y);
    void smoulder(int x, int y);
    Actor runner(int x, int y, bool right);
    void tend_runner(Actor& a);
    void update_sent();
    void supply(Soldier& s, bool first);
    int world() const;
    void end_at_thing(const Shot& s, int list);
    void update_traps();
    void update_trap(Trap& t);
    void hit_trap(Trap& t, const Shot& s, int list);
    void fire(Trap& t);
    void blow_up(const Trap& t, bool anywhere);
    void throw_fragment(uint32_t weapon, int x, int y, bool wet, int longer);
    void work(const Object& o);
    void update_ground();
    void splash_drops();
    void draw_person(Canvas& canvas, const Actor& a);
    enum Role : int { Player = -1, Extra = 0, Boss = 1, Second = 2, Bomber = 3, Pilot = 4 };
    uint32_t direct_robbery(Farce& f, Actor& who, Role role);
    uint32_t direct_meeting(Farce& f, Actor& who, Role role);
    uint32_t direct_cage(Farce& f, Actor& who, Role role);
    Farce* running_scene();
    uint32_t direct(Actor& who, Role role, uint32_t action);
    bool scene_runs() const { return std::any_of(here_->farces.begin(), here_->farces.end(), [](const Farce& f) { return f.running(); }); }
    void puff(uint32_t sequence, int x, int y);
    enum Shaking : int { Quaking, Rumbling };
    void shake(int ticks, Shaking kind);
    void update_shake();
    void apply_shake();
    void enter(const std::string& level);
    const Rock* use();
    void go_through(const Object& exit);
    void take(const ItemDef& item, int amount);
    void update_items();
    void buy(const Object& machine);
    void update_covers();
    void update_vending(const Object& machine, Scene::Sale& sale);
    void draw(Canvas& canvas);
    void draw_player(Canvas& canvas);
    void draw_label(Canvas& canvas, const std::string& text, uint8_t color, const Rect& over);
    int weapon_kind() const;
    void tint();
    void follow();
    void spawn();
    void muster(Soldier& leader);
    void equip(Actor& a);
    static int reach_of(uint32_t def);
    void step_out(Soldiers::iterator vehicle);
    void board(Soldiers::iterator who);
    void update_vehicles();
    void update_wrecks();
    void update_props();
    void rest(Actor& prop);
    void stand(const Actor& prop, bool there);  // 0x41ca5c: in the grid
    int push(Actor& by, int dx, bool chain = false);
    Actor::Push pusher(Actor& by) { return [this, &by](int dx) { return push(by, dx); }; }
    void man(Soldier& s);
    static bool leaves(Actor& a);
    static void brake(Actor& a, bool manned);
    static Soldiers::iterator outside(Soldiers& row, int aboard) { return std::next(row.begin(), aboard); }
    static void climb_out(const Actor& vehicle, Actor& rider, Soldiers& crew, int aboard);
    void park(Actor&& vehicle, Actor& rider, Soldiers& crew, int aboard);
    void settle(Actor& who);
    bool climb_in(Actor& who, const Actor& vehicle);
    const Soldier* first_ally() const;
    std::list<Actor>::iterator vehicle_at(const Actor& who);
    Actor take_vehicle(Actor& who);
    void abandon(Actor& a);
    void wreck(Actor&& a, int list);
    void tend_boss(Soldier& s);
    bool beat(const Actor& boss);
    Hud::Goal goal() const;
    void ride(uint32_t input);
    void throw_piece(int x, int y, int list = -1);
    void drive(Actor& a);
    void after_move(Actor& a);
    void splash(const Actor& a);
    void smoke(const Actor& a, int mask, uint32_t look, uint32_t wet_look, int vy);
    void blow_up(const Actor& a, int pieces, int list, uint32_t blast = 0);  // `list`: as for shots, or -1
    void draw_prop(Canvas& canvas, const Actor& a, int place);
    void draw_vehicle(Canvas& canvas, const Actor& a, bool manned, int place);
    Squad squad();  // who of the player's side can be hit
    const Actor* find_friend(int id) const;
    void join(Soldiers& from, Soldiers::iterator who, bool turned);
    void pick_up();
    void swap();
    void arm();
    void charge(const Actor& a);
    Soldiers::iterator turn(Soldiers::iterator leader, Soldiers::iterator who);
    Actor* first_enemy(const Rect& r, Soldiers::iterator& leader, Soldiers::iterator& who);
    void update_followers(Soldiers::iterator leader, const Actor* first_step);
    void shout(const Actor& who, PostControl& control, int x, int y);
    void update_waiting();
    void update_bodies(int side);
    void update_squad();
    void update_player(uint32_t input);
    void drop_shield();
    void update_effects();
    void say(int x, int y, const std::string& text, uint32_t tiles, int ticks, int vx, int vy);
    void draw_balloon(Canvas& canvas, const Effect& e);
    void stand_at(const Object* sign);
    void use_key(const Object& o, const Scene::Sign& s);
    void turn_key(const Object& o);
    void pay(int cost, int x, int y, int top);
    void show_price(int amount, int x, int top);
    void update_boxes();
    bool strike_money_box(const Shot& s, int list);
    void update_money_box();
    void transform(int state);
    void butterfly(int x, int y);
    void end_game();
    void draw_ending(Canvas& canvas);
    bool draw_credits(Canvas& canvas, uint32_t table, int& y) const;
    void leave_tail(const Shot& s);
    void bounce(const Shot& s);
    void smoke_out(const Shot& s);
    void finish(const Shot& s, int list, Shot::End end);
    // List 0 is the enemies', 1 the player's and -1 what belongs to nobody and hurts everybody.
    void update_shots(int list);
    std::vector<Shot>& shots_of(int list) { return list < 0 ? debris_ : shots_[list]; }
    std::vector<Blast>& blasts_of(int list) { return list < 0 ? loose_blasts_ : blasts_[list]; }
    void update_blasts(int list);
    void burn(const Blast& b, bool enemies, bool friends);
    void burst(const Shot& s, int list, int x, int y);
    void update_enemies();
    bool welcome(const Actor& a) const;  // a volunteer who touches the player
    void fire(Actor& who, int list, int owner);
    void launch(Actor& who, const std::vector<Launch>& volley, const Weapon& weapon, int list, int owner);
    void flash(uint32_t sequence, int x, int y);
    void die(Actor& who);  // leaves things behind; the body is up to the caller
    // A sound from a place in the level, as the player hears it (0x426a11).
    void sound_at(int id, int x, int y, int volume = 0, int pitch = 0x1000);
    struct Heard {
        int volume = 0, pan = 0, pitch = 0x1000;
    };
    // Neither the title's world has sounds, nor one in which the player has died (0x42683a).
    bool silent() const { return demo_ || world_silent_; }
    Heard hear(int x, int y, int volume, int pitch) const;
    int any_pitch() { return (machine_.random() & 3) * 0x155 + 0x1000; }
    Wind wind() const;

    static constexpr int kPlayerId = 0;

    const bool demo_;
    const View view_;
    Assets& assets_;
    Machine& machine_;
    SoundQueue& sounds_;
    std::map<std::string, std::unique_ptr<Place>> places_;
    Place* here_;
    Motions motions_;
    Armoury armoury_;
    Actor player_;  // or the vehicle the player is in
    std::optional<Actor> rider_;  // the player, while inside one
    Soldiers squad_;  // followers, in the order they walk; the first lends its weapon
    int aboard_ = 0;  // how many of them, from the first, sit in the player's vehicle; the others walk behind it
    Soldiers sent_;  // small soldiers on their way to the enemy, key men to a key hole
    int next_id_ = kPlayerId + 1;
    int followers_before_ = 0;
    const Object* sign_ = nullptr;  // which the player stands at
    int sign_ticks_ = 0;  // its label shows for the first 99
    bool sign_read_ = false;
    bool wants_to_save_ = false;
    bool paused_ = false;
    int paused_frames_ = 0;
    bool swapped_ = false;  // +0x104
    int place_ = 0;         // of the character being updated in its list; varies the sound of its weapon
    int name_ticks_ = 0;    // +0x12c: shows the weapon's name
    uint32_t charge_handle_ = 0, shield_loop_ = 0;
    struct WeatherLoop {
        uint32_t handle = 0;
        int id = 0;
    } rain_loop_, wind_loop_, water_loop_;
    std::array<int, 5> weather_fading_{};  // ticks until the only copy of 0x55 to 0x59 is free again
    bool world_silent_ = false;            // the player has died and the music has stopped (0x4267ea)
    KeyControl keys_;
    Hud hud_;
    Weapon item_flight_;
    Weapon medal_flight_;  // the same, but it lies longer
    RainLayer rain_front_, rain_back_;
    std::vector<Item> items_;
    std::vector<Shot> shots_[2];  // the enemies', the player's
    std::vector<Blast> blasts_[2];
    std::vector<Blast> loose_blasts_;  // of traps; they hurt everybody
    std::vector<Effect> effects_;
    std::vector<Shot> debris_;
    uint32_t tick_ = 0;
    int dead_ticks_ = 0;
    uint32_t held_ = 0;
    int camera_x_ = 0, camera_y_ = 0;
    std::optional<std::pair<int, int>> glide_to_;  // the camera goes there slowly
    std::optional<std::pair<int, int>> look_at_;  // the camera shows this place in this tick
    int shake_ticks_ = 0, shake_x_ = 0, shake_y_ = 0;
    Shaking shake_ = Quaking;
    uint32_t shake_handle_ = 0;
    // Signs in the middle of the picture; the upper one blinks. It can be a text.
    struct Caption {
        uint32_t lower = 0, upper = 0;
        std::string text = {};
        uint32_t font = 0;
        int ticks = 0;
    } caption_;
    int money_ = 1000;
    int shield_ = 0;       // ticks
    bool master_ = false;  // has the first Master item
    int transformation_ = 0;  // +0x138, at the money box: 1 cannot move, 2 is a butterfly
    int box_ticks_ = 0;       // +0x64: until the money box is done with the player; -1: it is
    int box_money_ = 0;       // +0x68: what it was given
    enum Ending : int { None, Waiting, Credits, Copyright } ending_ = None;  // +0xa4, +0xa8
    int ending_ticks_ = 0;    // +0xac
    Progress progress_;
    int pause_ = 0;                   // ticks before the level starts
    Hud::Banner banner_;              // its announcement
    std::optional<Trade> trade_;      // the screen that comes before it
    int jingle_ = -1, music_ = -1;    // sounds waiting for the above
    uint32_t music_handle_ = 0;
    int music_id_ = -1;
    int fade_ = 0;                    // from black
    int glare_ = 0;                   // when a boss is beaten; below 0: starts now
    int invert_ = 0, solarize_ = 0;   // ticks of coloured sky after some items
};

}  // namespace hdk
