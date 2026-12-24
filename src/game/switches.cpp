#include "game/switches.h"

#include <algorithm>

namespace hdk {

namespace {

constexpr int kSpeed = 0x8000;  // half a pixel per tick

}  // namespace

void Switches::Switch::set(int v)  // 0x444ece
{
    if (!moves)
        plain = v;
    else if (v >= 0 && v <= 2)
        target = levels[v];
}

void Switches::Switch::jump()  // 0x444ef7
{
    now = target;
    fraction = 0;
    shown = now + place;
}

void Switches::Switch::step()  // 0x444fa0, 0x444d16
{
    if (!moves) return;
    shown = now + place;
    if (now == target) return;
    fraction += kSpeed;
    const int by = fraction >> 16;
    fraction &= 0xffff;
    now = now < target ? std::min(now + by, target) : std::max(now - by, target);
    if (now == target) fraction = 0;
}

void Switches::add_height(const std::string& name, Kind kind, int start, int low, int mid, int high)
{
    Switch s{kind, true, 0, start, start, 0, {low, mid, high}};
    s.shown = start;
    all_[name] = s;
}

Switches::Switches(const Level& level)
{
    for (const char* name : {"key", "clear", "f_gA0", "f_gB0", "f_gC0", "f_gD0", "f_gE0", "f_gF0", "f_gG0", "f_gH0", "f_gI0", "f_gJ0"})
        all_[name] = {Plain};
    for (const char* name : {"skey", "nurse", "mkey0", "mkey1", "mkey2", "tmp0", "tmp1", "tmp2"}) all_[name] = {Stage};
    all_["def"] = {Plain};  // what everything without a switch refers to (CTmpFlg); its water is full
    add_height("water0", Plain, 0, 300, 150, 0);

    for (const int size : {40, 60, 80, 120}) {
        const std::string n = std::to_string(size);
        for (const char* which : {"a", "b"}) add_height("w" + n + which, Rain, 0, size * 2, size, 0);
        if (size == 120) break;
        add_height("wind_" + n + "a", Wind, size * 2, size * 2, size, 0);
        add_height("wind_" + n + "z", Wind, 0, 0, size, size * 2);
        add_height("windLR_" + n + "a", WindDirection, size, size * 2, size, 0);
        add_height("windLR_" + n + "z", WindDirection, size, 0, size, size * 2);
    }
    for (const auto& [prefix, kind] : {std::pair{"f_key", Key}, std::pair{"f_clear", Clear}})
        for (const int size : {40, 80, 160}) {
            const std::string n = prefix + std::to_string(size);
            const int top = size == 160 ? 320 : size * 2;
            add_height(n + "a", kind, 0, top, size, 0);
            add_height(n + "z", kind, size == 160 ? 320 : 160, 0, size, top);
        }
    for (const int size : {80, 120, 160}) {
        const std::string n = "skey" + std::to_string(size);
        add_height(n + "a", Stage, size * 2, size * 2, size, 0);
        add_height(n + "z", Stage, 0, 0, size, size * 2);
    }
    add_height("tmp80l", Stage, 160, 160, 80, 0);
    add_height("tmp80m", Stage, 80, 160, 80, 0);
    add_height("tmp80h", Stage, 0, 160, 80, 0);
    add_height("tmp80ll", Stage, 0, 0, 80, 160);
    add_height("tmp80mm", Stage, 80, 0, 80, 160);
    add_height("tmp80hh", Stage, 160, 0, 80, 160);
    find_places(level);
    continue_from(*this);
}

int Switches::value(const std::string& name) const
{
    const auto s = all_.find(name);
    return s == all_.end() ? 0 : s->second.value();
}

std::optional<int> Switches::height(const std::string& name) const
{
    const auto s = all_.find(name);
    if (s == all_.end()) return {};
    return s->second.moves ? s->second.shown : s->second.plain;
}

void Switches::set(const std::string& name, int value)
{
    const auto s = all_.find(name);
    if (s != all_.end()) s->second.set(value);
}

void Switches::set_all(const std::string& start, int value)
{
    for (auto& [name, s] : all_)
        if (name.compare(0, start.size(), start) == 0) s.set(value);
}

bool Switches::operate(const std::string& name, int how)
{
    const auto s = all_.find(name);
    if (s == all_.end()) return false;
    const int now = s->second.value();
    int next = now;
    switch (how) {
    case 0:
    case 1:
    case 2: next = how; break;
    case 3: next = std::min(now + 1, 2); break;
    case 4: next = std::max(now - 1, 0); break;
    case 5: next = now == 2 ? 0 : now == 0 ? 2 : now; break;
    default: return false;
    }
    s->second.set(next);
    return next != now;
}

void Switches::update(int rain, int wind, int wind_dir, bool wind_turned)  // 0x4407a4, 0x44cebb, 0x441ca6
{
    const int key = value("key"), clear = value("clear");
    for (auto& [name, s] : all_) {
        if (s.kind == Rain) s.set(rain);
        if (s.kind == Wind && wind_turned) s.set(wind);
        if (s.kind == WindDirection && wind_turned) s.set(wind_dir);
        if (s.kind == Key) s.set(key);
        if (s.kind == Clear) s.set(clear);
        s.step();
    }
    for (const char* name : {"tmp80l", "tmp80m", "tmp80h"}) all_.at(std::string(name) + name[5]).set(value(name));
}

void Switches::find_places(const Level& level)
{
    for (auto& [name, s] : all_) {
        const auto at = std::find_if(level.heights.begin(), level.heights.end(), [&](const HeightBase& h) { return h.name == name; });
        s.place = at == level.heights.end() ? 0 : at->y;
        s.shown = s.now + s.place;
    }
}

void Switches::continue_from(const Switches& from)
{
    const int key = from.value("key"), clear = from.value("clear");
    for (auto& [name, s] : all_) {
        if (s.kind == Stage) continue;
        const int place = s.place;
        s = from.all_.at(name);
        s.place = place;
        s.shown = s.now + place;
        if (s.kind != Key && s.kind != Clear) continue;
        s.set(s.kind == Key ? key : clear);
        s.jump();
    }
}

void Switches::settle()
{
    for (const char* name : {"tmp80l", "tmp80m", "tmp80h"}) all_.at(std::string(name) + name[5]).set(value(name));
    for (auto& [name, s] : all_)
        if (s.kind == Stage && s.moves) s.jump();
}

}  // namespace hdk
