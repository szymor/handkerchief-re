// scene NAME.bin [LAST]: runs the port from the very start of a0 and compares player, enemies, vehicles, balloons, camera and random
// numbers.
#include "common.h"
#define main trace_main
#include "../../src/tools/hdktrace.cpp"
#undef main
static void ppm(const char* n, const Canvas& c, Assets& as)
{
    auto pal = as.palette.shown();
    FILE* o = fopen(n, "wb");
    fprintf(o, "P6 640 480 255\n");
    for (uint8_t i : c.pixels) {
        fputc(pal[i].r, o);
        fputc(pal[i].g, o);
        fputc(pal[i].b, o);
    }
    fclose(o);
}
int main(int c, char** v)
{
    Assets as(game_dir());
    Machine m(as.exe);
    SoundQueue q;
    const char* SV = getenv("SAVE");
    auto pp =
        SV ? Import::load(read_save(SV, game_dir()), as, m, q) : std::make_unique<Play>(as, m, q, getenv("LEVEL") ? getenv("LEVEL") : "a0");
    Play& p = *pp;
    std::vector<Record> log;
    FILE* f = fopen(v[1], "rb");
    for (Record r; fread(&r, sizeof r, 1, f) == 1;) log.push_back(r);
    fclose(f);
    auto th = load_things(std::string(v[1]) + ".obj");
    size_t last = c > 2 ? atoi(v[2]) : log.size();
    std::map<std::string, int> bad;
    int shown = 0, n = 0, limit = getenv("N") ? atoi(getenv("N")) : 12;
    p.pause_ = 0;
    p.trade_.reset();
    Canvas cv;
    bool fresh = true;
    for (size_t t = 0; t < std::min({log.size(), th.size(), last}) && log[t].actor_at; ++t, ++n) {
        if (fresh)
            for (auto& o : th[t])
                if (o.kind == 0) {
                    static int start = -1;
                    (void)start;
                }
        p.held_ = t ? log[t - 1].input & kActionBits : 0;
        if (t == 0 && getenv("LEVEL") && !(p.here_->scene.level_.stage_flags & 1)) p.here_->scene.conditions_.weather = 0;
        if (t == 0 && (SV || getenv("START"))) {
            m.frame = log[0].random_step - 1;
            m.random_index = uint8_t(log[0].random_index - m.frame);
        }
        m.present();
        if (t == 0 && !SV) m.level_random_index = uint8_t(getenv("START") ? atoi(getenv("START")) : 0);
        if (t == 0 && getenv("LEVEL") && (p.here_->scene.level_.stage_flags & 1)) p.here_->scene.weather_left_ = m.level_random() & 3;
        if (!t && getenv("LEVEL")) p.follow();
        if (!t && getenv("MUSIC") && *getenv("MUSIC") && !p.music_handle_) p.play_music(strtol(getenv("MUSIC"), 0, 16));
        p.step(cv, log[t].input & kActionBits);
        if (getenv("SND"))
            for (auto& e : q.take()) {
                if (e.kind == SoundEvent::Play)
                    printf("sound %zu: %x loop %d vol %d\n", t, e.id, e.loop, e.volume);
                else if (e.kind != SoundEvent::Place)
                    printf("sound %zu: event %d\n", t, e.kind);
            }
        else
            q.take();
        if (getenv("PIC")) {
            std::istringstream s(getenv("PIC"));
            size_t w;
            while (s >> w)
                if (w == t) ppm((std::string(getenv("OUT")) + "/ours" + std::to_string(t) + ".ppm").c_str(), cv, as);
        }
        if (getenv("SHIELD")) {
            int w, n;
            sscanf(getenv("SHIELD"), "%d %d", &w, &n);
            if (w == int(t)) {
                ItemDef i{};
                i.kind = ItemDef::Star;
                p.take(i, n);
            }
        }
        if (getenv("WOUND")) {
            int w, x;
            sscanf(getenv("WOUND"), "%d %d", &w, &x);
            if (w == int(t) && !p.squad_.empty()) p.squad_.front().actor.health /= 2;
            if (x == int(t)) p.player_.health /= 2;
        }
        if (getenv("SAFE")) (p.rider_ ? *p.rider_ : p.player_).health = 0xa00000;
        if (getenv("AT")) {
            int w, x, y;
            sscanf(getenv("AT"), "%d %d %d", &w, &x, &y);
            if (w == int(t)) {
                auto& b = p.player_.body;
                b.x = x;
                b.y = y;
                p.player_.fall_speed = 0;
            }
        }
        if (getenv("AT2")) {
            int w, x, y;
            sscanf(getenv("AT2"), "%d %d %d", &w, &x, &y);
            if (w == int(t)) {
                auto mv = [&](Actor& a, bool tr) {
                    int dx = x - p.player_.body.x, dy = y - p.player_.body.y;
                    (void)tr;
                    a.body.x += dx;
                    a.body.y += dy;
                    for (auto& f : a.trail) f.x += dx, f.y += dy;
                };
                for (auto& s : p.squad_) mv(s.actor, true);
                mv(p.player_, true);
                p.player_.fall_speed = 0;
            }
        }
        if (getenv("VX") && atoi(getenv("VX")) == int(t)) {
            for (int l = 0; l < 2; ++l) {
                for (auto& s : p.shots_[l]) printf("ours %d %d,%d vx %d vy %d dmg %x\n", l, s.body.x, s.body.y, s.vx, s.vy, s.damage);
                for (auto& b : p.blasts_[l])
                    printf("ours blast %d %d,%d side %d dmg %x area %d,%d %d,%d\n", l, b.x, b.y, b.side, b.damage, b.area.left, b.area.top,
                           b.area.right, b.area.bottom);
            }
            for (auto& b : p.loose_blasts_) printf("loose %d,%d side %d\n", b.x, b.y, b.side);
        }
        if (getenv("ANIM") && int(t) >= atoi(getenv("ANIM")) && int(t) < atoi(getenv("ANIM")) + 8) {
            auto& a = p.player_;
            printf("%zu fr %x seq %x left %d index %d status %x effects %x right %d cold %d poison %d hit %x res %x\n", t, a.frame,
                   a.anim.sequence, a.anim.left, a.anim.index, a.status, a.effects, a.right, a.cold, a.poison, a.hit, a.result);
        }
        if (getenv("KEY") && atoi(getenv("KEY")) == int(t)) p.here_->scene.switches().set_all("skey", 2);
        if (getenv("BEAT")) {
            int u = -1, w = -1;
            sscanf(getenv("BEAT"), "%d %d", &u, &w);
            if (int(t) == u || int(t) == w)
                for (auto& e : p.here_->enemies) {
                    auto d = e.actor.def().va;
                    if ((d >= 0x47de90 && d <= 0x47e368) || (d >= 0x483a40 && d <= 0x483f18)) e.actor.health = 0;
                }
        }
        if (getenv("KEYS")) {
            static int was = -1;
            int v = p.here_->scene.switches().value("mkey0") * 100 + int(p.sent_.size()) * 10 + int(p.squad_.size());
            if (v != was)
                printf("t%zu mkey0 %d sent %d squad %d%s\n", t, v / 100, v / 10 % 10, v % 10,
                       p.sent_.empty() ? "" : (" x " + std::to_string(p.sent_.front().actor.body.x)).c_str());
            was = v;
        }
        if ((SV || getenv("START")) && t) p.pause_ = 0;
        p.trade_.reset();  // the recorder skips the announcements
        if (getenv("MASTER") && atoi(getenv("MASTER")) == int(t)) p.master_ = true;
        if (getenv("PAY")) {
            int w, x;
            sscanf(getenv("PAY"), "%d %d", &w, &x);
            if (w == int(t)) p.money_ = x;
        }
        if (p.take_save_request()) printf("t%zu saves, money %d\n", t, p.money_);
        if (getenv("HURT")) {
            int u = -1, w = -1;
            sscanf(getenv("HURT"), "%d %d", &u, &w);
            if (int(t) == u || int(t) == w) {
                for (auto at = p.here_->enemies.begin(); at != p.here_->enemies.end(); ++at) {
                    auto& e = *at;
                    const int i = p.here_->slot(at);  // the original's list has empty places
                    auto d = e.actor.def().va;
                    if (i % 4 == 0) e.actor.health = 0;
                    if (i % 4 == 1 && !e.followers.empty()) e.followers.front().actor.health = 0;
                    if (i % 4 == 2) e.actor.hit |= d >= 0x483280 && d <= 0x483a40 ? 0x200 : 0x100;
                }
            }
        }
        if (getenv("RAIN") && atoi(getenv("RAIN")) == int(t)) p.here_->scene.conditions_.weather = 1;
        if (getenv("NEAR") && atoi(getenv("NEAR")) == int(t))
            for (auto& e : p.here_->enemies) {
                auto pr = [&](const Actor& a, int f) {
                    if (std::abs(a.body.x - (getenv("NX") ? atoi(getenv("NX")) : p.player_.body.x)) < 120)
                        printf("ours eff %x hit %x floor %x/%x sp %d fy %x %zu %d %x %d,%d right %d st %x res %x fr %x hp %x\n", a.effects,
                               a.hit, a.floor, a.floor_before, a.fall_speed, a.fraction_y, t, f, a.def().va, a.body.x, a.body.y, a.right,
                               a.status, a.result, a.frame, a.health);
                };
                pr(e.actor, -1);
                int i = 0;
                for (auto& f : e.followers) pr(f.actor, i++);
            }
        if (getenv("RAINY")) {
            static int was = -1;
            int r = p.here_->scene.conditions().rain;
            if (r != was) printf("rain %zu: %d\n", t, r);
            was = r;
        }
        if (getenv("RAWP")) {
            int w = atoi(getenv("RAWP"));
            if (std::abs(int(t) - w) < 4) {
                const Record& r = log[t];
                printf(
                    "t%zu cold %d poison %d hit %x eff %x hp %x stat %x stun %x st110 %x | ours cold %d poison %d eff %x hp %x stat %x\n",
                    t, r.i32(0x84), r.i32(0x88), r.u32(0x108), r.u32(0x10c), r.i32(0x8c), r.u32(0x80), r.u32(0x94), r.u32(0x110),
                    p.player_.cold, p.player_.poison, p.player_.effects, p.player_.health, p.player_.status);
            }
        }
        if (getenv("TRAPS")) {
            static std::string was;
            std::string now;
            for (auto& q : p.here_->scene.traps())
                if (std::abs(q.x - p.player_.body.x) < atoi(getenv("TRAPS")))
                    now += " " + std::to_string(q.x) + ":w" + std::to_string(q.waiting) + " t" + std::to_string(q.timer) + " r" +
                           std::to_string(q.reload) + " h" + std::to_string(q.health);
            if (now != was) printf("t%zu%s blasts %zu\n", t, now.c_str(), p.loose_blasts_.size());
            was = now;
        }
        if (getenv("BLA") && std::abs(int(t) - atoi(getenv("BLA"))) < 4) {
            auto z = [&](const char* n, auto& v) {
                for (auto& q : v)
                    printf("t%zu blast %s %x area %d,%d %d,%d dmg %x kind %x step %x\n", t, n, q.weapon->va, q.area.left, q.area.top,
                           q.area.right, q.area.bottom, q.damage, q.weapon->blast_kind, q.weapon->blast_step);
            };
            z("e", p.blasts_[0]);
            z("p", p.blasts_[1]);
            z("l", p.loose_blasts_);
            printf("t%zu player %d,%d carriers", t, p.player_.body.x, p.player_.body.y);
            for (auto& q : p.here_->scene.carriers()) printf(" %d:%x/%d", q.x, q.health, q.sunk);
            puts("");
        }
        if (getenv("CAMW") && t < 4)
            printf("t%zu cam %d,%d look %d glide %d w %d h %d free %d %d %d %d top %d height %d body %d,%d\n", t, p.camera_x_, p.camera_y_,
                   bool(p.look_at_), bool(p.glide_to_), p.here_->scene.width(), p.here_->scene.height(), p.view_.free.left,
                   p.view_.free.right, p.view_.free.top, p.view_.free.bottom, p.view_.top, p.view_.height, p.player_.body.x,
                   p.player_.body.y);
        if (getenv("NEARO") && std::abs(int(t) - atoi(getenv("NEARO"))) < 3) {
            for (auto& o : th[t])
                if (o.kind && std::abs(o.i32(0x18) - p.player_.body.x) < 90 && std::abs(o.i32(0x1c) - p.player_.body.y) < 90)
                    printf("t%zu orig kind %d list %d vt %x %d,%d w84 %x w8c %x w78 %x w80 %x\n", t, o.kind, o.list, o.u32(0), o.i32(0x18),
                           o.i32(0x1c), o.u32(0x84), o.u32(0x8c), o.u32(0x78), o.u32(0x80));
            for (int l = 0; l < 2; ++l) {
                for (auto& s : p.shots_[l])
                    if (std::abs(s.body.x - p.player_.body.x) < 90)
                        printf("t%zu ours shot %d %x %d,%d\n", t, l, s.weapon->va, s.body.x, s.body.y);
                for (auto& s : p.blasts_[l])
                    if (std::abs(s.x - p.player_.body.x) < 90) printf("t%zu ours blast %d %x %d,%d\n", t, l, s.weapon->va, s.x, s.y);
            }
        }
        std::string d;
        char b[300];
        auto say = [&](const char* k, auto... x) {
            ++bad[k];
            snprintf(b, sizeof b, x...);
            d += b;
        };
        const Record& r = log[t];
        const Actor& a = p.player_;
        if ((SV || getenv("START")) && !t) m.random_index = uint8_t(r.random_index);
        int drawn = 0;
        if (p.here_->scene.conditions().rain) {
            Canvas again;
            const uint8_t kept = m.random_index;
            p.draw(again);
            drawn = uint8_t(m.random_index - kept);
            m.random_index = kept;
        }
        if (SV && !t) m.random_index = uint8_t(r.random_index + drawn); /*t0*/  // the original's log comes before drawing
        if (getenv("RAINW")) {
            auto c = p.here_->scene.conditions();
            static int wr = -1, wx = 0, wd = 0;
            int d = uint8_t(uint8_t(m.random_index - drawn) - uint8_t(r.random_index));
            if (c.rain * 10 + c.wind != wr || d != wd)
                printf("t%zu rain %d wind %d dir %d drawn %d diff %d player %d,%d cam %d,%d res %x\n", t, c.rain, c.wind, c.wind_dir, drawn,
                       d, p.player_.body.x, p.player_.body.y, p.camera_x_, p.camera_y_, p.player_.result);
            wr = c.rain * 10 + c.wind;
            wd = d;
        }
        if ((SV || getenv("START")) && uint8_t(m.random_index - drawn) != uint8_t(r.random_index))
            say("app", " app %d/%d;", uint8_t(m.random_index - drawn), r.random_index & 255);
        if (a.body.x != r.i32(0x18) || a.body.y != r.i32(0x1c) || (!getenv("SAFE") && a.health != r.i32(0x8c)) || a.frame != r.u32(0x44) ||
            a.result != r.u32(0x100))
            say("player", " player %d,%d hp %x fr %x r %x / %d,%d %x %x %x;", a.body.x, a.body.y, a.health, a.frame, a.result, r.i32(0x18),
                r.i32(0x1c), r.i32(0x8c), r.u32(0x44), r.u32(0x100));
        if (t + 1 < log.size() && (p.camera_x_ != -log[t + 1].camera_x || p.camera_y_ != 32 - log[t + 1].camera_y))
            say("camera", " cam %d,%d/%d,%d;", p.camera_x_, p.camera_y_, -log[t + 1].camera_x, 32 - log[t + 1].camera_y);
        for (auto& o : th[t])
            if (o.kind == 0) {
                if (uint8_t(o.u32(0x1c)) != m.level_random_index) say("random", " random %d/%d;", m.level_random_index, o.u32(0x1c) & 255);
                if (p.tick_ != o.u32(0x18)) say("tick", " tick;");
            }
        for (auto& o : th[t])
            if (o.kind == 6 && (o.u32(0x78) >= 0x47f6e8 && o.u32(0x78) <= 0x47f8d8)) {
                ++bad["(props compared)"];
                bool ok = false;
                for (auto& e : p.here_->props)
                    ok |= e.def().va == o.u32(0x78) && e.body.x == o.i32(0x18) && e.body.y == o.i32(0x1c) && e.frame == o.u32(0x44);
                if (!ok) say("prop", " prop %x %d,%d fr %x;", o.u32(0x78), o.i32(0x18), o.i32(0x1c), o.u32(0x44));
            }
        size_t ne = 0, ns = 0;
        for (auto& o : th[t]) {
            if (o.kind == 1) {
                ++ne;
                bool ok = false;
                for (auto& e : p.here_->enemies)
                    ok |= e.actor.def().va == o.u32(0x78) && e.actor.body.x == o.i32(0x18) && e.actor.body.y == o.i32(0x1c) &&
                          e.actor.health == o.i32(0x8c) && e.actor.frame == o.u32(0x44);
                if (!ok) {
                    say(o.u32(0x78) == 0x483a40   ? "truck"
                        : o.u32(0x78) == 0x47de90 ? "boss"
                                                  : "enemy",
                        " enemy %x at %d,%d hp %x fr %x r %x", o.u32(0x78), o.i32(0x18), o.i32(0x1c), o.i32(0x8c), o.u32(0x44),
                        o.u32(0x100));
                    for (auto& e : p.here_->enemies)
                        if (e.actor.def().va == o.u32(0x78) && abs(e.actor.body.x - o.i32(0x18)) < 60) {
                            snprintf(b, sizeof b, "(%d,%d %x %x);", e.actor.body.x, e.actor.body.y, e.actor.frame, e.actor.result);
                            d += b;
                            break;
                        }
                }
            }
            ns += o.kind == 2 && o.list <= 1 && o.u32(0) == 0x46ed68;
        }
        {
            std::vector<const Actor*> fo;
            for (auto& e : p.here_->enemies)
                if (!e.rider)
                    for (auto& f : e.followers) fo.push_back(&f.actor);
            size_t i = 0, n = 0;
            for (auto& o : th[t]) n += o.kind == 12;
            if (n && n != fo.size())
                say("followers", " followers %zu/%zu;", fo.size(), n);
            else if (n)
                for (auto& o : th[t])
                    if (o.kind == 12) {
                        auto& a = *fo[i++];
                        ++bad["(followers compared)"];
                        if (a.def().va != o.u32(0x78) || a.body.x != o.i32(0x18) || a.body.y != o.i32(0x1c) || a.frame != o.u32(0x44) ||
                            a.right != bool(o.u32(0x70) & 255) || a.health != o.i32(0x8c))
                            say("follower", " follower %x %d,%d r%d hp %x fr %x/%x %d,%d r%d hp %x fr %x;", a.def().va, a.body.x, a.body.y,
                                a.right, a.health, a.frame, o.u32(0x78), o.i32(0x18), o.i32(0x1c), o.u32(0x70) & 255, o.i32(0x8c),
                                o.u32(0x44));
                    }
        }
        if (getenv("SHIELD")) {
            const Thing* in = nullptr;
            for (auto& o : th[t])
                if (o.kind == 11 && o.list == 0) in = &o;
            ++bad["(shield compared)"];
            const int s = in ? in->i32(0x120) : r.i32(0x120);
            if (s != p.shield_) say("shield", " shield %d/%d;", p.shield_, s);
        }
        if (getenv("SQUAD")) {
            std::vector<const Thing*> so;
            const Thing* ri = nullptr;
            for (auto& o : th[t]) {
                if (o.kind == 5) so.push_back(&o);
                if (o.kind == 11) ri = &o;
            }
            auto s = std::next(p.squad_.begin(), p.aboard_);
            bad["(squad compared)"] += so.size();
            if (so.size() != p.squad_.size() - p.aboard_)
                say("squad", " squad %zu/%zu;", p.squad_.size() - p.aboard_, so.size());
            else
                for (auto* o : so) {
                    auto& a = s->actor;
                    if (a.body.x != o->i32(0x18) || a.body.y != o->i32(0x1c) || a.frame != o->u32(0x44) || a.health != o->i32(0x8c) ||
                        a.result != o->u32(0x100) || (s->ammo_max && s->ammo != o->i32(0x118)))
                        say("follower", " follower %x %d,%d fr %x r %x am %x/%d,%d %x %x %x;", a.def().va, a.body.x, a.body.y, a.frame,
                            a.result, s->ammo, o->i32(0x18), o->i32(0x1c), o->u32(0x44), o->u32(0x100), o->i32(0x118));
                    ++s;
                }
            int in = 0;
            if (uint32_t d = r.u32(0x78); d >= 0x483280 && d <= 0x483a40 && ri) in = ri->i32(8);
            if (in != p.aboard_) say("aboard", " aboard %d/%d;", p.aboard_, in);
        }
        if (ne != p.here_->enemies.size()) say("count", " enemies %zu/%zu;", p.here_->enemies.size(), ne);
        {
            std::vector<const Thing*> so;
            for (auto& o : th[t])
                if (o.kind == 13) so.push_back(&o);
            size_t i = 0;
            if (getenv("SENT")) {
                if (so.size() != p.sent_.size())
                    say("sent", " sent %zu/%zu;", p.sent_.size(), so.size());
                else
                    for (auto& e : p.sent_) {
                        auto& o = *so[i++];
                        auto& a = e.actor;
                        ++bad["(sent compared)"];
                        if (a.body.x != o.i32(0x18) || a.body.y != o.i32(0x1c) || a.frame != o.u32(0x44) || a.result != o.u32(0x100) ||
                            a.health != o.i32(0x8c))
                            say("sent", " sent %d,%d fr %x r %x/%d,%d %x %x;", a.body.x, a.body.y, a.frame, a.result, o.i32(0x18),
                                o.i32(0x1c), o.u32(0x44), o.u32(0x100));
                    }
            }
        }
        if (getenv("CARR") && t % 60 == 0) {
            printf("  t%d carriers", int(t));
            for (auto& q : p.here_->scene.carriers()) printf(" %x", q.health);
            printf(" boards");
            for (auto& q : p.here_->scene.billboards()) printf(" %x", q.health);
            puts("");
        }
        if (getenv("SHOTS") && std::abs(int(t) - atoi(getenv("SHOTS"))) < 2)
            for (int l = 0; l < 2; l++)
                for (auto& q : p.shots_[l]) printf("  t%d ours %d %x %d,%d\n", int(t), l, unsigned(q.weapon->damage), q.body.x, q.body.y);
        if (ns != p.shots_[0].size() + p.shots_[1].size()) say("shots", " shots %zu/%zu;", p.shots_[0].size() + p.shots_[1].size(), ns);
        {
            std::vector<const Thing*> bo;
            for (auto& o : th[t])
                if (o.kind == 7) bo.push_back(&o);
            size_t i = 0;
            for (auto& e : p.effects_)
                if (!e.text.empty() && !e.price) {
                    if (i < bo.size()) {
                        auto& o = *bo[i];
                        ++bad["(balloons compared)"];
                        if (e.x != o.i32(0x18) || e.y != o.i32(0x1c) || e.ticks != o.i32(0x78) + 1 || e.columns != o.i32(0x68) ||
                            e.rows != o.i32(0x6c))
                            say("balloon", " balloon %d,%d t%d %dx%d/%d,%d t%d %dx%d;", e.x, e.y, e.ticks - 1, e.columns, e.rows,
                                o.i32(0x18), o.i32(0x1c), o.i32(0x78), o.i32(0x68), o.i32(0x6c));
                    }
                    ++i;
                }
            bool rec = false;
            for (auto& o : th[t]) rec |= o.kind == 8;
            if (rec && i != bo.size()) say("balloon", " balloons %zu/%zu;", i, bo.size());
        }
        {
            std::vector<const Thing*> io;
            for (auto& o : th[t])
                if (o.kind == 3) io.push_back(&o);
            if (io.size() != p.items_.size())
                say("items", " items %zu/%zu;", p.items_.size(), io.size());
            else {
                size_t i = 0;
                for (auto& e : p.items_) {
                    ++bad["(items compared)"];
                    auto& o = *io[i++];
                    if (e.ball.body.x != o.i32(0x18) || e.ball.body.y != o.i32(0x1c))
                        say("item", " item %d,%d/%d,%d;", e.ball.body.x, e.ball.body.y, o.i32(0x18), o.i32(0x1c));
                }
            }
        }
        if (getenv("MONEY") && int(t) >= atoi(getenv("MONEY")) && int(t) < atoi(getenv("MONEY")) + 40 && t % 8 == 0)
            printf("%zu money %d\n", t, p.money_);
        if (!d.empty() && shown++ < limit) printf("tick %zu:%s\n", t, d.c_str());
    }
    printf("%s: %d ticks;", v[1], n);
    for (auto& [k, x] : bad) printf(" %s %d", k.c_str(), x);
    puts("");
}
