/* The wiiu profile: found by its own names, never by those of the Wii, and the
 * profiles of the Wii and the 3DS are what they were. */
#include "launcher_profile.h"
#include "launcher_model.h"
#include "launcher_system.h"
#include "launcher_theme.h"
#include "sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Pulled in by the model TU; unrelated to the profile. */
void launcher_binds_set_zapper(int a, int b);
void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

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

/* Its own colours, and those of no other console. */
static void theme(void) {
    RecompLauncherCGameInfo game = {0};
    launcher_profile_apply("wiiu", &game);
    const LauncherTheme own = launcher_theme_by_name(game.theme), usual = launcher_theme_default();
    expect(!own.scanlines && own.accent.b > own.accent.r && own.accent.r != usual.accent.r, "a theme of its own");
    expect(launcher_theme_by_name("wii").accent.r == usual.accent.r, "the Wii keeps the one it has");
}

/* A controller that was chosen and is away is shown so, also without a Type list. */
static void away(void) {
    RecompLauncherCGameInfo game = {0};
    RecompLauncherCSettings settings = {0};
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
    if (!m) { expect(0, "memory"); return; }
    launcher_profile_apply("wiiu", &game);
    settings.player_src[0] = 2;
    launcher_model_init(m, &settings, &game, NULL);
    expect(launcher_model_player_port_types(m, 0, NULL, 0) == 0, "no Type list unless the host has one");
    m->player_pad_id[0] = 0;
    expect(launcher_model_device_missing(m, 0), "away");
    m->player_pad_id[0] = 7;
    expect(!launcher_model_device_missing(m, 0), "there");
    m->s.player_src[0] = 1; m->player_pad_id[0] = 0;
    expect(!launcher_model_device_missing(m, 0) && !launcher_model_device_missing(m, -1), "the keyboard is always there");
    launcher_model_release(m);
    free(m);
}

/* A program is known by all of its bytes, whatever its size: one that is 512
 * above a multiple of 1024 has no copier header. The SNES page still takes one
 * off, and so does every console but the 3DS. */
static void whole_file(void) {
    static uint8_t file[4096 + 512];
    static uint8_t all[1][32], body[1][32];
    static const char path[] = "wiiu_profile_test.rpx";
    for (size_t i = 0; i < sizeof file; ++i) file[i] = (uint8_t)(i * 7 + i / 256);
    recompui_sha256_compute(file, sizeof file, all[0]);
    recompui_sha256_compute(file + 512, sizeof file - 512, body[0]);
    FILE* f = fopen(path, "wb");
    const int written = f && fwrite(file, 1, sizeof file, f) == sizeof file;
    if (f) fclose(f);
    expect(written, "a file to pick");
    for (int console = 0; console < 2; ++console) {
        RecompLauncherCGameInfo game = {0};
        RecompLauncherCSettings settings = {0};
        LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
        if (!m) { expect(0, "memory"); return; }
        launcher_profile_apply(console ? "snes" : "wiiu", &game);
        game.known_sha256 = all;
        game.num_known_sha256 = 1;
        game.host_persists_paths = 1;
        launcher_model_init(m, &settings, &game, path);
        expect(launcher_model_rom_verified(m) == !console, console ? "snes: without its header it is another file" : "wiiu: the whole file");
        m->known_sha256 = body;
        launcher_model_set_rom(m, path);
        expect(launcher_model_rom_verified(m) == !!console, console ? "snes: known without its header" : "wiiu: not without its first 512 bytes");
        launcher_model_release(m);
        free(m);
    }
    remove(path);
    static const char* const others[] = { "snes", "nes", "gb", "gbc", "gba", "n64", "genesis", "nds", "psx", "ps2", "psp",
        "psvita", "saturn", "dreamcast", "gamecube", "wii", "cdi", "3do", "xbox", "xbox360", "smsgg", "vb" };
    for (size_t i = 0; i < sizeof others / sizeof others[0]; ++i) {
        const SystemProfile* profile = launcher_system_by_id(others[i]);
        expect(profile && !profile->rom_whole_file, others[i]);
    }
    expect(launcher_system_by_id("3ds")->rom_whole_file == 1, "3ds: the whole file, as before");
}

