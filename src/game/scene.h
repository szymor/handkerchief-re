// Draws a level in the state it has when it is first entered.
// Characters are drawn by the caller, between the items and the front layer.
#pragma once
#include <array>
#include <set>

#include "formats/level.h"
#include "game/canvas.h"
#include "game/actor.h"
#include "game/machine.h"
#include "game/rock.h"

namespace hdk {

// Sprite sheets, their rectangle tables and the shared palette.
class Assets {
public:
    explicit Assets(const std::filesystem::path& game_dir);
    void load_sky(int number);  // 0-4; 4 is the special sky of world J
    void load_hud();            // puts the HUD sheet back after load_title
    void load_title();          // puts the title logo in place of the HUD sheet
    void load_logo(const std::string& name);  // puts a start-up logo in place of the sky

    // Draws a tile without looking at its animation bits (0x408c75).
    void draw_tile(Canvas& canvas, uint32_t id, int x, int y) const;
    Rect16 tile_rect(uint32_t id) const;

    std::filesystem::path root;
    Exe exe;
    std::array<Bitmap, 11> sheets;
    std::array<std::vector<Rect16>, 11> rects;
    Bitmap sky;
    std::vector<Rect16> sky_rects;
    Palette palette;

private:
    void set_colors(Bitmap& sheet, size_t first);
};

enum Layer : unsigned { kSky = 1, kVista = 2, kStage = 4, kGimk = 8, kExit = 16, kItem = 32, kFront = 64, kAllLayers = 127 };

// Values of the global switches that change the scenery (0, 1 or 2).
struct Conditions {
    int time = 0, weather = 0, rain = 0, wind = 0, wind_dir = 0;
};

// The values a level starts with in single-player (0x440da9, 0x440e9e).
Conditions start_conditions(const Level& level);

class Scene {
public:
    Scene(Assets& assets, Machine& machine, Level level);

    // Draws the part of the level whose top left corner is at x, y into the
    // canvas's drawing area. Call it once per shown frame: it moves the sky.
    void draw(Canvas& canvas, int x, int y, unsigned layers = kAllLayers);
    // Draws a character's or object's frame at level position x, y while the
    // camera is at camera_x, camera_y.
    void draw_sprite(Canvas& canvas, int camera_x, int camera_y, uint32_t frame, uint32_t base, int x, int y);
    void update();  // once per tick
    void update_ground();  // part of update(): ground that a switch removes or brings (0x42c015)
    void step_weather();  // part of update(): changes wind and rain as time passes (0x4407a4)
    void set_conditions(const Conditions& c);

    int width() const { return int(level_.rock.width) * 4; }
    int height() const { return int(level_.rock.height) * 4; }
    int sky_number() const;
    void set_sky_x(int x) { sky_x_ = x; }  // for comparisons with the original
    const Level& level() const { return level_; }
    // Weather and switches stay as they were in the level the player came from.
    void continue_from(const Scene& from);
    void set_switch(const std::string& name, int value) { switches_[name] = value; }
    // The first exit, sign or placed item there that a player may use (0x42a226).
    // `switched`: the player pressed the switch key.
    const Object* usable(const Rect& who, bool switched, bool right);
    // Something with a word above it that can be read or used: CMapKey.
    struct Sign {
        std::string label;       // shown while the player stands there
        uint8_t label_color = 0;
        Rect rect;
        uint32_t message = 0;    // text in HDKWIN.exe; 0: none
        int balloon_x = 0, balloon_y = 0;
        uint32_t balloon_tiles = 0;
        bool hidden = false;     // by its switch
    };
    std::optional<Sign> sign(const Object& o);
    // A machine that sells things (0x487160 list).
    struct Vending {
        enum Kind { Goods = 0, Lottery = 1, Switch = 2, Glucose = 3 };
        int kind = 0, price = 0;
        uint32_t item = 0;       // definition; 0: works a switch
        std::string label;
        uint8_t label_color = 0;
        Rect rect;
    };
    std::optional<Vending> vending(const Object& o);
    struct Sale {  // what one is doing
        int lit = 0;      // +0x58: ticks until it hands over
        int sold = 0;     // +0x5a: how many
        int shown = 0;    // +0x5c: the label shows for the first 99 ticks
        bool near = false;  // the player stands there
    };
    std::map<const Object*, Sale>& sales() { return sales_; }  // of all machines in the level
    void take(const Object& item) { taken_.insert(&item); }
    uint32_t item_definition(const Object& item);  // 0 if unknown
    Rock& rock() { return rock_; }
    const Machine& machine() const { return machine_; }
    const Conditions& conditions() const { return conditions_; }
    bool condition(uint32_t flags, const std::string& name) const;  // 0x42970e
    std::optional<Pond> pond_at(const Rect& r);  // 0x41c877
    Shower shower() const;
    // Names in the level that have no entry in HDKWIN.exe.
    const std::vector<std::string>& problems() const { return problems_; }

private:
    struct View {
        Canvas& canvas;
        int x, y;
    };
    struct Look {  // what an object shows
        bool visible = true;
        uint32_t base = 0;
        const Frame* frame = nullptr;
    };
    void prepare(const Object& o);
    void step_sky();
    void draw_tree(const View& v, const Object& o);
    void draw_children(const View& v, const Object& o);
    void draw_frame(const View& v, const Frame& frame, uint32_t base, int x, int y);
    void draw_pole(const View& v, const Object& o);
    void draw_pond(const View& v, const Object& o);
    void draw_sky(Canvas& canvas, int level_y);
    Look look(const Object& o);
    int pond_depth(const Object& o) const;
    void fill_rock(const Object& o);
    const Frame& frame_at(uint32_t va);
    uint32_t definition(const Object& o, uint32_t table);
    int switch_value(const std::string& name) const;
    std::optional<int> height_value(const std::string& name) const;

    Assets& assets_;
    Machine& machine_;
    Level level_;
    Rock rock_;
    Conditions conditions_;
    std::map<uint32_t, Frame> frames_;
    std::vector<std::string> problems_;
    std::set<const Object*> taken_;
    std::map<const Object*, Sale> sales_;
    std::map<std::string, int> switches_;
    std::vector<std::pair<const Object*, bool>> ground_;  // CEarthRock, and whether it is there
    int rain_left_ = 0, rain_phase_ = 0, wind_left_ = 750, wind_phase_ = 0;  // +0xd0
    int sky_x_ = 0, sky_speed_ = 0, sky_fraction_ = 0;
};

}  // namespace hdk
