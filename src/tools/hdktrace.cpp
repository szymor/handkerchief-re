// Compares the port's character movement with a log of the original made by
// tools/oracle. Every tick starts from the original's state, so one difference
// does not hide the next; --fight does the same for enemies and projectiles
// (needs LOG.obj too); --run lets the port run on by itself.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/control.h"
#include "game/item.h"
#include "game/scene.h"
#include "game/shot.h"

using namespace hdk;

namespace {

struct Record {  // as in tools/oracle/oracle.c
    int32_t tick;
    uint32_t input;
    int32_t random_index, random_step, camera_x, camera_y;
    uint32_t actor_at;
    uint8_t actor[0x140];
    int32_t i32(size_t at) const
    {
        int32_t v;
        std::memcpy(&v, actor + at, 4);
        return v;
    }
    uint32_t u32(size_t at) const { return uint32_t(i32(at)); }
};

void load(Actor& a, const Record& r)
{
    a.set_definition(r.u32(0x78));
    a.body = {r.i32(0x18), r.i32(0x1c), r.i32(0x20), r.i32(0x24), r.i32(0x28), r.i32(0x2c)};
    a.right = r.actor[0x70];
    a.status = r.u32(0x80);
    a.cold = r.i32(0x84);
    a.poison = r.i32(0x88);
    a.health = r.i32(0x8c);
    a.stunned = r.actor[0x96];
    a.shoot_ticks = r.actor[0x94];
    a.throw_ticks = r.actor[0x95];
    a.fall_speed = r.i32(0xa8);
    a.fraction_x = r.i32(0xac);
    a.fraction_y = r.i32(0xb0);
    a.floor = r.actor[0xf4];
    a.floor_before = r.actor[0xf5];
    a.floor_y = r.i32(0xf8);
    a.state = Move(r.i32(0xfc));
    a.result = r.u32(0x100);
    a.hit = r.u32(0x108) & 0xffff0000;  // the update clears the low half
    a.frame = r.u32(0x44);
    a.tile_base = r.u32(0x40);
    a.anim.sequence = r.u32(0x58);
    a.anim.ticks = r.actor[0x5c];
    a.anim.left = r.actor[0x5d];
    a.anim.flags = uint16_t(r.u32(0x5c) >> 16);
    a.anim.index = r.i32(0x60);
    a.anim.set = r.u32(0x64);
    a.anim.pose = r.i32(0x68);
    a.anim.variant = r.i32(0x6c);
    a.anim.slope = r.i32(0x74);
}

// Names what differs; empty when nothing does.
std::string compare(const Actor& a, const Record& r)
{
    std::string out;
    const auto check = [&](const char* name, long ours, long original) {
        char text[80];
        std::snprintf(text, sizeof text, " %s %lx/%lx", name, ours, original);
        if (ours != original) out += text;
    };
    check("x", a.body.x, r.i32(0x18));
    check("y", a.body.y, r.i32(0x1c));
    check("right", a.right, r.actor[0x70]);
    if (a.health == 0) check("health", 0, r.i32(0x8c));  // damage is not part of movement
    check("shoot", a.shoot_ticks, r.actor[0x94]);
    check("throw", a.throw_ticks, r.actor[0x95]);
    check("fall", a.fall_speed, r.i32(0xa8));
    check("fx", a.fraction_x, r.i32(0xac));
    check("fy", a.fraction_y, r.i32(0xb0));
    check("floor", a.floor, r.actor[0xf4]);
    check("floor_before", a.floor_before, r.actor[0xf5]);
    check("floor_y", a.floor_y, r.i32(0xf8));
    check("state", int(a.state), r.i32(0xfc));
    check("result", a.result, r.u32(0x100));
    check("frame", a.frame, r.u32(0x44));
    check("base", a.tile_base, r.u32(0x40));
    check("seq", a.anim.sequence, r.u32(0x58));
    check("index", a.anim.index, r.i32(0x60));
    check("left", a.anim.left, r.actor[0x5d]);
    check("pose", a.anim.pose, r.i32(0x68));
    check("slope", a.anim.slope, r.i32(0x74));
    return out;
}

struct Thing {  // an object from LOG.obj
    int kind = 0, list = 0;
    uint32_t at = 0;
    std::vector<uint8_t> bytes;
    uint32_t u32(size_t o) const
    {
        uint32_t v = 0;
        if (o + 4 <= bytes.size()) std::memcpy(&v, bytes.data() + o, 4);
        return v;
    }
    int i32(size_t o) const { return int(u32(o)); }
};

std::vector<std::vector<Thing>> load_things(const std::string& path)
{
    std::vector<std::vector<Thing>> out;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot read " + path);
    for (int32_t head[5]; std::fread(head, sizeof head, 1, f) == 1;) {
        if (head[3] < 0 || head[3] > 4096 || head[0] < 0 || head[0] > 1000000) break;
        Thing t{head[1], head[2], uint32_t(head[4]), std::vector<uint8_t>(size_t(head[3]))};
        if (std::fread(t.bytes.data(), t.bytes.size(), 1, f) != 1) break;
        if (out.size() <= size_t(head[0])) out.resize(size_t(head[0]) + 1);
        out[size_t(head[0])].push_back(std::move(t));
    }
    std::fclose(f);
    if (!out.empty()) out.pop_back();  // may be cut short
    return out;
}

Record as_record(const Thing& t)
{
    Record r{};
    std::memcpy(r.actor, t.bytes.data(), std::min<size_t>(0x120, t.bytes.size()));
    return r;
}

struct Fight {
    const Assets& assets;
    Machine& machine;
    Scene& scene;
    const Motions& motions;
    const std::vector<Record>& log;
    std::vector<std::vector<Thing>> things;
    std::map<uint32_t, Post> posts;
    Armoury armoury{assets.exe};
    int shown = 0, enemies = 0, enemies_wrong = 0, shots = 0, shots_wrong = 0, kills = 0, hits = 0, fired = 0, player_hits = 0, touches = 0, player_wrong = 0;
    int thrown = 0, bounces = 0, burns = 0, blasts = 0, blasts_wrong = 0;
    int items = 0, items_wrong = 0, dropped = 0, taken = 0;
    Weapon flight = item_flight(assets.exe);
    bool immune = false;  // the recording was made with HDK_SAFE

