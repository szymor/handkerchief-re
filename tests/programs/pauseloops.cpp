// pauseloops: opens the stop question and the controls window during play; loops must fall silent, then go on.
#include "common.h"
using namespace hdk;
static int wrong = 0;
static void check(bool ok, const char* what)
{
    printf("%s %s\n", ok ? "ok   " : "WRONG", what);
    wrong += !ok;
}
int main()
{
    const std::string dir = game_dir();
    Game g(dir);
    Mixer m(dir, sound_list(g.exe()));
    long loud = 0;
    const auto tick = [&](uint32_t b) {
        g.tick(b);
        const auto e = g.take_sounds();
        m.prepare(e), m.apply(e);
        int16_t out[1764 * 2];
        m.mix(out, 1764);
        loud = 0;
        for (int16_t s : out) loud += std::abs(int(s));
    };
    const auto loops = [&] { return std::count_if(m.voices_.begin(), m.voices_.end(), [](auto& v) { return v.loop; }); };
    const auto held = [&] { return std::count_if(m.voices_.begin(), m.voices_.end(), [](auto& v) { return v.paused; }); };
    g.logo_.reset(), g.wait_ticks_ = 0, g.sounds_.stop_all(), g.start_play();
    for (int i = 0; i < 100; ++i) tick(0);
    check(loops() > 0 && !held() && loud > 0, "loops play during the game");
    for (int round = 0; round < 2; ++round) {
        if (round == 0)
            g.ask("stop?", false);
        else
            g.open_controls();
        tick(0);
        const auto n = loops();
        check(g.window_open() && n > 0 && held() == n, round ? "controls: loops held" : "question: loops held");
        std::vector<double> at;
        for (auto& v : m.voices_)
            if (v.loop) at.push_back(v.position);
        for (int i = 0; i < 150; ++i) tick(0);
        check(loud == 0, "silence under it");
        std::vector<double> now;
        for (auto& v : m.voices_)
            if (v.loop) now.push_back(v.position);
        check(at == now, "same place");
        g.question_.reset(), g.controls_menu_.reset();
        tick(0);
        check(loops() == n && !held() && loud > 0, "loops go on");
    }
    g.ask("stop?", true), g.asks_to_stop_ = true;
    tick(0);
    g.question_.reset(), g.stop_play();
    tick(0);
    check(!held() && !g.loops_paused_, "nothing held after stopping the game");
    for (int i = 0; i < 1500 && !(g.title_ && loops()); ++i) tick(i % 20 == 0 ? 0xffff & ~0u : 0);
    if (!g.title_) g.logo_.reset(), g.start_title(), tick(0);
    g.open_controls();
    for (int i = 0; i < 5; ++i) tick(0);
    check(loops() > 0 && !held() && loud > 0, "title music goes on under a window");
    printf("wrong %d\n", wrong);
}
