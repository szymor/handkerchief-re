// keyscreen OUT: the controls window with held keys as the platform gives them: from the title and in play, choose, swap, refuse, cancel,
// reset, keep.
#include "common.h"
using namespace hdk;
static int wrong = 0;
static void check(bool ok, const char* what)
{
    printf("%s %s\n", ok ? "ok   " : "WRONG", what);
    wrong += !ok;
}
struct Run {
    Game g;
    explicit Run(const std::string& d) : g(game_dir(), d) {}
    void tick(std::set<int> held, int fresh = 0)
    {
        g.tick(g.controls().buttons(held, g.in_menu()) | (g.wants_code() ? uint32_t(fresh) << kCodeShift : 0));
    }
    void key(int c, int hold = 1)
    {
        tick({c}, c);
        while (--hold > 0) tick({c});
        tick({});
        tick({});
    }
    void to_title()
    {
        for (int i = 0; i < 400 && !g.title_; ++i) key(40);
        for (int i = 0; i < 40; ++i) tick({});
    }
    void ppm(const std::string& f)
    {
        std::ofstream o(f, std::ios::binary);
        o << "P6 640 480 255\n";
        const auto t = g.assets_.palette.shown();
        for (uint8_t p : g.canvas_.pixels) o.put(char(t[p].r)).put(char(t[p].g)).put(char(t[p].b));
    }
};
enum { Up = 82, Down = 81, Left = 80, Right = 79, Enter = 40, Esc = 41, W = 26, X = 27, Z = 29, F1 = 58, F3 = 60, Pad = 256 };
int main(int, char** v)
{
    const std::string out = v[1], dir = out + "/keys";
    std::filesystem::create_directories(dir);
    std::filesystem::remove(dir + "/controls.cfg");
    {
        Run r(dir);
        r.to_title();
        r.ppm(out + "/title.ppm");
        r.key(Down);
        r.key(Down);
        r.ppm(out + "/title2.ppm");
        r.key(Enter);
        check(r.g.controls_menu_.has_value(), "title opens it");
        r.ppm(out + "/keys1.ppm");
        r.key(Enter);
        check(r.g.wants_code(), "waits");
        r.ppm(out + "/keys2.ppm");
        r.key(F1);
        check(r.g.wants_code(), "F1 refused");
        r.key(Pad + 3);
        check(r.g.wants_code(), "pad button refused in the keyboard column");
        r.key(W, 5);
        check(!r.g.wants_code() && r.g.controls_menu_->controls().keys[0] == W, "W moves up");
        for (int i = 0; i < 5; ++i) r.key(Down);
        r.key(Enter);
        r.key(Z, 4);
        {
            auto& c = r.g.controls_menu_->controls();
            check(c.keys[5] == Z && c.keys[4] == X, "taken key changes places");
            check(!r.g.wants_code() && r.g.controls_menu_, "held new key does not press on");
        }
        r.key(Right);
        r.key(Enter);
        r.key(Pad + 4);
        check(!r.g.wants_code() && r.g.controls_menu_, "Back leaves it");
        r.key(Enter);
        r.key(kPadExtra + 5);
        check(r.g.controls_menu_->controls().pad[5] == kPadExtra + 5, "right trigger shoots");
        for (int i = 0; i < 4; ++i) r.key(Down);
        r.key(Enter);
        check(!r.g.controls_menu_->controls().up_jumps, "option off");
        r.ppm(out + "/keys3.ppm");
        check(r.g.controls() == Controls(), "nothing applies yet");
        r.key(Down);
        r.key(Down);
        r.key(Enter);
        check(!r.g.window_open() && r.g.controls().keys[0] == W && std::filesystem::exists(dir + "/controls.cfg"), "OK keeps and writes");
        const auto kept = r.g.controls();
        Run again(dir);
        check(again.g.controls() == kept, "read again");
        r.key(Up);
        r.key(Up);
        check(r.g.title_->menu_.selected() == 0, "arrows still work in the menu");
        r.key(Enter);
        for (int i = 0; i < 60; ++i) r.tick({});
        check(bool(r.g.play_), "new game");
        if (!r.g.play_) return 1;
        r.g.play_->pause_ = 0;
        for (int i = 0; i < 1200; ++i) r.tick({});
        auto& p = r.g.play_->player_;
        printf("     at %d,%d result %x hp %x pause %d paused %d dead %d tick %d buttons %x\n", p.body.x, p.body.y, p.result, p.health,
               r.g.play_->pause_, r.g.play_->paused_, r.g.play_->dead_ticks_, r.g.play_->tick_, r.g.controls().buttons({4}, r.g.in_menu()));
        r.ppm(out + "/play.ppm");
        int y = p.body.y, low = y;
        const auto lowest = [&](std::set<int> k) {
            low = y = p.body.y;
            r.tick(k);
            for (int i = 0; i < 12; ++i) r.tick(k), low = std::min(low, p.body.y);
            for (int i = 0; i < 40; ++i) r.tick({});
            return y - low;
        };
        check(lowest({W}) == 0, "up does not jump");
        check(lowest({Up}) == 0, "the old key does nothing");
        check(lowest({4}) > 20, "A jumps");
        const int t = r.g.play_->tick_;
        r.key(F3);
        check(r.g.controls_menu_ && r.g.play_->tick_ <= t + 1, "F3 opens it in play");
        const int t2 = r.g.play_->tick_;
        for (int i = 0; i < 20; ++i) r.tick({});
        check(r.g.play_->tick_ == t2, "time stands still");
        r.ppm(out + "/keys4.ppm");
        for (int i = 0; i < 3; ++i) r.key(Up);
        check(r.g.controls_menu_->row_ == 9, "wraps");
        r.key(Enter);
        r.key(Down);
        r.key(Enter);
        r.key(Esc);
        check(!r.g.window_open() && r.g.controls() == kept, "Escape drops the changes");
        r.key(F3);
        r.key(Up);
        r.key(Left);
        r.key(Enter);
        check(r.g.controls_menu_->controls() == Controls(), "Reset");
        r.key(Right);
        r.key(Enter);
        check(r.g.controls() == Controls(), "OK after Reset");
        check(lowest({Up}) > 20, "up jumps again");
        r.tick({Down});
        r.tick({});
        for (int i = 0; i < 5; ++i) r.tick({});
        check(p.result & 0x20000000, "down crouches");
        r.tick({Down});
        r.tick({});
        r.g.controls_.down_crouches = false;
        for (int i = 0; i < 10; ++i) r.tick({});
        r.tick({Down});
        for (int i = 0; i < 5; ++i) r.tick({});
        check(!(p.result & 0x20000000), "or not");
        r.tick({22});
        for (int i = 0; i < 5; ++i) r.tick({});
        check(p.result & 0x20000000, "S still does");
    }
    {
        std::ofstream f(dir + "/controls.cfg");
        f << "key shoot 9999\nkey up -5\npad jump 1\nkey shoot 41\ngarbage\noption up-jumps x\n\xff\xff";
        f.close();
        Controls c = Controls::load(dir + "/controls.cfg"), d;
        std::swap(d.pad[6], d.pad[7]);
        check(c == d, "bad lines keep the defaults");
    }
    // Whatever is chosen, every action keeps a key of its own.
    {
        Controls c;
        unsigned s = 7;
        bool ok = true;
        for (int i = 0; i < 20000; ++i) {
            s = s * 1103515245 + 12345;
            c.assign(int(s >> 8) % 9, s >> 20 & 1, int(s >> 12) % 400 - 20);
            std::set<int> k(c.keys.begin(), c.keys.end()), q(c.pad.begin(), c.pad.end());
            ok &= k.size() == 9 && q.size() == 9;
        }
        check(ok, "no action is ever left without a key");
    }
    printf("wrong %d\n", wrong);
    return wrong;
}
