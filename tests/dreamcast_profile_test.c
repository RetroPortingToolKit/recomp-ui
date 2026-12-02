#include "launcher_profile.h"
#include "launcher_system.h"
#include <assert.h>
#include <string.h>

int main(void) {
    RecompLauncherCGameInfo game = {0};
    assert(launcher_profile_apply("DC", &game));
    const SystemProfile* profile = launcher_system_infer(&game);
    assert(profile == launcher_system_by_id("Dreamcast"));
    assert(strcmp(profile->id, "dreamcast") == 0);
    assert(strcmp(game.rom_noun, "Disc") == 0);
    assert(game.num_players == 4);
    assert(game.settings_bindings && game.has_bios && game.has_deadzone_pct);
    assert(!game.pad_mode_supported && !game.pad_mode_selectable);
    assert(!game.has_renderer && !game.has_turbo_loads && !game.has_skip_fmv);
    /* One VMU slot on the shared host-managed card facility; the host
     * supplies GameInfo.card_paths. */
    assert(profile->save.kind == SAVE_HOST_MEMCARD);
    assert(profile->save.slots == 1);
    assert(!game.card_paths);
    assert(profile->controller.button_count == 15);
    assert(strcmp(profile->controller.buttons[10].label, "Start") == 0);
    assert(profile->rom_filter.pattern_count == 3);

    const SystemProfile* bios = launcher_system_by_id("dreamcast-bios");
    assert(bios && strcmp(bios->id, "dreamcast-bios") == 0);
    assert(bios->save.kind == SAVE_HOST_MEMCARD && bios->save.slots == 1);
    RecompLauncherCGameInfo firmware = {0};
    firmware.platform = "DREAMCAST BIOS";
    assert(launcher_system_infer(&firmware) == bios);
    return 0;
}
