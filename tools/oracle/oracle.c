// Runs inside the original HDKWIN.exe (Wine, i386) to get reference data for the
// port: feeds scripted input, forces one simulation tick per drawn frame, skips
// the logos and the title screen, and writes the player's state after every tick.
//
// Environment:
//   HDK_SCRIPT  text file, "tick hexmask" per line: held action bits from then on
//   HDK_LOG     output, one Record per tick; HDK_LOG.obj gets the world, the
//               enemies (each followed by its controller), the projectiles, the
//               dropped items, the player's followers, the enemies' (12) and the level's name
//   HDK_TICKS   stop after this many ticks
//   HDK_SAFE    if set, the player cannot die (the original's own -u switch)
//   HDK_LEVEL   level a new game starts in instead of a0
//   HDK_NO_TITLE  if set, new worlds are not announced (needed to start in the first part of one)
//   HDK_RAIN    tick at which the level's `weather` switch is turned on
//   HDK_PAUSE   "tick": presses the pause key (F1) after that tick
//   HDK_PLACE   "tick x y": moves the player there after that tick
//   HDK_KEY     tick after which the `skey` switches are set, as if all billboards were shot down
//   HDK_MONEY   "tick amount": the player has that much money after that tick
//   HDK_HURT    "tick tick": after those ticks every fourth enemy dies, the next one's first follower does,
//               and the third changes sides or leaves its vehicle
//   HDK_BEAT    "tick tick": bosses and their vehicles among the enemies lose all health after those ticks
//   HDK_WOUND   "tick tick": after the first the player's first follower has half its health, after the second the player
//   HDK_SHIELD  "tick ticks": the player picks up a shield that lasts so long
//   HDK_TITLE   if set, records the title screen instead of a new game
//   HDK_RANDOM  position in the random numbers just before the title screen
//   HDK_SAVE    "tick n": writes the saved game User/UserNN.HDK after that tick, followers and all
//   HDK_LOAD    n: starts from that saved game instead of a new one
//   HDK_PLACE2  the same for a second time, with the followers behind the player
//   HDK_KILL    tick after which the player dies
//   HDK_RND     if set, HDK_LOG.rnd gets every random number drawn and who drew it
// HDK_LOG.snd gets the calls of the sound functions, and pieces that fly about.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kActorSize = 0x140 };
struct Record {
    int tick;
    unsigned input;
    int random_index, random_step;
    int camera_x, camera_y;
    unsigned actor_at;
    unsigned char actor[kActorSize];
};

struct Object {                  // header in HDK_LOG.obj, followed by `size` bytes
    int tick, kind, list, size;  // kind 0: world, 1: enemy, 2: projectile, 3: item, 4: level name,
                                 // 5: follower (list: its place in the row), 6: waiting to join,
                                 // 7: speech balloon, 8: weather and wind, 9: number of drawn frames, and
                                 // the random position when the title's player decided
                                 // 10: empty vehicle, 11: rider (list: 0 the player, else 1 + its enemy's place)
    unsigned at;
};
enum { kEnemySize = 0x120, kControlSize = 0x24, kShotSize = 0x94, kItemSize = 0x78, kFollowerSize = 0x130 };

static struct {
    int tick;
    unsigned mask;
} script[4096];
static int script_len, ticks_wanted = 250, tick;
static FILE *out, *objects;
static unsigned held;

static void put(int kind, int list, const void* at, int size, const void* extra, int extra_size)
{
    static const char none[64];
    struct Object o = {tick, kind, list, size + extra_size, (unsigned)at};
    fwrite(&o, sizeof o, 1, objects);
    fwrite(at, size, 1, objects);
    if (extra_size) fwrite(extra ? extra : none, extra_size, 1, objects);
}

// Every object in one of the game's lists: +4 items, +8 count.
static void put_list(int kind, int number, const int* list)
{
    for (int i = 0; list && i < list[2]; ++i) {
        const int* o = ((const int**)list[1])[i];
        if (!o) continue;
        const int* rider = kind == 1 && o[0x78 / 4] >= 0x483280 && o[0x78 / 4] <= 0x483a40 ? (const int*)o[0x114 / 4] : 0;
        if (rider) put(11, i + 1, rider, kEnemySize, 0, 0);
        if (kind == 1) put_list(12, i, o);
        if (kind == 1 || kind == 6)
            put(kind, number, o, kEnemySize, (void*)o[0x7c / 4], kControlSize);
        else if (kind == 5)
            put(kind, i, o, kFollowerSize, 0, 0);
        else if (kind == 12)
            put(kind, number, o, kEnemySize, 0, 0);
        else
            put(kind, number, o, kind == 3 ? kItemSize : kind == 10 ? kEnemySize : kShotSize, 0, 0);
    }
}

