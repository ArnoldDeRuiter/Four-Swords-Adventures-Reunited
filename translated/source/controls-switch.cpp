// Controllers on a Switch: two Joy-Con, one held sideways, a Pro Controller, or a GameCube one in Nintendo's adapter, which the system
// shows as a Pro Controller. The console's own number for each is its player
#ifdef __SWITCH__
#define PadState SwitchPadState // The toolkit has another
#include <switch.h>
#undef PadState
#include <algorithm>
#include "../gcn-recomp/runtime/hw/pad.h"
#include "controls.h"

const char *const MENU_HELP = "Press + and - together for options";
static const uint32_t SIDEWAYS = HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight;
static SwitchPadState pads[4];
static HidVibrationDeviceHandle motors[4][2];
static uint32_t motorsFor[4]; // The style they're of
static int motorCount[4];

void startControls() {
    padConfigureInput(4, HidNpadStyleSet_NpadStandard);
    padInitialize(&pads[0], HidNpadIdType_No1, HidNpadIdType_Handheld);
    for (int i = 1; i < 4; i++) padInitialize(&pads[i], HidNpadIdType(HidNpadIdType_No1 + i));
}
bool controlsEvent(const SDL_Event &) { return false; }

struct Button {
    uint64_t button;
    uint16_t is;
};
template <int N> static uint16_t pressed(uint64_t held, const Button (&map)[N]) {
    uint16_t buttons = 0;
    for (const Button &b : map)
        if (held & b.button) buttons |= b.is;
    return buttons;
}

static void read(SwitchPadState &pad, Controller &to) {
    static const Button whole[] = { { HidNpadButton_A, PAD_A }, { HidNpadButton_B, PAD_B }, { HidNpadButton_X, PAD_X }, { HidNpadButton_Y, PAD_B },
        { HidNpadButton_Plus, PAD_START }, { HidNpadButton_Minus, PAD_Z }, { HidNpadButton_L, PAD_L }, { HidNpadButton_ZL, PAD_L }, { HidNpadButton_R, PAD_R },
        { HidNpadButton_ZR, PAD_R }, { HidNpadButton_Up, PAD_UP }, { HidNpadButton_Down, PAD_DOWN }, { HidNpadButton_Left, PAD_LEFT },
        { HidNpadButton_Right, PAD_RIGHT } };
    // Sideways, with the rail up: the button at the right is A and the lowest one B. A click of the stick is Select
    static const Button left[] = { { HidNpadButton_Down, PAD_A }, { HidNpadButton_Left, PAD_B }, { HidNpadButton_Up, PAD_B }, { HidNpadButton_Right, PAD_X },
        { HidNpadButton_Minus, PAD_START }, { HidNpadButton_StickL, PAD_Z }, { HidNpadButton_LeftSL, PAD_L }, { HidNpadButton_LeftSR, PAD_R } };
    static const Button right[] = { { HidNpadButton_X, PAD_A }, { HidNpadButton_A, PAD_B }, { HidNpadButton_B, PAD_B }, { HidNpadButton_Y, PAD_X },
        { HidNpadButton_Plus, PAD_START }, { HidNpadButton_StickR, PAD_Z }, { HidNpadButton_RightSL, PAD_L }, { HidNpadButton_RightSR, PAD_R } };
    const uint64_t held = padGetButtons(&pad);
    const uint32_t style = padGetStyleSet(&pad);
    const HidAnalogStickState l = padGetStickPos(&pad, 0), r = padGetStickPos(&pad, 1);
    const auto both = [&](uint64_t two) { return (held & two) == two; };
    to.click = style & SIDEWAYS ? both(HidNpadButton_LeftSL | HidNpadButton_LeftSR) || both(HidNpadButton_RightSL | HidNpadButton_RightSR) : held & HidNpadButton_StickL;
    const auto part = [](int v) { return v * 100 / JOYSTICK_MAX; };
    if (style & HidNpadStyleTag_NpadJoyLeft) to.buttons = pressed(held, left), to.x = part(-l.y), to.y = part(l.x);
    else if (style & HidNpadStyleTag_NpadJoyRight) to.buttons = pressed(held, right), to.x = part(r.y), to.y = part(-r.x);
    else to.buttons = pressed(held, whole), to.x = part(l.x), to.y = part(l.y), to.cx = part(r.x), to.cy = part(r.y);
}

static bool isWeak(int number) {
    // Only looked at every few seconds
    static bool weak[4];
    static uint32_t looks[4];
    if (looks[number]++ % 1000) return weak[number];
    const HidNpadIdType id = HidNpadIdType(HidNpadIdType_No1 + number);
    HidPowerInfo one = {}, two[2] = {};
    weak[number] = false;
    const uint32_t style = hidGetNpadStyleSet(id);
    if (style & HidNpadStyleTag_NpadJoyDual) hidGetNpadPowerInfoSplit(id, &two[0], &two[1]), weak[number] = !two[0].battery_level || !two[1].battery_level;
    else if (style & (HidNpadStyleTag_NpadFullKey | SIDEWAYS)) hidGetNpadPowerInfoSingle(id, &one), weak[number] = !one.battery_level && !one.is_powered;
    return weak[number];
}

void readControls(Controller (&to)[4]) {
    for (int i = 0; i < 4; i++) {
        to[i] = {};
        padUpdate(&pads[i]);
        if (!padIsConnected(&pads[i])) continue;
        to[i].there = true;
        read(pads[i], to[i]);
        to[i].weak = isWeak(i);
    }
}

void shakeControl(int number, bool on) {
    static bool shaking[4];
    if (!on && !shaking[number]) return;
    shaking[number] = on;
    const uint32_t style = padGetStyleSet(&pads[number]);
    if (!style) return;
    if (style != motorsFor[number]) {
        const uint32_t kind = style & -style;
        motorCount[number] = kind & SIDEWAYS ? 1 : 2;
        const HidNpadIdType id = padIsHandheld(&pads[number]) ? HidNpadIdType_Handheld : HidNpadIdType(HidNpadIdType_No1 + number);
        if (R_FAILED(hidInitializeVibrationDevices(motors[number], motorCount[number], id, HidNpadStyleTag(kind)))) return;
        motorsFor[number] = style;
    }
    HidVibrationValue value[2];
    for (HidVibrationValue &v : value) v = { on ? 0.45f : 0.0f, 160, on ? 0.35f : 0.0f, 320 };
    hidSendVibrationValues(motors[number], value, motorCount[number]);
}
#endif
