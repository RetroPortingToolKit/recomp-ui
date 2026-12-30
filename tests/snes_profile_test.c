/* SNES composes the shared System card, but draws it only for a game that has
 * something to put there: an ordinary cartridge (no system files, no BIOS,
 * no host controls) gets no System page; a game that declares a required
 * system file (GameInfo.system_files: the patch a fixed-content executable
 * needs beside the ROM) gets it, and cannot be played until the host has
 * accepted that file, which Home asks for right below the ROM. Also: the Hotkeys page offers what the engine acts on,
 * and an install that left something out says so. Includes the model translation unit, as the other model
 * tests do. CHECK, not assert: Release test builds define NDEBUG. */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif
#include "launcher_model.c"
#include "launcher_profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void launcher_binds_set_zapper(int a, int b);
void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* The host's side of one required file, as snesrecomp's host_main.c serves the
 * patch: the pick is kept with its verdict, whether accepted or not. */
static char s_pick[1024];
static int s_count = 1, s_verified, s_required = 1, s_nameless, s_silent;
static int file_count(void* ctx) { (void)ctx; return s_count; }
static int file_get(void* ctx, int index, RecompLauncherCSystemFile* out) {
    (void)ctx; (void)index;
    snprintf(out->id, sizeof(out->id), "%s", s_nameless ? "" : "patch");
    snprintf(out->label, sizeof(out->label), "Fixture patch");
    snprintf(out->path, sizeof(out->path), "%s", s_pick);
    snprintf(out->status, sizeof(out->status), "%s",
             s_silent ? "" : s_verified ? "Verified." : "Not the fixture patch.");
    snprintf(out->file_patterns, sizeof(out->file_patterns), "*.ips");
    out->required = s_required;
    out->verified = s_verified;
    return 1;
}
static int file_set(void* ctx, const char* id, const char* path) {
    (void)ctx;
    if (strcmp(id, "patch")) return 0;
    snprintf(s_pick, sizeof(s_pick), "%s", path);
    s_verified = !strcmp(path, "good.ips");
    return s_verified;
}

static void check_profile(void) {
    /* The exact pages of an SNES game's Settings, in order. */
    static const char* const expect[] = { "video", "audio", "system", "hotkeys" };
    const int expected = (int)(sizeof(expect) / sizeof(expect[0]));
    int n = 0;
    for (; kSystemProfileSnes.panels_settings[n]; ++n) {
        CHECK(n < expected);
        CHECK(!strcmp(kSystemProfileSnes.panels_settings[n], expect[n]));
    }
    CHECK(n == expected);
    CHECK(!strcmp(kSystemProfileSnes.id, "snes"));
    CHECK(kSystemProfileSnes.video.bios == 0);

    RecompLauncherCGameInfo game = {0};
    launcher_profile_apply("snes", &game);
    CHECK(game.platform && !strcmp(game.platform, "SUPER NINTENDO"));
    CHECK(game.rom_noun && !strcmp(game.rom_noun, "ROM"));
    CHECK(game.has_bios == 0);                  /* the profile asks for nothing itself */
    CHECK(game.system_files == NULL);
}

/* Home's rows, the state of each, and what keeps Play off: one case per line of
 * what a player can have picked. Play is on exactly when nothing is said. */