static void hook(unsigned at, void* to)
{
    DWORD old;
    unsigned char* p = (unsigned char*)at;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xe9;
    *(int*)(p + 1) = (int)to - (int)(at + 5);
}

static void* __attribute__((fastcall)) logos(void* self, int edx, int* result, int arg)
{
    (void)self, (void)edx, (void)arg;
    const char* random = getenv("HDK_RANDOM");
    if (random) *(unsigned char*)(0x4aa398 + 0x6c9 * 4) = (unsigned char)atoi(random);
    result[0] = 1, result[1] = -1;
    return result;
}

static void* __attribute__((fastcall)) title_loop(void* self, int edx, int* result, int a, int b)
{
    (void)self, (void)edx, (void)a, (void)b;
    const char* load = getenv("HDK_LOAD");
    result[0] = tick ? 5 : load ? 3 : 2, result[1] = load ? atoi(load) : 0;  // Continue or New Game
    return result;
}

static void* __attribute__((fastcall)) limiter(int* self, int edx, int* result, int a, int b)
{
    (void)edx, (void)a, (void)b;
    self[0x20 / 4] = 1;
    result[0] = result[1] = 0;
    return result;
}

static void* __attribute__((fastcall)) poll(unsigned* self, int edx, int config)
{
    (void)edx, (void)config;
    unsigned now = 0;
    for (int i = 0; i < script_len && script[i].tick <= tick; ++i) now = script[i].mask;
    now &= 0x3fff;
    *self = ((((now & ~*self) << 14) | *self) & (now << 14)) | now;  // as in 0x414c2a
    held = *self;
    return self;
}

