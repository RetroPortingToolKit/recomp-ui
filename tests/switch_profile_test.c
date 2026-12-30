/* The switch profile, and a host that identifies its image itself and asks for
 * a key file only when the image needs one. */
#include "launcher_profile.h"
#include "launcher_model.h"
#include "launcher_system.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void launcher_binds_set_zapper(int a, int b);
void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

static int encrypted, have_key, asked, dropped;

static int identify(void* ctx, const char* path, RecompLauncherCRomIdentity* out) {
    assert(ctx == &asked && path);
    if (!path[0]) { ++dropped; return 0; }
    ++asked;
    if (!encrypted || have_key) {
        if (strstr(path, "romfs")) snprintf(out->path, sizeof(out->path), "game/exefs/main");
        return 1;
    }
    snprintf(out->headline, sizeof(out->headline), "Game is encrypted");
    snprintf(out->detail, sizeof(out->detail), "Provide your prod.keys, or try again with a decrypted copy.");
    snprintf(out->companion, sizeof(out->companion), "keys");
    snprintf(out->companion_ask, sizeof(out->companion_ask), "Provide your prod.keys, or cancel and provide a decrypted one.");
    return 0;
}
static int count(void* ctx) { (void)ctx; return encrypted; }
static int get(void* ctx, int index, RecompLauncherCSystemFile* out) {
    (void)ctx;
    if (index || !encrypted) return 0;
    snprintf(out->id, sizeof(out->id), "keys");
    snprintf(out->label, sizeof(out->label), "key file");
    snprintf(out->noun, sizeof(out->noun), "Key File");
    out->required = 1, out->verified = have_key, out->asked_only = 1;
    if (have_key) snprintf(out->path, sizeof(out->path), "prod.keys");
    return 1;
}
static int set(void* ctx, const char* id, const char* path) {
    (void)ctx;
    assert(!strcmp(id, "keys") && path[0]);
    return have_key = strcmp(path, "bad.keys") != 0;
}

int main(void) {
    const char* aliases[] = { "switch", "SWITCH", "NintendoSwitch" };
    RecompLauncherCGameInfo game;
    for (unsigned i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        memset(&game, 0, sizeof(game));
        assert(launcher_profile_apply(aliases[i], &game));
        const SystemProfile* profile = launcher_system_infer(&game);
        assert(profile == launcher_system_by_id(aliases[i]) && !strcmp(profile->id, "switch"));
        assert(profile->controller.button_count == 24 && profile->controller.button_count <= RECOMP_LAUNCHER_MAX_BINDINGS);
        for (int button = 0; button < profile->controller.button_count; ++button)
            assert(profile->controller.buttons[button].code == button);
        assert(profile->save.kind == SAVE_SRAM && profile->verify.mode == 0 && profile->home_system_files);
        assert(profile->help_marks_in_nav && !launcher_system_by_id("snes")->help_marks_in_nav && !launcher_system_by_id("wiiu")->help_marks_in_nav);
        assert(launcher_console_selects_devices(profile->id) && game.settings_bindings);
        assert(!strcmp(game.rom_noun, "Game") && !game.has_bios && !game.widescreen_supported);
    }

    FILE* file = fopen("switch-game.nsp", "wb");
    assert(file && fputc(1, file) == 1 && !fclose(file));
    const RecompLauncherCSystemFiles files = { NULL, count, get, set };
    RecompLauncherCSettings settings;
    memset(&settings, 0, sizeof(settings));
    game.name = "Test", game.rom_identify = identify, game.rom_identify_ctx = &asked, game.system_files = &files;
    LauncherModel* m = calloc(1, sizeof(*m));
    assert(m);
    char line[128];

    /* A decrypted image is all it takes, and no key file is asked for. */
    launcher_model_init(m, &settings, &game, "switch-game.nsp");
    assert(asked && launcher_model_rom_verified(m) && launcher_model_home_file_count(m) == 1 && launcher_model_can_launch(m));
    launcher_model_rom_headline(m, line, sizeof(line));
    assert(!strcmp(line, "Game verified"));

    /* One part of an extracted game stands for its main. */
    launcher_model_set_rom(m, "game/romfs/a.bin");
    assert(launcher_model_rom_verified(m) && !strcmp(m->rom_full, "game/exefs/main") && !strcmp(m->rom_file, "main"));
    launcher_model_set_rom(m, "switch-game.nsp");

    /* An encrypted one says so and asks for the key file, which has no row; the key file makes the same image right. */
    encrypted = 1;
    launcher_model_set_rom(m, "switch-game.nsp");
    launcher_model_rom_headline(m, line, sizeof(line));
    assert(!strcmp(line, "Game is encrypted") && strstr(m->rom_detail, "prod.keys"));
    assert(!launcher_model_can_launch(m) && launcher_model_home_file_count(m) == 1);
    /* It asks for the file at once; Cancel brings back the image chosen before. */
    LngFileRow row;
    assert(launcher_model_companion_row(m, &row) && !strcmp(row.id, "keys") && strstr(m->companion_ask, "or cancel"));
    encrypted = 0;
    launcher_model_companion_cancel(m);
    assert(!launcher_model_companion_row(m, &row) && launcher_model_can_launch(m) && !dropped);
    /* With nothing chosen before, Cancel leaves nothing chosen and nothing refused. */
    launcher_model_set_rom(m, "");
    assert(dropped == 1);
    encrypted = 1;
    launcher_model_set_rom(m, "switch-game.nsp");
    assert(launcher_model_companion_row(m, &row));
    launcher_model_companion_cancel(m);
    launcher_model_rom_headline(m, line, sizeof(line));
    assert(dropped == 2 && !m->rom_present && !strcmp(line, "No Game loaded") && !launcher_model_companion_row(m, &row));
    /* A wrong file is asked for again, and Cancel still knows the image from before the prompt. */
    launcher_model_set_rom(m, "switch-game.nsp");
    assert(!launcher_model_set_system_file(m, "keys", "bad.keys") && launcher_model_companion_row(m, &row) && !m->companion_before[0]);
    const int before = asked;
    assert(launcher_model_set_system_file(m, "keys", "prod.keys") && asked > before);
    launcher_model_rom_headline(m, line, sizeof(line));
    assert(!strcmp(line, "Game verified") && !m->rom_detail[0] && launcher_model_can_launch(m));
    assert(!launcher_model_companion_row(m, &row) && launcher_model_home_file_count(m) == 1);
    free(m);
    remove("switch-game.nsp");
    return 0;
}
