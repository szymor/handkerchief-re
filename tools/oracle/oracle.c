// Runs inside the original HDKWIN.exe (Wine, i386) to get reference data for the
// port: feeds scripted input, forces one simulation tick per drawn frame, skips
// the logos and the title screen, and writes the player's state after every tick.
//
// Environment:
//   HDK_SCRIPT  text file, "tick hexmask" per line: held action bits from then on
//   HDK_LOG     output, one Record per tick; HDK_LOG.obj gets the world, the
//               enemies (each followed by its controller), the projectiles, the
//               dropped items and the level's name
//   HDK_TICKS   stop after this many ticks
//   HDK_SAFE    if set, the player cannot die (the original's own -u switch)
//   HDK_PLACE   "tick x y": moves the player there after that tick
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

struct Object {  // header in HDK_LOG.obj, followed by `size` bytes
    int tick, kind, list, size;  // kind 0: world, 1: enemy, 2: projectile, 3: item, 4: level name
    unsigned at;
};
enum { kEnemySize = 0x120, kControlSize = 0x24, kShotSize = 0x94, kItemSize = 0x78 };

static struct { int tick; unsigned mask; } script[4096];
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
        if (kind == 1)
            put(1, number, o, kEnemySize, (void*)o[0x7c / 4], kControlSize);
        else
            put(kind, number, o, kind == 3 ? kItemSize : kShotSize, 0, 0);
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
    result[0] = 1, result[1] = -1;
    return result;
}

static void* __attribute__((fastcall)) title_loop(void* self, int edx, int* result, int a, int b)
{
    (void)self, (void)edx, (void)a, (void)b;
    result[0] = tick ? 5 : 2, result[1] = 0;  // New Game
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

static void __attribute__((fastcall)) (*original_update)(int*, int, int);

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
    int when, x, y;
    const char* place = getenv("HDK_PLACE");
    if (player && place && sscanf(place, "%d %d %d", &when, &x, &y) == 3 && when == tick) {
        const int dx = x - player[6], dy = y - player[7];
        player[6] += dx, player[12] += dx, player[14] += dx;
        player[7] += dy, player[13] += dy, player[15] += dy;
        player[0xa8 / 4] = 0;
    }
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
    char level[16] = {0};
    strncpy(level, (const char*)stage[0x74 / 4], sizeof level - 1);
    put(4, 0, level, sizeof level, 0, 0);
    if (++tick >= ticks_wanted) {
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

    // World__update starts with five whole bytes of simple instructions.
    unsigned char* t = VirtualAlloc(0, 16, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    memcpy(t, (void*)0x424c01, 5);
    t[5] = 0xe9;
    *(int*)(t + 6) = 0x424c06 - (int)(t + 10);
    original_update = (void*)t;
    hook(0x424c01, update);
    hook(0x4540c2, logos);
    hook(0x45613a, title_loop);
    hook(0x421ec3, limiter);
    hook(0x414c2a, poll);
    return TRUE;
}
