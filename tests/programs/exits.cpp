// exits GAME: goes through every exit of every level.
#include "common.h"
using namespace hdk;
int main(int, char** v)
{
    Assets as(v[1]);
    Machine m(as.exe);
    SoundQueue q;
    Canvas cv;
    int ok = 0, noarr = 0;
    std::map<std::string, int> fail;
    for (auto& e : std::filesystem::directory_iterator(std::string(v[1]) + "/System")) {
        std::string n = e.path().stem().string(), x = e.path().extension().string();
        if (x != ".hdk" && x != ".HDK") continue;
        for (char& k : n) k = char(tolower(k));
        std::unique_ptr<Play> p;
        try {
            p.reset(new Play(as, m, q, "a0"));
            if (n != "a0") p->enter(n);
        } catch (std::exception& e) {
            ++fail["start " + std::string(e.what())];
            continue;
        }
        std::vector<const Object*> ex;
        Play::Place* home = p->here_;
        std::function<void(const Object&)> f = [&](const Object& o) {
            if (o.cls == "CExit" || o.cls == "CExitFlg") ex.push_back(&o);
            for (auto& k : o.children) f(k);
        };
        f(home->scene.level().exits);
        f(home->scene.level().gimk);
        for (auto* o : ex) try {
                p->here_ = home;
                p->player_.body.x = -9999;
                p->go_through(*o);
                if (p->player_.body.x < 0) ++noarr;
                p->pause_ = 0;
                p->trade_.reset();
                p->step(cv, 0);
                p->step(cv, 0);
                q.take();
                ++ok;
            } catch (std::exception& e) {
                ++fail[n + " " + o->text.at("target") + ": " + e.what()];
            }
    }
    printf("exits ok %d, arrival missing %d\n", ok, noarr);
    for (auto& [k, n] : fail) printf("  %s x%d\n", k.c_str(), n);
    return ok && !noarr && fail.empty() ? 0 : 1;
}
