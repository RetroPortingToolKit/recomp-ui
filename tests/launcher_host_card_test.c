/* Host-managed memory cards (SAVE_HOST_MEMCARD, GameInfo.card_paths) and the
 * optional members of RecompLauncherCCardPaths: the per-slot Enabled switch
 * and the card inspector with its launch check.
 *
 * Includes the model translation unit (like launcher_pak_kind_test.c) to run
 * the production model. The host here composes its own SystemProfile copy with
 * save.kind = SAVE_HOST_MEMCARD, as the PS2 host does.
 *
 * First case: a host that supplies none of the optional members (the PS2
 * shape) keeps the model exactly as before them: no switch, every slot counts
 * as enabled whatever memcard_enabled holds, the inspector state stays zero,
 * nothing blocks PLAY, and Settings change only by the path edits themselves. */
#include "launcher_model.c"
#include "launcher_profile.h"

#include <stdio.h>
#include <string.h>

void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

static int fails;
static void expect(int cond, const char* what) {
    if (cond) { printf("ok: %s\n", what); return; }
    fprintf(stderr, "FAIL: %s\n", what);
    ++fails;
}

static const char* const kPatterns[] = { "*.bin" };
static const RecompLauncherCCardPathSlot kSlots[2] = {
    { "Card 1", "No card", kPatterns, 1, "Card image" },
    { "Card 2", "No card", kPatterns, 1, "Card image" },
};

static int validate_calls, inspect_calls, inspect_slot_max = -1;
static int validate(void* ctx, int slot, const char* path, char* error, size_t cap) {
    (void)ctx; (void)slot;
    ++validate_calls;
    if (strstr(path, "refuse")) { snprintf(error, cap, "Refused by host."); return 1; }
    return 0;
}
static int create(void* ctx, int slot, const char* path, char* error, size_t cap) {
    (void)ctx; (void)slot; (void)path; (void)error; (void)cap;
    return 0;
}
/* Card facts by file name: "good" 37 of 200 used, "full" reports 999 used
 * (clamped), "bad" invalid, "decline" -> nothing to report. */
static int inspect(void* ctx, int slot, const char* path, RecompLauncherCCardInfo* info) {
    (void)ctx;
    ++inspect_calls;
    if (slot > inspect_slot_max) inspect_slot_max = slot;
    if (strstr(path, "decline")) return 1;
    if (strstr(path, "bad")) {
        info->valid = 0;
        snprintf(info->status, sizeof(info->status), "Broken card.");
        return 0;
    }
    info->valid = 1;
    info->capacity = 200;
    info->used = strstr(path, "full") ? 999 : 37;
    memset(info->status, 'x', sizeof(info->status));   /* unterminated on purpose */
    return 0;
}

static RecompLauncherCCardPaths paths;
static SystemProfile profile;
static LauncherModel model;
static RecompLauncherCSettings settings, defaults;
static RecompLauncherCGameInfo game;
static const char* kRom = "host_card_test.rom";

static void fresh(int with_switch, int with_inspect, int slots) {
    memset(&paths, 0, sizeof(paths));
    paths.slots = kSlots;
    paths.slot_count = slots;
    paths.validate = validate;
    paths.create = create;
    paths.enable_switch = with_switch;
    paths.inspect = with_inspect ? inspect : NULL;
    memset(&game, 0, sizeof(game));
    game.name = "Host card fixture";
    launcher_profile_apply("ps2", &game);
    game.card_paths = &paths;
    game.default_settings = &defaults;
    validate_calls = inspect_calls = 0;
    inspect_slot_max = -1;
    launcher_model_init(&model, &settings, &game, kRom);
    profile = *(const SystemProfile*)model.profile;
    profile.save.kind = SAVE_HOST_MEMCARD;
    model.profile = &profile;
}

static int info_zero(void) {
    static const RecompLauncherCCardInfo zero[2];
    return !memcmp(model.host_card_info, zero, sizeof(zero)) &&
           !model.host_card_inspected[0] && !model.host_card_inspected[1];
}

