#include "launcher_profile.h"
#include "launcher_system.h"

#include <assert.h>
#include <string.h>

int main(void) {
    const char* aliases[] = { "switch", "SWITCH", "NintendoSwitch" };
    for (unsigned i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        RecompLauncherCGameInfo game = {0};
        assert(launcher_profile_apply(aliases[i], &game));
        const SystemProfile* profile = launcher_system_infer(&game);
        assert(profile == launcher_system_by_id(aliases[i]));
        assert(strcmp(profile->id, "switch") == 0);
        assert(profile->controller.button_count == 24);
        assert(profile->controller.button_count <= RECOMP_LAUNCHER_MAX_BINDINGS);
        for (int button = 0; button < profile->controller.button_count; ++button)
            assert(profile->controller.buttons[button].code == button);
        assert(profile->save.kind == SAVE_NONE);
        assert(profile->verify.mode == 1 && profile->verify.image_hash_only);
        assert(profile->rom_filter.pattern_count == 1);
        assert(!game.has_bios && !game.widescreen_supported);
    }
    return 0;
}
