/* The PS1 Mouse port device (player_src 3, RECOMP_LAUNCHER_SRC_MOUSE).
 *
 * psxrecomp can put a Sony PS1 Mouse in a controller port, driven by the host
 * pointer. The launcher offers it as a Type whose Input is the Mouse, but only
 * for the PSX profile: no other console here has a mouse port device, so everywhere else
 * a 3 must read as None and never be stored.
 *
 * Includes the model translation unit, as launcher_pad_mode_test.c does.
 */
#include "launcher_model.c"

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

enum { SRC_NONE = 0, SRC_KEYBOARD = 1, SRC_GAMEPAD = 2 };

static LauncherModel* session_players(int psx, int players, int p0_src, int p1_src) {
    static RecompLauncherCGameInfo game;
    static RecompLauncherCSettings io;
    LauncherModel* m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    if (!m) { fprintf(stderr, "FAIL: out of memory\n"); ++fails; return NULL; }
    memset(&game, 0, sizeof(game));
    if (psx) launcher_profile_apply_psx(&game);
    else launcher_profile_apply_genesis(&game);
    game.has_native_mouse = psx;
    game.has_native_guncon=psx; game.has_native_negcon=psx;
    game.name = "Mouse Source Fixture";
    game.num_players = players;
    game.pad_mode_supported = 1;
    game.pad_mode_selectable = 1;
    memset(&io, 0, sizeof(io));
    io.player_src[0] = p0_src;
    io.player_src[1] = p1_src;
    launcher_model_init(m, &io, &game, NULL);
    return m;
}

static LauncherModel* session(int psx, int p0_src) {
    return session_players(psx, 2, p0_src, SRC_NONE);
}

static void test_host_without_native_mouse(void) {
    LauncherModel* m = session(1, SRC_KEYBOARD);
    if (!m) return;
    m->has_native_mouse = false;
    m->has_native_guncon = false;
    m->has_native_negcon = false;
    expect(!launcher_model_mouse_source_available(m), "host must explicitly offer native Mouse");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_NONE, "unsupported host cannot store Mouse source");
    expect(!launcher_model_guncon_source_available(m) &&
           !launcher_model_negcon_mode_available(m),
           "other new peripheral choices also require host support");
    m->player_count = 5;
    expect(launcher_model_multitap_available(m),
           "existing PSX multitap remains available without native pointer support");
    free(m);
}
static void test_psx_offers_mouse(void) {
    LauncherModel* m = session(1, SRC_KEYBOARD);
    if (!m) return;
    expect(launcher_model_mouse_source_available(m), "PSX offers the mouse source");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE, "set_source stores 3 on PSX");
    expect(strcmp(launcher_model_player_src_label(m, 0), "Mouse") == 0,
           "the Input label names the physical Mouse");
    expect(strcmp(launcher_model_port_type_label(m, 0), "PS1 Mouse") == 0,
           "the Type label names the emulated PS1 Mouse");
    expect(m->s.player_gamepad_guid[0][0] == '\0', "a mouse seat carries no pad GUID");
    launcher_model_set_source(m, 0, SRC_NONE, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_NONE, "choosing None clears the mouse");
    free(m);
}

static void test_host_seeded_mouse_survives_init(void) {
    /* psxrecomp seeds player_src = 3 from settings.toml pN_device = "mouse". */
    LauncherModel* m = session(1, RECOMP_LAUNCHER_SRC_MOUSE);
    if (!m) return;
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE,
           "a host-seeded mouse seat survives launcher_model_init");
    expect(strcmp(launcher_model_port_type_label(m, 0), "PS1 Mouse") == 0 &&
           strcmp(launcher_model_player_src_label(m, 0), "Mouse") == 0,
           "and reads Type PS1 Mouse, Input Mouse");
    free(m);
}

/* The Input cycle steps through physical devices only: the pointer devices
 * are Types now, so a pad Type cycles None/Keyboard/Gamepad and a pointer
 * Type cycles None/Mouse. */
static void test_cycle_is_physical_on_psx(void) {
    LauncherModel* m = session(1, SRC_GAMEPAD);
    if (!m) return;
    launcher_model_cycle_player_src(m, 0);
    expect(m->s.player_src[0] == SRC_NONE, "PSX pad cycle: Gamepad -> None");
    launcher_model_cycle_player_src(m, 0);
    expect(m->s.player_src[0] == SRC_KEYBOARD, "PSX pad cycle: None -> Keyboard");
    free(m);
    m = session(1, RECOMP_LAUNCHER_SRC_GUNCON);
    if (!m) return;
    launcher_model_cycle_player_src(m, 0);
    expect(m->s.player_src[0] == SRC_NONE &&
           launcher_model_port_type_pointer(m, 0) == RECOMP_LAUNCHER_SRC_GUNCON,
           "GunCon cycle: Mouse -> None, the Type stays GunCon");
    launcher_model_cycle_player_src(m, 0);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_GUNCON, "GunCon cycle: None -> Mouse");
    free(m);
}

