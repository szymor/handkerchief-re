// The parts of Play that run scripted scenes.
#include "game/play.h"

namespace hdk {

namespace {

// Bits of Farce::flags.
constexpr uint32_t kSinksInGround = 1, kQuakes = 4, kQuakesLong = 8, kSmokes = 0x10, kSeenOnHud = 0x20;
constexpr int kRuinTicks = 64;
constexpr uint32_t kSmoke = 0x492a18, kRuinSmoke = 0x492978, kBangSmoke = 0x492a90, kBang = 0x494160;
constexpr uint32_t kDebris[2] = {0x482c60, 0x482cdc};
constexpr uint32_t kSnore = 0x38, kShout = 0x36, kSpeechTiles = 0x8131;  // texts in HDKWIN.exe
constexpr uint32_t kGo = 0x801a;
constexpr int kStageMusic = 0x68;
constexpr uint32_t kFire = kShoot, kBoard = 0x2000000;
constexpr uint32_t kUnhurt = 1, kUnseen = 2, kStepOut = 0x200, kLeave = 0x80000000;  // Actor::hit

}  // namespace

std::optional<Farce> Play::load_farce(const Level& level) const
{
    constexpr uint32_t kDefinitions = 0x4862a0;
    for (const Object& o : level.gimk.children) {
        if (o.cls != "CFarce") continue;
        const auto at = assets_.exe.lookup(kDefinitions, o.text.at("def"));
        if (!at) continue;
        const auto i32 = [&](uint32_t offset) { return int(assets_.exe.u32(*at + offset)); };
        Farce f;
        f.kind = i32(0);
        if (f.kind > 1) continue;  // milestone 5
        f.flags = uint32_t(i32(4));
        f.health = i32(0x18);
        f.whole = uint32_t(i32(0x1c)), f.ruin = uint32_t(i32(0x20)), f.struck_look = uint32_t(i32(0x24));
        f.bang_x = i32(0x28), f.bang_y = i32(0x2c);
        f.smoke_x = i32(0x30), f.smoke_y = i32(0x34);
        f.x = o.x, f.y = o.y;
        // The picture's rectangle, grown by the four numbers at +8 (0x410f38).
        const Rect16 r = assets_.tile_rect(assets_.exe.u32(f.whole));
        const int left = f.x + int(assets_.exe.u32(f.whole + 4)), top = f.y + int(assets_.exe.u32(f.whole + 8));
        f.box = {left - i32(8), top - i32(0xc), left + r.w + i32(0x10), top + r.h + i32(0x14)};
        return f;
    }
    return std::nullopt;
}

// The scene is over: music and a sign (0x444c44).
void Play::start_stage()
{
    play_music(kStageMusic);
    caption_ = kGo;
    caption_ticks_ = 100;
}

void Play::update_farce()  // 0x4444fb
{
    if (!here_->farce) return;
    Farce& f = *here_->farce;
    if (f.kind == 1) {  // 0x44d3a4
        if (!std::exchange(f.met, true) && f.phase == Farce::Over) start_stage();
        if (f.phase != Farce::Over) {
            ++f.ticks;
            switch (f.phase) {
            case Farce::Asleep:
                if (f.ticks == 125) {
                    say(f.x, f.y - 32, assets_.exe.resource_string(kSnore), kSpeechTiles, 150, 0, -0x5555);
                    sounds_.play(0x50);
                }
                if (f.ticks > 175) f.enter(Farce::Rumble);
                break;
            case Farce::Rumble:
                shake(2, Rumbling);
                if (f.ticks > 50) f.enter(Farce::Arrives);
                break;
            case Farce::Arrives: shake(2, Rumbling); break;
            case Farce::Settled:
                if (f.ticks > 12) f.enter(Farce::Chases);
                break;
            case Farce::Awake:
                if (f.ticks > 50) {
                    start_stage();
                    f.enter(Farce::Over);
                }
                break;
            default: break;
            }
        }
        if (f.phase == Farce::Asleep) look_at_ = {f.x, f.y + 64};
    }
    if (f.health) {
        if ((f.flags & kSmokes) && !(machine_.level_random() & 7)) puff(kSmoke, f.x + f.smoke_x, f.y + f.smoke_y);
        return;
    }
    int x = f.x + f.bang_x, y = f.y + f.bang_y + (f.flags & kSinksInGround ? f.sunk / 2 : 0);
    if (f.sunk >= kRuinTicks) {
        if (machine_.level_random() & 3) return;
        x += machine_.level_random() >> 2;
        y += (machine_.level_random() >> 4) - 32;
        puff(kRuinSmoke, x, y);
        return;
    }
    if (f.sunk % 4 == 0) {
        if (f.sunk) {
            x += machine_.level_random() >> 2;
            y += machine_.level_random() >> 3;
        }
        flash(kBang, x, y);
        effects_.back().behind = true;
        puff(kBangSmoke, x, y);
        for (int i = 0; i < 4; ++i) {  // 0x427c5a: pieces that hurt nobody
            const int r = machine_.level_random();
            Launch from;
            from.x = x, from.y = y;
            from.right = r & 2;
            from.slope = machine_.level_random() & 3;
            from.vx = machine_.level_random();
            from.vy = machine_.level_random();
            Shot s(motions_, *armoury_.get(kDebris[r & 1]), from);
            s.life = std::max(s.life + (r >> 3), 0);
            debris_.push_back(s);
        }
        sound_at(0x1e | (~machine_.random() & 1), f.x, f.y);
    }
    ++f.sunk;
}

void Play::puff(uint32_t sequence, int x, int y)
{
    flash(sequence, x, y);
    effects_.back().rises = effects_.back().behind = true;
}

void Play::update_debris()
{
    std::erase_if(debris_, [&](Shot& s) {
        if (!s.fly(here_->scene.rock(), wind())) return true;
        const Shot::End end = s.land(motions_, here_->scene.rock());
        if (end == Shot::Bounced) sound_at(s.weapon->bounce_sound, s.body.x, s.body.y, 0, any_pitch());
        if (end == Shot::HitWall) {
            flash(s.weapon->wall_effect, s.body.x, s.body.y);
            sound_at(s.weapon->wall_sound, s.body.x, s.body.y, 0, any_pitch());
        }
        return end == Shot::HitWall || end == Shot::Expired;
    });
}

// 0x4449c1, 0x4288e7: true if the shot ended at the house or the like.
bool Play::strike_farce(const Shot& s, int list)
{
    if (!here_->farce) return false;
    Farce& f = *here_->farce;
    const Weapon& w = *s.weapon;
    if (!f.running() && !(list && (w.ball_flags & 0x40))) return false;
    const Rect r = s.body.rect();
    if (r.left >= f.box.right || f.box.left >= r.right || r.top >= f.box.bottom || f.box.top >= r.bottom) return false;
    if (!f.health || (w.damage_kind & 0x40)) return false;
    if (s.damage) {
        f.health = std::max(f.health - s.damage, 0);
        f.struck = s.vx > 0 ? 2 : 1;
        if (f.flags & kSeenOnHud) hud_.react(Hud::Disturbed);
        if (!f.health && (f.flags & kQuakes)) shake(f.flags & kQuakesLong ? 0x40 : 0x20, Quaking);
    }
    sound_at(w.hit_sound[1], s.body.x, s.body.y, 0, any_pitch());
    burst(s, list, s.body.x, s.body.y);
    if (!s.explodes() || !(w.flags & 0x10)) flash(w.armour_effect[s.vx >= 0], s.body.x, s.body.y);
    return true;
}

// What a character does while a scene runs, instead of `action` (0x444bca, 0x44d4ce).
uint32_t Play::direct(Actor& who, Role role, uint32_t action)
{
    if (!here_->farce || !here_->farce->running()) return action;
    Farce& f = *here_->farce;
    const int x = who.body.x;
    uint32_t out = 0;
    who.hit |= kUnhurt;
    switch (f.phase) {
    case Farce::Asleep:
    case Farce::Rumble: who.hit |= kUnseen; break;
    case Farce::Arrives:
        if (role != Boss) break;
        if (x >= f.x - 200) f.enter(Farce::StepsOut);
        out = kRight;
        break;
    case Farce::StepsOut:
        if (role != Boss) break;
        if (f.ticks == 25) {
            who.hit |= kStepOut;
            f.parked_x = x;
        } else if (f.ticks >= 50) {
            f.enter(Farce::Walks);
        }
        break;
    case Farce::Walks:
        if (role != Boss) break;
        if (x >= f.x - 80) f.enter(Farce::Fires);
        out = kRight;
        break;
    case Farce::Fires:
        if (role != Boss) break;
        if (f.ticks == 12) out = kFire;
        if (f.ticks == 50) f.enter(Farce::Returns);
        break;
    case Farce::Returns:
        if (role != Boss) break;
        out = kLeft;
        if (x > f.parked_x) break;
        out = kBoard;
        f.enter(Farce::RunsOver);
        break;
    case Farce::RunsOver:
        if (role != Boss) break;
        out = kRight;
        if (x < f.x + 64) break;
        sounds_.play(0x49);
        f.enter(Farce::Thrown);
        break;
    case Farce::Thrown:
        if (role != Player) break;
        out = kLeft;
        if (x <= f.x - 64) f.enter(Farce::Settled);
        break;
    case Farce::Chases:
        if (role != Player) break;
        out = kRight | kFire;
        if (x < f.x + 64) break;
        say(x, who.body.y - 40, assets_.exe.resource_string(kShout), kSpeechTiles, 75, 0, -0x8000);
        sounds_.play(0x4b);
        f.enter(Farce::Awake);
        break;
    default: break;
    }
    if (f.phase < Farce::Thrown) {
        if (role == Player) {
            who.hit |= kUnseen;
            out = 0;
        }
    } else if (role == Boss) {
        out = kRight;
        if (x >= f.x + 360) who.hit |= kLeave;
    }
    return out;
}

void Play::draw_farce(Canvas& canvas)  // 0x444938
{
    if (!here_->farce) return;
    Farce& f = *here_->farce;
    const int jolt = f.struck ? int(machine_.frame & 1) + 2 : 0;
    here_->scene.draw_sprite(canvas, camera_x_, camera_y_, f.look(), 0, f.x + (f.struck == 1 ? -jolt : jolt),
                             f.y + (f.flags & kSinksInGround ? f.sunk / 2 : 0));
    f.struck = 0;
}

void Play::shake(int ticks, Shaking kind)  // 0x4245fe
{
    shake_ticks_ = std::max(shake_ticks_, ticks);
    shake_ = kind;
}

void Play::update_shake()  // 0x424539
{
    if (!shake_ticks_) return;
    if (--shake_ticks_ == 0) {
        if (shake_handle_) sounds_.fade(std::exchange(shake_handle_, 0), -400);
    } else if (shake_ == Rumbling && !shake_handle_) {
        shake_handle_ = sounds_.play(0x33, true);
    }
}

// Moves the camera off its place and later back again (0x4245a9, 0x411f7e).
void Play::apply_shake()
{
    constexpr int kOffsets[2][4][2] = {{{4, 4}, {1, 3}, {2, 2}, {3, 1}}, {{2, 2}, {0, 2}, {1, 1}, {2, 0}}};  // 0x46e3b0
    const int* to = kOffsets[shake_][tick_ & 3];
    const int x = shake_ticks_ ? to[0] : 0, y = shake_ticks_ ? to[1] : 0;
    camera_x_ -= x - std::exchange(shake_x_, x);
    camera_y_ -= y - std::exchange(shake_y_, y);
}

}  // namespace hdk