    static constexpr uint32_t kShotClass = 0x46ed68, kSoldier = 0x470150, kGunner = 0x470250, kBomber = 0x4701d0, kBlastClass = 0x46e608;
    static constexpr uint32_t kControls[3] = {0x46e9f8, 0x46e938, 0x46e9b8};

    void complain(size_t tick, const std::string& what)
    {
        if (shown++ < 25) std::printf("tick %zu %s\n", tick, what.c_str());
    }
    // Projectiles that roll or bounce on floors are not ported yet.
    bool ported(const Thing& t) { return t.u32(0) == kShotClass && !(armoury.get(t.u32(0x84))->ball_flags & 0xd00); }

    Shot shot(const Thing& t)
    {
        Shot s;
        s.weapon = armoury.get(t.u32(0x84));
        s.body = {t.i32(0x18), t.i32(0x1c), t.i32(0x20), t.i32(0x24), t.i32(0x28), t.i32(0x2c)};
        s.fraction_x = t.i32(0x54), s.fraction_y = t.i32(0x58);
        s.vx = t.i32(0x5c), s.vy = t.i32(0x60);
        s.life = t.i32(0x64);
        s.wet = t.u32(0x68) & 1;
        s.bounced = t.u32(0x68) & 8;
        s.extra_stops = t.bytes[0x6d];
        s.floor_y = t.i32(0x70);
        s.damage = t.i32(0x8c);
        s.anim.sequence = t.u32(0x78);
        s.anim.ticks = t.bytes[0x7c], s.anim.left = t.bytes[0x7d];
        s.anim.index = t.i32(0x80);
        s.frame = t.u32(0x44);
        return s;
    }

