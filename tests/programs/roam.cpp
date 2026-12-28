// roam PART PARTS TICKS: plays every level with random keys, moves the player next to random enemies and machines,
// and makes random enemies change sides or die. Meant for the sanitizers; also checks the squads' bookkeeping.
#include "common.h"
using namespace hdk;
int main(int, char** v)
{
    const int part = atoi(v[1]), parts = atoi(v[2]), ticks = atoi(v[3]);
    Assets as(game_dir());
    std::vector<std::string> names;
    for (auto& e : std::filesystem::directory_iterator(game_dir() + "/System")) {
        const std::string x = e.path().extension().string();
        if (x == ".hdk" || x == ".HDK") names.push_back(e.path().stem().string());
    }
    std::sort(names.begin(), names.end());
    int turns = 0, squads = 0, heirs = 0, sold = 0, bad = 0, levels = 0;
    for (size_t n = 0; n < names.size(); ++n) {
        if (int(n) % parts != part) continue;
        ++levels;
        std::mt19937 r{unsigned(n)};
        Machine m(as.exe);
        SoundQueue q;
        Play p(as, m, q, "a0");
        if (names[n] != "a0") p.enter(names[n]);
        Canvas cv;
        p.pause_ = 0;
        p.trade_.reset();
        uint32_t keys = 0;
        for (int t = 0; t < ticks; ++t) {
            if (!(r() % 6)) keys = r() & 0x3ff & r();
            p.money_ = 5000;
            p.player_.health = p.player_.max_health;
            auto& all = p.here_->enemies;
            for (auto& e : all) squads += !e.followers.empty();
            if (t % 40 == 0 && !all.empty()) {
                auto e = std::next(all.begin(), r() % all.size());
                p.player_.body.x = e->actor.body.x + int(r() % 200) - 100;
                p.player_.body.y = e->actor.body.y;
            } else if (t % 40 == 20 && !p.here_->scene.sales().empty()) {
                auto s = std::next(p.here_->scene.sales().begin(), r() % p.here_->scene.sales().size());
                p.player_.body.x = s->first->x, p.player_.body.y = s->first->y - 1;
                keys = kSwitch;
            }
            if (t % 5 == 0 && !all.empty()) {
                auto e = std::next(all.begin(), r() % all.size());
                Actor* a = &e->actor;
                if (!e->followers.empty() && r() % 2) a = &std::next(e->followers.begin(), r() % e->followers.size())->actor;
                if (!e->rider && !(a->def().traits & 0x40000000u)) {
                    if (r() % 3)
                        a->hit |= r() % 4 ? 0x100 : 0x200, ++turns, heirs += a == &e->actor && !e->followers.empty();
                    else if (r() % 4 == 0)
                        a->health = 0;
                }
            }
            p.step(cv, keys);
            q.take();
            for (auto& [o, s] : p.here_->scene.sales()) sold += s.lit == 11;
            for (auto& e : p.here_->enemies) {
                const Actor* last = e.followers.empty() ? nullptr : &e.followers.back().actor;
                bad += (e.rider ? *e.rider : e.actor).bearer != last;  // the vehicle itself carries nobody's hits
                for (auto& f : e.followers) bad += !f.followers.empty() || f.actor.bearer != (&f.actor == last ? nullptr : last);
            }
        }
    }
    printf("part %d: %d levels, squad ticks %d, turned %d, led squads turned %d, sales %d, wrong %d\n", part, levels, squads, turns, heirs,
           sold, bad);
}
