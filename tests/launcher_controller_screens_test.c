/* Controllers that carry a screen, and controllers the console takes one of
 * (RecompLauncherCControllerType.second_screen and .exclusive).
 *
 * The Screen layout row follows the chosen controller as soon as the host's
 * list says which one has a screen; the saved layout stays while the row is
 * away. A list without either flag, and a host without a list, behave as
 * before.
 *
 * Includes the model translation unit, as launcher_port_type_test.c does.
 */
#include "launcher_model.c"
#include "launcher_profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void launcher_binds_set_zapper(int a, int b);
void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

static int fails;

static void expect(int cond, const char* what) {
    if (cond) { printf("ok: %s\n", what); return; }
    fprintf(stderr, "FAIL: %s\n", what);
    ++fails;
}

enum { PAD = 1, PRO = 2 };
static const char* const kLayouts[] = { "Side by side", "Above/below", "Separate windows" };
/* Positional up to image_path, as existing hosts write them, and with both. */
static const RecompLauncherCControllerType kPlain[] = {
    { PAD, 3u, 0, "GamePad", NULL, NULL },
    { PRO, 3u, 0, "Pro Controller", NULL, NULL },
};
static const RecompLauncherCControllerType kScreens[] = {
    { PAD, 3u, 0, "GamePad", NULL, NULL, 1, 1 },
    { PRO, 3u, 0, "Pro Controller", NULL, NULL, 0, 0 },
};

static RecompLauncherCSettings io;

static LauncherModel* session(const char* console, const RecompLauncherCControllerType* types, int count, int players) {
    static RecompLauncherCGameInfo game;
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    if (!m) { fprintf(stderr, "FAIL: out of memory\n"); exit(1); }
    memset(&game, 0, sizeof(game));
    launcher_profile_apply(console, &game);
    game.name = "Screens Fixture";
    game.num_players = players;
    game.controller_types = types;
    game.controller_type_count = count;
    game.display_layout_labels = kLayouts;
    game.num_display_layouts = 3;
    launcher_model_init(m, &io, &game, NULL);
    return m;
}

static void test_without_flags(void) {
    memset(&io, 0, sizeof(io));
    io.display_layout = 1;
    LauncherModel* m = session("nds", NULL, 0, 1);
    expect(launcher_model_display_layout_shown(m), "layouts without a controller list: the row is there");
    m->num_display_layouts = 0;
    expect(!launcher_model_display_layout_shown(m), "and without layouts it is not");
    free(m);

    m = session("3ds", kPlain, 2, 1);
    expect(launcher_model_display_layout_shown(m), "a list that names no screen changes nothing");
    launcher_model_set_port_type(m, 0, 1);
    expect(m->s.pad_mode[0] == PRO && launcher_model_display_layout_shown(m), "whatever is chosen from it");
    free(m);

    m = session("wii", kPlain, 2, 2);
    expect(m->s.pad_mode[0] == PAD && m->s.pad_mode[1] == PAD, "the first choice is still the default of every seat");
    expect(!launcher_model_port_type_unavailable(m, 1, 0), "and every seat may take it");
    free(m);
}

static void test_layout_follows_controller(void) {
    memset(&io, 0, sizeof(io));
    io.display_layout = 2;
    LauncherModel* m = session("wiiu", kScreens, 2, 1);
    expect(m->s.pad_mode[0] == PAD && launcher_model_display_layout_shown(m), "the GamePad has a screen: the row is there");
    expect(!strcmp(launcher_model_display_layout_label(m), "Separate windows"), "with the saved layout");
    launcher_model_set_port_type(m, 0, 1);
    expect(m->s.pad_mode[0] == PRO && !launcher_model_display_layout_shown(m), "a Pro Controller alone: one screen, no row");
    expect(m->s.display_layout == 2, "the saved layout stays");
    RecompLauncherCSettings out;
    memset(&out, 0, sizeof(out));
    launcher_model_commit(m, &out);
    expect(out.display_layout == 2 && out.pad_mode[0] == PRO, "and goes back to the host");
    launcher_model_set_port_type(m, 0, 0);
    expect(launcher_model_display_layout_shown(m) && m->s.display_layout == 2, "the GamePad again: the same layout");
    free(m);
}