/* ---- the GunCon source (player_src 4) ---- */

static void test_psx_offers_guncon(void) {
    LauncherModel* m = session(1, SRC_KEYBOARD);
    if (!m) return;
    expect(launcher_model_guncon_source_available(m), "PSX offers the GunCon source");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_GUNCON, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_GUNCON, "set_source stores 4 on PSX");
    expect(strcmp(launcher_model_player_src_label(m, 0), "Mouse") == 0 &&
           strcmp(launcher_model_port_type_label(m, 0), "GunCon") == 0,
           "the GunCon reads Type GunCon, Input Mouse");
    expect(m->s.player_gamepad_guid[0][0] == '\0', "a GunCon seat carries no pad GUID");
    expect(launcher_model_source_is_pointer(RECOMP_LAUNCHER_SRC_GUNCON) &&
           launcher_model_source_is_pointer(RECOMP_LAUNCHER_SRC_MOUSE) &&
           !launcher_model_source_is_pointer(SRC_GAMEPAD) &&
           !launcher_model_source_is_pointer(SRC_KEYBOARD),
           "the mouse and the GunCon are the pointer sources");
    free(m);

    m = session(1, RECOMP_LAUNCHER_SRC_GUNCON);
    if (!m) return;
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_GUNCON,
           "a host-seeded GunCon seat survives launcher_model_init");
    free(m);

    m = session(0, SRC_GAMEPAD);
    if (!m) return;
    expect(!launcher_model_guncon_source_available(m), "Genesis offers no GunCon source");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_GUNCON, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_NONE, "set_source maps 4 to None off PSX");
    m->s.player_src[1] = RECOMP_LAUNCHER_SRC_GUNCON;   /* a stray value from a host */
    expect(strcmp(launcher_model_player_src_label(m, 1), "None") == 0,
           "a stray 4 is labelled None off PSX");
    free(m);
}

static void test_guncon_leaves_mouse_pair(void) {
    /* One-card title, mouse in port 2 with a pad in port 1: picking the
     * GunCon for Player 1 ends the pair and empties port 2. */
    LauncherModel* m = session_players(1, 1, SRC_GAMEPAD, RECOMP_LAUNCHER_SRC_MOUSE);
    if (!m) return;
    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_GUNCON, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_GUNCON && m->s.player_src[1] == SRC_NONE,
           "GunCon for Player 1 replaces the mouse pair");
    expect(launcher_model_mouse_pair_port(m) == 0, "and there is no mouse pair");
    free(m);
}

static void test_other_profiles_refuse_mouse(void) {
    LauncherModel* m = session(0, SRC_GAMEPAD);
    if (!m) return;
    expect(!launcher_model_mouse_source_available(m), "Genesis offers no mouse source");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_NONE, "set_source maps 3 to None off PSX");
    launcher_model_cycle_player_src(m, 0);
    launcher_model_cycle_player_src(m, 0);
    launcher_model_cycle_player_src(m, 0);
    expect(m->s.player_src[0] == SRC_NONE, "non-PSX cycle stays None/Kbd/Pad");
    m->s.player_src[1] = RECOMP_LAUNCHER_SRC_MOUSE;   /* a stray value from a host */
    expect(strcmp(launcher_model_player_src_label(m, 1), "None") == 0,
           "a stray 3 is labelled None off PSX");
    free(m);
}

/* ---- PS1 Mouse + pad in a one-card title ---- */

static void test_pair_only_for_one_card_psx(void) {
    LauncherModel* m = session_players(1, 1, SRC_KEYBOARD, SRC_NONE);
    if (!m) return;
    expect(launcher_model_mouse_pair_available(m), "a one-player PSX title offers mouse + pad");
    expect(launcher_model_mouse_pair_port(m) == 0, "no mouse yet: pair port 0");
    expect(launcher_model_mouse_pair_pad_seat(m) == -1, "no mouse yet: no pad seat");
    free(m);
    m = session_players(1, 2, SRC_KEYBOARD, SRC_NONE);
    if (!m) return;
    expect(!launcher_model_mouse_pair_available(m),
           "a two-player title has a Player 2 card instead");
    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE &&
           m->s.player_src[1] == SRC_NONE,
           "there the primary pick is a plain seat 0 pick");
    free(m);
    m = session_players(0, 1, SRC_KEYBOARD, SRC_NONE);
    if (!m) return;
    expect(!launcher_model_mouse_pair_available(m), "Genesis offers no mouse + pad");
    free(m);
}

