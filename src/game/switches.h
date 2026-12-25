// The named switches of the game (CFListSolo, CFListStage). Each is 0, 1 or 2. Some
// also stand for a height that slides to the place that belongs to its value;
// moving ground and water follow those.
#pragma once
#include <map>
#include <optional>
#include <string>

#include "formats/level.h"

namespace hdk {

class Switches {
public:
    explicit Switches(const Level& level);  // 0x43ffd8, 0x44cb0c, 0x4415d0

    int value(const std::string& name) const;  // 0 if there is no such switch
    // Where water or ground with that name is; nothing if there is no such height.
    std::optional<int> height(const std::string& name) const;
    void set(const std::string& name, int value);
    void set_all(const std::string& start, int value);  // every one whose name starts so
    // What a button does (0x429318). 0 to 2 set that value, 3 and 4 step up and
    // down, 5 turns 0 to 2 and back. True if that changed something.
    bool operate(const std::string& name, int how);
    // One tick. The heights for rain follow it at once, those for wind when it turns.
    void update(int rain, int wind, int wind_dir, bool wind_turned);
    void find_places(const Level& level);
    // Takes over what lasts from level to level (0x44d023).
    void continue_from(const Switches& from);
    void settle();  // the level's own heights are at their ends when it is entered again (0x4418ca)

private:
    friend struct Snapshot;
    friend struct Import;
    enum Kind { Plain, Rain, Wind, WindDirection, Key, Clear, Stage };
    struct Switch {
        Kind kind;
        bool moves = false;
        int plain = 0;             // the value, unless it moves
        int now = 0, target = 0;   // +4, +0xc
        int fraction = 0;          // +0x10
        int levels[3] = {};        // +0x18, for each value
        int place = 0;             // +0x24: added to the height
        int shown = 0;             // +0x28

        int value() const { return !moves ? plain : target == levels[0] ? 0 : target == levels[2] ? 2 : 1; }  // 0x444eb2
        void set(int v);
        void jump();
        void step();
    };
    void add_height(const std::string& name, Kind kind, int start, int low, int mid, int high);
    std::map<std::string, Switch> all_;
};

}  // namespace hdk
