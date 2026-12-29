#include "launcher_profile.h"
#include "launcher_system.h"
#include <string.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void) {
    RecompLauncherCGameInfo game = {0};
    CHECK(launcher_profile_apply("PS3", &game));
    const SystemProfile* profile = launcher_system_infer(&game);
    CHECK(profile && profile == launcher_system_by_id("PlayStation 3"));
    CHECK(profile == launcher_system_by_id("ps3"));
    CHECK(profile != launcher_system_by_id("ps2"));
    CHECK(profile != launcher_system_by_id("psx"));
    CHECK(strcmp(game.platform, "PLAYSTATION 3") == 0);
    CHECK(game.num_players == 1 && profile->controller.max_players == 7);
    CHECK(profile->save.kind == SAVE_NONE && profile->hide_audio_freq);
    CHECK(profile->rom_filter.pattern_count == 1);
    CHECK(strcmp(profile->rom_filter.patterns[0], "*.iso") == 0);
    CHECK(profile->controller.button_count == 16);
    const char* labels[] = {
        "Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left",
        "L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square"
    };
    for (int i = 0; i < 16; ++i) {
        CHECK(profile->controller.buttons[i].code == i);
        CHECK(strcmp(profile->controller.buttons[i].label, labels[i]) == 0);
    }
    return 0;
}
