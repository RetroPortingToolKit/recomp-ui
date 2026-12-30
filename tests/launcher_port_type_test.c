/* Type (emulated device) and Input (physical device) on the controller card.
 *
 * The Type list names the device the console sees in the port; the Input list
 * names the host device the player holds. On PSX the PS1 Mouse and the GunCon
 * used to sit in the Input list beside Keyboard and the gamepads. They are
 * Types now, and their Input is the host Mouse. Storage did not change (a
 * pointer device is still player_src 3/4, a pad type is still pad_mode), so a
 * seat that psxrecomp seeds from an existing settings.toml loads into the
 * equivalent Type + Input. These checks pin the lists, that mapping, and the
 * moves between Types.
 *
 * Includes the model translation unit, as launcher_pad_mode_test.c does.
 */
#include "launcher_model.c"
#include "consoles/ps2/ps2_profile.h"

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

enum { SRC_NONE = 0, SRC_KEYBOARD = 1, SRC_GAMEPAD = 2,
       SRC_MOUSE = RECOMP_LAUNCHER_SRC_MOUSE, SRC_GUNCON = RECOMP_LAUNCHER_SRC_GUNCON };
enum { MODE_ANALOG = 1, MODE_DIGITAL = 2, MODE_NEGCON = RECOMP_LAUNCHER_PAD_MODE_NEGCON,
       MODE_HOLD = RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD };

typedef struct {
    int psx, caps, players, locked, locked_mode;
    int src[2], mode[2];
} Fixture;

static LauncherModel* session(const Fixture* f) {
    static RecompLauncherCGameInfo game;
    static RecompLauncherCSettings io;
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    if (!m) { fprintf(stderr, "FAIL: out of memory\n"); ++fails; return NULL; }
    memset(&game, 0, sizeof(game));
    if (f->psx) launcher_profile_apply_psx(&game);
    else launcher_profile_apply_genesis(&game);
    game.has_native_mouse = f->caps;
    game.has_native_guncon = f->caps;
    game.has_native_negcon = f->caps;
    game.has_analog_hold_mode = f->caps;
    game.name = "Port Type Fixture";
    game.num_players = f->players ? f->players : 2;
    game.pad_mode_supported = 1;
    game.pad_mode_selectable = f->locked ? 0 : 1;
    game.locked_pad_mode = f->locked_mode;
    memset(&io, 0, sizeof(io));
    for (int i = 0; i < 2; ++i) { io.player_src[i] = f->src[i]; io.pad_mode[i] = f->mode[i]; }
    launcher_model_init(m, &io, &game, NULL);
    return m;
}

static int list_is(const LauncherModel* m, const char* const* want, int n) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    const int got = launcher_model_port_types(m, t, LNG_PORT_TYPE_MAX);
    if (got != n) { fprintf(stderr, "  list has %d entries, want %d\n", got, n); return 0; }
    for (int i = 0; i < n; ++i)
        if (strcmp(t[i].label, want[i]) != 0) {
            fprintf(stderr, "  entry %d is \"%s\", want \"%s\"\n", i, t[i].label, want[i]);
            return 0;
        }
    return 1;
}

static int find_type(const LauncherModel* m, const char* label) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    const int n = launcher_model_port_types(m, t, LNG_PORT_TYPE_MAX);
    for (int i = 0; i < n && i < LNG_PORT_TYPE_MAX; ++i)
        if (!strcmp(t[i].label, label)) return i;
    return -1;
}

static int seat_reads(const LauncherModel* m, int p, const char* type, const char* input) {
    const char* t = launcher_model_port_type_label(m, p);
    const char* i = launcher_model_player_src_label(m, p);
    if (strcmp(t, type) || strcmp(i, input)) {
        fprintf(stderr, "  seat %d reads Type \"%s\" Input \"%s\"\n", p + 1, t, i);
        return 0;
    }
    return 1;
}