static void test_mouse_keeps_keyboard_in_port_2(void) {
    LauncherModel* m = session_players(1, 1, SRC_KEYBOARD, SRC_NONE);
    if (!m) return;
    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE, "PS1 Mouse goes to port 1");
    expect(m->s.player_src[1] == SRC_KEYBOARD, "the keyboard Player 1 had moves to port 2");
    expect(m->s.pad_mode[1] == 1, "and keeps the public profile's automatic controller mode");
    expect(launcher_model_mouse_pair_port(m) == 1, "pair port reads 1");
    expect(launcher_model_mouse_pair_pad_seat(m) == 1, "pad seat reads 1");

    launcher_model_set_mouse_pair_port(m, 2);
    expect(m->s.player_src[0] == SRC_KEYBOARD && m->s.player_src[1] == RECOMP_LAUNCHER_SRC_MOUSE,
           "mouse in port 2 swaps the seats");
    expect(m->s.pad_mode[0] == 1, "the automatic controller mode moves with the keyboard");
    expect(launcher_model_mouse_pair_port(m) == 2 && launcher_model_mouse_pair_pad_seat(m) == 0,
           "pair port 2, pad seat 0");
    launcher_model_set_mouse_pair_port(m, 2);
    expect(m->s.player_src[1] == RECOMP_LAUNCHER_SRC_MOUSE, "picking the same port changes nothing");

    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[1] == RECOMP_LAUNCHER_SRC_MOUSE && m->s.player_src[0] == SRC_KEYBOARD,
           "picking PS1 Mouse again keeps the layout");

    launcher_model_set_primary_source(m, SRC_KEYBOARD, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_KEYBOARD && m->s.player_src[1] == SRC_NONE,
           "leaving the mouse from port 2 empties port 2");
    expect(launcher_model_mouse_pair_port(m) == 0, "and ends the pair");
    free(m);
}

static void test_mouse_keeps_gamepad_in_port_2(void) {
    LauncherModel* m = session_players(1, 1, SRC_NONE, SRC_NONE);
    if (!m) return;
    launcher_model_set_source(m, 0, SRC_GAMEPAD, 7, "Xbox One Controller", "guid-xbox");
    m->s.player_gamepad_instance[0] = 73;
    m->s.deadzone[0] = 15;
    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[1] == SRC_GAMEPAD &&
           strcmp(m->s.player_gamepad_guid[1], "guid-xbox") == 0,
           "the pad Player 1 had moves to port 2 with its GUID");
    expect(strcmp(m->player_pad_name[1], "Xbox One Controller") == 0 && m->player_pad_id[1] == 7,
           "with its name and device id");
    expect(m->s.deadzone[1] == 15, "and its deadzone");
    expect(m->s.player_gamepad_instance[1] == 73,
           "the live gamepad instance moves with its GUID");
    expect(m->s.player_gamepad_guid[0][0] == '\0' && m->player_pad_id[0] == 0,
           "the mouse seat carries no pad");

    /* Leaving the mouse by picking that same pad puts it back in port 1 once. */
    launcher_model_set_primary_source(m, SRC_GAMEPAD, 7, "Xbox One Controller", "guid-xbox");
    expect(m->s.player_src[0] == SRC_GAMEPAD &&
           strcmp(m->s.player_gamepad_guid[0], "guid-xbox") == 0,
           "picking the port 2 pad as Player 1 moves it to port 1");
    expect(m->s.player_src[1] == SRC_NONE, "and never leaves it in two ports");
    free(m);
}

static void test_leaving_mouse_in_port_1_keeps_port_2_pad(void) {
    LauncherModel* m = session_players(1, 1, RECOMP_LAUNCHER_SRC_MOUSE, SRC_NONE);
    if (!m) return;
    launcher_model_set_source(m, 1, SRC_GAMEPAD, 3, "Pad", "guid-pad");
    launcher_model_set_primary_source(m, SRC_KEYBOARD, 0, NULL, NULL);
    expect(m->s.player_src[0] == SRC_KEYBOARD, "the pick replaces the mouse in port 1");
    expect(m->s.player_src[1] == SRC_GAMEPAD, "a different pad in port 2 stays");
    free(m);
}