static int refuse_at_length(void* ctx, const char* source, char* message, size_t size) {
    (void)source;
    snprintf(message, size, "%s", (const char*)ctx);
    return 1;
}

/* Without a file the card reads as the disc consoles' does before a disc is
 * picked; other cartridge consoles keep their own way. A long reason of the
 * host is whole. */
static void card(void) {
    static char why[401];
    RecompLauncherCGameInfo game = {0};
    RecompLauncherCSettings settings = {0};
    RecompLauncherCNativeSaveHost save = {0};
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
    char line[64];
    if (!m) { expect(0, "memory"); return; }
    memset(why, 'w', sizeof why - 1);
    save.ctx = why;
    save.import_file = refuse_at_length;
    launcher_profile_apply("wiiu", &game);
    game.region = "USA";
    game.sram_path = "none.sav";
    game.native_save_host = &save;
    game.host_persists_paths = 1;
    launcher_model_init(m, &settings, &game, "");
    launcher_model_rom_headline(m, line, sizeof line);
    expect(launcher_model_empty_card(m) && !strcmp(line, "No Game loaded") && !strcmp(m->rom_file, "(none)") &&
           !strcmp(launcher_model_region_label(m), "\xE2\x80\x94") && !m->rom_detail[0] && !launcher_model_can_launch(m),
           "no game: the words of the other consoles, a dash and no reason");
    expect(!launcher_model_save_status(m)[0], "nothing is said of the save yet");
    launcher_model_release(m);
    save.said = "A save that was cut off was taken back.";
    launcher_model_init(m, &settings, &game, "");
    expect(!strcmp(launcher_model_save_status(m), save.said), "what the host has to say of it before anybody does something");
    launcher_model_import_sram(m, "from.sav");
    expect(!strcmp(launcher_model_save_status(m), why), "the whole reason");
    m->rom_present = true;
    expect(!launcher_model_empty_card(m) && !strcmp(launcher_model_region_label(m), "USA"), "with a file: its region");
    m->region = "";
    expect(!launcher_model_region_label(m)[0], "no region, no row");
    m->rom_present = false;
    m->region = "USA";
    m->profile = launcher_system_by_id("snes");
    expect(!launcher_model_empty_card(m) && !strcmp(launcher_model_region_label(m), "USA"), "snes: as before");
    launcher_model_release(m);
    free(m);
}

/* The layout of the screens counts for whoever has the controller with a
 * screen. Without one it waits, and a list that names none changes nothing. */
static void layout(void) {
    static const char* const layouts[] = { "Side by side", "Stacked window", "Separate windows" };
    static const RecompLauncherCControllerType screens[] = {
        { 1, 3u, 0, "GamePad", NULL, NULL, 1 }, { 2, 3u, 0, "Pro", NULL, NULL } };
    static const RecompLauncherCControllerType plain[] = {
        { 1, 3u, 0, "GamePad", NULL, NULL }, { 2, 3u, 0, "Pro", NULL, NULL } };
    for (int with = 0; with < 2; ++with) {
        RecompLauncherCGameInfo game = {0};
        RecompLauncherCSettings settings = {0}, out = {0};
        LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
        if (!m) { expect(0, "memory"); return; }
        launcher_profile_apply("wiiu", &game);
        game.num_players = 2;
        game.controller_types = with ? screens : plain;
        game.controller_type_count = 2;
        game.display_layout_labels = layouts;
        game.num_display_layouts = 3;
        settings.pad_mode[0] = 1;
        settings.pad_mode[1] = 2;
        settings.display_layout = 1;
        launcher_model_init(m, &settings, &game, NULL);
        expect(!launcher_model_display_layout_waits_for(m), "somebody has the screen");
        launcher_model_set_display_layout(m, 2);
        launcher_model_set_display_layout(m, 3);
        launcher_model_set_display_layout(m, -1);
        expect(m->s.display_layout == 2, "one of the list");
        launcher_model_set_port_type(m, 0, 1);
        const char* name = launcher_model_display_layout_waits_for(m);
        expect(with ? name && !strcmp(name, "GamePad") : !name, "only the list with a screen has somebody to wait for");
        launcher_model_set_display_layout(m, 0);
        expect(m->s.display_layout == (with ? 2 : 0), "nothing is chosen on a greyed row");
        launcher_model_commit(m, &out);
        expect(out.display_layout == m->s.display_layout, "the host gets it back either way");
        launcher_model_set_port_type(m, 1, 0);
        expect(!launcher_model_display_layout_waits_for(m), "any player can have the screen");
        m->player_count = 1;
        expect(!launcher_model_display_layout_waits_for(m) == !with, "one who is there");
        expect(!launcher_model_display_layout_in_band(m), "beside the filter row it is a fifth row");
        m->linear_filter_hidden = true;
        expect(launcher_model_display_layout_in_band(m), "in its place it is not");
        launcher_model_release(m);
        free(m);
    }
}

