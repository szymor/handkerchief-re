// loops PART PARTS TICKS: looks for gun loops that nobody fires any more; made from roam. DOOR=1: also changes levels.
// roam PART PARTS TICKS: plays every level with random keys, moves the player next to random enemies and machines,
// and makes random enemies change sides or die. Meant for the sanitizers; also checks the squads' bookkeeping.
#include "common.h"
using namespace hdk;
static int stuck = 0, guns = 0, own = 0, forced = 0;
static void check(Play& p, SoundQueue& q, const std::string& level, int t)
{
    std::set<uint32_t> fine;
    std::map<uint32_t, uint32_t> idle;
    const auto one = [&](Actor& a) {
        for (uint32_t h : {a.suffering, a.contact, a.steps, a.engine}) fine.insert(h);
        if (a.noise && a.health && a.shoot_ticks)
            fine.insert(a.noise);
        else
            idle[a.noise] = a.def().va;
    };
    const auto all = [&](Play::Soldiers& l) {
        for (auto& s : l) {
            one(s.actor);
            if (s.rider) one(*s.rider);
            for (auto& f : s.followers) one(f.actor);
        }
    };
    one(p.player_);
    if (p.rider_) one(*p.rider_);
    all(p.squad_);
    all(p.sent_);
    auto& h = *p.here_;
    all(h.enemies);
    all(h.waiting);
    for (auto* l : {&h.vehicles, &h.wrecks, &h.props, &h.bodies[0], &h.bodies[1]})
        for (auto& a : *l) one(a);
    for (auto& c : h.scene.carriers()) fine.insert(c.noise);
    for (auto& c : h.scene.pools()) fine.insert(c.flow), fine.insert(c.splash);
    for (uint32_t x : {p.charge_handle_, p.shield_loop_, p.rain_loop_.handle, p.wind_loop_.handle, p.water_loop_.handle, p.shake_handle_,
                       p.music_handle_})
        fine.insert(x);
    static std::map<uint32_t, int> age;
    if (!t) age.clear();
    for (auto& [n, l] : q.loops_)
        if (!l.fading && !fine.count(n) && ++age[n] == 25)
            ++stuck, printf("%s tick %d: sound %x of %x plays on\n", level.c_str(), t, l.id, idle.count(n) ? idle[n] : 0);
}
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
            static const Weapon* gun;
            if (!t) gun = nullptr;
            if (!gun)
                for (auto& e : all)
                    if (e.actor.weapon && e.actor.weapon->sound_loops) gun = e.actor.weapon;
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
            const auto stop = [&](Actor& a, bool in) {
                if (!a.noise || (a.def().traits & 0x40000000u) || r() % 12) return;
                ++guns;
                if (in)
                    r() % 3 ? (void)(a.hit |= 0x200, ++forced) : (void)(a.health = 0);
                else if (r() % 3)
                    a.health = 0;
                else
                    a.hit |= 0x100;
            };
            for (auto& e : all) {
                stop(e.actor, bool(e.rider));
                for (auto& f : e.followers) stop(f.actor, false);
            }
            if (p.rider_ && p.player_.noise && r() % 8 == 0) p.player_.hit |= 0x200, ++own;
            if (t % 60 == 5 && !p.rider_ && p.player_.health) {  // into a car with a machine gun
                Actor v(p.motions_, 0x483280 + r() % 7 * 0xf8, p.player_.body.x, p.player_.body.y);
                v.health = v.max_health;
                v.status |= 0x80;
                if (p.here_->vehicles.size() < 6) p.here_->vehicles.push_front(std::move(v));
                keys = kSwitch | kUp;
            }
            if (p.rider_) {
                if (gun) p.rider_->weapon = gun, p.rider_->rounds = nullptr;
                keys |= kShoot;
            }
            if (getenv("DOOR")) {
                bool fell = false;
                for (auto& l : p.here_->bodies)
                    for (auto& a : l) fell |= a.noise != 0;
                if (fell || r() % 150 == 0) {
                    std::string to;
                    int k = 0;
                    for (auto& z : names)
                        if (z[0] == names[n][0] && z != p.here_->scene.level().name && !(r() % ++k)) to = z;
                    if (!to.empty()) p.enter(to), p.pause_ = 0, p.trade_.reset();
                }
            }
            p.step(cv, keys);
            check(p, q, names[n], t);
            q.take();
            for (auto& [o, s] : p.here_->scene.sales()) sold += s.lit == 11;
            for (auto& e : p.here_->enemies) {
                const Actor* last = e.followers.empty() ? nullptr : &e.followers.back().actor;
                bad += (e.rider ? *e.rider : e.actor).bearer != last;  // the vehicle itself carries nobody's hits
                for (auto& f : e.followers) bad += !f.followers.empty() || f.actor.bearer != (&f.actor == last ? nullptr : last);
            }
        }
    }
    printf("guns stopped %d, drivers out %d, own vehicle left %d, stuck %d\n", guns, forced, own, stuck);
    printf("part %d: %d levels, squad ticks %d, turned %d, led squads turned %d, sales %d, wrong %d\n", part, levels, squads, turns, heirs,
           sold, bad);
}