static void test_mouse_does_not_evict_port_2(void) {
    LauncherModel* m = session_players(1, 1, SRC_KEYBOARD, SRC_NONE);
    if (!m) return;
    launcher_model_set_source(m, 1, SRC_GAMEPAD, 3, "Pad", "guid-pad");
    launcher_model_set_primary_source(m, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE &&
           m->s.player_src[1] == SRC_GAMEPAD &&
           strcmp(m->s.player_gamepad_guid[1], "guid-pad") == 0,
           "a device already in port 2 stays; the mouse takes port 1");
    free(m);
}

static void test_host_seeded_mouse_in_port_2(void) {
    /* A settings.toml with p1 = pad and p2 = "mouse" (Final Doom layout). */
    LauncherModel* m = session_players(1, 1, SRC_GAMEPAD, RECOMP_LAUNCHER_SRC_MOUSE);
    if (!m) return;
    expect(launcher_model_mouse_pair_port(m) == 2, "a seeded port 2 mouse reads as pair port 2");
    expect(launcher_model_mouse_pair_pad_seat(m) == 0, "with the pad in port 1");
    launcher_model_set_mouse_pair_port(m, 3);
    expect(launcher_model_mouse_pair_port(m) == 2, "port 3 is refused");
    free(m);
}

/* A controller-device option shows only on a seat whose Type is its device:
 * a PS1 Mouse option on a Mouse seat, a neGcon option on a neGcon seat, an
 * any-pad option on every pad Type, and an ordinary option on none. */
static void test_device_options_follow_type(void) {
    LauncherModel* m = session(1, SRC_KEYBOARD);
    if (!m) return;
    RecompLauncherCModOption mouse_opt, negcon_opt, any_pad_opt, plain_opt;
    memset(&mouse_opt, 0, sizeof mouse_opt);
    memset(&negcon_opt, 0, sizeof negcon_opt);
    memset(&any_pad_opt, 0, sizeof any_pad_opt);
    memset(&plain_opt, 0, sizeof plain_opt);
    mouse_opt.device_option = 1; mouse_opt.device_pointer = RECOMP_LAUNCHER_SRC_MOUSE;
    negcon_opt.device_option = 1; negcon_opt.device_pad_mode = RECOMP_LAUNCHER_PAD_MODE_NEGCON;
    any_pad_opt.device_option = 1;
    m->s.pad_mode[0] = 1;
    expect(!launcher_model_device_option_shown(m, 0, &mouse_opt) &&
           !launcher_model_device_option_shown(m, 0, &negcon_opt) &&
           launcher_model_device_option_shown(m, 0, &any_pad_opt) &&
           !launcher_model_device_option_shown(m, 0, &plain_opt),
           "an Analog seat shows only the any-pad device option");
    launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
    expect(launcher_model_device_option_shown(m, 0, &mouse_opt) &&
           !launcher_model_device_option_shown(m, 0, &any_pad_opt),
           "a PS1 Mouse seat shows the PS1 Mouse option, not pad options");
    launcher_model_set_source(m, 0, SRC_KEYBOARD, 0, NULL, NULL);
    m->s.pad_mode[0] = RECOMP_LAUNCHER_PAD_MODE_NEGCON;
    expect(launcher_model_device_option_shown(m, 0, &negcon_opt) &&
           !launcher_model_device_option_shown(m, 0, &mouse_opt),
           "a neGcon seat shows the neGcon option");
    expect(!launcher_model_device_option_shown(m, LNG_MAX_PLAYERS, &any_pad_opt) &&
           !launcher_model_device_option_shown(NULL, 0, &any_pad_opt),
           "out-of-range seats show nothing");
    free(m);
}

int main(void) {
    test_device_options_follow_type();
    test_host_without_native_mouse();
    test_psx_offers_mouse();
    test_host_seeded_mouse_survives_init();
    test_cycle_is_physical_on_psx();
    test_other_profiles_refuse_mouse();
    test_pair_only_for_one_card_psx();
    test_mouse_keeps_keyboard_in_port_2();
    test_mouse_keeps_gamepad_in_port_2();
    test_leaving_mouse_in_port_1_keeps_port_2_pad();
    test_mouse_does_not_evict_port_2();
    test_host_seeded_mouse_in_port_2();
    test_psx_offers_guncon();
    test_guncon_leaves_mouse_pair();
    if (fails) { fprintf(stderr, "launcher_mouse_source_test: %d failure(s)\n", fails); return 1; }
    printf("launcher_mouse_source_test: all checks passed\n");
    return 0;
}
