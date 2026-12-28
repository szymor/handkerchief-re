// padtest OUT: a virtual gamepad through Platform into the game, from the logos to a jump, with a changed button. SDL_VIDEODRIVER=dummy.
#define HDK_WITH_SDL
#include "common.h"
using namespace hdk;
static int wrong = 0;
static void check(bool ok, const char* what)
{
    printf("%s %s\n", ok ? "ok   " : "WRONG", what);
    wrong += !ok;
}
int main(int, char** v)
{
    const std::string dir = std::string(v[1]) + "/pad";
    std::filesystem::create_directories(dir);
    std::filesystem::remove(dir + "/controls.cfg");
    Game g(game_dir(), dir);
    Platform p({});
    g.set_code_name([&](int c) { return p.code_name(c); });
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "Test pad";
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    SDL_Joystick* j = SDL_OpenJoystick(id);
    check(j != nullptr, "virtual pad");
    if (!j) {
        puts(SDL_GetError());
        return 1;
    }
    const auto tick = [&](int n = 1) {
        while (n--) {
            SDL_UpdateJoysticks();
            p.poll();
            g.tick(p.take_buttons(g.controls(), g.in_menu(), g.wants_code()));
            g.take_sounds();
        }
    };
    const auto b = [&](int x) {
        SDL_SetJoystickVirtualButton(j, x, true);
        tick();
        SDL_SetJoystickVirtualButton(j, x, false);
        tick(2);
    };
    const auto axis = [&](int a, int x) { SDL_SetJoystickVirtualAxis(j, a, Sint16(x)); };
    axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    tick(5);
    check(p.pads_.size() == 1, "found");
    for (int i = 0; i < 400 && !g.title_; ++i) b(SDL_GAMEPAD_BUTTON_START);
    tick(40);
    check(bool(g.title_), "Start skips the logos");
    axis(SDL_GAMEPAD_AXIS_LEFTY, 32000);
    tick();
    axis(SDL_GAMEPAD_AXIS_LEFTY, 0);
    tick(2);
    check(g.title_->menu_.selected() == 1, "stick moves");
    b(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    b(SDL_GAMEPAD_BUTTON_SOUTH);
    check(g.controls_menu_.has_value(), "controls open");
    for (int i = 0; i < 7; ++i) b(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    b(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    b(SDL_GAMEPAD_BUTTON_SOUTH);
    check(g.wants_code(), "waits");
    axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    tick();
    axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    tick(2);
    check(!g.wants_code() && g.controls_menu_->controls().pad[7] == kPadExtra + 5, "trigger taken for jumping");
    printf("      %s, %s, %s, %s\n", p.code_name(kPadCode).c_str(), p.code_name(kPadExtra + 5).c_str(), p.code_name(29).c_str(),
           p.code_name(79).c_str());
    for (int i = 0; i < 4; ++i) b(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    b(SDL_GAMEPAD_BUTTON_SOUTH);
    check(!g.window_open() && std::filesystem::exists(dir + "/controls.cfg"), "kept");
    b(SDL_GAMEPAD_BUTTON_DPAD_UP);
    b(SDL_GAMEPAD_BUTTON_DPAD_UP);
    b(SDL_GAMEPAD_BUTTON_SOUTH);
    tick(1400);
    check(bool(g.play_), "new game");
    if (!g.play_) return 1;
    auto& me = g.play_->player_;
    const auto top = [&](auto f) {
        int y = me.body.y, low = y;
        f();
        for (int i = 0; i < 12; ++i) tick(), low = std::min(low, me.body.y);
        tick(40);
        return y - low;
    };
    check(top([&] { b(SDL_GAMEPAD_BUTTON_SOUTH); }) == 0, "old jump button does nothing");
    check(top([&] {
              axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
              tick(4);
              axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
          }) > 20,
          "trigger jumps");
    b(SDL_GAMEPAD_BUTTON_START);
    check(g.play_->paused_, "Start pauses");
    b(SDL_GAMEPAD_BUTTON_START);
    check(!g.play_->paused_, "and goes on");
    b(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    check(g.window_open(), "shoulder: notice about saving");
    b(SDL_GAMEPAD_BUTTON_SOUTH);
    check(!g.window_open(), "closed");
    axis(SDL_GAMEPAD_AXIS_LEFTX, 32000);
    tick(20);
    const int x = me.body.x;
    SDL_CloseJoystick(j);
    SDL_DetachVirtualJoystick(id);
    tick(30);
    const int x2 = me.body.x;
    tick(20);
    check(me.body.x == x2, "unplugged: stops walking");
    (void)x;
    printf("wrong %d\n", wrong);
    return wrong;
}
