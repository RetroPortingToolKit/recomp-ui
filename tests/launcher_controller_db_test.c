/* gamecontrollerdb.txt beside the program makes SDL treat an unknown device as
 * a gamepad, in the launcher and again in the game that starts after SDL_Quit. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include "launcher_platform.h"
#include "recomp_launcher.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

/* The build folder may hold any characters, so the paths are UTF-8. */
static void write_db(const char* path, const char* line) {
#if defined(LNG_SDL3)
    assert(SDL_SaveFile(path,line,strlen(line)));
#else
    SDL_RWops* file=SDL_RWFromFile(path,"wb");assert(file);
    assert(SDL_RWwrite(file,line,1,strlen(line))==strlen(line));assert(SDL_RWclose(file)==0);
#endif
}
static void remove_db(const char* path) {
#if defined(_WIN32)
    wchar_t wide[4096];assert(MultiByteToWideChar(CP_UTF8,0,path,-1,wide,4096));_wremove(wide);
#else
    remove(path);
#endif
}

static bool start_and_ask(char* guid, size_t size) {
#if defined(LNG_SDL3)
    assert(SDL_Init(SDL_INIT_JOYSTICK|SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc desc;SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_UNKNOWN;desc.naxes=2;desc.nbuttons=10;
    desc.vendor_id=0xfeed;desc.product_id=0xbeef;desc.name="Unknown USB adapter";
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);assert(id);
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id),guid,(int)size);
    bool gamepad=SDL_IsGamepad(id);
#else
    SDL_SetMainReady();assert(SDL_Init(SDL_INIT_JOYSTICK|SDL_INIT_GAMECONTROLLER)==0);
    SDL_VirtualJoystickDesc desc;memset(&desc,0,sizeof(desc));
    desc.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;desc.type=SDL_JOYSTICK_TYPE_UNKNOWN;
    desc.naxes=2;desc.nbuttons=10;desc.vendor_id=0xfeed;desc.product_id=0xbeef;desc.name="Unknown USB adapter";
    int device=SDL_JoystickAttachVirtualEx(&desc);assert(device>=0);
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(device),guid,(int)size);
    bool gamepad=SDL_IsGameController(device)==SDL_TRUE;
#endif
    SDL_Quit();
    return gamepad;
}

int main(void) {
    char guid[40],path[4096];
#if defined(LNG_SDL3)
    snprintf(path,sizeof(path),"%sgamecontrollerdb.txt",SDL_GetBasePath());
#else
    char* base=SDL_GetBasePath();assert(base);
    snprintf(path,sizeof(path),"%sgamecontrollerdb.txt",base);SDL_free(base);
#endif
    remove_db(path);
    assert(!recomp_launcher_use_controller_db());
    assert(!start_and_ask(guid,sizeof(guid)));
    char line[256];snprintf(line,sizeof(line),"%s,Adapter,a:b0,b:b1,x:b2,y:b3,back:b6,start:b7,leftx:a0,lefty:a1,platform:%s,\n",guid,SDL_GetPlatform());
    write_db(path,line);
    assert(recomp_launcher_use_controller_db());
    assert(start_and_ask(guid,sizeof(guid)));   /* the launcher */
    assert(start_and_ask(guid,sizeof(guid)));   /* the game, after SDL_Quit */
    assert(recomp_launcher_use_controller_db());
    remove_db(path);
    puts("PASS: controller mapping file reaches the launcher and the game");
    return 0;
}
