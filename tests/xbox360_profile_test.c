#include "launcher_profile.h"
#include "launcher_system.h"
#include <assert.h>
#include <string.h>

int main(void) {
    RecompLauncherCGameInfo game = {0};
    assert(launcher_profile_apply("xbox360", &game));
    const SystemProfile* profile = launcher_system_infer(&game);
    assert(profile == launcher_system_by_id("X360"));
    assert(profile == launcher_system_by_id("Xbox 360"));
    assert(strcmp(profile->id, "xbox360") == 0);
    assert(strcmp(game.platform, "XBOX 360") == 0);
    assert(strcmp(game.rom_noun, "Disc") == 0);
    assert(game.num_players == 4);
    assert(profile->save.kind == SAVE_NONE);
    assert(profile->controller.button_count == 16);
    assert(strcmp(profile->controller.buttons[8].label, "LB") == 0);
    assert(strcmp(profile->controller.buttons[15].label, "Right Trigger") == 0);
    assert(profile->rom_filter.pattern_count == 2);
    /* The original Xbox keeps its own distinct profile. */
    assert(launcher_system_by_id("xbox") != profile);
    RecompLauncherCGameInfo original = {0};
    assert(launcher_profile_apply("xbox", &original));
    assert(launcher_system_infer(&original) != profile);
    return 0;
}
