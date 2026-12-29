// Controllers on a PC, through SDL. It knows the usual ones, and the USB adapter for GameCube controllers
#ifndef __SWITCH__
#include <SDL.h>
#include <algorithm>
#include <cstdlib>
#include "../gcn-recomp/runtime/hw/pad.h"
#include "../gcn-recomp/runtime/input_map.h"
#include "controls.h"

#ifdef __WEBOS__
const char *const MENU_HELP = "Press the blue button for options, and the red one for Start";
#else
const char *const MENU_HELP = "Press Start and Select together, or F1, for options";
#endif
static SDL_GameController *open[4];

void startControls() {}
bool controlsEvent(const SDL_Event &e) {
    if (e.type == SDL_CONTROLLERDEVICEADDED) {
        if (input_map_binds_index(e.cdevice.which)) return false;
        for (int i = 0; i < 4; i++)
            if (!open[i]) {
                if ((open[i] = SDL_GameControllerOpen(e.cdevice.which))) SDL_GameControllerSetPlayerIndex(open[i], i);
                break;
            }
        return true;
    }
    if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
        for (SDL_GameController *&c : open)
            if (c && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == e.cdevice.which) SDL_GameControllerClose(c), c = nullptr;
        return true;
    }
    return false;
}

static void read(SDL_GameController *c, Controller &to) {
    static const struct {
        SDL_GameControllerButton button;
        uint16_t is, onGameCube;
    } map[] = {
        { SDL_CONTROLLER_BUTTON_A, PAD_A, PAD_A }, { SDL_CONTROLLER_BUTTON_B, PAD_B, PAD_B }, { SDL_CONTROLLER_BUTTON_X, PAD_B, PAD_X },
        { SDL_CONTROLLER_BUTTON_Y, PAD_X, PAD_Y }, { SDL_CONTROLLER_BUTTON_START, PAD_START, PAD_START }, { SDL_CONTROLLER_BUTTON_BACK, PAD_Z, PAD_Z },
        { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_L, PAD_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_R, PAD_Z },
        { SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP, PAD_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN, PAD_DOWN },
        { SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT, PAD_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT, PAD_RIGHT },
    };
    const char *const name = SDL_GameControllerName(c);
    const bool gameCube = name && (strstr(name, "GameCube") || strstr(name, "gamecube") || strstr(name, "GAMECUBE"));
    for (auto &m : map)
        if (SDL_GameControllerGetButton(c, m.button)) to.buttons |= gameCube ? m.onGameCube : m.is;
    to.click = SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_LEFTSTICK);
    const auto axis = [&](SDL_GameControllerAxis a) { return SDL_GameControllerGetAxis(c, a) * 100 / 32767; };
    if (axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 30) to.buttons |= PAD_L;
    if (axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 30) to.buttons |= PAD_R;
    to.x = axis(SDL_CONTROLLER_AXIS_LEFTX), to.y = -axis(SDL_CONTROLLER_AXIS_LEFTY);
    to.cx = axis(SDL_CONTROLLER_AXIS_RIGHTX), to.cy = -axis(SDL_CONTROLLER_AXIS_RIGHTY);
    const SDL_JoystickPowerLevel power = SDL_JoystickCurrentPowerLevel(SDL_GameControllerGetJoystick(c));
    to.weak = power == SDL_JOYSTICK_POWER_EMPTY;
}

void readControls(Controller (&to)[4]) {
    for (int i = 0; i < 4; i++) {
        to[i] = {};
        if (open[i]) to[i].there = true, read(open[i], to[i]);
    }
}

void shakeControl(int number, bool on) {
    static bool shaking[4];
    static uint32_t told[4];
    const uint32_t now = SDL_GetTicks();
    if (on == shaking[number] && (!on || now - told[number] < 100)) return;
    shaking[number] = on, told[number] = now;
    if (open[number]) SDL_GameControllerRumble(open[number], on ? 0x9000 : 0, on ? 0xA000 : 0, on ? 200 : 0);
}
#endif
