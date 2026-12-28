// menus DIR: saves a running game through the menus into DIR, loads it from the title screen, replaces, deletes and damages it.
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
    explicit Run(const std::string& dir) : g(game_dir(), dir) {}
    void press(uint32_t b, int after = 2)
    {
        g.tick(b);
        for (int i = 0; i < after; ++i) g.tick(0);
    }
    void idle(int n)
    {
        while (n--) g.tick(0);
    }
    void ppm(const std::string& f)
    {
        std::ofstream o(f, std::ios::binary);
        o << "P6 640 480 255\n";
        const auto t = g.assets_.palette.shown();
        for (uint8_t p : g.canvas_.pixels) o.put(char(t[p].r)).put(char(t[p].g)).put(char(t[p].b));
    }
    void to_title()
    {
        for (int i = 0; i < 400 && !g.title_; ++i) press(kConfirm);
        idle(5);
    }
};
int main(int, char** v)
{
    const std::string dir = v[1], out = v[2];
    // DIR is for this test's own saves; it must be new. Nothing is ever deleted here.
    if (std::filesystem::exists(dir)) {
        fprintf(stderr, "menus: %s exists, give a new folder\n", dir.c_str());
        return 2;
    }
    Bytes kept;
    {
        Run r(dir);
        r.to_title();
        check(bool(r.g.title_), "title");
        r.press(kConfirm);
        r.idle(60);
        check(bool(r.g.play_), "new game");
        if (!r.g.play_) return 1;
        r.press(kSave);
        check(r.g.question_ && !r.g.menu_, "no men: notice");
        r.press(kConfirm);
        check(!r.g.window_open(), "notice closed");
        r.g.play_->wants_to_save_ = true;
        r.g.play_->money_ = 4321;
        r.idle(2);
        check(bool(r.g.menu_), "save box opens menu");
        const int before = r.g.play_->tick_;
        r.press(kDown);
        r.press(kDown);
        r.idle(20);
        check(r.g.play_->tick_ == before, "time stands still");
        r.ppm(out + "/save.ppm");
        r.press(kConfirm, 0);
        check(!r.g.window_open(), "saved");
        check(std::filesystem::exists(dir + "/save3.sav"), "file written");
        {
            const auto l = *r.g.store_.label(2);
            int a[6];
            char d[4];
            check(sscanf(l.c_str(), "%d/%d/%d %3s %d:%d:%d", a, a + 1, a + 2, d, a + 3, a + 4, a + 5) == 7, l.c_str());
        }
        kept = r.g.store_.read(2);
        {
            Machine m(r.g.assets_.exe);
            SoundQueue q;
            auto p = Snapshot::load(kept, r.g.assets_, m, q);
            p->hold(kConfirm);
            r.g.play_->hold(kConfirm);
            kept = Snapshot::save(*p);
        }
        check(Snapshot::save(*r.g.play_) == kept, "file holds the game");
        check(r.g.play_->progress_.counts[Progress::Saves] == 1, "save counted");
        const Bytes first = r.g.store_.read(2);
        r.g.play_->wants_to_save_ = true;
        r.idle(2);
        check(r.g.menu_ && r.g.menu_->slot() == 2, "menu again");
        r.press(kConfirm);
        r.ppm(out + "/replace.ppm");
        check(r.g.menu_ && r.g.menu_->question_, "replacing asks");
        r.press(kCancel);
        check(r.g.menu_ && !r.g.menu_->question_ && r.g.store_.read(2) == first, "no: kept");
        r.press(kConfirm);
        r.press(kConfirm);
        check(!r.g.window_open() && r.g.store_.read(2) != first && r.g.play_->progress_.counts[Progress::Saves] == 2, "yes: replaced");
        r.press(kStop);
        check(r.g.question_.has_value(), "stop asks");
        r.press(kRight);
        r.press(kConfirm);
        check(bool(r.g.play_), "no: goes on");
        r.press(kStop);
        r.press(kConfirm);
        r.idle(60);
        check(!r.g.play_, "yes: stops");
    }
    {
        Run r(dir);
        r.to_title();
        r.press(kDown);
        r.press(kConfirm);
        check(bool(r.g.menu_), "load menu");
        r.press(kConfirm);
        check(r.g.menu_ && !r.g.play_, "empty place does nothing");
        r.press(kDown);
        r.press(kDown);
        r.ppm(out + "/load.ppm");
        r.press(kCancel);
        check(!r.g.menu_ && r.g.title_, "cancelled: title goes on");
        r.idle(3);
        r.press(kConfirm);
        check(r.g.menu_ && r.g.menu_->slot() == 2, "place remembered");
        r.press(kConfirm);
        for (int i = 0; i < 200 && !r.g.play_; ++i) r.idle(1);
        check(r.g.play_ && r.g.play_->money_ == 4321, "loaded");
        for (int i = 0; i < 5; ++i) {
            r.idle(i ? 25 : 3);
            r.ppm(out + "/loaded" + std::to_string(i) + ".ppm");
        }
    }
    {
        std::string d;
        {
            std::ifstream f(dir + "/save3.sav", std::ios::binary);
            d.assign(std::istreambuf_iterator<char>(f), {});
        }
        d[d.size() / 2] ^= 4;
        {
            std::ofstream f(dir + "/save3.sav", std::ios::binary);
            f << d;
        }
        {
            std::ofstream f(dir + "/save5.sav");
            f << "junk";
        }
        Run r(dir);
        r.to_title();
        r.press(kDown);
        r.press(kConfirm);
        r.press(kDown);
        r.press(kDown);
        r.press(kConfirm);
        check(r.g.question_.has_value() && r.g.title_, "damaged file refused");
        r.ppm(out + "/damaged.ppm");
        r.press(kConfirm);
        check(!r.g.question_ && r.g.menu_, "back to the menu");
        check(r.g.store_.label(4) == "(damaged)", "junk shown as damaged");
        r.press(kRight);
        r.press(kConfirm);
        check(r.g.menu_ && r.g.menu_->question_, "delete asks");
        r.press(kConfirm);
        check(r.g.store_.label(2).has_value(), "default keeps it");
        r.press(kConfirm);
        r.press(kLeft);
        r.press(kConfirm);
        check(!r.g.store_.label(2) && !std::filesystem::exists(dir + "/save3.sav"), "deleted");
    }
    printf("wrong %d\n", wrong);
    // From C2 through the door into D0: Trade In, then the save menu, then D0; the result can be loaded.
    {
        Run r("");
        r.to_title();
        r.press(kConfirm);
        r.idle(60);
        Play& p = *r.g.play_;
        p.pause_ = 0;
        p.enter("c2");
        p.pause_ = 0;
        p.player_.body.x = 3044, p.player_.body.y = 1079;
        r.idle(5);
        r.press(kSwitch, 5);
        printf("%s %d,%d trade %d pause %d paused %d dead %d\n", p.level().c_str(), p.player_.body.x, p.player_.body.y, p.trades(),
               p.pause_, p.paused_, p.dead_ticks_);
        check(p.level() == "d0" && p.trades(), "door leads to D0 and Trade In");
        r.press(kSave);
        check(!r.g.window_open(), "no menu during Trade In");
        for (int i = 0; i < 400 && !r.g.menu_; ++i) r.press(kConfirm);
        check(r.g.menu_ && !p.trades(), "save menu follows");
        r.press(kConfirm);
        check(!r.g.window_open(), "saved");
        r.idle(200);
        check(r.g.play_ && p.pause_ == 0 && p.level() == "d0", "D0 goes on");
        r.ppm(out + "/d0.ppm");
        Machine m(r.g.assets_.exe);
        SoundQueue q;
        auto b = Snapshot::load(r.g.store_.read(0), r.g.assets_, m, q);
        check(b->level() == "d0" && !b->trades(), "and can be loaded");
    }
    // Every level must be reachable from a0, as far as doors go.
    {
        Assets as(game_dir());
        std::set<std::string> seen{"a0"};
        std::vector<std::string> todo{"a0"};
        std::map<std::string, std::string> from;
        while (!todo.empty()) {
            const std::string n = todo.back();
            todo.pop_back();
            Machine m(as.exe);
            SoundQueue q;
            Play p(as, m, q, n);
            Play::Place* home = p.here_;
            std::vector<const Object*> ex;
            const auto f = [&](const auto& self, const Object& o) -> void {
                if (o.cls == "CExit" || o.cls == "CExitFlg") ex.push_back(&o);
                for (auto& c : o.children) self(self, c);
            };
            f(f, home->scene.level().exits);
            f(f, home->scene.level().gimk);
            for (auto* o : ex) {
                p.here_ = home;
                p.go_through(*o);
                if (seen.insert(p.level()).second) todo.push_back(p.level()), from[p.level()] = n;
            }
        }
        {
            std::string no;
            for (auto& e : std::filesystem::directory_iterator(game_dir() + "/System")) {
                std::string x = e.path().extension().string(), n = e.path().stem().string();
                for (char& c : x) c = char(tolower(c));
                for (char& c : n) c = char(tolower(c));
                if (x == ".hdk" && !seen.count(n)) no += " " + n;
            }
            printf("levels reachable %zu, not:%s\n", seen.size(), no.c_str());
        }
        check(seen.count("j0_a"), "J0_A can be reached");
        std::string way;
        for (std::string n = "j0_a"; n != "a0"; n = from[n]) way = " " + n + way;
        printf("a0%s\n", way.c_str());
    }
    printf("wrong %d\n", wrong);
}