static void test_psx_lists(void) {
    Fixture f = { 1, 1, 2, 0, 0, { SRC_KEYBOARD, SRC_NONE }, { MODE_ANALOG, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    static const char* const full[] = { "Auto (DualShock)", "DualShock (Analog)", "NeGcon", "PS1 Mouse", "GunCon" };
    expect(list_is(m, full, 5), "PSX Type list: Auto (DualShock), DualShock (Analog), NeGcon, PS1 Mouse, GunCon");
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    launcher_model_port_types(m, t, LNG_PORT_TYPE_MAX);
    expect(t[0].pad_mode == MODE_ANALOG && t[0].pointer == 0 && t[0].help,
           "Auto stores pad_mode 1 and explains itself");
    expect(t[1].pad_mode == MODE_HOLD && t[2].pad_mode == MODE_NEGCON &&
           t[3].pointer == SRC_MOUSE && t[4].pointer == SRC_GUNCON,
           "held DualShock is pad_mode 4, NeGcon 3; the pointer types are player_src 3 and 4");
    int short_help = 1;
    for (int i = 0; i < 5; ++i) if (t[i].help && strlen(t[i].help) > 60) short_help = 0;
    expect(short_help, "every Type tooltip is one short line (60 characters or less)");
    free(m);

    f.caps = 0;
    m = session(&f);
    if (!m) return;
    static const char* const bare[] = { "Auto (DualShock)" };
    expect(list_is(m, bare, 1), "a host without native peripherals lists Auto alone");
    free(m);
}

/* psxrecomp seeds player_src / pad_mode from settings.toml pN_device /
 * pN_mode (runtime/src/main.cpp, launcher_source_from_device). Each row is a
 * seat a current build can have saved. */
static void test_saved_settings_map(void) {
    struct { int src, mode; const char* type; const char* input; int keep_src, keep_mode; const char* what; } rows[] = {
        { SRC_KEYBOARD, MODE_ANALOG,  "Auto (DualShock)", "Keyboard", SRC_KEYBOARD, MODE_ANALOG,
          "keyboard + analog -> Auto (DualShock) + Keyboard" },
        { SRC_KEYBOARD, MODE_DIGITAL, "Auto (DualShock)", "Keyboard", SRC_KEYBOARD, MODE_ANALOG,
          "keyboard + digital -> Auto (DualShock) + Keyboard (unlocked digital is the same live DualShock)" },
        { SRC_NONE,     MODE_ANALOG,  "Auto (DualShock)", "None",     SRC_NONE,     MODE_ANALOG,
          "none -> Auto (DualShock) + None" },
        { SRC_KEYBOARD, MODE_NEGCON,  "NeGcon",           "Keyboard", SRC_KEYBOARD, MODE_NEGCON,
          "keyboard + negcon -> NeGcon + Keyboard" },
        { SRC_KEYBOARD, MODE_HOLD,    "DualShock (Analog)", "Keyboard", SRC_KEYBOARD, MODE_HOLD,
          "keyboard + analog_hold -> DualShock (Analog) + Keyboard" },
        { SRC_MOUSE,    MODE_ANALOG,  "PS1 Mouse",        "Mouse",    SRC_MOUSE,    MODE_ANALOG,
          "device mouse -> PS1 Mouse + Mouse" },
        { SRC_GUNCON,   MODE_ANALOG,  "GunCon",           "Mouse",    SRC_GUNCON,   MODE_ANALOG,
          "device guncon -> GunCon + Mouse" },
        { SRC_GUNCON,   MODE_NEGCON,  "GunCon",           "Mouse",    SRC_GUNCON,   MODE_NEGCON,
          "device guncon with a stored negcon mode -> GunCon + Mouse, mode kept" },
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        Fixture f = { 1, 1, 2, 0, 0, { rows[i].src, SRC_NONE }, { rows[i].mode, MODE_ANALOG } };
        LauncherModel* m = session(&f);
        if (!m) return;
        expect(seat_reads(m, 0, rows[i].type, rows[i].input) &&
               m->s.player_src[0] == rows[i].keep_src && m->s.pad_mode[0] == rows[i].keep_mode,
               rows[i].what);
        free(m);
    }

    /* A gamepad seat keeps its GUID; its Input names the pad. */
    Fixture f = { 1, 1, 2, 0, 0, { SRC_GAMEPAD, SRC_NONE }, { MODE_NEGCON, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    launcher_model_set_source(m, 0, SRC_GAMEPAD, 5, "DualSense Wireless Controller", "guid-ds");
    expect(seat_reads(m, 0, "NeGcon", "DualSense Wireless Controller"),
           "gamepad + negcon -> NeGcon + the named gamepad");
    free(m);
}

static void test_locked_titles(void) {
    Fixture f = { 1, 1, 1, 1, MODE_ANALOG, { SRC_KEYBOARD, SRC_NONE }, { MODE_DIGITAL, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    static const char* const analog[] = { "DualShock (Analog)", "PS1 Mouse", "GunCon" };
    expect(list_is(m, analog, 3), "analog-locked title: DualShock (Analog) plus the pointer types");
    expect(seat_reads(m, 0, "DualShock (Analog)", "Keyboard") && m->s.pad_mode[0] == MODE_ANALOG,
           "the locked DualShock is the seat's Type, the stored mode is the locked one");
    launcher_model_set_port_type(m, 0, find_type(m, "GunCon"));
    expect(m->s.player_src[0] == SRC_GUNCON && m->s.pad_mode[0] == MODE_ANALOG,
           "a locked title may still put a GunCon in the port (as the old Input list allowed)");
    launcher_model_set_port_type(m, 0, 0);
    expect(seat_reads(m, 0, "DualShock (Analog)", "Keyboard") && m->s.pad_mode[0] == MODE_ANALOG,
           "and goes back to its locked pad with the Keyboard");
    free(m);

    f.locked_mode = MODE_DIGITAL;
    f.caps = 0;
    m = session(&f);
    if (!m) return;
    static const char* const digital[] = { "Digital Pad" };
    expect(list_is(m, digital, 1), "digital-locked title without peripherals: Digital Pad alone (no longer a dash)");
    expect(launcher_model_port_type_index(m, 0) == 0, "and it is the seat's Type");
    free(m);
}

static void test_dashboard_deadzone(void) {
    Fixture f = { 1, 1, 8, 0, 0, { SRC_GAMEPAD, SRC_KEYBOARD }, { MODE_DIGITAL, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    expect(launcher_model_dashboard_deadzone(m, 0), "a digital PSX pad can use a host stick");
    expect(!launcher_model_dashboard_deadzone(m, 1), "keyboard has no stick slider");
    launcher_model_set_source(m, 1, SRC_MOUSE, 0, NULL, NULL);
    expect(!launcher_model_dashboard_deadzone(m, 1), "mouse has no stick slider");

    if (!launcher_model_multitap_enabled(m)) launcher_model_toggle_multitap(m);
    launcher_model_set_player_tab(m, 7);
    const int p = launcher_model_controller_port(m, launcher_model_player_tab(m));
    expect(p == 7, "last multitap tab edits player eight");
    launcher_model_set_source(m, p, SRC_NONE, 0, NULL, NULL);
    expect(!launcher_model_dashboard_deadzone(m, p), "empty seat has no slider");
    launcher_model_set_source(m, p, SRC_GAMEPAD, 8, "Pad", "guid-eight");
    expect(launcher_model_dashboard_deadzone(m, p), "assigning a pad exposes its slider");
    launcher_model_set_deadzone(m, 0, 65);
    launcher_model_set_deadzone(m, p, 17);
    launcher_model_set_player_tab(m, 0);
    expect(m->s.deadzone[7] == 17 && m->s.deadzone[0] == 65,
           "changing player eight leaves a custom player one value intact");
    free(m);

    f.psx = 0;
    m = session(&f);
    if (!m) return;
    expect(!launcher_model_dashboard_deadzone(m, 0), "Genesis dashboard is unchanged");
    free(m);
}

static void test_moves_between_types(void) {
    Fixture f = { 1, 1, 2, 0, 0, { SRC_KEYBOARD, SRC_NONE }, { MODE_ANALOG, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    launcher_model_set_port_type(m, 0, find_type(m, "GunCon"));
    expect(seat_reads(m, 0, "GunCon", "Mouse") && m->s.player_src[0] == SRC_GUNCON,
           "Type GunCon makes the Mouse the Input (a keyboard cannot aim it)");
    launcher_model_choose_source(m, 0, SRC_NONE, 0, NULL, NULL);
    expect(seat_reads(m, 0, "GunCon", "None") &&
           launcher_model_port_type_pointer(m, 0) == SRC_GUNCON,
           "Input None keeps the Type GunCon");
    launcher_model_choose_source(m, 0, SRC_GUNCON, 0, NULL, NULL);
    expect(seat_reads(m, 0, "GunCon", "Mouse"), "Input Mouse plugs the GunCon back in");
    launcher_model_set_port_type(m, 0, find_type(m, "NeGcon"));
    expect(seat_reads(m, 0, "NeGcon", "Keyboard") && m->s.pad_mode[0] == MODE_NEGCON,
           "a pad Type after a pointer one takes the Keyboard as its Input");
    launcher_model_set_port_type(m, 0, find_type(m, "DualShock (Analog)"));
    expect(seat_reads(m, 0, "DualShock (Analog)", "Keyboard") && m->s.pad_mode[0] == MODE_HOLD,
           "DualShock (Analog) stores its own pad_mode 4");
    launcher_model_set_port_type(m, 0, find_type(m, "PS1 Mouse"));
    expect(seat_reads(m, 0, "PS1 Mouse", "Mouse") && m->s.player_src[0] == SRC_MOUSE,
           "Type PS1 Mouse");
    launcher_model_choose_source(m, 0, SRC_NONE, 0, NULL, NULL);
    launcher_model_set_port_type(m, 0, find_type(m, "Auto (DualShock)"));
    expect(seat_reads(m, 0, "Auto (DualShock)", "None") && m->s.pad_mode[0] == MODE_ANALOG,
           "an empty pointer seat goes back to an empty Auto seat");
    launcher_model_set_source(m, 0, SRC_GAMEPAD, 3, "Pad", "guid-pad");
    expect(seat_reads(m, 0, "Auto (DualShock)", "Pad"), "a gamepad Input is a pad Type");
    free(m);
}

static void test_one_mouse_for_all_seats(void) {
    Fixture f = { 1, 1, 2, 0, 0, { SRC_GUNCON, SRC_KEYBOARD }, { MODE_ANALOG, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    const int mouse = find_type(m, "PS1 Mouse"), gun = find_type(m, "GunCon");
    const char* why = launcher_model_port_type_unavailable(m, 1, mouse);
    expect(why && strstr(why, "Player 1") && strstr(why, "GunCon"),
           "Player 2 cannot take a PS1 Mouse while Player 1's GunCon has the mouse, and is told why");
    expect(launcher_model_port_type_unavailable(m, 1, gun) != NULL && !launcher_model_pointer_free_for(m, 1),
           "nor a second GunCon, nor the Mouse Input");
    launcher_model_set_port_type(m, 1, gun);
    expect(m->s.player_src[1] == SRC_KEYBOARD && seat_reads(m, 1, "Auto (DualShock)", "Keyboard"),
           "a refused pick changes nothing");
    expect(launcher_model_port_type_unavailable(m, 0, mouse) == NULL,
           "the seat holding the mouse may switch it to a PS1 Mouse");
    free(m);
}

static void test_mouse_pair_card(void) {
    /* One-card title saved as pad in port 1 + mouse in port 2. */
    Fixture f = { 1, 1, 1, 0, 0, { SRC_GAMEPAD, SRC_MOUSE }, { MODE_ANALOG, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    expect(launcher_model_port_type_index(m, 0) == 0, "Player 1's card shows its port 1 pad as Auto");
    expect(launcher_model_visible_player_count(m) == 2, "a saved port 2 mouse keeps its Player 2 tab");
    launcher_model_set_port_type(m, 0, find_type(m, "PS1 Mouse"));
    expect(m->s.player_src[0] == SRC_MOUSE && m->s.player_src[1] == SRC_NONE,
           "Type PS1 Mouse on Player 1 moves the one mouse to port 1; port 2 empties");
    expect(launcher_model_visible_player_count(m) == 1, "and the Player 2 tab goes away");
    free(m);
}

/* Picking the PS1 Mouse or GunCon for Player 1 changes Player 1 only: no
 * device moves to port 2, no Player 2 tab appears, the open tab stays 1. */
static void test_pointer_on_player_1_has_no_side_effect(void) {
    const char* types[2] = { "PS1 Mouse", "GunCon" };
    for (int k = 0; k < 2; ++k) {
        Fixture f = { 1, 1, 1, 0, 0, { SRC_KEYBOARD, SRC_NONE }, { MODE_ANALOG, MODE_ANALOG } };
        LauncherModel* m = session(&f);
        if (!m) return;
        launcher_model_set_port_type(m, 0, find_type(m, types[k]));
        char what[128];
        snprintf(what, sizeof what, "%s on Player 1 stays in port 1 with no Player 2 side effect", types[k]);
        expect(m->s.player_src[0] == (k ? SRC_GUNCON : SRC_MOUSE) && m->s.player_src[1] == SRC_NONE &&
               launcher_model_visible_player_count(m) == 1 && launcher_model_player_tab(m) == 0,
               what);
        launcher_model_choose_source(m, 0, SRC_NONE, 0, NULL, NULL);
        launcher_model_choose_source(m, 0, k ? SRC_GUNCON : SRC_MOUSE, 0, NULL, NULL);
        expect(m->s.player_src[1] == SRC_NONE && launcher_model_visible_player_count(m) == 1,
               "the Input Mouse pick does not touch port 2 either");
        free(m);
    }
    /* Two-player title: Player 2's device is left alone. */
    Fixture f = { 1, 1, 2, 0, 0, { SRC_KEYBOARD, SRC_GAMEPAD }, { MODE_ANALOG, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    launcher_model_set_port_type(m, 0, find_type(m, "PS1 Mouse"));
    expect(m->s.player_src[0] == SRC_MOUSE && m->s.player_src[1] == SRC_GAMEPAD,
           "a two-player title keeps Player 2's gamepad");
    free(m);
}

static void test_hold_needs_host(void) {
    Fixture f = { 1, 1, 2, 0, 0, { SRC_KEYBOARD, SRC_NONE }, { MODE_HOLD, MODE_ANALOG } };
    LauncherModel* m = session(&f);
    if (!m) return;
    expect(m->s.pad_mode[0] == MODE_HOLD, "a saved held DualShock survives init");
    free(m);
    static RecompLauncherCGameInfo game;
    static RecompLauncherCSettings io;
    m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    memset(&game, 0, sizeof game); memset(&io, 0, sizeof io);
    launcher_profile_apply_psx(&game);
    game.name = "Old host"; game.num_players = 2;
    game.pad_mode_supported = 1; game.pad_mode_selectable = 1;
    io.player_src[0] = SRC_KEYBOARD; io.pad_mode[0] = MODE_HOLD;
    launcher_model_init(m, &io, &game, NULL);
    expect(m->s.pad_mode[0] == MODE_ANALOG && find_type(m, "DualShock (Analog)") < 0,
           "a host without the held DualShock neither lists nor keeps pad_mode 4");
    free(m);
}

static void test_genesis_unchanged(void) {
    Fixture f = { 0, 0, 2, 0, 0, { SRC_GAMEPAD, SRC_NONE }, { 0, 0 } };
    LauncherModel* m = session(&f);
    if (!m) return;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    const int n = launcher_model_port_types(m, t, LNG_PORT_TYPE_MAX);
    int same = n == prof->controller.mode_count;
    for (int i = 0; same && i < n; ++i)
        same = t[i].pad_mode == prof->controller.modes[i].mode && !t[i].pointer &&
               !strcmp(t[i].label, prof->controller.modes[i].label);
    expect(same, "Genesis: the Type list is exactly its pad modes, no pointer device");
    launcher_model_set_port_type(m, 0, 1);
    expect(m->s.pad_mode[0] == prof->controller.modes[1].mode && m->s.player_src[0] == SRC_GAMEPAD,
           "picking a Genesis Type stores its pad_mode and leaves the Input alone");
    expect(launcher_model_port_type_index(m, 0) == 1 && launcher_model_port_type_pointer(m, 0) == 0,
           "and reads back as that Type");
    m->s.player_src[1] = SRC_GUNCON;   /* a stray value from a host */
    expect(launcher_model_port_type_pointer(m, 1) == 0 &&
           strcmp(launcher_model_player_src_label(m, 1), "None") == 0,
           "a stray 4 is neither a Type nor an Input off PSX");
    free(m);
}

static void test_psx_player_deadzones(void) {
    static RecompLauncherCGameInfo game;
    static RecompLauncherCSettings io;
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    if (!m) { expect(0, "allocate launcher model"); return; }
    launcher_profile_apply_psx(&game);
    game.name = "PSX deadzone fixture";
    game.num_players = 8;
    io.player_src[0] = io.player_src[1] = io.player_src[4] = SRC_GAMEPAD;
    io.deadzone[0] = 13;
    io.deadzone[1] = 15;
    io.deadzone[4] = 21;
    launcher_model_init(m, &io, &game, NULL);
    expect(m->s.deadzone[0] == 13, "PSX preserves P1's whole-percent setting");
    expect(m->s.deadzone[1] == 15, "PSX preserves P2's own deadzone");

    launcher_model_set_deadzone(m, 1, 17);
    launcher_model_commit(m, &io);
    launcher_model_init(m, &io, &game, NULL);
    expect(m->s.deadzone[0] == 13 && m->s.deadzone[1] == 17 && m->s.deadzone[4] == 21,
           "editing P2 survives reopening without changing P1 or P5");

    memset(&game, 0, sizeof(game));
    launcher_profile_apply_ps2(&game);
    launcher_model_init(m, &io, &game, NULL);
    expect(m->s.deadzone[0] == 10 && m->s.deadzone[1] == 10,
           "PS2 still uses its shared five-percent steps");
    free(m);
}

int main(void) {
    test_psx_player_deadzones();
    test_psx_lists();
    test_saved_settings_map();
    test_locked_titles();
    test_moves_between_types();
    test_dashboard_deadzone();
    test_one_mouse_for_all_seats();
    test_mouse_pair_card();
    test_pointer_on_player_1_has_no_side_effect();
    test_hold_needs_host();
    test_genesis_unchanged();
    if (fails) { fprintf(stderr, "launcher_port_type_test: %d failure(s)\n", fails); return 1; }
    printf("launcher_port_type_test: all checks passed\n");
    return 0;
}
