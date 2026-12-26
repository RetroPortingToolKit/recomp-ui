/* A connected device SDL has no layout for is reported, with the GUID a
 * gamecontrollerdb.txt line needs, and stops being reported once it has one. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include "launcher_input.h"
#include "launcher_platform.h"
#include <assert.h>

static int listed(const char* name, char guid[40]) {
    LauncherPad pads[8];
    const int n = launcher_input_unmapped(pads, 8);
    for (int i = 0; i < n; ++i)
        if (!strcmp(pads[i].name, name)) { snprintf(guid, 40, "%s", pads[i].guid); return 1; }
    return 0;
}

int main(void) {
    static const char name[] = "Plain USB pad";
    char guid[40] = "", line[256];
#if defined(LNG_SDL3)
    assert(SDL_Init(SDL_INIT_JOYSTICK|SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc desc;SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_UNKNOWN;desc.naxes=2;desc.nbuttons=10;
    desc.vendor_id=0xfeed;desc.product_id=0xbeed;desc.name=name;
    assert(SDL_AttachVirtualJoystick(&desc));
#else
    SDL_SetMainReady();assert(SDL_Init(SDL_INIT_JOYSTICK|SDL_INIT_GAMECONTROLLER)==0);
    SDL_VirtualJoystickDesc desc;memset(&desc,0,sizeof(desc));
    desc.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;desc.type=SDL_JOYSTICK_TYPE_UNKNOWN;
    desc.naxes=2;desc.nbuttons=10;desc.vendor_id=0xfeed;desc.product_id=0xbeed;desc.name=name;
    assert(SDL_JoystickAttachVirtualEx(&desc)>=0);
#endif
    assert(listed(name, guid) && strlen(guid) == 32);
    LauncherPad pads[LNG_MAX_PADS];
    int n = launcher_input_poll(pads, LNG_MAX_PADS, 0);
    for (int i = 0; i < n; ++i) assert(strcmp(pads[i].guid, guid));
    snprintf(line, sizeof line, "%s,Plain pad,a:b0,b:b1,back:b6,start:b7,leftx:a0,lefty:a1,", guid);
#if defined(LNG_SDL3)
    assert(SDL_AddGamepadMapping(line) >= 0);
#else
    assert(SDL_GameControllerAddMapping(line) >= 0);
#endif
    char again[40];
    assert(!listed(name, again));
    n = launcher_input_poll(pads, LNG_MAX_PADS, 0);
    int found = 0;
    for (int i = 0; i < n; ++i) found |= !strcmp(pads[i].guid, guid);
    assert(found);
    launcher_input_shutdown();
    SDL_Quit();
    puts("PASS: an unmapped device is named until it has a layout");
    return 0;
}
