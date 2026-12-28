// SPDX-License-Identifier: MIT
// Wii U launcher composition. Hosts own title verification, the console's
// storage, controllers and the settings returned through the shared C ABI.
#ifndef RUI_CONSOLE_WIIU_PROFILE_H
#define RUI_CONSOLE_WIIU_PROFILE_H

#include "launcher_system_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Stable host binding indices: what the GamePad and the Pro Controller have in
// common, which is every button that a title reads from either. They fill
// RECOMP_LAUNCHER_MAX_BINDINGS; HOME is the console's own button and stays
// where the host has it. Touch and motion are separate host capabilities.
// Hosts name the picture of each controller in their list (controller_types).
static const ButtonDef kWiiUPadButtons[] = {
    { "A", 0 }, { "B", 1 }, { "X", 2 }, { "Y", 3 },
    { "L", 4 }, { "R", 5 }, { "ZL", 6 }, { "ZR", 7 },
    { "+", 8 }, { "-", 9 },
    { "Up", 10 }, { "Down", 11 }, { "Left", 12 }, { "Right", 13 },
    { "Left stick click", 14 }, { "Right stick click", 15 },
    { "Left stick up", 16 }, { "Left stick down", 17 },
    { "Left stick left", 18 }, { "Left stick right", 19 },
    { "Right stick up", 20 }, { "Right stick down", 21 },
    { "Right stick left", 22 }, { "Right stick right", 23 },
};
#define LNG_WIIU_PAD_BUTTON_COUNT ((int)(sizeof(kWiiUPadButtons) / sizeof(kWiiUPadButtons[0])))

static const char* const kPanelsSettingsWiiU[] = { "video", "audio", NULL };
static const char* const kWiiUTitlePatterns[] = { "*.rpx" };

static const SystemProfile kSystemProfileWiiU = {
    "wiiu", "NINTENDO WII U", "wiiu", "Game",
    { kWiiUPadButtons, LNG_WIIU_PAD_BUTTON_COUNT,
      "pad_wiiu_gamepad.png", NULL, NULL, 5 /* the GamePad and four others */, 0, 1, NULL, 0, 1,
      NULL, 0, 0, 0, /* player_tabs: Type and Input have their names */ 1 },
    // The Save row of the Game card, for a title whose host names its save.
    { SAVE_SRAM, 1, NULL },
    // Per-title GameInfo capability flags remain authoritative.
    { 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 },
    { 0, NULL },
    0, // Hosts expose only the hotkeys their runtime actually consumes.
    kPanelsDashboardCommon, kPanelsSettingsWiiU, kPanelsControllerCommon,
    NULL, 0,
    { kWiiUTitlePatterns, 1, "Wii U program (.rpx)" },
    NULL, 1, "",
    NULL, 0, 0, /* rom_whole_file */ 1, /* neutral_empty_card */ 1,
    /* keyboard_returns */ 1,
};

// Never "wii": that is another console, with a profile of its own.
static inline int launcher_console_is_wiiu(const char* name) {
    return lps_streq_ci(name, "wiiu") || lps_streq_ci(name, "wii-u") ||
           lps_streq_ci(name, "nintendowiiu");
}

static inline void launcher_profile_apply_wiiu(RecompLauncherCGameInfo* gi) {
    gi->theme = "wiiu";
    gi->platform = "NINTENDO WII U";
    gi->rom_noun = "Game";
    gi->num_players = 1;
    gi->settings_bindings = 1;
}

#ifdef __cplusplus
}
#endif
#endif
