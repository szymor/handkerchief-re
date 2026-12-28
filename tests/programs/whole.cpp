// Replays a recording through the whole Play: whole GAME LOG FIRST. Compares position, health, money, form.
#include "common.h"
using namespace hdk;
struct Rec {
    int tick;
    uint32_t input;
    int random, x3, cx, cy;
    uint32_t at;
    unsigned char a[0x140];
    int i(int o) const
    {
        int v;
        std::memcpy(&v, a + o, 4);
        return v;
    }
};
int main(int c, char** v)
{
    Assets as(v[1]);
    Machine m(as.exe);
    SoundQueue q;
    Play p(as, m, q, "a0");
    std::vector<Rec> log;
    FILE* f = fopen(v[2], "rb");
    Rec r;
    while (fread(&r, sizeof r, 1, f) == 1) log.push_back(r);
    size_t first = atoi(v[3]);
    const Rec& s = log[first];
    Actor& a = p.player_;
    p.pause_ = 0;
    p.trade_.reset();
    p.here_->farces[0].phase = Farce::Over;
    p.here_->farces[0].health = 0;
    p.here_->farces[0].sunk = 64;
    p.here_->farces[0].met = true;
    a.body.x = s.i(0x18);
    a.body.y = s.i(0x1c);
    a.right = s.a[0x70];
    a.health = s.i(0x8c);
    a.max_health = s.i(0x90);
    a.status = s.i(0x80);
    a.fall_speed = s.i(0xa8);
    a.fraction_x = s.i(0xac);
    a.fraction_y = s.i(0xb0);
    a.state = Move(s.i(0xfc));
    a.result = s.i(0x100);
    a.floor = s.a[0xf4];
    a.floor_before = s.a[0xf5];
    a.floor_y = s.i(0xf8);
    a.anim.sequence = s.i(0x58);
    a.anim.ticks = s.a[0x5c];
    a.anim.left = s.a[0x5d];
    a.anim.flags = uint16_t(uint32_t(s.i(0x5c)) >> 16);
    a.anim.index = s.i(0x60);
    a.anim.set = s.i(0x64);
    a.anim.pose = s.i(0x68);
    a.anim.variant = s.i(0x6c);
    a.anim.slope = s.i(0x74);
    p.camera_x_ = -s.cx;
    p.camera_y_ = 32 - s.cy;
    Canvas cv;
    int bad = 0, n = 0;
    std::string lev = "a0";
    const bool immune = c > 4;
    for (size_t t = first + 1; t < log.size(); ++t) {
        const Rec& g = log[t];
        if (p.pause_) printf("pause at %zu\n", t), p.pause_ = 0;
        p.trade_.reset();
        p.held_ = log[t - 1].input & kActionBits;
        p.step(cv, g.input & kActionBits);
        q.take();
        ++n;
        if (p.level() != lev) printf("tick %d: level %s\n", g.tick, (lev = p.level()).c_str());
        bool d = a.body.x != g.i(0x18) || a.body.y != g.i(0x1c) || (!immune && a.health != g.i(0x8c)) || a.max_health != g.i(0x90) ||
                 int(a.state) != g.i(0xfc) || (a.frame != uint32_t(g.i(0x44)) && !(a.hit & 0x30) && !(uint32_t(g.i(0x100)) & 0xc000000)) ||
                 p.camera_x_ != -(t + 1 < log.size() ? log[t + 1].cx : -p.camera_x_) ||
                 (t + 1 < log.size() && p.camera_y_ != 32 - log[t + 1].cy) ||
                 a.def().status_tile != as.exe.u32(uint32_t(g.i(0x78)) + 0xe8) || p.money_ != g.i(0x118);
        if (d && bad++ < 8)
            printf("tick %d: ours %d,%d st %d hp %x/%x frame %x $%d cam %d,%d; original %d,%d st %d hp %x/%x frame %x $%d\n", g.tick,
                   a.body.x, a.body.y, int(a.state), a.health, a.max_health, a.frame, p.money_, p.camera_x_, p.camera_y_, g.i(0x18),
                   g.i(0x1c), g.i(0xfc), g.i(0x8c), g.i(0x90), g.i(0x44), g.i(0x118));
    }
    printf("%s: %d ticks, %d differ\n", v[2], n, bad);
}