static FILE* heard;
static unsigned __attribute__((fastcall)) (*sp)(void*, int, unsigned, unsigned, unsigned, unsigned);
static unsigned __attribute__((fastcall)) (*s1)(void*, int, unsigned);
static unsigned __attribute__((fastcall)) (*sv)(void*, int, unsigned, int);
static unsigned __attribute__((fastcall)) (*sf)(void*, int, unsigned, int);
static unsigned __attribute__((fastcall)) (*sn)(void*, int, unsigned, int);
static unsigned __attribute__((fastcall)) (*st)(void*, int, unsigned, int);
static unsigned __attribute__((fastcall)) h_play(void* t, int e, unsigned id, unsigned loop, unsigned a, unsigned b)
{
    unsigned h = sp(t, e, id, loop, a, b);
    if (id != 0xffffffff) fprintf(heard, "%d play %x %x %d\n", tick, h, id, loop != 0);
    return h;
}
static unsigned __attribute__((fastcall)) h_stop(void* t, int e, unsigned h)
{
    if (h) fprintf(heard, "%d stop %x\n", tick, h);
    return s1(t, e, h);
}
static unsigned __attribute__((fastcall)) h_vol(void* t, int e, unsigned h, int v)
{
    if (h) fprintf(heard, "%d vol %x %d\n", tick, h, v);
    return sv(t, e, h, v);
}
static unsigned __attribute__((fastcall)) h_fade(void* t, int e, unsigned h, int v)
{
    if (h) fprintf(heard, "%d fade %x %d\n", tick, h, v);
    return sf(t, e, h, v);
}
static unsigned __attribute__((fastcall)) h_pan(void* t, int e, unsigned h, int v)
{
    if (h) fprintf(heard, "%d pan %x %d\n", tick, h, v);
    return sn(t, e, h, v);
}
static unsigned __attribute__((fastcall)) h_pitch(void* t, int e, unsigned h, int v)
{
    if (h) fprintf(heard, "%d pitch %x %d\n", tick, h, v);
    return st(t, e, h, v);
}
static int __attribute__((fastcall)) h_shoot(int* t, int e, int* a, int b, int* list)
{
    fprintf(heard, "%d shoot %p at %d,%d st %x list %p vt %x n %d cursor %d last %x ret %p\n", tick, (void*)t, t[6], t[7], t[0x20],
            (void*)list, list ? list[0] : 0, list ? list[2] : 0, list ? list[0x13] : 0, t[0x26], __builtin_return_address(0));
    return ((int(__attribute__((thiscall))*)(void*, int*, int, int*))0x41db15)(t, a, b, list);
}
static FILE* drawn;
static int __attribute__((fastcall)) h_random(unsigned char* t)
{
    int* o;
    __asm__ __volatile__("movl %%esi,%0" : "=m"(o));
    unsigned ret = (unsigned)__builtin_return_address(0);
    int i = ++t[0x1b24];
    if (drawn) {
        fprintf(drawn, "%d %d %x", tick, i, ret);
        if (ret == 0x4190ff) fprintf(drawn, " actor %x at %d,%d st %x hit %x", o[0x1e], o[6], o[7], o[0x20], o[0x42]);
        if (ret == 0x4284d0)
            fprintf(drawn, " shot w %x at %d,%d v %x %x fl %x life %d", o[0x21], o[6], o[7], o[0x17], o[0x18], o[0x1a], o[0x19]);
        fprintf(drawn, "\n");
    }
    return ((signed char*)0x47b148)[i];
}
static void* detour(unsigned at, void* to)
{
    unsigned char* t = VirtualAlloc(0, 16, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(t, (void*)at, 5);
    t[5] = 0xe9;
    *(int*)(t + 6) = (int)at + 5 - (int)(t + 10);
    hook(at, to);
    return t;
}
static int demo_random;
static unsigned __attribute__((fastcall)) (*original_demo)(void*, int, int, int, int);
static unsigned __attribute__((fastcall)) demo(void* self, int edx, int a, int b, int c)
{
    demo_random = *(unsigned char*)(0x4aa398 + 0x6c9 * 4);
    return original_demo(self, edx, a, b, c);
}

static void __attribute__((fastcall)) (*original_update)(int*, int, int);

// Moves a character, and the steps its followers will take.
static void shift(int* who, int dx, int dy, int trail)
{
    who[6] += dx, who[12] += dx, who[14] += dx;
    who[7] += dy, who[13] += dy, who[15] += dy;
    int* step = (int*)who[0xdc / 4];
    for (int i = 0; trail && step && i < 10; ++i, step += 5) step[0] += dx, step[1] += dy;
}

static void __attribute__((fastcall)) update(int* world, int edx, int arg)
{
    if (getenv("HDK_SAFE")) *(int*)0x4ac84c = *(int*)0x47bcd8 = 1;
    original_update(world, edx, arg);
    int** list = *(int***)(world[0x40 / 4] + 4);
    int* group = list[world[0x64 / 4]];
    int* player = group && *(int**)(group + 1) ? **(int***)(group + 1) : 0;
    struct Record r = {tick, held, *(unsigned char*)(0x4aa398 + 0x6c9 * 4), *(int*)(0x4aa398 + 0x6ca * 4), 0, 0, (unsigned)player, {0}};
    const int* view = *(int**)(*(int*)(world + 8) + 0x2c);  // still the previous frame's
    r.camera_x = view[0], r.camera_y = view[1];
    if (tick == 0) {  // the camera's fixed numbers, once
        char name[MAX_PATH];
        snprintf(name, sizeof name, "%s.view", getenv("HDK_LOG"));
        FILE* f = fopen(name, "w");
        for (int i = 0; f && i < 20; ++i) fprintf(f, "%d ", view[i]);
        if (f) fclose(f);
    }
    for (int second = 0; player && second < 2; ++second) {
        int when, x, y;
        const char* place = getenv(second ? "HDK_PLACE2" : "HDK_PLACE");
        if (!place || sscanf(place, "%d %d %d", &when, &x, &y) != 3 || when != tick) continue;
        const int dx = x - player[6], dy = y - player[7];
        for (int i = second ? player[2] : 0; i >= 0; --i) shift(i ? ((int**)player[1])[i - 1] : player, dx, dy, second);
        player[0xa8 / 4] = 0;
    }
    if (getenv("HDK_KEY") && atoi(getenv("HDK_KEY")) == tick)
        ((void(__attribute__((thiscall))*)(void*, int))0x441d67)((void*)((const int*)world[0x3c / 4])[0x70 / 4], 2);
    int paid, money;
    if (player && getenv("HDK_MONEY") && sscanf(getenv("HDK_MONEY"), "%d %d", &paid, &money) == 2 && paid == tick)
        player[0x118 / 4] = money;
    if (player && getenv("HDK_MASTER") && atoi(getenv("HDK_MASTER")) == tick) player[0x134 / 4] = 0;  // no longer without the Master item
    int beat[2] = {-1, -1};
    if (getenv("HDK_BEAT")) sscanf(getenv("HDK_BEAT"), "%d %d", &beat[0], &beat[1]);
    if (tick == beat[0] || tick == beat[1]) {
        const int* enemies = *(const int**)((const int*)((const int*)world[0x3c / 4])[0x60 / 4])[1];
        for (int i = 0; i < enemies[2]; ++i) {
            int* o = ((int**)enemies[1])[i];
            if (!o) continue;
            const int def = o[0x78 / 4];
            if ((def >= 0x47de90 && def <= 0x47e368) || (def >= 0x483a40 && def <= 0x483f18)) o[0x8c / 4] = 0;
        }
    }
    int hurt[2] = {-1, -1};
    if (getenv("HDK_HURT")) sscanf(getenv("HDK_HURT"), "%d %d", &hurt[0], &hurt[1]);
    if (tick == hurt[0] || tick == hurt[1]) {
        const int* enemies = *(const int**)((const int*)((const int*)world[0x3c / 4])[0x60 / 4])[1];
        for (int i = 0; i < enemies[2]; ++i) {
            int* o = ((int**)enemies[1])[i];
            if (!o) continue;
            if (i % 4 == 0) o[0x8c / 4] = 0;
            if (i % 4 == 1 && o[2]) ((int**)o[1])[0][0x8c / 4] = 0;
            if (i % 4 == 2) o[0x108 / 4] |= o[0x78 / 4] >= 0x483280 && o[0x78 / 4] <= 0x483a40 ? 0x200 : 0x100;
        }
    }
    int wound[2] = {-1, -1};
    if (player && getenv("HDK_WOUND")) sscanf(getenv("HDK_WOUND"), "%d %d", &wound[0], &wound[1]);
    if (tick == wound[0] && player[2]) ((int**)player[1])[0][0x8c / 4] /= 2;
    if (tick == wound[1]) player[0x8c / 4] /= 2;
    if (player && getenv("HDK_KILL") && atoi(getenv("HDK_KILL")) == tick) player[0x8c / 4] = 0;
    int item[6] = {0, 0, 10}, shield;
    if (player && getenv("HDK_SHIELD") && sscanf(getenv("HDK_SHIELD"), "%d %d", &shield, &item[3]) == 2 && shield == tick)
        ((int(__attribute__((thiscall))*)(void*, void*))((void**)player[0])[0x54 / 4])(player, item);
    if (player) memcpy(r.actor, player, kActorSize);
    if (tick == 0) {
        const int* rock = *(int**)(world[0x3c / 4] + 0x6c);
        fprintf(stderr, "oracle: rock %d x %d, world %p\n", rock[3], rock[4], (void*)world);
    }
    fwrite(&r, sizeof r, 1, out);
    const int* stage = (const int*)world[0x3c / 4];
    put(0, 0, world, 0x70, 0, 0);
    put_list(1, 0, *(const int**)((const int*)stage[0x60 / 4])[1]);
    const int* shots = (const int*)stage[0x50 / 4];
    for (int i = 0; i < shots[2]; ++i) put_list(2, i, ((const int**)shots[1])[i]);
    put_list(3, 0, (const int*)stage[0x4c / 4]);
    if (player) put_list(5, 0, player);
    if (player && player[0x78 / 4] >= 0x483280 && player[0x78 / 4] <= 0x483a40 && player[0x114 / 4])
        put(11, 0, (const int*)player[0x114 / 4], kActorSize, 0, 0);
    const int* sides = (const int*)stage[0x60 / 4];
    const int* friends = sides[2] > 1 ? ((const int**)sides[1])[1] : 0;
    for (int i = 0; friends && i < friends[2]; ++i) {
        const int* o = ((const int**)friends[1])[i];
        if (o && o != player) put(13, i, o, kEnemySize, 0, 0);
    }
    put_list(10, 0, (const int*)stage[0x54 / 4]);
    put_list(6, 0, (const int*)stage[0x58 / 4]);
    put_list(6, 1, (const int*)stage[0x5c / 4]);
    for (int l = 0x40; l <= 0x4c; l += 4) {
        const int* q = (const int*)stage[l / 4];
        if (l != 0x44)
            for (int i = 0; q && i < q[2]; ++i) {
                const int* e = ((const int**)q[1])[i];
                if (e && *e == 0x46ed68)
                    fprintf(heard, "%d piece %x %d,%d v %x %x fl %x life %d w %x\n", tick, (int)e, e[6], e[7], e[0x5c / 4], e[0x60 / 4],
                            e[0x68 / 4], e[0x64 / 4], e[0x84 / 4]);
            }
    }
    const int* effects = (const int*)stage[0x44 / 4];
    for (int i = 0; i < effects[2]; ++i) {
        const int* e = ((const int**)effects[1])[i];
        if (e && *e == 0x472008) put(7, i, e, 0x90, 0, 0);  // CSpBalSMOKE
        if (e && *e == 0x46ed68)
            fprintf(heard, "%d piece %x %d,%d v %x %x fl %x life %d w %x\n", tick, (int)e, e[6], e[7], e[0x5c / 4], e[0x60 / 4],
                    e[0x68 / 4], e[0x64 / 4], e[0x84 / 4]);
    }
    const int* conditions = (const int*)world[0x50 / 4];  // weather, then 12 bytes each: rain, wind, direction
    if (conditions) put(8, 0, (const char*)conditions + 0x9c, 0x34, 0, 0);
    put(9, 0, (const void*)0x4abec0, 4, &demo_random, 4);
    const char* when = getenv("HDK_RAIN");
    if (when && atoi(when) == tick) {
        int* weather = (int*)(world[0x50 / 4] + 0x9c);
        ((void(__attribute__((thiscall))*)(void*, int))((int*)*weather)[0x14 / 4])(weather, 1);
    }
    when = getenv("HDK_PAUSE");
    if (when && atoi(when) == tick) *(int*)(0x4aa148 + 0x20) = 1;
    char level[16] = {0};
    strncpy(level, (const char*)stage[0x74 / 4], sizeof level - 1);
    put(4, 0, level, sizeof level, 0, 0);
    int save, number;
    if (getenv("HDK_SAVE") && sscanf(getenv("HDK_SAVE"), "%d %d", &save, &number) == 2 && save == tick)
        fprintf(stderr, "oracle: saved %d\n", ((int(__attribute__((thiscall))*)(void*, int))0x425d03)(world, number));
    if (++tick >= ticks_wanted) {
        fclose(heard);
        if (drawn) fclose(drawn);
        fclose(out);
        fclose(objects);
        TerminateProcess(GetCurrentProcess(), 0);
    }
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved)
{
    (void)self, (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    const char* s = getenv("HDK_SCRIPT");
    FILE* f = s ? fopen(s, "r") : 0;
    while (f && script_len < 4096 && fscanf(f, "%d %x", &script[script_len].tick, &script[script_len].mask) == 2) ++script_len;
    if (f) fclose(f);
    if ((s = getenv("HDK_TICKS"))) ticks_wanted = atoi(s);
    out = fopen(getenv("HDK_LOG"), "wb");
    char name[MAX_PATH];
    snprintf(name, sizeof name, "%s.obj", getenv("HDK_LOG"));
    objects = fopen(name, "wb");
    if (!out || !objects) return FALSE;
    snprintf(name, sizeof name, "%s.snd", getenv("HDK_LOG"));
    heard = fopen(name, "w");
    sp = detour(0x45d1f6, h_play), s1 = detour(0x45d2c9, h_stop), sv = detour(0x45d303, h_vol), sf = detour(0x45d347, h_fade),
    sn = detour(0x45d386, h_pan), st = detour(0x45d3ca, h_pitch);

    // World__update starts with five whole bytes of simple instructions.
    unsigned char* t = VirtualAlloc(0, 16, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(t, (void*)0x424c01, 5);
    t[5] = 0xe9;
    *(int*)(t + 6) = 0x424c06 - (int)(t + 10);
    original_update = (void*)t;
    if (getenv("HDK_RND")) {
        snprintf(name, sizeof name, "%s.rnd", getenv("HDK_LOG"));
        drawn = fopen(name, "w");
        setvbuf(drawn, 0, _IOFBF, 1 << 16);
        hook(0x40f512, h_random);
    }
    hook(0x424c01, update);
    // So does CCtrlDEMO's decision.
    t = VirtualAlloc(0, 16, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(t, (void*)0x45651c, 5);
    t[5] = 0xe9;
    *(int*)(t + 6) = 0x456521 - (int)(t + 10);
    original_demo = (void*)t;
    hook(0x45651c, demo);
    if (getenv("HDK_LEVEL")) *(const char**)0x4899a0 = strdup(getenv("HDK_LEVEL"));
    if (getenv("HDK_NO_TITLE")) {  // skip the announcement of a new world, which fails without a game start before it
        DWORD old;
        VirtualProtect((void*)0x4553d5, 1, PAGE_EXECUTE_READWRITE, &old);
        *(unsigned char*)0x4553d5 = 0xeb;
    }
    hook(0x4540c2, logos);
    if (!getenv("HDK_TITLE")) hook(0x45613a, title_loop);
    hook(0x421ec3, limiter);
    hook(0x414c2a, poll);
    return TRUE;
}
