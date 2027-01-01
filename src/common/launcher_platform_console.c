/* SDL2-only hosts share one renderer with the game when borrowing its window. */
#include "launcher_platform.h"
#include "launcher_gl.h"
#include <string.h>

static SDL_Renderer *active;
static bool owns_renderer;
static bool hidden;
static bool quit_sdl = true;

SDL_Renderer *launcher_active_renderer(void) { return active; }
void launcher_platform_set_hidden_window(bool value) { hidden = value; }
void launcher_platform_set_quit_sdl(bool value) { quit_sdl = value; }

void launcher_platform_refresh_metrics(LauncherPlatform *p) {
    int w, h;
    SDL_GetWindowSize(p->window, &w, &h);
    if (SDL_GetRendererOutputSize(active, &p->pixel_w, &p->pixel_h) < 0) {
        p->pixel_w = w;
        p->pixel_h = h;
    }
    if (w <= 0 || h <= 0) return;
    const float fit = SDL_min(1.0f, SDL_min(w / 820.0f, h / 600.0f));
    p->scale_changed = p->display_scale != fit;
    p->display_scale = fit;
    p->input_scale = fit;
    int lw = (int)(w / fit + 0.5f), lh = (int)(h / fit + 0.5f);
    p->size_changed = p->logical_w != lw || p->logical_h != lh;
    p->logical_w = lw;
    p->logical_h = lh;
}

static bool bind_window(LauncherPlatform *p, SDL_Window *window, bool borrowed) {
    memset(p, 0, sizeof *p);
    p->window = window;
    p->borrowed_window = borrowed;
    active = SDL_GetRenderer(window);
    owns_renderer = !active;
    if (!active) active = SDL_CreateRenderer(window, -1, 0);
    if (!active) {
        if (!borrowed) SDL_DestroyWindow(window);
        p->window = NULL;
        return false;
    }
    launcher_platform_refresh_metrics(p);
    return true;
}

bool launcher_platform_open_on_window(LauncherPlatform *p, SDL_Window *window) {
    return p && window && !active && bind_window(p, window, true);
}

bool launcher_platform_open(LauncherPlatform *p, const char *title, int w, int h) {
    if (!p || active) return false;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) < 0) return false;
    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0) {
        w = mode.w;
        h = mode.h;
    }
    SDL_Window *window = SDL_CreateWindow(title, 0, 0, w, h,
        hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN);
    if (window && bind_window(p, window, false)) return true;
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    return false;
}

void launcher_platform_present(LauncherPlatform *p) {
    if (p && active) SDL_RenderPresent(active);
}

void launcher_platform_set_icon(LauncherPlatform *p, const char *path) {
    /* Console icons are packaged by the SDK. */
    (void)p;
    (void)path;
}

void launcher_platform_close(LauncherPlatform *p) {
    if (!p || !p->window) return;
    if (owns_renderer && active) SDL_DestroyRenderer(active);
    active = NULL;
    if (!p->borrowed_window) {
        SDL_DestroyWindow(p->window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
        if (quit_sdl) SDL_Quit();
    }
    memset(p, 0, sizeof *p);
}
