// Goes on with a game that the original has saved (User/UserNN.HDK). Only for
// comparing with the original; the game itself does not offer it.
#pragma once
#include "formats/save.h"
#include "game/play.h"

namespace hdk {

struct Import {
    // Throws FormatError if something in it is not understood.
    static std::unique_ptr<Play> load(const SavedGame& saved, Assets& assets, Machine& machine, SoundQueue& sounds);

private:
    Import(Play& play, const SavedGame& saved) : p_(play), saved_(saved) {}
    void whole();
    void switches(Switches& to, const SavedLevel& from);
    void weather();
    void state(Play::Place& at, const Object& o, const SavedState& s);
    void level(const std::string& name, const SavedLevel& from);
    Actor actor(const SavedObject& o) const;
    void animation(const SavedObject& o, Animation& to) const;
    void add(std::list<Actor>& to, const std::vector<SavedObject>& from) const;
    PostControl control(const SavedObject* c, const Object* mark) const;
    Play::Soldier soldier(const SavedObject& o);
    Play::Soldier squad(const SavedObject& o);  // a leader with its followers, and what they are in
    void player(const SavedObject& o);
    void enemy(const SavedObject& o);
    void sent(const SavedObject& o);
    Shot shot(const SavedObject& o) const;
    void item(const SavedObject& o);
    void effect(const SavedObject& o, bool behind, int list);
    const Weapon* blast(const SavedObject& o) const;

    Play& p_;
    const SavedGame& saved_;
    std::map<uint32_t, int> leaders_;  // which one a mark has placed
};

}  // namespace hdk
