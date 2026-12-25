/* Player-supplied controller mappings.
 *
 * SDL reports a device as a gamepad only when it knows the device's layout, so
 * plain USB HID adapters never reach the launcher or the game. SDL reads extra
 * layouts from the file named by SDL_GAMECONTROLLERCONFIG_FILE whenever its
 * gamepad subsystem starts. Naming gamecontrollerdb.txt there covers both the
 * launcher and the game that starts after it: SDL_Quit drops hints and added
 * mappings, but not the process environment. */
#include "launcher_platform.h"
#include "recomp_launcher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32) && defined(LNG_SDL3)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define DB_NAME "gamecontrollerdb.txt"
#define DB_HINT "SDL_GAMECONTROLLERCONFIG_FILE"

static bool file_exists(const char* path) {
#if defined(LNG_SDL3)
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
#else
    SDL_RWops* file = SDL_RWFromFile(path, "rb");
    if (!file) { SDL_ClearError(); return false; }
    SDL_RWclose(file);
    return true;
#endif
}

static bool find_database(char* out, size_t size) {
#if defined(__linux__) && !defined(__ANDROID__)
    /* An AppImage runs from a read-only mount; players put files beside it. */
    const char* image = getenv("APPIMAGE");
    const char* slash = image ? strrchr(image, '/') : NULL;
    if (slash) {
        int n = snprintf(out, size, "%.*s/" DB_NAME, (int)(slash - image), image);
        if (n > 0 && (size_t)n < size && file_exists(out)) return true;
    }
#endif
#if defined(LNG_SDL3)
    const char* base = SDL_GetBasePath();
    int n = base ? snprintf(out, size, "%s" DB_NAME, base) : -1;
#else
    char* base = SDL_GetBasePath();
    int n = base ? snprintf(out, size, "%s" DB_NAME, base) : -1;
    SDL_free(base);
#endif
    return n > 0 && (size_t)n < size && file_exists(out);
}

int recomp_launcher_use_controller_db(void) {
    char path[4096];
    const char* chosen = SDL_getenv(DB_HINT);
    if (chosen && *chosen) return 1;   /* the player's own setting wins */
    if (!find_database(path, sizeof(path))) return 0;
#if defined(LNG_SDL3)
    /* SDL3 answers from a cached copy of the environment, rebuilt after
     * SDL_Quit from the process's own. Set both. */
    bool set = SDL_SetEnvironmentVariable(SDL_GetEnvironment(), DB_HINT, path, true);
#if defined(_WIN32)
    /* SDL_setenv_unsafe takes the ANSI code page here; SDL reads UTF-16. */
    wchar_t wide[4096];
    set = MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 4096) > 0 &&
          SetEnvironmentVariableW(L"" DB_HINT, wide) && set;
#else
    set = SDL_setenv_unsafe(DB_HINT, path, 1) == 0 && set;
#endif
#else
    bool set = SDL_setenv(DB_HINT, path, 1) == 0;
#endif
    if (set) fprintf(stderr, "[launcher] controller mappings: %s\n", path);
    return set ? 1 : 0;
}