static void test_exclusive(void) {
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("wiiu", kScreens, 2, 2);
    expect(m->s.pad_mode[0] == PAD && m->s.pad_mode[1] == PRO, "one GamePad: the second seat gets the next choice");
    const char* why = launcher_model_port_type_unavailable(m, 1, 0);
    expect(why && strstr(why, "Player 1"), "and is told who has it");
    launcher_model_set_port_type(m, 1, 0);
    expect(m->s.pad_mode[1] == PRO, "so it cannot be chosen");
    launcher_model_set_port_type(m, 0, 1);
    expect(!launcher_model_port_type_unavailable(m, 1, 0), "free once Player 1 lets go");
    launcher_model_set_port_type(m, 1, 0);
    expect(m->s.pad_mode[1] == PAD && launcher_model_display_layout_shown(m), "a GamePad in any seat has the screen");
    expect(launcher_model_port_type_unavailable(m, 0, 0) != NULL, "and Player 1 has to wait for it now");
    free(m);

    io.pad_mode[0] = io.pad_mode[1] = PAD;
    m = session("wiiu", kScreens, 2, 2);
    expect(m->s.pad_mode[0] == PAD && m->s.pad_mode[1] == PRO, "saved twice: the lower seat keeps it");
    free(m);
}

static void test_rows(void) {
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("3ds", NULL, 0, 1);
    expect(!m->window_scale_hidden && !m->fullscreen_hidden && !m->volume_hidden && !launcher_model_fixed_input(m, 0),
           "a host that says nothing keeps every row and the Input list");
    expect(!launcher_model_start_folder_offered(m) && !launcher_model_set_start_folder(m, "x") && !m->rom_art,
           "and has no folder for a start and no picture of the file");
    free(m);
}

/* What a device is can depend on the seat, its controller and the others. */
static const char* input_text(void* ctx, int seat, const int* modes, int seats) {
    if (ctx != &io) return "wrong context";
    if (seats == 2 && seat == 1 && modes[0] == PAD) return "the second pad";
    return modes[seat] == PAD ? "keyboard and mouse" : seat ? NULL : "keyboard";
}

static void test_fixed_input(void) {
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("wiiu", kScreens, 2, 2);
    m->fixed_input = input_text;
    m->fixed_input_ctx = &io;
    expect(!strcmp(launcher_model_fixed_input(m, 0), "keyboard and mouse") &&
           !strcmp(launcher_model_fixed_input(m, 1), "the second pad"), "each seat has its own text");
    launcher_model_set_port_type(m, 0, 1);
    expect(!strcmp(launcher_model_fixed_input(m, 0), "keyboard") && !strcmp(launcher_model_fixed_input(m, 1), ""),
           "which follows the controllers, and may be empty");
    expect(!strcmp(launcher_model_fixed_input(m, 2), ""), "a seat that is not there says nothing");
    free(m);
}

static const char* art(void* ctx, const char* path) {
    ++*(int*)ctx;
    return strstr(path, "good") ? "/icons/good.tga" : NULL;
}

static void test_rom_art(void) {
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("wiiu", kScreens, 2, 1);
    int asked = 0;
    m->rom_art = art;
    m->rom_art_ctx = &asked;
    launcher_model_set_rom(m, "good/one.rpx");
    expect(asked == 1 && !strcmp(m->rom_art_path, "/icons/good.tga"), "the picture comes with the chosen file");
    launcher_model_set_rom(m, "bad/one.rpx");
    expect(asked == 2 && !m->rom_art_path[0], "and goes with it");
    free(m);
}

static void test_start_folder(void) {
    static char folder[8] = "before";
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("wiiu", kScreens, 2, 1);
    m->start_folder_label = "Import a save...";
    m->start_folder_path = folder;
    m->start_folder_capacity = sizeof(folder);
    expect(launcher_model_start_folder_offered(m) && launcher_model_set_start_folder(m, "a/saves") &&
           !strcmp(folder, "a/saves"), "the folder goes into the host's buffer");
    expect(!launcher_model_set_start_folder(m, "too/long") && !strcmp(folder, "a/saves"), "one that does not fit changes nothing");
    expect(launcher_model_set_start_folder(m, NULL) && !folder[0], "and it can be taken back");
    m->in_session = true;
    expect(!launcher_model_start_folder_offered(m), "not while the game runs");
    free(m);
}

static void test_defaults_settle(void) {
    memset(&io, 0, sizeof(io));
    LauncherModel* m = session("wiiu", kScreens, 2, 2);
    m->has_default_settings = true;
    memset(&m->default_settings, 0, sizeof(m->default_settings));
    m->default_settings.pad_mode[0] = m->default_settings.pad_mode[1] = PAD;
    launcher_model_restore_defaults(m);
    expect(m->s.pad_mode[0] == PAD && m->s.pad_mode[1] == PRO, "defaults that name one controller twice are settled as well");
    free(m);
}

int main(void) {
    test_without_flags();
    test_layout_follows_controller();
    test_exclusive();
    test_rows();
    test_fixed_input();
    test_rom_art();
    test_start_folder();
    test_defaults_settle();
    if (fails) { fprintf(stderr, "launcher_controller_screens_test: %d failure(s)\n", fails); return 1; }
    printf("launcher_controller_screens_test: all checks passed\n");
    return 0;
}
