// ending MONEY OUT: throws money into the box of J0_A until there is none, then watches the game end.
#include "common.h"
using namespace hdk;
int main(int, char** v)
{
    Game g(game_dir());
    const int money = atoi(v[1]);
    const std::string out = v[2];
    g.logo_.reset();
    g.play_ = std::make_unique<Play>(g.assets_, g.machine_, g.sounds_, "a0");
    g.play_->trade_.reset();
    Play& p = *g.play_;
    p.master_ = true;
    p.enter("j0_a");
    p.pause_ = 0;
    p.trade_.reset();
    p.money_ = money;
    p.master_ = true;
    const Object* o = p.here_->money_box;
    const Rect r = p.here_->scene.sign(*o)->rect;
    printf("box %d,%d slot %d,%d-%d,%d level %dx%d\n", o->x, o->y, r.left, r.top, r.right, r.bottom, p.here_->scene.width(),
           p.here_->scene.height());
    auto ppm = [&](const std::string& f) {
        const auto t = g.assets_.palette.shown();
        std::ofstream s(out + "/" + f + ".ppm", std::ios::binary);
        s << "P6 640 480 255\n";
        for (uint8_t c : g.canvas_.pixels) s.put(char(t[c].r)).put(char(t[c].g)).put(char(t[c].b));
    };
    p.player_.body.x = atoi(v[3]), p.player_.body.y = o->y;
    p.player_.right = true;
    int box = -1, tr = 0, en = 0, bt = 0;
    size_t shots = 0, most = 0;
    for (int t = 0; t < 4000 && g.play_; ++t) {
        const uint32_t keys = p.money_ && t > 20 && t % 12 < 2 ? uint32_t(kShoot) : 0;
        const bool press = t > 3900;
        g.tick(press ? kConfirm * (t & 1) : keys);
        if (!g.play_) {
            printf("t%d over\n", t);
            break;
        }
        for (auto& e : g.sounds_.take())
            if (e.kind != SoundEvent::Place && e.kind != SoundEvent::Pitch && (e.kind != SoundEvent::Play || e.loop || e.id == 0x50))
                printf("t%d sound kind %d id %x loop %d\n", t, e.kind, e.id, e.loop);
        shots = std::max(shots, p.shots_[1].size());
        if (getenv("PATHS") && t < 80)
            for (auto& s : p.shots_[1])
                printf("t%d shot %d,%d %dx%d v %d,%d dk %x\n", t, s.body.x, s.body.y, s.body.w, s.body.h, s.vx >> 16, s.vy >> 16,
                       s.weapon->damage_kind);
        size_t fl = 0;
        for (auto& e : p.effects_) fl += e.butterfly;
        most = std::max(most, fl);
        if (p.box_money_ != box || p.transformation_ != tr || p.ending_ != en || (p.box_ticks_ < 0) != bt) {
            box = p.box_money_, tr = p.transformation_, en = p.ending_, bt = p.box_ticks_ < 0;
            printf("t%d money %d box %d state %d ending %d ticks %d player %d,%d camera %d,%d\n", t, p.money_, box, tr, en, p.box_ticks_,
                   p.player_.body.x, p.player_.body.y, p.camera_x_, p.camera_y_);
        }
        static int seen = 0;
        if (p.ending_ && !seen) seen = t;
        if (tr == 2 && !p.ending_ && p.box_ticks_ == 110) ppm("e0");
        if (seen && t == seen + 60) ppm("e1");
        if (p.ending_ == Play::Credits && p.ending_ticks_ == 300) ppm("e2");
        if (t == 3890) ppm("e3");
    }
    printf("most shots %zu, most butterflies %zu\n", shots, most);
}
