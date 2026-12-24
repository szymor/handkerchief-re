// The parts of Play that run scripted scenes.
#include "game/play.h"

namespace hdk {

namespace {

// Bits of Farce::flags.
constexpr uint32_t kSinksInGround = 1, kQuakes = 4, kQuakesLong = 8, kSmokes = 0x10, kSeenOnHud = 0x20;
constexpr int kRuinTicks = 64;
constexpr uint32_t kSmoke = 0x492a18;
constexpr uint32_t kDebris[2] = {0x482c60, 0x482cdc};
constexpr uint32_t kSnore = 0x38, kShout = 0x36, kSpeechTiles = 0x8131;  // texts in HDKWIN.exe
constexpr uint32_t kGo = 0x801a;
constexpr int kStageMusic = 0x68;
constexpr uint32_t kFire = kShoot, kBoard = 0x2000000;
constexpr uint32_t kUnhurt = 1, kUnseen = 2, kStepOut = 0x200, kLeave = 0x80000000;  // Actor::hit

}  // namespace

std::vector<Farce> Play::load_farces(const Level& level) const
{
    std::vector<Farce> all;
    constexpr uint32_t kDefinitions = 0x4862a0;
    for (const Object& o : level.gimk.children) {
        if (o.cls != "CFarce") continue;
        const auto at = assets_.exe.lookup(kDefinitions, o.text.at("def"));
        if (!at) continue;
        const auto i32 = [&](uint32_t offset) { return int(assets_.exe.u32(*at + offset)); };
        Farce f;
        f.kind = i32(0);
        f.flags = uint32_t(i32(4));
        f.strength = f.health = i32(0x18);
        f.whole = uint32_t(i32(0x1c)), f.ruin = uint32_t(i32(0x20)), f.struck_look = uint32_t(i32(0x24));
        f.bang_x = i32(0x28), f.bang_y = i32(0x2c);
        f.smoke_x = i32(0x30), f.smoke_y = i32(0x34);
        f.x = o.x, f.y = o.y;
        // The picture's rectangle, grown by the four numbers at +8 (0x410f38).
        const Rect16 r = assets_.tile_rect(assets_.exe.u32(f.whole));
        const int left = f.x + int(assets_.exe.u32(f.whole + 4)), top = f.y + int(assets_.exe.u32(f.whole + 8));
        f.box = {left - i32(8), top - i32(0xc), left + r.w + i32(0x10), top + r.h + i32(0x14)};
        all.push_back(f);
    }
    return all;
}

// The scene is over: music and a sign (0x444c44).
void Play::start_stage()
{
    play_music(kStageMusic);
    caption_ = {0, kGo, {}, 0, 100};
}

void Play::update_farce(Farce& f)  // 0x4444fb
{
    if (f.kind && !std::exchange(f.met, true) && f.phase == Farce::Over) start_stage();
    if (f.kind > 1 && f.running()) tell(f);
    if (f.kind == 1) {  // 0x44d3a4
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
        smoulder(x, y);
        return;
    }
    if (f.sunk % 4 == 0) {
        if (f.sunk) {
            x += machine_.level_random() >> 2;
            y += machine_.level_random() >> 3;
        }
        wreck_bang(x, y, f.x, f.y);
    }
    ++f.sunk;
}

// 0x427c5a: debris. It hurts the other side of whoever blew up, otherwise nobody (0x425456).
void Play::throw_piece(int x, int y, bool wet, int list)
{
    const int r = machine_.level_random();
    Launch from;
    from.x = x, from.y = y;
    from.right = r & 2;
    from.slope = machine_.level_random() & 3;
    from.vx = machine_.level_random();
    from.vy = machine_.level_random();
    from.wet = wet;
    from.debris = true;
    Shot s(motions_, *armoury_.get(kDebris[r & 1]), from);
    s.life = std::max(s.life + (r >> 3), 0);
    s.wet = wet;
    s.owner = -1;
    (list < 0 ? debris_ : shots_[list]).push_back(s);
}

void Play::puff(uint32_t sequence, int x, int y)
{
    flash(sequence, x, y);
    effects_.back().rises = effects_.back().behind = true;
}

void Play::update_debris()
{
    std::erase_if(debris_, [&](Shot& s) {
        leave_tail(s);
        if (!s.fly(here_->scene.rock(), wind())) return true;
        const Shot::End end = s.land(motions_, here_->scene.rock());
        if (s.bounced_now) bounce(s);
        finish(s, 0, end);
        return end != Shot::Flying;
    });
}

void Play::end_at_thing(const Shot& s, int list)  // 0x4288e7
{
    const Weapon& w = *s.weapon;
    count_hit(w, list, Actor::kStopped);
    if (!s.touched) sound_at(w.hit_sound[1], s.body.x, s.body.y, 0, any_pitch());
    burst(s, list, s.body.x, s.body.y);
    if (!s.explodes() || !(w.flags & 0x10)) flash(w.armour_effect[s.vx >= 0], s.body.x, s.body.y);
}

// 0x4449c1, 0x4288e7: true if the shot ended at the house or the like.
bool Play::strike_farce(Shot& s, int list)
{
    return std::any_of(here_->farces.begin(), here_->farces.end(), [&](Farce& f) { return strike_farce(f, s, list); });
}

bool Play::strike_farce(Farce& f, Shot& s, int list)
{
    const Weapon& w = *s.weapon;
    if (!scene_runs() && !(list && (w.ball_flags & 0x40))) return false;
    const Rect r = s.body.rect();
    if (r.left >= f.box.right || f.box.left >= r.right || r.top >= f.box.bottom || f.box.top >= r.bottom) return false;
    s.touches = true;
    if (!f.health || (w.damage_kind & 0x40)) return false;
    if (s.damage) {
        f.health = std::max(f.health - s.damage, 0);
        f.struck = s.vx > 0 ? 2 : 1;
        if (f.flags & kSeenOnHud) hud_.react(Hud::Disturbed);
        if (!f.health) {
            if (list) count(Progress::Wrecks);
            destroy(f);
        }
    }
    end_at_thing(s, list);
    return true;
}

// What a character does while a scene runs, instead of `action` (0x444bca, 0x44d4ce).
uint32_t Play::direct(Actor& who, Role role, uint32_t action)
{
    Farce* const script = running_scene();
    if (!script) return action;
    Farce& f = *script;
    const int x = who.body.x;
    uint32_t out = 0;
    who.hit |= kUnhurt;
    if (f.kind == 2) return direct_robbery(f, who, role);
    if (f.kind == 3) return direct_meeting(f, who, role);
    if (f.kind == 4) return direct_cage(f, who, role);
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
            f.mark = x;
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
        if (x > f.mark) break;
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

Farce* Play::running_scene()
{
    for (Farce& f : here_->farces)
        if (f.running()) return &f;
    return nullptr;
}

void Play::destroy(Farce& f)  // 0x444b7d
{
    f.health = 0;
    if (f.flags & kQuakes) shake(f.flags & kQuakesLong ? 0x40 : 0x20, Quaking);
}

void Play::speak(const Actor& who, uint32_t text, int sound, bool long_one, uint32_t tiles, bool in_front)  // 0x42b16e
{
    say(who.body.x, who.body.y - 40, assets_.exe.resource_string(text), tiles, long_one ? 150 : 75, 0, long_one ? -0x5555 : -0x8000);
    effects_.back().behind = !in_front;
    sounds_.play(sound);
}

// What the scenes of kind 2 to 4 do by themselves in every tick.
void Play::tell(Farce& f)
{
    auto& switches = here_->scene.switches();
    const auto after = [&](int ticks, int sound = 0) {
        if (f.ticks <= ticks) return false;
        f.next();
        if (sound) sounds_.play(sound);
        return true;
    };
    const auto finish = [&] {
        start_stage();
        f.enter(Farce::Over);
    };
    ++f.ticks;
    const int phase = f.phase;
    if (f.kind == 2) {  // 0x44d722
        if (phase == 0) {
            if (f.ticks == 125) {
                say(f.x, f.y - 32, assets_.exe.resource_string(kSnore), kSpeechTiles, 150, 0, -0x5555);
                sounds_.play(0x50);
            }
            after(175);
        } else if (phase < 4) {
            shake(2, Rumbling);
            if (phase == 1) after(50, 0x52);
        } else if (phase == 4) {
            after(25);
        } else if (phase == 11 && f.ticks > 50) {
            finish();
        }
        if (f.phase >= 0 && f.phase < 10 && f.mark < f.x) look_at_ = {f.x, f.y + 0x68};
    } else if (f.kind == 3) {  // 0x44dbfa
        switch (phase) {
        case 0: after(125, 0x52); break;
        case 1: after(25, 0x52); break;
        case 2: after(25); break;
        case 3: after(50); break;
        case 4:
            shake(2, Rumbling);
            if (after(25)) switches.set("mkey0", 2);
            break;
        case 5: shake(2, Rumbling); break;
        case 6: after(75); break;
        default: break;
        }
        if (f.phase < 12) f.health = f.strength;
        if (f.phase < 11) look_at_ = {f.x + 0x48, f.y + 0x40};
    } else {  // 0x44e121
        if (phase == 0) {
            if (f.ticks == 50) sounds_.play(0x47);
            if (after(125)) f.shows_player = true;
        } else if (phase == 22 && f.ticks > 50) {
            finish();
        }
        if (f.phase >= 0 && f.phase < 22) look_at_ = {f.x, f.y + 0x40};
    }
}

// b0: the boss tears down the house and drives off (0x44d891).
uint32_t Play::direct_robbery(Farce& f, Actor& who, Role role)
{
    const int x = who.body.x;
    uint32_t out = 0;
    if (f.phase < 2) who.hit |= kUnseen;
    if (role == Player) {
        switch (int(f.phase)) {
        case 2:
            if (f.ticks <= 25) break;
            out = kRight;
            if (x >= f.x + 56) f.next();
            break;
        case 3:
            if (f.ticks <= 25) break;
            out = kLeft;
            if (x > f.x - 56) break;
            out = kRight;
            f.next();
            here_->scene.switches().set("mkey0", 2);
            destroy(f);
            break;
        case 5:
            out = kLeft | kUp;
            if (f.ticks == 0) {
                speak(who, kShout, 0x4b);
                out = kLeft | kJump;
            }
            if (x > f.x - 128) break;
            out = kRight | kUp;
            f.next();
            break;
        case 6:
        case 7:
        case 8: out = kUp; break;
        case 9: out = f.ticks > 50 ? kUp | kRight | kFire : kUp; break;
        case 10:
            out = kRight | kUp;
            f.mark = x;
            if (x < f.x + 470) break;
            out = kRight | kUp | kFire;
            speak(who, 0x40, 0x4b);
            f.next();
            break;
        default: break;
        }
    } else if (role == Boss) {
        switch (int(f.phase)) {
        case 6:
            if (f.ticks <= 75) break;
            who.hit |= kStepOut;
            f.next();
            break;
        case 7:
            out = kLeft;
            if (x > f.x - 56) break;
            out = kFire;
            f.next();
            break;
        case 8:
            out = kFire;
            if (f.ticks <= 50) break;
            out = kRight;
            if (x < f.x) break;
            out = kBoard;
            f.next();
            break;
        case 9:
            if (f.ticks <= 25) break;
            out = kRight | kUp;
            if (x < f.x + 360) break;
            who.hit |= kLeave;
            f.next();
            break;
        default: break;
        }
    }
    return f.phase < 2 && role == Player ? 0 : out;
}

// C0: the boss talks, and somebody fetches it (0x44dd56).
uint32_t Play::direct_meeting(Farce& f, Actor& who, Role role)
{
    constexpr uint32_t kBossTiles = 0x814f;
    const int x = who.body.x;
    uint32_t out = 0;
    switch (int(f.phase)) {
    case 0: who.hit |= kUnseen; break;
    case 1:
        if (role != Player) who.hit |= kUnseen;
        break;
    case 3:
        if (role == Player && f.ticks == 0) {
            speak(who, 0x3a, 0x50, true);
            out = kLeft;
        } else if (role == Boss && f.ticks == 12) {
            speak(who, 0x3b, 0x50, true, kBossTiles);
            out = kRight;
        }
        break;
    case 4:
        if (role == Player && f.ticks == 12) out = kRight;
        break;
    case 5:
        if (role != Second) break;
        out = kLeft;
        if (x <= f.x + 256) f.next();
        break;
    case 6:
        if (role == Player && f.ticks == 50) speak(who, 0x39, 0x50, true);
        break;
    case 7:
        if (role != Boss) break;
        out = kRight;
        if (x < f.x + 256) break;
        out = kLeft;
        f.next();
        break;
    case 8:
        if (role != Boss) break;
        if (f.ticks == 12) speak(who, 0x3c, 0x50, true, kBossTiles, true);
        if (f.ticks != 25) break;
        out = kFire;
        f.next();
        break;
    case 9:
        if (role == Player) out = f.ticks > 12 ? kLeft : f.ticks == 12 ? kLeft | kJump : 0;
        if (role != Boss || f.ticks != 25) break;
        who.hit |= kLeave;
        sounds_.play(0x50);
        f.next();
        break;
    case 10:
        if (role == Player && f.ticks == 0) {
            speak(who, kShout, 0x4b);
            out = kRight;
        } else if (role == Second) {
            out = kRight;
            if (x < f.x + 360) break;
            who.hit |= kLeave;
            f.next();
        }
        break;
    case 11:
        if (role != Player || f.ticks <= 50) break;
        out = kRight;
        if (x >= f.x + 128) f.next();
        break;
    case 12:
        if (role != Player) break;
        if (f.ticks == 50) out = kLeft;
        if (f.ticks == 75) {
            speak(who, 0x3c, 0x4b, false, kSpeechTiles, true);
            out = kFire;
        }
        if (f.ticks == 100) out = kRight;
        if (f.ticks < 150) break;
        start_stage();
        f.enter(Farce::Over);
        break;
    default: break;
    }
    return out;
}

// D0: in and out of the cage, with the hen and a bomber (0x44e1ec).
uint32_t Play::direct_cage(Farce& f, Actor& who, Role role)
{
    auto& switches = here_->scene.switches();
    const int x = who.body.x, phase = f.phase, ticks = f.ticks;
    uint32_t out = 0;
    const auto next = [&](int sound = 0) {
        f.next();
        if (sound) sounds_.play(sound);
    };
    const auto walk = [&](uint32_t way, int to) {
        out = way;
        if (way == kRight ? x >= f.x + to : x <= f.x + to) next();
    };
    if (role == Player) {
        switch (phase) {
        case 1:
            out = kRight;
            if (x < f.x - 200) break;
            speak(who, 0x3f, 0x50);
            f.shows_boss = true;
            next();
            break;
        case 3: out = kRight; break;
        case 4: walk(kRight, 0); break;
        case 5:
        case 11:
            if (ticks > 25) walk(kLeft, -32);
            break;
        case 6:
        case 8:
            if (ticks == 12) speak(who, 0x3e, 0x3f);
            if (ticks > 25) next(phase == 6 ? 0x48 : 0x46);
            break;
        case 7:
            if (ticks > 25) walk(kRight, -16);
            break;
        case 9:
            if (ticks > 25) walk(kRight, 32);
            break;
        case 10:
            if (ticks == 12) speak(who, 0x3e, 0x3f);
            if (ticks == 25) sounds_.play(0x4c);
            if (ticks == 50) {
                f.mark = 2;
                switches.set("mkey2", 1);
                sounds_.play(0x52);
            }
            if (ticks == 75) out = kLeft;
            if (ticks == 87) sounds_.play(0x48);
            if (ticks != 100) break;
            f.frees_hen = true;
            next();
            break;
        case 12:
            if (ticks == 25) {
                f.shows_player = false;
                f.mark = 1;
                sounds_.play(0x3d);
            } else if (ticks > 50) {
                f.mark = 3;
                switches.set("mkey2", 2);
                next(0x52);
            }
            break;
        case 20:
            if (ticks == 0) speak(who, 0x39, 0x49, true);
            if (ticks <= 75) break;
            out = kLeft;
            if (x > f.x - 32) break;
            f.shows_player = true;
            f.mark = 6;
            next(0x52);
            break;
        case 21:
            out = kRight;
            if (x < f.x + 12) break;
            out = kRight | kFire;
            speak(who, 0x3d, 0x4b);
            next();
            break;
        default: break;
        }
    } else if (role == Boss) {
        switch (phase) {
        case 2:
            if (ticks <= 12) break;
            out = kLeft;
            if (x < f.x + 48) next();
            break;
        case 3:
            if (ticks <= 12) break;
            f.shows_boss = false;
            f.mark = 1;
            next(0x3d);
            break;
        case 16:
            if (ticks <= 25) break;
            f.shows_boss = true;
            f.mark = 4;
            next(0x52);
            break;
        case 17:
            if (ticks <= 24) break;
            out = x <= f.x - 100 ? kLeft | kJump : kLeft;
            if (x > f.x - 160) break;
            who.hit |= kLeave;
            next(0x50);
            break;
        default: break;
        }
    } else if (role == Bomber) {
        if (phase == 13 && ticks > 25) {
            out = kLeft;
            if (x <= f.x - 160) {
                out = kJump;
                switches.set("mkey1", 2);
                next(0x4a);
            }
        } else if (phase == 15) {
            out = kJump;
            if (ticks > 8) {
                who.hit |= kLeave;
                next(0x50);
            }
        }
    } else if (role == Pilot) {
        if (phase == 14 && who.body.y > f.y) {
            next();
        } else if (phase == 18) {
            if (ticks == 25) out = kFire;
            if (f.struck) f.mark = 5;
            if (ticks > 50) next();
        } else if (phase == 19) {
            if (x <= f.x) {
                out = kRight;
            } else {  // it is pulled out of the picture
                who.body.x += 8;
                who.body.y -= 16;
                if (who.body.y < f.y - 200) {
                    next();
                    who.hit |= kLeave;
                }
                if (!std::exchange(f.climbed, true)) sounds_.play(0x27);
            }
        }
    } else if (role == Second && f.frees_hen) {
        out = kLeft | kJump;
        if (x <= f.x - 368) who.hit |= kLeave;
    }
    if (role == Player ? !f.shows_player : role == Boss ? !f.shows_boss : role == Extra) who.hit |= kUnseen;
    return out;
}

void Play::draw_farce(Canvas& canvas)  // 0x444938
{
    for (Farce& f : here_->farces) draw_farce(canvas, f);
}

void Play::draw_farce(Canvas& canvas, Farce& f)
{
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
