// Draws a level in the state it has when it is first entered.
// Characters are drawn by the caller, between the items and the front layer.
#pragma once
#include <algorithm>
#include <array>
#include <set>
#include <utility>

#include "formats/level.h"
#include "game/canvas.h"
#include "game/carrier.h"
#include "game/actor.h"
#include "game/machine.h"
#include "game/rock.h"
#include "game/switches.h"
#include "game/trap.h"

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
    // The most similar colour that is always there, on the title screen too.
    uint8_t nearest(Color c) const;

    std::filesystem::path root;
    Exe exe;
    std::array<Bitmap, 11> sheets;
    std::array<std::vector<Rect16>, 11> rects;
    Bitmap sky;
    std::vector<Rect16> sky_rects;
    Palette palette;
    Bitmap metal;  // plain part of the HUD, for windows; it fits the present palette

private:
    void set_colors(Bitmap& sheet, size_t first);
    void color_metal();
    std::vector<Color> metal_colors_;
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
    void update_ground();  // part of update(): ground that a switch removes, brings or moves
    void step_weather();  // part of update(): changes wind and rain as time passes (0x4407a4)
    bool rain_turned() const { return rain_turned_; }  // in this tick, and so its sound starts anew
    bool wind_turned() const { return wind_turned_; }
    void set_conditions(const Conditions& c);
    void end_night() { conditions_.time = 0; }  // the boss of the world is beaten; the sky changes with the next level

    int width() const { return int(level_.rock.width) * 4; }
    int height() const { return int(level_.rock.height) * 4; }
    int sky_number() const;
    void set_sky_x(int x) { sky_x_ = x; }  // for comparisons with the original
    const Level& level() const { return level_; }
    // The player comes from there: weather and some switches stay as they were.
    // Gives whether the weather was chosen anew, which ends its sounds at once.
    bool continue_from(const Scene& from);
    Switches& switches() { return switches_; }
    // Water (CPond), which may rise and sink.
    struct Pool {
        const Object* object;
        int depth = 0;       // +0x68, in units of 4 pixels; 0: dry but for what is always there
        int depth_before = 0;
        int moving = 0;      // +0x6c: ticks until its sound ends
        uint32_t flow = 0, splash = 0;  // +0x70, +0x74: sounds
    };
    std::vector<Pool>& pools() { return pools_; }
    Rect pool_rect(const Object& o) const;
    std::optional<Pond> pond(const Object& o);
    std::optional<int> water_line(const Object& o) const { return switches_.height(o.text.at("switch")); }
    bool lift_shook() { return std::exchange(lift_shook_, false); }  // one that shakes the picture moved
    std::vector<Trap>& traps() { return traps_; }  // in the order they act
    std::vector<Carrier>& carriers() { return carriers_; }  // `order` tells how both and the machines mix
    std::vector<Billboard>& billboards() { return billboards_; }
    struct Count {
        int left = 0, all = 0;
    };
    Count count_billboards() const;  // those that count, see Billboard::kCounts
    bool billboards_gone() const { return !count_billboards().left; }
    bool had_billboards() const { return std::any_of(billboards_.begin(), billboards_.end(), [](const Billboard& b) { return b.flags & Billboard::kCounts; }); }
    // The trap, carrier or billboard a shot there hits (0x4493fe, 0x412d29).
    const Object* target_at(const Rect& r, bool* vending = nullptr);  // `vending`: a machine stood in the way
    const Trap* trap(const Object& o) const;
    // Of an object's direct children that are traps, all are destroyed (0x42a389).
    bool stripped(const Object& o) const;
    void block(const Trap& t, bool there);  // 0x449bbb: a solid one in the grid
    void block(const Carrier& c, bool there);  // 0x44c1d3
    // The first exit, sign or placed item there that a player may use (0x42a226).
    // `switched`: the player pressed the switch key. `driving`: is inside a vehicle.
    const Object* usable(const Rect& who, bool switched, bool right, bool driving);
    // Something with a word above it that can be read or used: CMapKey.
    struct Sign {
        enum Kind { KeyHole = 0, SaveBox = 1, Lamp = 3, MoneyBox = 4, Board = 5 };
        int kind = Board, cost = 0;
        std::string label;       // shown while the player stands there
        uint8_t label_color = 0;
        Rect rect;
        uint32_t message = 0;    // text in HDKWIN.exe; 0: none
        int balloon_x = 0, balloon_y = 0;
        uint32_t balloon_tiles = 0;
        bool hidden = false;     // by its switch
    };
    std::optional<Sign> sign(const Object& o);
    bool open(const Object& exit) const;  // a CExitFlg
    std::vector<const Object*> turned_doors();  // that opened or closed since the last call
    std::map<const Object*, int, LevelOrder>& busy() { return busy_; }  // +0x64: ticks until a save box opens; not 0: used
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
        int order = 0;      // among the traps and carriers
    };
    std::map<const Object*, Sale, LevelOrder>& sales() { return sales_; }  // of all machines in the level
    // Scenery that hides the inside of a tunnel or house, and shows it while somebody is in there.
    struct Cover {
        Rect box;      // of its picture
        int open = 0;  // +0x50: ticks it stays open once everybody has left
        bool shut = true;
    };
    std::map<const Object*, Cover, LevelOrder>& covers() { return covers_; }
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
    friend struct Snapshot;
    friend struct Import;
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
    Rect picture_rect(uint32_t frame, int x, int y);
    Rect picture_rect(const Frame& frame, int x, int y);
    void draw_frame(const View& v, const Frame& frame, uint32_t base, int x, int y);
    void draw_pole(const View& v, const Object& o);
    void draw_pond(const View& v, const Object& o);
    void draw_sky(Canvas& canvas, int level_y);
    Look look(const Object& o);
    template <typename Things>
    static auto* of(Things& all, const Object& o)  // the one that belongs to the object, or null
    {
        for (auto& t : all)
            if (t.object == &o) return &t;
        return static_cast<decltype(&all[0])>(nullptr);
    }
    int pond_depth(const Object& o) const;
    int lift_y(const Object& o) const { return switches_.height(o.text.at("switch")).value_or(0) & ~3; }  // 0x42c51b
    void settle();
    void fill_rock(const Object& o);
    void fill_pool(const Object& o, int depth, bool there);
    const Frame& frame_at(uint32_t va);
    uint32_t definition(const Object& o, uint32_t table);
    int switch_value(const std::string& name) const;

    Assets& assets_;
    Machine& machine_;
    Level level_;
    Rock rock_;
    Conditions conditions_;
    std::map<uint32_t, Frame> frames_;
    std::vector<std::string> problems_;
    std::set<const Object*, LevelOrder> taken_;
    std::map<const Object*, Sale, LevelOrder> sales_;
    std::map<const Object*, int, LevelOrder> busy_;
    std::map<const Object*, Cover, LevelOrder> covers_;
    Switches switches_;
    std::vector<std::pair<const Object*, bool>> ground_;  // CEarthRock, and whether it is there
    std::vector<std::pair<const Object*, int>> lifts_;    // CEarthFluct, and where it was put into the grid
    std::vector<Pool> pools_;
    std::vector<Trap> traps_;
    std::vector<Carrier> carriers_;
    std::vector<Billboard> billboards_;
    bool lift_shook_ = false;
    std::map<const Object*, bool, LevelOrder> doors_;  // CExitFlg with a picture; whether it was open
    int sky_ = 0;           // the picture that was loaded
    int weather_left_ = 7;  // +0xa8: levels to enter until the weather changes
    bool rain_turned_ = false, wind_turned_ = false;
    int rain_left_ = 0, rain_phase_ = 0, wind_left_ = 750, wind_phase_ = 0;  // +0xd0
    int sky_x_ = 0, sky_speed_ = 0, sky_fraction_ = 0;
};

}  // namespace hdk
