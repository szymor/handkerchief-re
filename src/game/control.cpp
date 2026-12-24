#include "game/control.h"

#include <cstdlib>

namespace hdk {

namespace {

constexpr uint32_t kShootNow = 0x200, kThrowNow = 0x400;

uint32_t walk(bool right) { return right ? kRight : kLeft; }

// What the character can do right now (0x41f612). Low byte: situation, 2-5 on
// the ground (odd: touching a wall or without footing), 6-7 on a ladder, 8 in
// the air, 9 no footing at all, 10 and up the same in water. The bits above say
// which directions are open.
uint32_t options(const Actor& a, uint8_t floor, uint32_t now)
{
    enum { kLeftOk = 0x100, kRightOk = 0x200, kUpOk = 0x400, kDownOk = 0x800 };
    const uint32_t old = a.result, def = a.def().flags;
    const bool ladder = (now & 0x20000) && (def & kCanClimb);
    if (now & 8) return 0;
    if (a.status & 2) return 1;
    uint32_t can, mode;
    if (!(floor & 0x4f)) {
        if (!(old & 0x300)) {
            if (!ladder) {
                can = 0x31300;
                mode = 9;
            } else {
                mode = old & 0xc0000 ? 7 : 6;
                can = a.right ? 0x5100 : 0x5200;
                if (!(floor & 0x41)) can |= kDownOk;
                if (!(old & 0x100000)) can |= 0x2400;
            }
        } else {
            mode = 8;
            can = a.right ? 0x31100 : 0x31200;
            if (ladder) {
                can |= old & 0x400 ? 0x4000u : 0x4400u;
                if (!(floor & 0x41)) can |= kDownOk;
            }
        }
    } else {
        mode = (old & 1 ? 2 : 3) + (floor & 4 ? 2 : 0);
        can = !(floor & 0x41) && ((def & kCanDrop) || !(floor & 8)) ? 0x33c00 : 0x33400;
        if (!(old & 0x20))
            can |= kLeftOk | kRightOk;
        else
            can |= a.right ? kLeftOk : kRightOk;
        if (ladder) can |= 0x4000;
    }
    if (now & 0x2000) {  // in water
        const uint32_t dry = can;
        mode += 8;
        if (now & 0x4000) mode = old & 1 ? 0x10 : 0x11;
        can = dry & 0xfffddfff;
        if (!(def & kCanSwim)) {
            if (!(dry & 0x4000)) can = dry & 0xfffdd3ff;
        } else {
            can |= 0x8400;
            if (old & 0x10000) can &= ~uint32_t(kUpOk);
        }
    }
    if (a.status & 4) can &= a.right ? ~uint32_t(kLeftOk) : ~uint32_t(kRightOk);
    if (!(def & kCanJump)) can &= 0xffffdfff;
    if (!(def & 0x200)) can &= 0xfffeffff;
    if (!(def & 0x400)) can &= 0xfffdffff;
    return can | mode;
}

// The wanted direction if it is open, else the other one, else 0.
uint32_t sideways(int side, uint32_t can)  // 0x41f895
{
    if (side < 0) return 0;
    const uint32_t left = can & 0x100 ? kLeft : 0u, right = can & 0x200 ? kRight : 0u;
    return side ? (right ? right : left) : (left ? left : right);
}

uint32_t upright(int side, uint32_t can)  // 0x41f8d6
{
    if (side < 0) return 0;
    const uint32_t up = can & 0x400 ? kUp : 0u, down = can & 0x800 ? kDown : 0u;
    // As in the original, "above" tries down first and "below" up first.
    return side ? (up ? up : down) : (down ? down : up);
}

// What they answer to message 4 (0x43f047, 0x43f242, 0x43fac1, 0x43fc84); the last two are boss vehicles.
constexpr uint32_t kGunPost = 0x483850, kHighGunPost = 0x483948, kStillBoss = 0x483e20, kStillerBoss = 0x483f18;

bool heavy(const Actor& a) { return a.def().traits & 0xc0000; }

}  // namespace

Post post_of(const Object& m)
{
    const Rect sight{m.rect[2], m.rect[3], m.rect[2] + m.rect[0], m.rect[3] + m.rect[1]};
    return {m.x, m.y, sight, m.num.at("c"), m.num.at("d"), uint32_t(m.num.at("flags"))};
}

Post no_post()
{
    constexpr int kAnywhere = 1 << 28;
    return {0, 0, {-0x80, -0x20, 0x80, 0x20}, kAnywhere, kAnywhere, 0};
}

Actor* first_at(const Squad& squad, const Rect& r)
{
    for (Actor* a : squad)
        if (a->touches(r)) return a;
    return nullptr;
}

PostControl::Sight PostControl::look(const Actor& self, const Squad& targets) const
{
    Sight s;
    s.from = post_.x - post_.before;
    s.to = post_.x + post_.after;
    const Rect view{self.body.x + post_.sight.left, self.body.y + post_.sight.top, self.body.x + post_.sight.right,
                    self.body.y + post_.sight.bottom};
    const Actor* target = first_at(targets, view);
    if (!target) return s;
    s.target = target;
    Rect close = self.body.rect();
    close.left -= self.body.w;
    close.right += self.body.w;
    const int dx = target->body.x - self.body.x, dy = target->body.y - self.body.y;
    const bool near = target->touches(close);
    s.far = !near && std::abs(dx) >= self.reach;
    s.side = dx < -10 ? 0 : dx > 10 ? 1 : -1;
    s.level = dy < -10 ? 0 : dy > 10 ? 1 : -1;
    return s;
}

void PostControl::start_run(const Actor& self, int ticks, Machine& machine)  // 0x443249, 0x443806
{
    stand_at(self.body);
    run_ticks_ = ticks;
    seed_ = machine.level_random();
    turn_ticks_ = (machine.level_random() & 15) + (kind_ == Runs ? 8 : 25);
    if (kind_ == Sent) turns_ = seed_;
}

uint32_t PostControl::run(const Actor& self, uint32_t can, const Squad& targets, uint32_t tick, Machine& machine)  // 0x443565
{
    gives_up = --run_ticks_ == 0;
    const uint32_t mode = can & 0xff, phase = (tick + uint32_t(seed_)) * 2;
    // The original takes x for y at the bottom.
    const Actor* const target = first_at(targets, {last_x - 0xf0, last_y - 0xf0, last_x + 0xf0, last_x + 0xf0});
    uint32_t out = 0, climb = 0;
    if (mode <= 1) {
        gives_up = true;
    } else if (mode == 8 || mode == 9) {
        out = walk(self.right);
    } else if (mode <= 17) {
        if ((mode >= 10 && mode <= 13) || mode >= 16) climb = turns_ & 1 ? uint32_t(kUp) : 0u;
        if (!(phase & 0x100)) {
            const int turn = turns_ & 3;
            out = turn < 2 ? heading_ : turn == 2 ? heading_ ^ (kLeft | kRight) : 0;
        } else if (target) {
            out = heading_ = walk(target->body.x >= last_x);
            if (mode != 3 && target->body.y < last_y) climb = kUp;
        }
        if (self.result & 0x20) out |= kJump;
        if (self.result & 0x20000) climb = target && target->body.y > last_y ? kDown : kUp;
    }
    if (--turn_ticks_ == 0) {
        ++turns_;
        turn_ticks_ = (machine.level_random() & 15) + 8;
    }
    return out | climb;
}

uint32_t PostControl::sent(const Actor& self, uint32_t now, Machine& machine)  // 0x443a14
{
    uint32_t out = walk(self.right);
    if (!run_ticks_) {
        gives_up = true;
    } else {
        --run_ticks_;
        const bool ladder = now & 0x20000;
        if (self.result & (ladder ? 0x100000 : 0x100020)) {
            gives_up = true;
        } else if (ladder) {
            out = kUp;
        } else {
            if (turns_ & 1) out |= kUp;
            if (!(turn_ticks_ & 0x1f)) out |= kJump;
        }
    }
    if (--turn_ticks_ == 0) {
        ++turns_;
        turn_ticks_ = (machine.level_random() & 15) + 25;
    }
    return out;
}

// Straight to the post, whatever is in the way; after 30 seconds it gives up.
uint32_t PostControl::errand(const Actor& self)  // 0x442f82, 0x4431db
{
    const int x = self.body.x, y = self.body.y, away = std::abs(x - post_.x);
    uint32_t out = 0;
    if (x != post_.x) out = walk(x < post_.x);
    if (y != post_.y) out |= post_.y < y ? kUp : kDown;
    if (away > 48) out |= kJump;
    arrived = away < 8;
    leaves = arrived || ++run_ticks_ > 750;
    return out;
}

uint32_t PostControl::decide(const Actor& self, uint8_t floor, uint32_t now, const Squad& targets, uint32_t tick, Machine& machine)
{
    voice_ = Silent;
    // A manned gun post only guards, whatever its soldier would do on foot.
    const uint32_t def = self.def().va;
    const int gun = def == kGunPost || def == kStillBoss || def == kStillerBoss ? 1 : def == kHighGunPost ? 2 : 0;
    if (gun || kind_ == Guard) return guard(self, look(self, targets), gun, targets, tick, machine);
    const uint32_t can = options(self, floor, now);
    uint32_t out = 0;
    switch (kind_) {
    case Area: out = area(self, can, look(self, targets), tick); break;
    case Earth: out = earth(self, can, tick, machine); break;
    case Chase: out = chase(self, can, look(self, targets), tick, machine); break;
    case Guard: break;
    case Escape: out = escape(self, can, look(self, targets), tick); break;
    case AreaEscape:  // 0x42172d
        out = tick & 0x100 ? area(self, can, look(self, targets), tick) : escape(self, can, look(self, targets), tick);
        break;
    case VehicleArea:  // 0x4218d0
        out = heavy(self) ? area(self, can, look(self, targets), tick) : escape(self, can, look(self, targets), tick);
        break;
    case Runs: out = run(self, can, targets, tick, machine); break;
    case Sent: return sent(self, now, machine);
    case Errand: return errand(self);
    case None: return 0;
    }
    last_x = self.body.x;
    last_y = self.body.y;
    return out;
}

uint32_t PostControl::area(const Actor& a, uint32_t can, const Sight& s, uint32_t tick)  // 0x420c40
{
    const uint32_t phase = tick * 2 + uint32_t(a.body.x >> 1);
    const uint32_t block = a.body.x < s.from ? kLeft : a.body.x > s.to ? kRight : 0u;
    const bool stuck = (a.result & 0x20) || (a.body.x == last_x && a.body.y == last_y);
    const bool may_rise = !heavy(a) || !(phase & 0xe0);
    const bool near_post = s.target && s.target->body.x >= s.from - a.reach && s.target->body.x <= s.to + a.reach;
    const int face = a.right;
    uint32_t out = 0, extra = 0;
    const auto go_home = [&] {
        if (hold && s.target) return;
        const int home = post_.x & ~7, x = a.body.x & ~7;
        out = home < x ? kLeft : home > x ? kRight : 0u;
    };
    bool swims = false;
    switch (can & 0xff) {
    case 6: case 7: case 14: case 15: out = walk(!a.right) | kJump; break;
    case 8: case 9: out = walk(a.right); break;
    case 10: case 12: case 16:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 2: case 4:
        if (!near_post) {
            go_home();
        } else if (s.side >= 0) {
            if (s.side != face) hold = 0;
            if (!hold && s.far) out = sideways(s.side, can);
        }
        break;
    case 11: case 13: case 17:
        if (may_rise) extra = kUp;
        swims = true;
        [[fallthrough]];
    case 3: case 5:
        if (!near_post) {
            go_home();
            break;
        }
        if (s.side >= 0) {
            if (s.side != face) hold = 0;
            if (s.side != face || (!hold && s.far)) out = sideways(s.side, can);
        }
        if (swims && s.level >= 0) extra = upright(s.level, can);
        if (stuck && !heavy(a)) out ^= kLeft | kRight;
        break;
    default: break;
    }
    out = (out | extra) & ~block;
    if (s.target && s.side == face) {
        if (!(phase & 0x30)) out |= kShootNow;
        if (!(phase & 0x60)) out |= kThrowNow;
    }
    if (hold) --hold;
    return out;
}

uint32_t PostControl::guard(const Actor& a, const Sight& s, int gun, const Squad& targets, uint32_t tick, Machine& machine)  // 0x41fcf8
{
    const uint32_t phase = tick * 2 + uint32_t(post_.x >> 1);
    uint32_t out = 0;
    if (!s.target) {
        if (gun < 2 || (phase & 0x7f)) return 0;
        const Rect above{a.body.x + post_.sight.left, a.body.y + post_.sight.top - 0xa0, a.body.x + post_.sight.right,
                         a.body.y + post_.sight.bottom - 0xa0};
        if (!first_at(targets, above)) return 0;
        out = kJump;
    }
    if (!(phase & 0x20)) out |= kShootNow;
    if (!(phase & 0x60)) out |= kThrowNow;
    if (s.side >= 0 && s.side != int(a.right)) {
        speak(Alert, machine.random() & 3);
        out |= walk(s.side);
    }
    return out;
}

uint32_t PostControl::escape(const Actor& a, uint32_t can, const Sight& s, uint32_t tick)  // 0x421032
{
    constexpr uint32_t kSideways = kLeft | kRight;
    const uint32_t phase = tick * 2 + uint32_t(a.body.x >> 1);
    uint32_t want = 0, block = 0, out = 0, extra = 0;
    if (a.body.x < s.from)
        want = kRight, block = kLeft;
    else if (a.body.x > s.to)
        want = kLeft, block = kRight;
    const int face = a.right, home = post_.x & ~7, x = a.body.x & ~7;
    const bool may_rise = !heavy(a) || !(phase & 0xe0);
    const uint32_t homewards = home < x ? kLeft : home > x ? kRight : 0u;
    bool swims = false;
    switch (can & 0xff) {
    case 6: case 7: case 14: case 15: out = walk(!a.right) | kJump; break;
    case 8: case 9: out = walk(a.right); break;
    case 10: case 12: case 16:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 2: case 4:
        if (!s.target)
            out = homewards;
        else if (s.side >= 0 && (!s.far || ((phase & 0x40) && home == x)))
            out = sideways(s.side, can) ^ kSideways;
        else if (s.side >= 0 && s.side != face)
            out = sideways(s.side, can);
        break;
    case 11: case 13: case 17:
        if (may_rise) extra = kUp;
        swims = true;
        [[fallthrough]];
    case 3: case 5:
        if (!s.target) {
            out = homewards;
            break;
        }
        if (s.side >= 0 && s.side != face) {
            out = sideways(s.side, can) ^ kSideways;
            if (swims && s.level >= 0) extra = upright(s.level, can) ^ (kUp | kDown);
        }
        if (((a.result & 0x20) || (a.body.x == last_x && a.body.y == last_y)) && !heavy(a)) out &= ~kSideways, extra = 0;
        break;
    default: break;
    }
    out |= extra;
    if (block) {
        out &= ~block;
        if (phase & 0x20) out |= want | kJump;
    }
    if (s.target && s.side == face) {
        if (!(phase & 0x30)) out |= kShootNow;
        if (!(phase & 0x60)) out |= kThrowNow;
    }
    if (hold) --hold;
    return out;
}

uint32_t PostControl::earth(const Actor& a, uint32_t can, uint32_t tick, Machine& machine)  // 0x41f917
{
    const uint32_t phase = tick * 2 + uint32_t(post_.x >> 1), mode = can & 0xff;
    uint32_t want = 0, block = 0, out = 0, extra = 0;
    if (a.body.x < post_.x - post_.before)
        want = kRight, block = kLeft;
    else if (a.body.x > post_.x + post_.after)
        want = kLeft, block = kRight;
    if (phase & 0x10) want = 0;
    const bool may_rise = !heavy(a) || !(phase & 0xe0);
    switch (mode) {
    case 6: case 7: case 14: case 15: out = walk(!a.right) | kJump; break;
    case 8: case 9: out = block ? want : walk(a.right); break;
    case 10: case 12: case 16:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 2: case 4:
        if (phase & 0x3f) break;
        speak(Idle, !(machine.random() & 15));
        if (block) {
            out = want;
        } else {
            out = sideways(phase & 1, can);
            if (!out) extra = upright(phase & 1, can);
        }
        break;
    case 11: case 13: case 17:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 3: case 5:
        if (!(phase & 0x300)) break;
        if (!block)
            out = walk(a.right);
        else if (post_.flags & 0x10)
            out = want;
        if (mode == 3 && (phase & 0x20)) out |= kUp;
        if ((a.result & 0x20) || (a.body.x == last_x && a.body.y == last_y)) out ^= kLeft | kRight;
        break;
    default: break;
    }
    out = (out | extra) & ~block;
    if (phase & 0x600) {
        if (phase & 0x10) out |= kShootNow;
        if (phase & 0x80) out |= kThrowNow;
    }
    if (!(phase & 0xff)) out |= kJump;
    return out;
}

uint32_t PostControl::chase(const Actor& a, uint32_t can, const Sight& s, uint32_t tick, Machine& machine)  // 0x420519
{
    const uint32_t phase = tick * 2 + uint32_t(post_.x >> 1), mode = can & 0xff;
    uint32_t want = 0, block = 0, out = 0, extra = 0;
    if (a.body.x < s.from)
        want = kRight, block = kLeft;
    else if (a.body.x > s.to)
        want = kLeft, block = kRight;
    const int face = a.right;
    const bool hunt = (phase & 0x100) && s.target;
    const bool may_rise = !heavy(a) || !(phase & 0xe0);
    switch (mode) {
    case 6: case 7: case 14: case 15: out = walk(!a.right) | kJump; break;
    case 8: case 9: out = block ? want : walk(a.right); break;
    case 10: case 12: case 16:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 2: case 4:
        if (!(phase & 0x60)) break;
        if (hunt) {
            if (s.side < 0 || s.side == face) break;
            speak(Alert, machine.random() & 3);
            out = sideways(s.side, can);
        } else if (block) {
            out = want;
        } else {
            if (!extra) extra = upright(machine.level_random() & 1, can);
            speak(Idle, !(machine.random() & 3));
        }
        break;
    case 11: case 13: case 17:
        if (may_rise) extra = kUp;
        [[fallthrough]];
    case 3: case 5:
        if (!(phase & 0x60)) break;
        if (hunt) {
            if (s.side >= 0 && s.side != face) {
                out = sideways(s.side, can);
                speak(Alert, machine.random() & 3);
            }
            if (mode != 3 && s.level >= 0) extra = upright(s.level, can);
        } else {
            if (!block)
                out = walk(a.right);
            else if (post_.flags & 0x10)
                out = want;
            if (!extra) {
                if (mode == 3) {
                    if (phase & 0x20) extra = kUp;
                } else if ((phase & 0x300) == 0x100) {
                    extra = kUp;
                } else if ((phase & 0x300) == 0x300) {
                    extra = kDown;
                }
            }
        }
        if (!heavy(a) && ((a.result & 0x20) || (a.body.x == last_x && a.body.y == last_y))) out ^= kLeft | kRight;
        break;
    default: break;
    }
    out = (out | extra) & ~block;
    if (s.target && s.side == face) {
        if (!(phase & 0x10)) out |= kShootNow;
        if (!(phase & 0x60)) out |= kThrowNow;
    }
    return out;
}

}  // namespace hdk