    Item item(const Thing& t)
    {
        const uint8_t index = machine.level_random_index;
        Item i(load_item(assets.exe, t.u32(0x74)), flight, {t.i32(0x18), t.i32(0x1c), t.i32(0x20), t.i32(0x24), t.i32(0x28), t.i32(0x2c)}, 1,
               t.bytes[0x6d], t.i32(0x70), machine);
        machine.level_random_index = index;
        i.ball.fraction_x = t.i32(0x54), i.ball.fraction_y = t.i32(0x58);
        i.ball.vx = t.i32(0x5c), i.ball.vy = t.i32(0x60);
        i.ball.life = t.i32(0x64);
        i.ball.wet = t.u32(0x68) & 1;
        i.ball.rolling = t.u32(0x68) & 2;
        i.ball.bounced = t.u32(0x68) & 8;
        i.landed = t.u32(0x68) & 0x80;
        return i;
    }

    void compare_items(size_t t, const std::vector<Item>& lying, const std::vector<Thing>& after)
    {
        size_t real = 0;
        for (const Thing& n : after) {
            if (n.kind != 3) continue;
            ++real, ++items;
            const Item r = item(n);
            const bool found = std::any_of(lying.begin(), lying.end(), [&](const Item& i) {
                return i.ball.body.x == r.ball.body.x && i.ball.body.y == r.ball.body.y && i.ball.vx == r.ball.vx && i.ball.vy == r.ball.vy &&
                       i.ball.fraction_x == r.ball.fraction_x && i.ball.fraction_y == r.ball.fraction_y && i.ball.life == r.ball.life &&
                       i.ball.rolling == r.ball.rolling && i.ball.bounced == r.ball.bounced && i.landed == r.landed && i.frame == n.u32(0x44) &&
                       i.ball.floor_y == r.ball.floor_y && i.ball.extra_stops == r.ball.extra_stops;
            });
            if (found) continue;
            char text[160];
            std::snprintf(text, sizeof text, "original item at %d,%d speed %x,%x life %d state %x floor %d,%x: missing", r.ball.body.x, r.ball.body.y,
                          unsigned(r.ball.vx), unsigned(r.ball.vy), r.ball.life, n.u32(0x68), r.ball.floor_y, r.ball.extra_stops);
            ++items_wrong, complain(t, text);
            for (const Item& i : lying) {
                std::snprintf(text, sizeof text, "   ours at %d,%d speed %x,%x life %d rolling %d landed %d bounced %d floor %d,%x", i.ball.body.x, i.ball.body.y,
                              unsigned(i.ball.vx), unsigned(i.ball.vy), i.ball.life, i.ball.rolling, i.landed, i.ball.bounced, i.ball.floor_y, i.ball.extra_stops);
                complain(t, text);
            }
        }
        if (real != lying.size()) ++items_wrong, complain(t, "number of items differs");
    }

    // The log does not say which weapon an explosion came from; only grenades
    // explode in the levels compared so far.
    Blast blast(const Thing& t)
    {
        Blast b;
        b.weapon = armoury.get(0x48241c);
        b.x = t.i32(0x18), b.y = t.i32(0x1c);
        b.area = {t.i32(0x30), t.i32(0x34), t.i32(0x38), t.i32(0x3c)};
        b.damage = t.i32(0x68);
        b.right = t.bytes[0x70];
        b.anim.sequence = t.u32(0x50 + 4);
        b.anim.ticks = t.bytes[0x58], b.anim.left = t.bytes[0x59];
        b.anim.index = t.i32(0x5c);
        b.frame = t.u32(0x44);
        return b;
    }

