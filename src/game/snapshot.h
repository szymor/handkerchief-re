// A running game as bytes, and back. Nothing from the original's files is in it:
// levels, definitions and weapons are named and read again when it is loaded.
#pragma once
#include "game/play.h"

namespace hdk {

struct Snapshot {
    // The sounds of the level stop, as they will be silent after loading too; they
    // start again by themselves.
    static Bytes save(Play& play);
    // Throws FormatError if the bytes are no such game.
    static std::unique_ptr<Play> load(const Bytes& data, Assets& assets, Machine& machine, SoundQueue& sounds);

private:
    template <typename A> static void whole(A& a, Play& p);
    template <typename A> static void place(A& a, Play::Place& p);
    template <typename A> static void scene(A& a, Scene& s);
    template <typename A> static void soldiers(A& a, Play::Soldiers& all, Play::Place& at);
    template <typename A> static void soldier(A& a, Play::Soldier& s, Play::Place& at);
    template <typename A> static void crew(A& a, int& aboard, const std::optional<Actor>& rider, const Play::Soldiers& row);
    template <typename A> static void gaps(A& a, int& n);
    template <typename A> static void links(A& a, Play& p);
    template <typename A> static void fields(A& a, Switches::Switch& s);
    template <typename A> static void fields(A& a, Play::Effect& e);
    template <typename A> static void fields(A& a, Play::Mark& m);
    template <typename A> static void fields(A& a, Play::Caption& c);
    template <typename A> static void fields(A& a, PostControl& c);
    template <typename A> static void fields(A& a, RainLayer& r);
    template <typename A> static void fields(A& a, Machine& m);
    template <typename A> static void fields(A& a, Shot& s);
    friend class SaveWriter;
    friend class SaveReader;
};

}  // namespace hdk
