// demo NAME.bin RANDOM [LAST]: runs the port's title squad and compares it with a recording made with HDK_TITLE and HDK_RANDOM.
#include "common.h"
int demo_index = -1;
#include "demo_play.cpp"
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
    m.random_index = uint8_t(atoi(v[2]));
    Play p(as, m, q, "t0", true);
    as.load_title();
    std::vector<Record> log;
    FILE* f = fopen(v[1], "rb");
    for (Record r; fread(&r, sizeof r, 1, f) == 1;) log.push_back(r);
    fclose(f);
    auto th = load_things(std::string(v[1]) + ".obj");
    size_t last = c > 3 ? atoi(v[3]) : log.size();
    bool snap = getenv("SNAP");
    std::map<std::string, int> bad, first;
    int shown = 0, n = 0, limit = getenv("N") ? atoi(getenv("N")) : 6;
    Canvas cv;
    for (size_t t = 0; t < std::min({log.size(), th.size(), last}); ++t, ++n) {
        for (auto& o : th[t])
            if (o.kind == 9) {
                m.frame = o.u32(0);
                if (!getenv("OWN")) demo_index = int(o.u32(4));
            }
        if (t)
            for (auto& o : th[t - 1])
                if (o.kind == 0) m.level_random_index = uint8_t(o.u32(0x1c));
        if (snap && t) m.random_index = uint8_t(log[t - 1].random_index);
        p.step_demo(cv);
        q.take();
        if (getenv("PIC")) {
            std::istringstream s(getenv("PIC"));
            size_t w;
            while (s >> w)
                if (w == t) ppm((std::string(getenv("OUT")) + "/demo" + std::to_string(t) + ".ppm").c_str(), cv, as);
        }
        if (getenv("SQ") && int(t) >= atoi(getenv("SQ")) && int(t) < atoi(getenv("SQ")) + 20) {
            printf("%zu en:", t);
            for (auto& e : p.here_->enemies) {
                printf(" %x@%d,%d hp%x", e.actor.def().va & 0xffff, e.actor.body.x, e.actor.body.y, e.actor.health);
                printf("{hold %d reach %d f%d}", e.control.hold, e.actor.reach, e.actor.right);
                for (auto& f : e.followers)
                    printf("(+%x@%d,%d hp%x st%x h%x)", f.actor.def().va & 0xffff, f.actor.body.x, f.actor.body.y, f.actor.health,
                           f.actor.status, f.actor.hit);
            }
            printf(" waiting %zu", p.here_->waiting.size());
            printf(" | theirs:");
            for (auto& o : th[t])
                if (o.kind == 1 && o.i32(0x18) < 3000)
                    printf(" %x@%d,%d hp%x", o.u32(0x78) & 0xffff, o.i32(0x18), o.i32(0x1c), o.i32(0x8c));
            puts("");
        }
        if (getenv("SH") && int(t) >= atoi(getenv("SH")) && int(t) < atoi(getenv("SH")) + 4) {
            printf("%zu ours:", t);
            for (auto& s : p.shots_[1])
                printf(" %x@%d,%d v%x,%x l%d d%x", s.weapon->flags, s.body.x, s.body.y, s.vx, s.vy, s.life, s.damage);
            printf("\n   theirs:");
            for (auto& o : th[t])
                if (o.kind == 2 && o.list == 1 && o.u32(0) == 0x46ed68)
                    printf(" %x@%d,%d v%x,%x l%d d%x", o.u32(0x84), o.i32(0x18), o.i32(0x1c), o.u32(0x5c), o.u32(0x60), o.i32(0x64),
                           o.i32(0x8c));
            puts("");
        }
        std::string d;
        char b[300];
        auto say = [&](const char* k, auto... x) {
            ++bad[k];
            first.emplace(k, t);
            snprintf(b, sizeof b, x...);
            d += b;
        };
        const Record& r = log[t];
        auto cmp = [&](const char* k, const Actor& a, auto i32, auto u32) {
            if (a.def().va != u32(0x78) || a.body.x != i32(0x18) || a.body.y != i32(0x1c) || a.frame != u32(0x44) || a.result != u32(0x100))
                say(k, " %s %x %d,%d hp %x fr %x r %x / %x %d,%d %x %x %x;", k, a.def().va, a.body.x, a.body.y, a.health, a.frame, a.result,
                    u32(0x78), i32(0x18), i32(0x1c), i32(0x8c), u32(0x44), u32(0x100));
        };
        cmp("player", p.player_, [&](int o) { return r.i32(o); }, [&](int o) { return r.u32(o); });
        size_t ns = 0;
        auto s = p.squad_.begin();
        for (auto& o : th[t])
            if (o.kind == 5) {
                ++ns;
                if (s != p.squad_.end()) {
                    cmp("follower", s->actor, [&](int k) { return o.i32(k); }, [&](int k) { return o.u32(k); });
                    if (s->ammo != o.i32(0x118)) say("ammo", " ammo %d/%d;", s->ammo, o.i32(0x118));
                    ++s;
                }
            }
        if (ns != p.squad_.size()) say("squad", " squad %zu/%zu;", p.squad_.size(), ns);
        if (t + 1 < log.size() && (p.camera_x_ != -log[t + 1].camera_x || p.camera_y_ != -log[t + 1].camera_y))
            say("camera", " cam %d,%d/%d,%d;", p.camera_x_, p.camera_y_, -log[t + 1].camera_x, -log[t + 1].camera_y);
        if (m.random_index != uint8_t(r.random_index)) say("random", " random %d/%d;", m.random_index, r.random_index & 255);
        {
            std::vector<const Thing*> en;
            for (auto& o : th[t])
                if (o.kind == 1) en.push_back(&o);
            if (en.size() != p.here_->enemies.size())
                say("enemies", " enemies %zu/%zu;", p.here_->enemies.size(), en.size());
            else {
                size_t i = 0;
                for (auto& e : p.here_->enemies) {
                    auto& o = *en[i++];
                    const Actor& a = e.actor;
                    if (a.def().va != o.u32(0x78) || a.body.x != o.i32(0x18) || a.body.y != o.i32(0x1c) || a.health != o.i32(0x8c) ||
                        a.frame != o.u32(0x44) || a.result != o.u32(0x100))
                        say(a.def().va >= 0x483280 ? "vehicle" : "enemy", " enemy %x %d,%d hp %x fr %x r %x h%x / %x %d,%d %x %x %x h%x;",
                            a.def().va, a.body.x, a.body.y, a.health, a.frame, a.result, a.hit, o.u32(0x78), o.i32(0x18), o.i32(0x1c),
                            o.i32(0x8c), o.u32(0x44), o.u32(0x100), o.u32(0x108));
                }
            }
        }
        size_t shots = 0;
        for (auto& o : th[t]) shots += o.kind == 2 && o.list == 1 && o.u32(0) == 0x46ed68;
        if (shots != p.shots_[1].size()) say("shots", " shots %zu/%zu;", p.shots_[1].size(), shots);
        if (!d.empty() && shown++ < limit) printf("tick %zu:%s\n", t, d.c_str());
    }
    printf("%s: %d ticks;", v[1], n);
    for (auto& [k, x] : bad) printf(" %s %d (from %d)", k.c_str(), x, first[k]);
    puts("");
}