/* The motion rows are for whoever has the controller with the sensors. A host
 * that knows nothing of them has none and gets its zeroes back. */
static void motion(void) {
    static const RecompLauncherCControllerType sensors[] = {
        { 1, 3u, 0, "GamePad", NULL, NULL, 1, 1 }, { 2, 3u, 0, "Pro", NULL, NULL } };
    static const RecompLauncherCControllerType plain[] = {
        { 1, 3u, 0, "GamePad", NULL, NULL, 1 }, { 2, 3u, 0, "Pro", NULL, NULL } };
    static const struct { int set, kept; } percents[] = { { 150, 150 }, { 152, 150 }, { 153, 155 }, { 1, 25 }, { 26, 25 }, { 999, 400 }, { 100, 100 } };
    for (int with = 0; with < 2; ++with) {
        RecompLauncherCGameInfo game = {0};
        RecompLauncherCSettings settings = {0}, out = {0};
        LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
        if (!m) { expect(0, "memory"); return; }
        launcher_profile_apply("wiiu", &game);
        game.num_players = 2;
        game.controller_types = with ? sensors : plain;
        game.controller_type_count = 2;
        settings.pad_mode[0] = 2;
        settings.pad_mode[1] = 1;
        launcher_model_init(m, &settings, &game, NULL);
        expect(!launcher_model_motion_offered(m, 0) && launcher_model_motion_offered(m, 1) == !!with, "the GamePad has them, a Pro Controller has not");
        expect(!launcher_model_motion_offered(m, -1) && !launcher_model_motion_offered(m, 2) && !launcher_model_motion_offered(NULL, 0), "nobody else");
        expect(!m->s.motion_off[1] && launcher_model_motion_sensitivity(m, 1) == 100, "on and as far as the controller, until somebody chooses");
        launcher_model_set_motion(m, 0, false);
        launcher_model_set_motion_sensitivity(m, 0, 200);
        expect(!m->s.motion_off[0] && !m->s.motion_sensitivity[0], "nothing is chosen without the rows");
        for (size_t i = 0; i < sizeof percents / sizeof percents[0]; ++i) {
            launcher_model_set_motion_sensitivity(m, 1, percents[i].set);
            expect(launcher_model_motion_sensitivity(m, 1) == (with ? percents[i].kept : 100), "steps of 5 from 25 to 400");
        }
        launcher_model_set_motion_sensitivity(m, 1, 175);
        launcher_model_set_motion(m, 1, false);
        launcher_model_commit(m, &out);
        expect(out.motion_off[1] == with && out.motion_sensitivity[1] == (with ? 175 : 0) && !out.motion_off[0] && !out.motion_sensitivity[0], "the host gets them back");
        launcher_model_set_motion(m, 1, true);
        expect(!m->s.motion_off[1], "and on again");
        launcher_model_set_port_type(m, 1, 1);
        expect(!launcher_model_motion_offered(m, 1), "gone with the GamePad");
        launcher_model_release(m);
        free(m);
    }
    RecompLauncherCGameInfo wii = {0};
    RecompLauncherCSettings settings = {0};
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof *m);
    if (!m) { expect(0, "memory"); return; }
    launcher_profile_apply("wii", &wii);
    launcher_model_init(m, &settings, &wii, NULL);
    expect(!launcher_model_motion_offered(m, 0), "a console without such a list has no rows");
    launcher_model_release(m);
    free(m);
}

int main(void) {
    wiiu();
    motion();
    theme();
    away();
    card();
    layout();
    whole_file();
    others();
    if (fails) { fprintf(stderr, "wiiu_profile_test: %d failure(s)\n", fails); return 1; }
    printf("wiiu_profile_test: all checks passed\n");
    return 0;
}
