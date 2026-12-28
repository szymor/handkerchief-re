// Presses the pause key: the game must stand still, "PAUSE" must blink 12 of 16 frames, and a second press goes on.
#include "common.h"
using namespace hdk;
int main()
{
    Assets as(game_dir());
    Machine m(as.exe);
    SoundQueue q;
    Play p(as, m, q, "a0");
    Canvas c;
    Farce& scene = p.here_->farces[0];  // over, or nobody could move
    scene.phase = Farce::Over;
    scene.health = 0;
    scene.sunk = 64;
    scene.met = true;
    for (int i = 0; i < 100; ++i) {
        p.step(c, kRight);
        m.present();
        q.take();
    }
    const int x = p.player().body.x, s = p.enemy_state();
    int seen = 0;
    Rect box{999, 999, 0, 0};
    for (int i = 0; i < 32; ++i) {
        p.step(c, kPause | kRight);
        m.present();
        const Rect16 t = as.tile_rect(0x8019);
        int blue = 0;
        const auto pal = as.palette.shown();
        for (int y = 100; y < 180; ++y)
            for (int xx = 250; xx < 400; ++xx) {
                const Color k = pal[c.pixels[size_t(y * 640 + xx)]];
                if (k.r < 90 && k.g < 90 && k.b > 150) {
                    ++blue;
                    box = {std::min(box.left, xx), std::min(box.top, y), std::max(box.right, xx), std::max(box.bottom, y)};
                }
            }
        seen += blue > 300;
        if (!i) printf("tile %dx%d\n", t.w, t.h);
    }
    printf("moved %d state %d seen %d/32 box %d,%d-%d,%d\n", p.player().body.x - x, p.enemy_state() != s, seen, box.left, box.top,
           box.right, box.bottom);
    const bool still = p.player().body.x == x && p.enemy_state() == s;
    p.step(c, kPause | kRight);
    p.step(c, kRight);
    p.step(c, kPause | kRight);
    for (int i = 0; i < 10; ++i) p.step(c, kPause | kRight);
    printf("after: moved %d\n", p.player().body.x - x);
    return still && seen == 24 && p.player().body.x > x ? 0 : 1;
}