static void test_host_without_new_members(void) {
    memset(&settings, 0, sizeof(settings));
    memset(&defaults, 0, sizeof(defaults));
    snprintf(settings.memcard_path[0], sizeof(settings.memcard_path[0]), "bad.bin");
    settings.memcard_enabled[0] = -1;          /* ignored by this mode */
    snprintf(defaults.memcard_path[1], sizeof(defaults.memcard_path[1]), "bad2.bin");
    fresh(0, 0, 2);
    expect(launcher_model_host_card_slot_count(&model) == 2, "none: two slots");
    expect(!launcher_model_host_card_has_switch(&model), "none: no Enabled switch");
    expect(launcher_model_host_card_enabled(&model, 0) &&
           launcher_model_host_card_enabled(&model, 1),
           "none: every slot counts as enabled whatever memcard_enabled holds");
    expect(info_zero(), "none: no inspection state at start");
    expect(launcher_model_host_card_blocking_slot(&model) < 0, "none: nothing blocks");
    expect(launcher_model_can_launch(&model), "none: PLAY available with any card path");

    RecompLauncherCSettings before = model.s;
    launcher_model_toggle_host_card(&model, 0);
    expect(!memcmp(&before, &model.s, sizeof(before)), "none: toggle changes nothing");

    expect(launcher_model_select_card_path(&model, 1, "other.bin", 0) == 1, "none: pick accepted");
    snprintf(before.memcard_path[1], sizeof(before.memcard_path[1]), "other.bin");
    expect(!memcmp(&before, &model.s, sizeof(before)), "none: a pick changes only that path");
    expect(launcher_model_select_card_path(&model, 1, "refuse.bin", 0) == 0, "none: refusal kept");
    expect(!memcmp(&before, &model.s, sizeof(before)), "none: a refusal changes nothing");
    expect(launcher_model_select_card_path(&model, 0, "", 0) == 1, "none: eject accepted");
    before.memcard_path[0][0] = 0;
    expect(!memcmp(&before, &model.s, sizeof(before)), "none: eject clears only that path");
    expect(validate_calls == 3, "none: validate called once per edit, as before");

    launcher_model_refresh_host_cards(&model);
    expect(info_zero(), "none: refresh reports nothing");

    model.has_default_settings = true;   /* Restore Defaults is offered */
    launcher_model_restore_defaults(&model);
    expect(!memcmp(model.s.memcard_path, defaults.memcard_path, sizeof(defaults.memcard_path)) &&
           !memcmp(model.s.memcard_enabled, defaults.memcard_enabled, sizeof(defaults.memcard_enabled)),
           "none: Restore Defaults leaves the card fields as the defaults hold them");
    expect(info_zero() && launcher_model_can_launch(&model),
           "none: still nothing inspected and nothing blocks after Restore Defaults");
}

static void test_enabled_switch(void) {
    memset(&settings, 0, sizeof(settings));
    memset(&defaults, 0, sizeof(defaults));
    snprintf(settings.memcard_path[0], sizeof(settings.memcard_path[0]), "good.bin");
    settings.memcard_enabled[0] = -1;   /* off */
    settings.memcard_enabled[1] = 0;    /* unset: on */
    defaults.memcard_enabled[0] = 0;    /* unset: on */
    defaults.memcard_enabled[1] = -1;   /* off */
    fresh(1, 0, 2);
    expect(launcher_model_host_card_has_switch(&model), "switch: offered");
    expect(!launcher_model_host_card_enabled(&model, 0), "switch: -1 reads off");
    expect(launcher_model_host_card_enabled(&model, 1), "switch: 0 (unset) reads on");
    expect(!strcmp(model.s.memcard_path[0], "good.bin"), "switch: disabled slot keeps its path");
    launcher_model_toggle_host_card(&model, 0);
    expect(launcher_model_host_card_enabled(&model, 0) && model.s.memcard_enabled[0] == 1,
           "switch: toggle on -> Settings 1");
    launcher_model_toggle_host_card(&model, 0);
    expect(!launcher_model_host_card_enabled(&model, 0) && model.s.memcard_enabled[0] == 0,
           "switch: toggle off -> Settings 0 (read back as > 0)");
    expect(launcher_model_select_card_path(&model, 0, "", 0) == 1 &&
           !model.s.memcard_path[0][0] && !launcher_model_host_card_enabled(&model, 0),
           "switch: Eject clears the path and leaves the switch alone");
    model.in_session = true;
    launcher_model_toggle_host_card(&model, 1);
    expect(launcher_model_host_card_enabled(&model, 1), "switch: refused while in session");
    model.in_session = false;
    launcher_model_toggle_host_card(&model, 5);
    launcher_model_toggle_host_card(&model, -1);
    expect(model.s.memcard_enabled[0] == 0 && model.s.memcard_enabled[1] == 1,
           "switch: out-of-range slots ignored");
    model.has_default_settings = true;
    launcher_model_restore_defaults(&model);
    expect(model.s.memcard_enabled[0] == 1 && model.s.memcard_enabled[1] == 0,
           "switch: Restore Defaults reads the host tri-state (0 on, -1 off)");

    /* One slot: the second Settings slot is not a card. */
    fresh(1, 0, 1);
    launcher_model_toggle_host_card(&model, 1);
    expect(model.s.memcard_enabled[1] == 1, "switch: a slot past slot_count is not toggled");
}

