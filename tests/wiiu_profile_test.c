/* The wiiu profile: found by its own names, never by those of the Wii, and the
 * profiles of the Wii and the 3DS are what they were. */
#include "launcher_profile.h"
#include "launcher_system.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void expect(int cond, const char* what) {
    if (cond) return;
    fprintf(stderr, "FAIL: %s\n", what);
    ++fails;
}

static int has_panel(const char* const* panels, const char* name) {
    for (; *panels; ++panels) if (strcmp(*panels, name) == 0) return 1;
    return 0;
}

static void wiiu(void) {
    const char* aliases[] = { "wiiu", "WiiU", "wii-u", "NintendoWiiU" };
    for (unsigned i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        RecompLauncherCGameInfo game = {0};
        expect(launcher_profile_apply(aliases[i], &game), "the name is known");
        const SystemProfile* profile = launcher_system_infer(&game);
        expect(profile == launcher_system_by_id(aliases[i]), "id and platform name the same profile");
        expect(strcmp(profile->id, "wiiu") == 0, "it is wiiu");
        expect(profile->controller.button_count <= RECOMP_LAUNCHER_MAX_BINDINGS, "every button has a place in the settings");
        for (int button = 0; button < profile->controller.button_count; ++button)
            expect(profile->controller.buttons[button].code == button, "indices without a gap");
        expect(strcmp(profile->controller.buttons[0].label, "A") == 0 &&
               strcmp(profile->controller.buttons[7].label, "ZR") == 0 &&
               strcmp(profile->controller.buttons[23].label, "Right stick right") == 0, "the order that hosts rely on");
        expect(strcmp(profile->controller.image, "pad_wiiu_gamepad.png") == 0, "the card has a picture");
        expect(profile->controller.max_players == 5, "the GamePad and four others");
        expect(profile->save.kind == SAVE_SRAM && !game.sram_path, "the Save row, once the host names a save");
        expect(launcher_console_selects_devices(profile->id), "each connected controller is a device of its own");
        expect(has_panel(profile->panels_settings, "video") && has_panel(profile->panels_settings, "audio") &&
               !has_panel(profile->panels_settings, "hotkeys"), "Display and Audio");
        expect(game.num_players == 1 && game.settings_bindings, "one player until the host says more");
        expect(!game.controller_types && !game.num_display_layouts, "controllers and layouts are the host's");
        expect(!game.has_bios && !game.has_renderer && !game.has_supersampling && !game.widescreen_supported,
               "no capability by itself");
        /* A title may add capabilities without being inferred as PSX. */
        game.has_renderer = 1;
        expect(launcher_system_infer(&game) == profile, "the platform decides");
    }
}

static void others(void) {
    RecompLauncherCGameInfo wii = {0}, ctr = {0};
    expect(launcher_profile_apply("wii", &wii) && launcher_profile_apply("3ds", &ctr), "both are known");
    const SystemProfile* w = launcher_system_infer(&wii);
    expect(strcmp(w->id, "wii") == 0 && w == launcher_system_by_id("wii") && w == launcher_system_by_id("nintendowii"),
           "wii stays the Wii");
    expect(strcmp(wii.platform, "NINTENDO WII") == 0 && w->controller.button_count == 15 &&
           w->controller.max_players == 4 && !w->controller.player_tabs, "with its own controller");
    const SystemProfile* c = launcher_system_infer(&ctr);
    expect(strcmp(c->id, "3ds") == 0 && c->controller.button_count == 16 && !c->controller.player_tabs, "3ds as well");
    expect(launcher_console_selects_devices("wii") && launcher_console_selects_devices("gamecube") &&
           !launcher_console_selects_devices("3ds") && !launcher_console_selects_devices("psx"),
           "the consoles with such a list are the same as before");
    expect(!wii.native_save_host && !ctr.native_save_host, "saves stay as they were");
}

int main(void) {
    wiiu();
    others();
    if (fails) { fprintf(stderr, "wiiu_profile_test: %d failure(s)\n", fails); return 1; }
    printf("wiiu_profile_test: all checks passed\n");
    return 0;
}