    void weather(size_t t)
    {
        for (const Thing& o : things[t ? t - 1 : 0])
            if (o.kind == 0) machine.level_random_index = uint8_t(o.u32(0x1c));
        scene.step_weather();
    }

    void tick(size_t t)
    {
        weather(t);
        const auto& before = things[t - 1];
        const auto& after = things[t];
        Actor player(motions, log[t - 1].u32(0x78), 0, 0);
        load(player, log[t - 1]);
        std::vector<Actor> soldiers;
        std::vector<const Thing*> sources;
        uint32_t now = 0;
        for (const Thing& o : after)
            if (o.kind == 0) now = o.u32(0x18);
        for (const Thing& o : before) {
            if (o.kind != 1) continue;
            Actor a(motions, o.u32(0x78), 0, 0);
            const Record r = as_record(o);
            load(a, r);
            a.max_health = o.i32(0x90);
            a.weapon = armoury.get(a.def().weapon);
            if (o.u32(0) == kBomber) {
                a.weapon = armoury.get(a.def().side_arm);
                a.bombs = armoury.get(a.def().weapon);
                a.shoots_crouched = true;
                a.reach = 0xb4;
            }
            soldiers.push_back(std::move(a));
            sources.push_back(&o);
        }
        std::vector<Shot> flying[2];
        std::vector<Blast> burning[2];
        const Wind wind{scene.conditions().wind, scene.conditions().wind_dir == 1};
        std::vector<Item> lying;
        for (const Thing& o : before)
            if (o.kind == 3) lying.push_back(item(o));
        std::erase_if(lying, [&](Item& i) {
            if (!i.fly(scene.rock(), wind)) return true;
            if (i.takeable() && player.touches(i.ball.body.rect())) return ++taken, true;
            return i.land(scene.rock()) == Item::Gone;
        });
        for (const Thing& o : before)
            if (o.kind == 2 && o.list <= 1 && o.u32(0) == kBlastClass) burning[o.list].push_back(blast(o));
        std::vector<bool> struck(soldiers.size());
        for (const Thing& o : before) {
            if (o.kind != 2 || o.list > 1 || !ported(o)) continue;
            Shot s = shot(o);
            if (!s.fly(scene.rock(), wind)) continue;
            bool gone = false;
            const auto strike = [&](Actor& target) {
                if (gone || !target.touches(s.body.rect())) return;
                const uint32_t effect = target.take_hit(s.weapon->damage_kind, s.damage, s.vx > 0);
                if (effect & Actor::kNoEffect) return;
                gone = true;
                ++hits;
                if (s.explodes() && !(effect & 0x10)) burning[o.list].emplace_back(motions, s, s.hit_x(target.body), s.hit_y(target.body));
            };
            if (o.list == 0) {
                strike(player);
                if (gone) {
                    ++player_hits;
                    for (size_t i = 0; i < soldiers.size(); ++i)
                        if (sources[i]->u32(0x12c) == o.u32(0x90)) struck[i] = true;
                }
            }
            for (size_t i = 0; o.list == 1 && i < soldiers.size(); ++i) strike(soldiers[i]);
            if (gone) continue;
            const Shot::End end = s.land(motions, scene.rock());
            if (end == Shot::Flying || end == Shot::Bounced) flying[o.list].push_back(s);
            if (end == Shot::Bounced) ++bounces;
            if (end == Shot::HitWall && s.explodes()) burning[o.list].emplace_back(motions, s, s.body.x, s.body.y);
        }
        for (int list = 0; list < 2; ++list)
            std::erase_if(burning[list], [&](Blast& b) {
                const auto burn = [&](Actor& who) {
                    if (!b.damage || !who.touches(b.area)) return false;
                    who.take_hit(b.weapon->blast_kind, b.damage, b.right);
                    ++burns;
                    return true;
                };
                if (list == 0)
                    burn(player);
                else
                    for (Actor& a : soldiers)
                        if (burn(a)) break;
                return !b.update(motions);
            });
        for (size_t i = 0; i < soldiers.size(); ++i) {
            Actor& a = soldiers[i];
            const Thing& o = *sources[i];
            int kind = -1;
            for (int k = 0; k < 3; ++k)
                if (o.u32(0x120) == kControls[k]) kind = k;
            if ((o.u32(0) != kSoldier && o.u32(0) != kGunner && o.u32(0) != kBomber) || kind < 0) continue;
            const Post post = find_post(o);
            PostControl control(PostControl::Kind(kind), post);
            control.last_x = o.i32(0x130), control.last_y = o.i32(0x134);
            control.hold = kind == PostControl::Area ? o.i32(0x140) : 0;
            if (struck[i]) control.on_target_hit();
            uint32_t wish = 0;
            a.begin_tick();
            a.move(scene.rock(), [&](uint8_t floor, uint32_t result) {
                return wish = control.decide(a, floor, result, &player, now, machine);
            });
            if (a.launched) ++fired, flying[0].emplace_back(motions, *a.weapon, *a.launched);
            if (a.thrown) ++thrown, flying[0].emplace_back(motions, *a.bombs, *a.thrown);
            if (a.press(player)) ++touches;
            ++enemies;
            const Thing* same = nullptr;
            for (const Thing& n : after)
                if (n.kind == 1 && n.at == o.at) same = &n;
            char name[64];
            std::snprintf(name, sizeof name, "%s at %d (control %d):", o.u32(0) == kSoldier ? "soldier" : o.u32(0) == kBomber ? "bomber" : "gunner", o.i32(0x18), kind);
            if (!same || !a.health) {
                if (same || a.health) ++enemies_wrong, complain(t, name + std::string(same ? " should live" : " should die"));
                ++kills;
                const size_t had = lying.size();
                // Scenery that is not ported yet also takes random numbers, so
                // find the position from where the original stood afterwards.
                for (const Thing& n : after)
                    if (n.kind == 0) machine.level_random_index = uint8_t(n.u32(0x1c) - 3 * uint32_t(std::abs(a.def().drops_money)));
                drop_items(assets.exe, flight, a, lying, machine);
                dropped += int(lying.size() - had);
                continue;
            }
            std::string d = compare(a, as_record(*same));
            char text[80];
            std::snprintf(text, sizeof text, " wish %x/%x", wish, same->u32(0x138));
            if (wish != same->u32(0x138)) d += text;
            std::snprintf(text, sizeof text, " health %x/%x", unsigned(a.health), same->u32(0x8c));
            if (a.health != same->i32(0x8c)) d += text;
            if (!d.empty()) ++enemies_wrong, complain(t, name + d);
        }
        KeyControl keys(log[t - 1].actor[0x103] & 0x20);
        player.weapon = armoury.get(player.def().weapon);
        player.begin_tick();
        const uint32_t input = keys.actions(log[t].input, log[t - 1].u32(0x100));
        const Rect stood = player.body.rect();
        player.move(scene.rock(), [&](uint8_t, uint32_t) { return input; });
        if (player.health) {
            const std::optional<Pond> pond = player.result & 0x2000 ? scene.pond_at(stood) : std::nullopt;
            player.end_tick(pond ? &*pond : nullptr);
        }
        if (!immune && player.health != log[t].i32(0x8c)) {
            char text[80];
            std::snprintf(text, sizeof text, "player health %x/%x, was %x", unsigned(player.health), log[t].u32(0x8c), log[t - 1].u32(0x8c));
            ++player_wrong, complain(t, text);
        }
        if (player.launched) ++fired, flying[1].emplace_back(motions, *player.weapon, *player.launched);

        for (int list = 0; list < 2; ++list) {
            size_t real = 0;
            for (const Thing& n : after) {
                if (n.kind != 2 || n.list != list || n.u32(0) != kBlastClass) continue;
                ++real;
                const Blast r = blast(n);
                const bool found = std::any_of(burning[list].begin(), burning[list].end(), [&](const Blast& b) {
                    return b.x == r.x && b.y == r.y && b.damage == r.damage && b.frame == r.frame && b.anim.index == r.anim.index &&
                           b.right == r.right && b.area.left == r.area.left && b.area.bottom == r.area.bottom;
                });
                ++blasts;
                if (!found) ++blasts_wrong, complain(t, "original explosion at " + std::to_string(r.x) + "," + std::to_string(r.y) + " missing");
            }
            if (real != burning[list].size()) ++blasts_wrong, complain(t, "number of explosions differs");
        }

        compare_items(t, lying, after);

        // Bullets of soldiers that are not ported yet are left out on both sides.
        for (int list = 0; list < 2; ++list) {
            std::vector<const Thing*> real;
            for (const Thing& n : after)
                if (n.kind == 2 && n.list == list && ported(n)) real.push_back(&n);
            std::vector<bool> used(real.size());
            for (const Shot& s : flying[list]) {
                ++shots;
                bool found = false;
                for (size_t i = 0; i < real.size() && !found; ++i) {
                    const Thing& n = *real[i];
                    if (used[i] || n.u32(0x84) == 0 || armoury.get(n.u32(0x84)) != s.weapon) continue;
                    if (s.body.x == n.i32(0x18) && s.body.y == n.i32(0x1c) && s.vx == n.i32(0x5c) && s.vy == n.i32(0x60) &&
                        s.fraction_x == n.i32(0x54) && s.fraction_y == n.i32(0x58) && s.life == n.i32(0x64) && s.damage == n.i32(0x8c) &&
                        s.frame == n.u32(0x44) && s.extra_stops == n.bytes[0x6d] && s.floor_y == n.i32(0x70))
                        used[i] = found = true;
                }
                if (found) continue;
                ++shots_wrong;
                char text[120];
                std::snprintf(text, sizeof text, "shot of list %d at %d,%d speed %x,%x life %d damage %x: not in the original", list,
                              s.body.x, s.body.y, unsigned(s.vx), unsigned(s.vy), s.life, unsigned(s.damage));
                complain(t, text);
            }
            for (size_t i = 0; i < real.size(); ++i) {
                if (used[i]) continue;
                ++shots_wrong;
                char text[120];
                std::snprintf(text, sizeof text, "original shot of list %d at %d,%d speed %x,%x life %d damage %x: missing", list,
                              real[i]->i32(0x18), real[i]->i32(0x1c), real[i]->u32(0x5c), real[i]->u32(0x60), real[i]->i32(0x64), real[i]->u32(0x8c));
                complain(t, text);
            }
        }
    }

