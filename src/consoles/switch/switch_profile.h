// SPDX-License-Identifier: MIT
// Nintendo Switch host profile. The host imports the original image and owns
// native save data; motion and touch are host capabilities, not pad buttons.
#ifndef RUI_CONSOLE_SWITCH_PROFILE_H
#define RUI_CONSOLE_SWITCH_PROFILE_H
#include "launcher_system_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Stable host binding indices for one full controller (Pro Controller or a
// Joy-Con pair). HOME and Capture belong to the system, not to a title.
static const ButtonDef kSwitchPadButtons[] = {
    { "Up", 0 }, { "Down", 1 }, { "Left", 2 }, { "Right", 3 },
    { "A", 4 }, { "B", 5 }, { "X", 6 }, { "Y", 7 },
    { "L", 8 }, { "R", 9 }, { "ZL", 10 }, { "ZR", 11 },
    { "+", 12 }, { "-", 13 },
    { "Left stick press", 14 }, { "Right stick press", 15 },
    { "Left stick up", 16 }, { "Left stick down", 17 },
    { "Left stick left", 18 }, { "Left stick right", 19 },
    { "Right stick up", 20 }, { "Right stick down", 21 },
    { "Right stick left", 22 }, { "Right stick right", 23 },
};
#define LNG_SWITCH_PAD_BUTTON_COUNT ((int)(sizeof(kSwitchPadButtons) / sizeof(kSwitchPadButtons[0])))

static const char* const kSwitchImagePatterns[] = { "*.nsp" };
static const char* const kPanelsSettingsSwitch[] = { "system", "video", "audio", NULL };

static const SystemProfile kSystemProfileSwitch = {
    "switch", "NINTENDO SWITCH", NULL, "Game",
    { kSwitchPadButtons, LNG_SWITCH_PAD_BUTTON_COUNT, "", NULL, NULL, 1, 0, 1, NULL, 0, 1 },
    { SAVE_NONE, 0, NULL },
    { 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 },
    // The host verifies its finished import; there is no single-file hash.
    { 1, NULL, 1 },
    0, // Hosts expose only the hotkeys their runtime actually consumes.
    kPanelsDashboardCommon, kPanelsSettingsSwitch, kPanelsControllerCommon,
    NULL, 0,
    { kSwitchImagePatterns, 1, "Original Nintendo Switch game (.nsp)" },
    NULL, 1, "",
};

static inline int launcher_console_is_switch(const char* name) {
    return lps_streq_ci(name, "switch") || lps_streq_ci(name, "nintendoswitch");
}

static inline void launcher_profile_apply_switch(RecompLauncherCGameInfo* gi) {
    gi->theme = NULL;
    gi->platform = "NINTENDO SWITCH";
    gi->rom_noun = "Game";
    gi->num_players = 1;
}

#ifdef __cplusplus
}
#endif
#endif
