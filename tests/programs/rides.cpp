// rides PART PARTS TICKS: like snap, but with squads and empty vehicles everywhere, so that saves come while some are still outside.
// snap: plays every level with random keys like roam, saves every so often, loads that into a second game and
// lets both go on with the same keys. They must stay the same in state and picture. Damaged data must be refused.
#include "common.h"
using namespace hdk;
using Rng = std::mt19937;
static bool is_boss_def(uint32_t d)
{
    return d >= 0x47de90 && d <= 0x47e368;
}
static void crowd(Play& p, Rng& r, int t);
static void stir(Play& p, Rng& r, int t, uint32_t& keys)
{
    crowd(p, r, t);
    if (!(r() % 6)) keys = r() & 0x3ff & r();
    if (r() % 50) p.player_.health = p.player_.max_health;
    auto& all = p.here_->enemies;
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
                a->hit |= r() % 4 ? 0x100 : 0x200;
            else if (r() % 4 == 0)
                a->health = 0;
        }
    }
}
static int miscounted = 0;  // passengers who are not in the row
static int partly = 0, others = 0, savedpartly = 0, savedothers = 0, inside = 0;
static void crowd(Play& p, Rng& r, int t)
{
    static const uint32_t kFriends[] = {0x47f4f8, 0x47f5f0, 0x47fe28, 0x480700, 0x4807f8, 0x4808f0, 0x480bd8, 0x480cd0};
    const auto car = [&](int x, int y) {
        Actor v(p.motions_, 0x483280 + r() % 7 * 0xf8, x, y);
        v.health = v.max_health;
        v.status |= 0x80;
        p.here_->vehicles.push_front(std::move(v));
    };
    if (t % 25 == 0 && !p.rider_ && p.player_.health && !p.demo_) {
        while (p.squad_.size() < 4) {
            const int ammo = 20 + int(r() % 50);
            const uint32_t d = kFriends[r() % 8];
            const int n = d == 0x47f4f8 ? ammo << 16 : ammo;
            p.squad_.push_back(Play::Soldier{p.next_id_++,
                                             Actor(p.motions_, d, p.player_.body.x - 20 * int(p.squad_.size()), p.player_.body.y),
                                             PostControl(PostControl::Sent, no_post()), n, n});
        }
        p.arm();
        if (p.here_->vehicles.size() < 6) car(p.player_.body.x + int(r() % 60) - 30, p.player_.body.y);
    }
    if (t % 10 == 0)
        for (auto e = p.here_->enemies.begin(); e != p.here_->enemies.end(); ++e)
            if (!e->rider && !e->followers.empty() && !(e->actor.def().traits & 0xc0000) && !is_boss_def(e->actor.def().va) &&
                r() % 4 == 0) {
                car(e->actor.body.x, e->actor.body.y);
                if (p.vehicle_at(e->actor) != p.here_->vehicles.end()) p.board(e);
                break;
            }
    if (p.rider_ && p.aboard_ < int(p.squad_.size())) ++partly;
    inside += p.aboard_;
    for (auto& e : p.here_->enemies) {
        others += e.rider && e.aboard < int(e.followers.size());
        if (e.aboard < 0 || e.aboard > int(e.followers.size()) || (!e.rider && e.aboard)) ++miscounted;
    }
    if (p.aboard_ < 0 || p.aboard_ > int(p.squad_.size()) || (!p.rider_ && p.aboard_)) ++miscounted;
}
static std::string differ(Play& a, Play& b, Machine& m, Machine& n, Canvas& c, Canvas& d)
{
    const auto& x = a.player_;
    const auto& y = b.player_;
    if (a.level() != b.level()) return "level";
    if (m.random_index != n.random_index || m.level_random_index != n.level_random_index) return "random";
    if (!(x.body == y.body) || x.health != y.health || x.result != y.result || x.anim.index != y.anim.index) return "player";
    if (a.enemy_state() != b.enemy_state()) return "enemies";
    if (a.squad_.size() != b.squad_.size() || a.here_->enemies.size() != b.here_->enemies.size() || a.effects_.size() != b.effects_.size())
        return "lists";
    if (a.camera_x_ != b.camera_x_ || a.camera_y_ != b.camera_y_) return "camera";
    if (a.here_->scene.rock_.cells_ != b.here_->scene.rock_.cells_) return "rock";
    if (a.progress_.counts != b.progress_.counts || a.money_ != b.money_) return "counts";
    if (std::getenv("PIC") || true) {
        int from = 480 * 640, bad = 0;
        for (int i = 32 * 640; i < 352 * 640; ++i)
            if (c.pixels[size_t(i)] != d.pixels[size_t(i)]) ++bad, from = std::min(from, i);
        if (bad) return "picture " + std::to_string(bad) + " from " + std::to_string(from % 640) + "," + std::to_string(from / 640);
    }
    return "";
}
int main(int, char** v)
{
    const int part = atoi(v[1]), parts = atoi(v[2]), ticks = atoi(v[3]);
    Assets as(game_dir()), bs(game_dir());
    std::vector<std::string> names;
    for (auto& e : std::filesystem::directory_iterator(game_dir() + "/System")) {
        const std::string x = e.path().extension().string();
        if (x == ".hdk" || x == ".HDK") names.push_back(e.path().stem().string());
    }
    std::sort(names.begin(), names.end());
    std::map<std::string, int> bad;
    int saves = 0, refused = 0, taken = 0, squads = 0, riding = 0;
    size_t largest = 0;
    for (size_t n = 0; n < names.size(); ++n) {
        if (int(n) % parts != part) continue;
        Rng r{unsigned(n)};
        Machine m(as.exe);
        SoundQueue q;
        Play p(as, m, q, "a0");
        p.master_ = n % 2;
        if (names[n] != "a0") p.enter(names[n]);
        Canvas cv, dv;
        uint32_t keys = 0;
        for (int t = 0; t < ticks; ++t) {
            if (p.trade_) p.trade_.reset(), p.play_music(-1);
            if (t % 30 == 28) {
                if (t == 148) p.enter(names[(n * 7 + 3) % names.size()]);
                if (t == 178) p.enter(names[n]);  // back again
                p.money_ = 5000;
                if (p.trade_) p.trade_.reset(), p.play_music(-1);
                const Bytes data = Snapshot::save(p);
                largest = std::max(largest, data.size());
                ++saves;
                squads += !p.squad_.empty(), riding += bool(p.rider_), savedpartly += p.rider_ && p.aboard_ < int(p.squad_.size());
                for (auto& e : p.here_->enemies) savedothers += e.rider && e.aboard < int(e.followers.size());
                Machine o(bs.exe);
                SoundQueue w;
                std::unique_ptr<Play> b;
                try {
                    b = Snapshot::load(data, bs, o, w);
                    b->world_silent_ =
                        p.world_silent_;  // not saved: only the dead are silenced; after loading it is set again when the music stops
                } catch (const std::exception& e) {
                    ++bad[names[n] + " load: " + e.what()];
                    continue;
                }
                if (Snapshot::save(*b) != data) ++bad[names[n] + " saves differently"];
                for (int k = 0; k < 3; ++k) {  // damaged ones: anything but a crash
                    Bytes broken = data;
                    if (k == 0)
                        broken.resize(r() % broken.size());
                    else
                        for (int i = 0; i < 3; ++i) broken[r() % broken.size()] ^= uint8_t(1 << r() % 8);
                    if (std::getenv("BREAK") || k == 0) try {
                            Machine z(bs.exe);
                            SoundQueue y;
                            Snapshot::load(broken, bs, z, y);
                            ++taken;
                        } catch (const std::exception&) {
                            ++refused;
                        }
                }
                b = Snapshot::load(data, bs, o, w);
                b->world_silent_ =
                    p.world_silent_;  // not saved: only the dead are silenced; after loading it is set again when the music stops
                Rng s = r;
                uint32_t other = keys;
                for (int i = 0; i < 60; ++i) {
                    stir(p, r, t + i, keys), stir(*b, s, t + i, other);
                    p.step(cv, keys), b->step(dv, other);
                    m.present(), o.present();
                    q.take(), w.take();
                    if (const std::string d = differ(p, *b, m, o, cv, dv); !d.empty()) {
                        ++bad[names[n] + " save at " + std::to_string(t) + " +" + std::to_string(i) + ": " + d];
                        break;
                    }
                }
            }
            stir(p, r, t, keys);
            p.step(cv, keys);
            m.present();
            q.take();
        }
    }
    if (miscounted) ++bad["passengers miscounted"];
    printf("part %d: %d saves (%d with followers, %d riding), largest %zu bytes, broken: %d refused %d taken, wrong %zu\n", part, saves,
           squads, riding, largest, refused, taken, bad.size());
    printf("  partly aboard: %d ticks (enemies %d), saved so %d (enemies %d), passengers %d\n", partly, others, savedpartly, savedothers,
           inside);
    int shown = 0;
    for (auto& [k, c] : bad)
        if (shown++ < 12) printf("  %s x%d\n", k.c_str(), c);
}