static void check_home_files(LauncherModel* m, const char* rom) {
    static const RecompLauncherCSystemFiles files = { NULL, file_count, file_get, file_set };
    static const char refused[] = "Not the fixture patch.";
    char why[1024];
    LngFileRow row, card;
    s_pick[0] = 0;
    s_count = 1; s_verified = 0; s_required = 1;

    /* No required file: Home has the ROM only, whether or not there is a list. */
    m->system_files = NULL;
    CHECK(launcher_model_home_file_count(m) == 1 && !launcher_model_home_offers_files(m));
    CHECK(!launcher_model_home_file_get(m, 1, &row));
    CHECK(!launcher_model_home_files_blocker(m, why, sizeof(why)) && !why[0]);
    m->system_files = &files;
    s_required = 0;
    CHECK(launcher_model_home_file_count(m) == 1);
    CHECK(!launcher_model_pick_home_file(m, "patch", "good.ips") && !s_pick[0]);
    s_required = 1;
    /* A console that has not opted in: likewise, and its Play text is its own. */
    SystemProfile elsewhere = kSystemProfileSnes;
    elsewhere.home_system_files = 0;
    m->profile = &elsewhere;
    CHECK(launcher_model_home_file_count(m) == 1 && !launcher_model_home_files_blocker(m, why, sizeof(why)));
    CHECK(!launcher_model_pick_home_file(m, "patch", "good.ips") && !s_pick[0]);
    CHECK(!launcher_model_can_launch(m));                      /* gated all the same */
    m->profile = &kSystemProfileSnes;

    /* Opted in: the ROM, then the file. */
    CHECK(launcher_model_home_file_count(m) == 2 && !launcher_model_home_file_get(m, 2, &row));
    CHECK(launcher_model_home_file_get(m, 0, &row) && !strcmp(row.id, "rom") && !strcmp(row.noun, "ROM"));
    CHECK(launcher_model_home_file_get(m, 1, &row) && !strcmp(row.id, "patch") && !strcmp(row.label, "Fixture patch"));
    CHECK(!strcmp(row.noun, "File") && !strcmp(row.name, "(none)") && !strcmp(row.patterns, "*.ips"));

    static const struct {
        int rom; const char* patch; LngFileState rom_state, patch_state; const char* why;
    } cases[] = {
        { 0, "",         LNG_FILE_MISSING, LNG_FILE_MISSING, "Select a valid ROM and the Fixture patch first" },
        { 1, "",         LNG_FILE_READY,   LNG_FILE_MISSING, "Select the Fixture patch first" },
        { 1, "bad.ips",  LNG_FILE_READY,   LNG_FILE_REFUSED, "Select the Fixture patch first\nNot the fixture patch." },
        { 0, "good.ips", LNG_FILE_MISSING, LNG_FILE_READY,   "Select a valid ROM first" },
        { 1, "good.ips", LNG_FILE_READY,   LNG_FILE_READY,   "" },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        launcher_model_pick_home_file(m, "rom", cases[i].rom ? rom : "");
        launcher_model_pick_home_file(m, "patch", cases[i].patch);
        CHECK(launcher_model_home_file_get(m, 0, &row) && row.state == cases[i].rom_state);
        CHECK(launcher_model_home_file_get(m, 1, &row) && row.state == cases[i].patch_state);
        CHECK(!strcmp(row.path, cases[i].patch) && !strcmp(row.status, cases[i].patch_state == LNG_FILE_READY ? "Verified." : refused));
        /* Settings > System draws the very same row; only a verified one is
         * shorter on Home. */
        CHECK(launcher_model_system_file_row(m, 0, &card));
        if (row.state == LNG_FILE_READY) {
            memcpy(card.headline, row.headline, sizeof(card.headline));
            memcpy(card.detail, row.detail, sizeof(card.detail));
        }
        CHECK(!memcmp(&row, &card, sizeof(row)));
        CHECK(launcher_model_home_files_blocker(m, why, sizeof(why)) == (cases[i].why[0] != 0));
        if (strcmp(why, cases[i].why)) fprintf(stderr, "case %u: %s\n", i, why);
        CHECK(!strcmp(why, cases[i].why));
        CHECK(launcher_model_can_launch(m) == !why[0]);
    }
    /* A pick in Settings is Home's too. */
    CHECK(!launcher_model_set_system_file(m, "patch", "C:\\dir/other.ips"));
    CHECK(launcher_model_home_file_get(m, 1, &row) && row.state == LNG_FILE_REFUSED && !strcmp(row.name, "other.ips"));
    /* Home shows a refusal under the file's name, once. */
    CHECK(!strcmp(row.headline, "Fixture patch") && !strcmp(row.detail, refused));
    CHECK(!launcher_model_pick_home_file(m, "bios", "good.ips"));
    /* A verified file's row is short on Home (the noun, "File" without one);
     * the Settings card keeps the host's words. */
    CHECK(launcher_model_pick_home_file(m, "patch", "good.ips"));
    CHECK(launcher_model_home_file_get(m, 1, &row) && row.state == LNG_FILE_READY);
    CHECK(!strcmp(row.headline, "File verified.") && !row.detail[0] && !strcmp(row.name, "good.ips"));
    CHECK(launcher_model_system_file_row(m, 0, &row) && !strcmp(row.headline, "Fixture patch") && !strcmp(row.detail, "Verified."));
    /* A list that cannot be read is said, never passed over. */
    s_nameless = 1;
    CHECK(launcher_model_home_files_blocker(m, why, sizeof(why)) && !strcmp(why, "System file information is unavailable."));
    s_nameless = 0;
    s_pick[0] = 0;
    s_verified = 0;
    m->system_files = NULL;
}

static void check_hotkeys(void) {
    /* No renderer toggle: the engine switches nothing. The rest is offered. */
    const uint32_t mask = kSystemProfileSnes.hotkeys_mask;
    CHECK(!(mask & (1u << LNG_HK_TOGGLE_RENDERER)));
    for (int key = LNG_HK_FULLSCREEN; key <= LNG_HK_DISPLAY_PERF; ++key) CHECK(mask & (1u << key));
    CHECK((mask & (1u << LNG_HK_SAVE_STATE_MENU)) && (mask & (1u << LNG_HK_REWIND)));
    /* Per-title capabilities are GameInfo fields, never profile bits. */
    CHECK(!(mask & ((1u << LNG_HK_SCREENSHOT) | (1u << LNG_HK_OPEN_LAUNCHER) | LNG_HOTKEYS_SOLAR)));
}

