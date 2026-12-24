// The screen between two worlds: what the player has done so far, and the followers
// being sold one after the other (0x4570b6).
#pragma once
#include "game/panel.h"
#include "game/progress.h"

namespace hdk {

class Trade {
public:
    struct Entry {
        uint32_t portrait = 0, name = 0;  // tiles
        int value = 0;
        uint32_t medal = 0;
        int medals = 0;
    };
    static Entry entry(const Exe& exe, uint32_t actor, int medals);  // 0x457a00

    Trade(std::vector<Entry> sold, int world) : sold_(std::move(sold)), world_(world) {}
    void step();  // 0x45723e
    bool done() const { return done_; }  // a button ends it now
    int total() const { return total_; }
    void draw(Canvas& canvas, const Assets& assets, const Machine& machine, const Progress& progress) const;

private:
    static constexpr size_t kRows = 7;
    std::vector<Entry> sold_;
    int world_;
    size_t shown_ = 0;
    int ticks_ = 25, total_ = 0;
    bool last_ = false, done_ = false;
};

}  // namespace hdk