static void test_inspector(void) {
    memset(&settings, 0, sizeof(settings));
    memset(&defaults, 0, sizeof(defaults));
    snprintf(settings.memcard_path[0], sizeof(settings.memcard_path[0]), "good.bin");
    snprintf(settings.memcard_path[1], sizeof(settings.memcard_path[1]), "full.bin");
    fresh(1, 1, 2);
    expect(model.host_card_inspected[0] && model.host_card_info[0].valid &&
           model.host_card_info[0].capacity == 200 && model.host_card_info[0].used == 37,
           "inspect: start-up inspection of slot 1");
    expect(model.host_card_info[1].used == 200, "inspect: used clamped to capacity");
    expect(model.host_card_info[0].status[sizeof(model.host_card_info[0].status) - 1] == 0,
           "inspect: status always terminated");
    expect(launcher_model_can_launch(&model), "inspect: valid cards do not block");

    expect(launcher_model_select_card_path(&model, 0, "bad.bin", 0) == 1,
           "inspect: validate accepted the path");
    expect(model.host_card_inspected[0] && !model.host_card_info[0].valid &&
           !strcmp(model.host_card_info[0].status, "Broken card."),
           "inspect: an accepted path is inspected");
    expect(launcher_model_host_card_blocking_slot(&model) == 0 &&
           !launcher_model_can_launch(&model), "inspect: enabled invalid card blocks PLAY");
    launcher_model_toggle_host_card(&model, 0);
    expect(launcher_model_host_card_blocking_slot(&model) < 0 &&
           launcher_model_can_launch(&model), "inspect: a disabled slot never blocks");
    launcher_model_toggle_host_card(&model, 0);
    model.in_session = true;
    expect(launcher_model_host_card_blocking_slot(&model) < 0, "inspect: RESUME is never blocked");
    model.in_session = false;
    expect(launcher_model_select_card_path(&model, 0, "", 0) == 1 &&
           !model.host_card_inspected[0] && launcher_model_host_card_blocking_slot(&model) < 0,
           "inspect: an empty slot is not inspected and never blocks");
    expect(launcher_model_select_card_path(&model, 0, "decline.bin", 0) == 1 &&
           !model.host_card_inspected[0] && launcher_model_can_launch(&model),
           "inspect: a declined inspection reports nothing and does not block");

    snprintf(model.s.memcard_path[1], sizeof(model.s.memcard_path[1]), "bad.bin");
    expect(model.host_card_info[1].valid, "inspect: a path changed behind the model is stale");
    launcher_model_refresh_host_cards(&model);
    expect(!model.host_card_info[1].valid && launcher_model_host_card_blocking_slot(&model) == 1,
           "inspect: refresh before launch re-reads every slot");

    /* The model copied the defaults at init; restore what it holds. */
    snprintf(model.default_settings.memcard_path[0],
             sizeof(model.default_settings.memcard_path[0]), "good.bin");
    model.has_default_settings = true;
    launcher_model_restore_defaults(&model);
    expect(model.host_card_inspected[0] && model.host_card_info[0].valid &&
           !model.host_card_inspected[1] && launcher_model_can_launch(&model),
           "inspect: Restore Defaults re-inspects the restored paths");

    /* No switch, with an inspector: every slot counts as enabled. */
    snprintf(settings.memcard_path[0], sizeof(settings.memcard_path[0]), "bad.bin");
    settings.memcard_enabled[0] = -1;
    fresh(0, 1, 2);
    expect(launcher_model_host_card_blocking_slot(&model) == 0,
           "inspect: without a switch an invalid card blocks whatever memcard_enabled holds");

    /* slot_count bounds the inspector. */
    snprintf(settings.memcard_path[1], sizeof(settings.memcard_path[1]), "bad.bin");
    fresh(1, 1, 1);
    expect(inspect_slot_max == 0 && !model.host_card_inspected[1],
           "inspect: never called for a slot past slot_count");
}

int main(void) {
    FILE* rom = fopen(kRom, "wb");
    if (rom) { fputs("rom", rom); fclose(rom); }
    test_host_without_new_members();
    test_enabled_switch();
    test_inspector();
    remove(kRom);
    if (fails) { fprintf(stderr, "%d failure(s)\n", fails); return 1; }
    printf("ok: host-managed memory cards\n");
    return 0;
}
