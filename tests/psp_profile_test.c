#include "launcher_profile.h"
#include "launcher_system.h"
#include <string.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void) {
    RecompLauncherCGameInfo game = {0};
    CHECK(launcher_profile_apply("psp", &game));
    const SystemProfile* psp = launcher_system_infer(&game);
    CHECK(psp && psp == launcher_system_by_id("psp"));
    // One row of the DISPLAY card: the renderer, when the host has a choice of them.
    CHECK(strcmp(psp->panels_settings[0], "video") == 0);
    CHECK(psp->video.renderer && psp->video.renderer_help);
    CHECK(psp->video.hide_window_scale && psp->video.hide_fullscreen && psp->video.hide_legacy_filter);
    CHECK(!game.has_renderer);
    // Everybody else keeps the rows every card has, and the shared tooltip.
    const char* const others[] = {"snes", "psx", "ps2", "ps3", "psvita", "gba", "n64", "nes", "genesis", "gb", "gbc", "nds",
        "gamecube", "wii", "wiiu", "switch", "3ds", "cdi", "3do", "vb", "saturn", "dreamcast", "xbox", "xbox360"};
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); ++i) {
        RecompLauncherCGameInfo other = {0};
        CHECK(launcher_profile_apply(others[i], &other));
        const SystemProfile* profile = launcher_system_infer(&other);
        CHECK(profile && profile != psp);
        CHECK(!profile->video.hide_window_scale && !profile->video.hide_fullscreen && !profile->video.renderer_help);
    }
    return 0;
}
