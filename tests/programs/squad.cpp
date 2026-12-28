// squad NAME.bin FIRST: runs the whole game from the original's state at FIRST and compares squad, enemies, items, player.
#include "common.h"
#define main trace_main
#include "../../src/tools/hdktrace.cpp"
#undef main
// SHOTS="a.ppm b.ppm": finds the tick each picture of the original shows, and writes ours beside it.
struct Photo {
    std::string name;
    int w, h;
    std::vector<uint8_t> px, best;
    long low = 1L << 60;
    size_t tick = 0;
    int dx = 0, dy = 0;
};
static std::vector<Photo> photos;
static int balloons = 0;
static void look(const Canvas& c, Assets& as, size_t t)
{
    static bool once = [] {
        std::istringstream n(getenv("SHOTS") ? getenv("SHOTS") : "");
        std::string f;
        while (n >> f) {
            Photo p;
            p.name = f;
            FILE* o = fopen(f.c_str(), "rb");
            if (!o || fscanf(o, "P6 %d %d 255", &p.w, &p.h) != 2) abort();
            fgetc(o);
            p.px.resize(p.w * p.h * 3);
            if (fread(p.px.data(), 1, p.px.size(), o) != p.px.size()) abort();
            fclose(o);
            photos.push_back(p);
        }
        return true;
    }();
    (void)once;
    if (photos.empty()) return;
    auto pal = as.palette.shown();
    for (auto& p : photos) {
        auto diff = [&](int dx, int dy, int sx, int sy) {
            long n = 0;
            for (int y = 205; y < 460; y += sy)
                for (int x = 8; x < 630; x += sx) {
                    const Color k = pal[c.pixels[(y + dy) * 640 + x + dx]];
                    const uint8_t* q = &p.px[(y * p.w + x) * 3];
                    n += abs(k.r - q[0]) + abs(k.g - q[1]) + abs(k.b - q[2]) > 24;
                }
            return n;
        };
        static int ox = 0, oy = 0;
        long n;
        if (ox == 99) {
            long m = 1L << 60;
            for (int y = -6; y <= 6; ++y)
                for (int x = -6; x <= 6; ++x) {
                    n = diff(x, y, 13, 9);
                    if (n < m) m = n, p.dx = x, p.dy = y;
                }
            n = m;
        } else
            p.dx = ox, p.dy = oy, n = diff(ox, oy, 13, 9);
        if (true) {
            n = diff(p.dx, p.dy, 3, 2) / 10;
            if (n < p.low) {
                p.low = n;
                p.tick = t;
                p.best.clear();
                for (uint8_t i : c.pixels) {
                    p.best.push_back(pal[i].r);
                    p.best.push_back(pal[i].g);
                    p.best.push_back(pal[i].b);
                }
            }
        }
    }
}
int main(int c, char** v)
{
    Assets as(game_dir());
    Machine m(as.exe);
    SoundQueue q;
    Play p(as, m, q, "a0");
    std::vector<Record> log;
    FILE* f = fopen(v[1], "rb");
    for (Record r; fread(&r, sizeof r, 1, f) == 1;) log.push_back(r);
    fclose(f);
    auto th = load_things(std::string(v[1]) + ".obj");
    size_t first = atoi(v[2]);
    Fight fi{as, m, p.here_->scene, p.motions_, log, th, {}};
    Actor& a = p.player_;
    load(a, log[first]);
    a.max_health = log[first].i32(0x90);
    a.hit &= 0xffff0000;
    p.master_ = log[first].u32(0x78) == 0x480510;
    p.pause_ = 0;
    p.trade_.reset();
    p.camera_x_ = -log[first].camera_x;
    p.camera_y_ = 32 - log[first].camera_y;
    auto numbers = [&](size_t t) {
        uint32_t wt = 0;
        for (auto& o : th[t - 1])
            if (o.kind == 0) {
                m.level_random_index = uint8_t(o.u32(0x1c));
                wt = o.u32(0x18);
            }
        auto& sc = p.here_->scene;
        if (!sc.wind_left_ || (sc.conditions_.weather && !sc.rain_left_)) {
            sc.step_weather();
            ++sc.wind_left_;
            if (sc.conditions_.weather) ++sc.rain_left_;
        }
        return wt;
    };
    p.here_->farces[0].phase = Farce::Over;
    p.here_->farces[0].health = 0;
    p.here_->farces[0].sunk = 64;
    p.here_->farces[0].met = true;
    p.here_->scene.update();
    for (size_t t = 1; t <= first; ++t) {
        numbers(t);
        p.here_->scene.update();
    }
    p.spawn();
    if (p.master_) p.here_->scene.switches().set("nurse", 2);
    p.here_->enemies.clear();
    std::map<uint32_t, int> ids;
    for (auto& o : th[first])
        if (o.kind == 1) {
            uint32_t cl = o.u32(0);
            if (cl != Fight::kSoldier && cl != Fight::kGunner && cl != Fight::kBomber) continue;
            int k = -1;
            for (int i = 0; i < 3; ++i)
                if (o.u32(0x120) == Fight::kControls[i]) k = i;
            if (k < 0) {
                printf("no control\n");
                continue;
            }
            Actor s(p.motions_, o.u32(0x78), 0, 0);
            load(s, as_record(o));
            s.max_health = o.i32(0x90);
            s.hit &= 0xffff0000;
            s.reset_trail();
            if (cl == Fight::kBomber) {
                s.bombs = p.armoury_.get(s.def().weapon);
                s.reach = 0xb4;
            } else
                s.weapon = p.armoury_.get(s.def().weapon);
            PostControl pc(PostControl::Kind(k), fi.find_post(o));
            pc.last_x = o.i32(0x130);
            pc.last_y = o.i32(0x134);
            pc.hold = k == 0 ? o.i32(0x140) : 0;
            int id = p.next_id_++;
            ids[o.at] = id;
            p.here_->enemies.push_back({id, std::move(s), pc, int(o.u32(0x118)), int(o.u32(0x11c)), 0});
        }
    for (auto& o : th[first])
        if (o.kind == 2 && o.list <= 1 && fi.ported(o)) {
            Shot s = fi.shot(o);
            s.owner = ids.count(o.u32(0x90)) ? ids[o.u32(0x90)] : -1;
            p.shots_[o.list].push_back(s);
        }
    for (auto& o : th[first])
        if (o.kind == 3) p.items_.push_back(fi.item(o));
    bool immune = c > 3;
    Canvas cv;
    int bad = 0, shown = 0;
    std::string ev;
    size_t lastn = 0;
    for (size_t t = first + 1; t < std::min(log.size(), th.size()) && log[t].actor_at; ++t) {
        static const int rain = getenv("RAIN") ? atoi(getenv("RAIN")) : -1;
        if (int(t) == rain + 1) p.here_->scene.conditions_.weather = 1;
        uint8_t idx = 0;
        for (auto& o : th[t - 1])
            if (o.kind == 0) idx = uint8_t(o.u32(0x1c));
        const uint32_t wt = numbers(t);
        for (auto& o : th[t])
            if (o.kind == 0 && getenv("WX")) printf("w %zu:%x %x %x %x\n", t, o.u32(0x50), o.u32(0x54), o.u32(0xd0), o.u32(0xd4));
        p.tick_ = wt;
        p.held_ = log[t - 1].input & kActionBits;
        if (immune && !p.dead_ticks_) a.health = a.max_health;
        p.step(cv, log[t].input & kActionBits);
        q.take();
        if (getenv("SHIFT") && int(t) == atoi(getenv("SHIFT"))) {
            const int dx = log[t].i32(0x18) - a.body.x, dy = log[t].i32(0x1c) - a.body.y;
            auto mv = [&](Actor& w) {
                w.body.x += dx;
                w.body.y += dy;
                for (auto& f : w.trail) {
                    f.x += dx;
                    f.y += dy;
                }
            };
            mv(a);
            a.fall_speed = 0;
            for (auto& z : p.squad_) mv(z.actor);
            printf("shift %d,%d\n", dx, dy);
        }
        {
            static std::string lv;
            if (getenv("SHIFT") && lv != p.level()) printf("tick %zu: level %s\n", t, (lv = p.level()).c_str());
        }
        {
            static int ph = -1;
            auto& sc = p.here_->scene;
            if (getenv("W") && ph != sc.wind_phase_)
                printf("wind at %zu: phase %d left %d str %d dir %d index before %d after %d\n", t, sc.wind_phase_, sc.wind_left_, m.wind,
                       m.wind_dir, int(idx), int(m.level_random_index));
            ph = sc.wind_phase_;
        }
        look(cv, as, t);
        std::string d;
        char b[200];
        auto say = [&](auto... x) {
            snprintf(b, sizeof b, x...);
            d += b;
        };
        const Record& r = log[t];
        if (a.body.x != r.i32(0x18) || a.body.y != r.i32(0x1c) || (!immune && a.health != r.i32(0x8c)) || a.charge != r.i32(0x11c) ||
            a.frame != r.u32(0x44))
            say(" player %d,%d hp %x ch %x fr %x / %d,%d hp %x ch %x fr %x;", a.body.x, a.body.y, a.health, a.charge, a.frame, r.i32(0x18),
                r.i32(0x1c), r.i32(0x8c), r.i32(0x11c), r.u32(0x44));
        if (getenv("EN") && t >= 696 && t < 700) {
            for (auto& e : p.here_->enemies)
                printf("  %zu our enemy %x %d,%d hp %x fr %x idx %d left %d stat %x\n", t, e.actor.def().va, e.actor.body.x, e.actor.body.y,
                       e.actor.health, e.actor.frame, e.actor.anim.index, e.actor.anim.left, e.actor.status);
        }
        for (auto& o : th[t])
            if (o.kind == 8 && (o.i32(0x14) != p.here_->scene.conditions_.rain || o.i32(0x20) != p.here_->scene.conditions_.wind))
                say(" rain %d wind %d/%d %d;", p.here_->scene.conditions_.rain, p.here_->scene.conditions_.wind, o.i32(0x14), o.i32(0x20));
        {
            std::vector<const Thing*> bo;
            for (auto& o : th[t])
                if (o.kind == 7) bo.push_back(&o);
            size_t i = 0;
            for (auto& e : p.effects_)
                if (!e.text.empty()) {
                    if (i < bo.size()) {
                        auto& o = *bo[i];
                        ++balloons;
                        if (e.x != o.i32(0x18) || e.y != o.i32(0x1c) || e.ticks != o.i32(0x78) + 1 || e.tiles != o.u32(0x7c) ||
                            e.columns != o.i32(0x68) || e.rows != o.i32(0x6c))
                            say(" balloon %d,%d t%d %x %dx%d/%d,%d t%d %x %dx%d;", e.x, e.y, e.ticks - 1, e.tiles, e.columns, e.rows,
                                o.i32(0x18), o.i32(0x1c), o.i32(0x78), o.u32(0x7c), o.i32(0x68), o.i32(0x6c));
                    }
                    ++i;
                }
            bool rec = false;
            for (auto& o : th[t]) rec |= o.kind == 8;
            if (rec && i != bo.size()) say(" balloons %zu/%zu;", i, bo.size());
        }
        auto sq = SquadCheck::squad(th[t]);
        if (sq.size() != p.squad_.size())
            say(" squad of %zu/%zu;", p.squad_.size(), sq.size());
        else {
            size_t i = 0;
            for (auto& s : p.squad_) {
                auto& o = *sq[i++];
                auto& w = s.actor;
                if (w.body.x != o.i32(0x18) || w.body.y != o.i32(0x1c) || w.health != o.i32(0x8c) || w.max_health != o.i32(0x90) ||
                    w.def().va != o.u32(0x78) || (w.def().va != 0x47f9d0 && (s.ammo != o.i32(0x118) || s.ammo_max != o.i32(0x11c))) ||
                    w.frame != o.u32(0x44) || w.poison != o.i32(0x88) || w.cold != o.i32(0x84))
                    say(" follower %zu %d,%d hp %x am %d fr %x / %d,%d hp %x am %d fr %x;", i, w.body.x, w.body.y, w.health, s.ammo,
                        w.frame, o.i32(0x18), o.i32(0x1c), o.i32(0x8c), o.i32(0x118), o.u32(0x44));
            }
        }
        size_t ne = 0;
        for (auto& o : th[t])
            if (o.kind == 1 &&
                (o.u32(0) == Fight::kSoldier || o.u32(0) == Fight::kGunner || o.u32(0) == Fight::kBomber || o.u32(0) == 0x470950)) {
                ++ne;
                bool ok = false;
                for (auto& e : p.here_->enemies)
                    ok |= e.actor.body.x == o.i32(0x18) && e.actor.body.y == o.i32(0x1c) && e.actor.health == o.i32(0x8c) &&
                          e.actor.frame == o.u32(0x44);
                if (!ok) say(" enemy %x at %d,%d hp %x fr %x;", o.u32(0x78), o.i32(0x18), o.i32(0x1c), o.i32(0x8c), o.u32(0x44));
            }
        if (ne != p.here_->enemies.size()) say(" enemies %zu/%zu;", p.here_->enemies.size(), ne);
        size_t ni = 0, ns = 0, nw = 0;
        for (auto& o : th[t]) {
            ni += o.kind == 3;
            ns += o.kind == 2 && o.list <= 1 && o.u32(0) == Fight::kShotClass;
            nw += o.kind == 6;
        }
        if (ni != p.items_.size()) say(" items %zu/%zu;", p.items_.size(), ni);
        if (nw != p.here_->waiting.size()) say(" waiting %zu/%zu;", p.here_->waiting.size(), nw);
        if (ns != p.shots_[0].size() + p.shots_[1].size()) say(" shots %zu/%zu;", p.shots_[0].size() + p.shots_[1].size(), ns);
        if (sq.size() != lastn) {
            ev += " " + std::to_string(t) + ":" + std::to_string(sq.size());
            lastn = sq.size();
        }
        if (getenv("T") && abs(int(t) - atoi(getenv("T"))) < 4) {
            printf("-- %zu\n", t);
            for (auto* l : {&p.shots_[0], &p.shots_[1]})
                for (auto& s : *l)
                    printf("   ours %d,%d v %x,%x life %d dmg %x kind %x\n", s.body.x, s.body.y, s.vx, s.vy, s.life, s.damage,
                           s.weapon->damage_kind);
            for (auto& o : th[t])
                if (o.kind == 2)
                    printf("   orig %d,%d v %x,%x life %d dmg %x list %d def %x cls %x\n", o.i32(0x18), o.i32(0x1c), o.u32(0x5c),
                           o.u32(0x60), o.i32(0x64), o.i32(0x8c), o.list, o.u32(0x84), o.u32(0));
            printf("   player %d,%d r %x w%d h%d\n", a.body.x, a.body.y, a.result, a.body.w, a.body.h);
            for (auto& s : p.squad_)
                printf("   follower %d,%d r %x st %x hit %x size %d %d %d %d\n", s.actor.body.x, s.actor.body.y, s.actor.result,
                       s.actor.status, s.actor.hit, s.actor.body.w, s.actor.body.h, s.actor.body.left, s.actor.body.top);
        }
        if (getenv("L")) {
            size_t i = 0;
            for (auto& w : p.squad_) {
                if (i < sq.size()) {
                    auto& o = *sq[i];
                    auto& x = w.actor;
                    printf("L %zu.%zu ours %d,%d st%d lag%d w%d r%d b%d h%d | %d,%d st%d lag%d w%d r%d b%d h%d\n", t, i, x.body.x, x.body.y,
                           int(x.state), x.trail_lag, x.trail_write, x.trail_read, x.trail_back, x.trail_hold, o.i32(0x18), o.i32(0x1c),
                           o.i32(0xfc), o.i32(0xe0), o.i32(0xe4), o.i32(0xe8), o.i32(0xec), o.i32(0xf0));
                }
                ++i;
            }
        }
        if (!d.empty() && (++bad, shown++ < (getenv("N") ? atoi(getenv("N")) : 6))) printf("tick %zu:%s\n", t, d.c_str());
    }
    for (auto& p : photos) {
        printf("%s: tick %zu offset %d,%d differ %ld\n", p.name.c_str(), p.tick, p.dx, p.dy, p.low);
        FILE* o = fopen((p.name + ".ours").c_str(), "wb");
        fprintf(o, "P6 640 480 255\n");
        fwrite(p.best.data(), 1, p.best.size(), o);
        fclose(o);
    }
    printf("balloons compared %d\n", balloons);
    printf("%s: %d ticks differ; squad size in the original:%s\n", v[1], bad, ev.c_str());
}