    // The log does not hold the post; the level has only a few, so take the
    // nearest with the same behaviour whose stretch could hold the soldier.
    Post find_post(const Thing& o)
    {
        static const char* const kNames[3] = {"CCtrlArea", "CCtrlEarth", "CCtrlChase"};
        const auto known = posts.find(o.at);
        if (known != posts.end()) return known->second;
        const Object* best = nullptr;
        for (const Object& m : scene.level().enemies.children) {
            if (m.text.at("leader") != (o.u32(0) == kSoldier ? "CAPistol" : o.u32(0) == kBomber ? "CABomber" : "CAGunner")) continue;
            for (int k = 0; k < 3; ++k)
                if (o.u32(0x120) == kControls[k] && m.text.at("controller") == kNames[k] &&
                    (!best || distance(m, o) < distance(*best, o)))
                    best = &m;
        }
        if (!best) throw std::runtime_error("no post for a soldier");
        return posts[o.at] = post_of(*best);
    }
    static int distance(const Object& m, const Thing& o) { return std::abs(m.x - o.i32(0x18)) + std::abs(m.y - o.i32(0x1c)); }
};

}  // namespace

int main(int argc, char** argv)
try {
    if (argc < 4) {
        std::fprintf(stderr, "usage: hdktrace GAME_DIR LEVEL LOG [FIRST_TICK [--run|--fight]]\n");
        return 2;
    }
    Assets assets(argv[1]);
    Machine machine(assets.exe);
    Scene scene(assets, machine, load_level(find_nocase(assets.root, std::string("System/") + argv[2] + ".hdk")));
    const Motions motions(assets.exe);
    std::vector<Record> log;
    if (std::FILE* f = std::fopen(argv[3], "rb")) {
        for (Record r; std::fread(&r, sizeof r, 1, f) == 1;) log.push_back(r);
        std::fclose(f);
    }
    if (log.size() < 2) throw std::runtime_error("the log is empty");

    int shown = 0, wrong = 0, ticks = 0;
    const auto run = [&](size_t first, bool restart) {
        Actor a(motions, log[first].u32(0x78), 0, 0);
        KeyControl keys(log[first].actor[0x103] & 0x20);
        load(a, log[first]);
        Armoury armoury(assets.exe);
        a.weapon = armoury.get(a.def().weapon);
        for (size_t i = first + 1; i < log.size() && log[i].actor_at; ++i) {
            const Record& r = log[i];
            const uint32_t actions = keys.actions(log[i].input, log[i - 1].u32(0x100));
            if (restart) load(a, log[i - 1]);
            a.set_definition(r.u32(0x78));
            a.intent = a.effects = 0;
            a.launched.reset();
            // Damage comes from outside the movement code, so take it from the log.
            a.hit = (a.hit & ~0x30u) | (r.u32(0x100) & 0x8000000 ? 0x20u : 0) | (r.u32(0x100) & 0x4000000 ? 0x10u : 0);
            if (!log[i - 1].i32(0x8c)) break;
            a.move(scene.rock(), [&](uint8_t, uint32_t) { return actions; });
            a.hit = 0;
            ++ticks;
            const std::string d = compare(a, r);
            if (d.empty()) continue;
            ++wrong;
            if (shown++ < 25) std::printf("tick %d input %x:%s\n", r.tick, r.input, d.c_str());
            if (!restart) break;
        }
    };
    const size_t first = argc > 4 ? std::stoul(argv[4]) : 0;
    if (first + 1 >= log.size()) throw std::runtime_error("the log ends before that tick");
    if (argc > 5 && std::string(argv[5]) == "--fight") {
        Fight f{assets, machine, scene, motions, log, load_things(std::string(argv[3]) + ".obj"), {}};
        f.immune = std::all_of(log.begin() + long(first), log.end(), [&](const Record& r) { return !r.actor_at || r.i32(0x8c) == log[first].i32(0x8c); });
        for (size_t t = 0; t <= first && t < f.things.size(); ++t) f.weather(t);
        for (size_t t = first + 1; t < std::min(log.size(), f.things.size()) && log[t].actor_at; ++t) f.tick(t);
        std::printf("soldier ticks %d, %d differ; shot ticks %d, %d differ; %d shots fired, %d hits, %d kills; %d thrown, %d bounces, explosion ticks %d, %d differ, burnt %d; player shot %d times, touched %d ticks, health %d differ%s\n%d dropped, %d taken, item ticks %d, %d differ\n", f.enemies, f.enemies_wrong,
                    f.shots, f.shots_wrong, f.fired, f.hits, f.kills, f.thrown, f.bounces, f.blasts, f.blasts_wrong, f.burns, f.player_hits, f.touches, f.player_wrong, f.immune ? " (immune: not compared)" : "",
                    f.dropped, f.taken, f.items, f.items_wrong);
        return f.enemies_wrong || f.shots_wrong || f.blasts_wrong || f.player_wrong || f.items_wrong;
    }
    run(first, argc < 6);
    std::printf("%d ticks compared, %d differ\n", ticks, wrong);
    return wrong != 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "hdktrace: %s\n", e.what());
    return 1;
}