static const char* s_notice;
static const char* install_notice(void* ctx) { (void)ctx; return s_notice; }
static void check_install_text(LauncherModel* m) {
    RecompLauncherCModProvider mods = {0};
    m->mods = &mods;
    launcher_model_note_mod_installed(m, "Package installed.");       /* a provider without the callback */
    CHECK(!strcmp(m->mod_status, "Package installed."));
    mods.install_notice = install_notice;
    launcher_model_note_mod_installed(m, "Package installed.");       /* nothing to say: NULL, then "" */
    CHECK(!strcmp(m->mod_status, "Package installed."));
    s_notice = "";
    launcher_model_note_mod_installed(m, "Package installed.");
    CHECK(!strcmp(m->mod_status, "Package installed."));
    s_notice = "Installed without gone.";
    launcher_model_note_mod_installed(m, "Package installed.");
    CHECK(!strcmp(m->mod_status, "Installed without gone."));
    m->mods = NULL;
}

int main(void) {
    check_profile();
    check_hotkeys();

    LauncherModel* m = (LauncherModel*)calloc(1, sizeof(LauncherModel));
    CHECK(m);
    m->profile = &kSystemProfileSnes;
    check_install_text(m);
    static const char rom[] = "snes_profile_test.sfc";
    FILE* f = fopen(rom, "wb");
    CHECK(f);
    static const unsigned char bytes[0x8000];
    CHECK(fwrite(bytes, 1, sizeof(bytes), f) == sizeof(bytes));
    CHECK(fclose(f) == 0);
    launcher_model_set_rom(m, rom);

    /* An ordinary SNES game: no System page, nothing to wait for. */
    CHECK(!launcher_model_system_page_offered(m, 0));
    CHECK(launcher_model_system_files_ready(m));
    CHECK(launcher_model_can_launch(m));

    check_home_files(m, rom);

    /* A game with a required patch: the page is there and Play waits. */
    const RecompLauncherCSystemFiles files = { NULL, file_count, file_get, file_set };
    m->system_files = &files;
    CHECK(launcher_model_system_page_offered(m, 0));
    RecompLauncherCSystemFile file;
    CHECK(launcher_model_system_file_count(m) == 1);
    CHECK(launcher_model_system_file_get(m, 0, &file) && !strcmp(file.id, "patch") && file.required);
    CHECK(!launcher_model_system_file_get(m, 1, &file));
    CHECK(!launcher_model_system_files_ready(m));
    CHECK(!launcher_model_can_launch(m));

    CHECK(!launcher_model_set_system_file(m, "bios", "good.ips"));   /* no such row */
    CHECK(s_pick[0] == 0);
    CHECK(!launcher_model_set_system_file(m, "patch", "bad.ips"));
    /* The row carries the host's verdict: it is not said a second time. */
    CHECK(launcher_model_system_file_get(m, 0, &file) && !strcmp(file.status, "Not the fixture patch."));
    CHECK(m->system_file_error[0] == 0);
    s_silent = 1;                                                    /* a host without a verdict */
    CHECK(!launcher_model_set_system_file(m, "patch", "bad.ips"));
    CHECK(!strcmp(m->system_file_error, "This system file was not accepted."));
    s_silent = 0;
    CHECK(!launcher_model_system_files_ready(m));
    CHECK(!launcher_model_can_launch(m));                            /* picked is not verified */
    CHECK(launcher_model_set_system_file(m, "patch", "good.ips"));
    CHECK(m->system_file_error[0] == 0);
    CHECK(launcher_model_system_files_ready(m));
    CHECK(launcher_model_can_launch(m));
    s_pick[0] = 0;                                                   /* verified needs a path */
    CHECK(!launcher_model_system_files_ready(m));
    s_required = 0;                                                  /* an optional row never blocks */
    CHECK(launcher_model_system_files_ready(m));
    /* A provider that cannot name its rows is refused, not skipped. */
    s_nameless = 1;
    CHECK(!launcher_model_system_files_ready(m));
    s_nameless = 0;
    s_count = 2;                                                     /* two rows, one id */
    CHECK(!launcher_model_system_files_ready(m));
    free(m);
    remove(rom);
    puts("snes profile: settings pages, hotkeys, install text, Home file rows, system page and required file gating passed");
    return 0;
}
