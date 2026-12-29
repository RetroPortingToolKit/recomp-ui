// SPDX-License-Identifier: MIT
#ifndef RUI_CONSOLE_PS3_PROFILE_H
#define RUI_CONSOLE_PS3_PROFILE_H

#include "launcher_system_types.h"

// Bit order of the two digital button bytes reported by CellPad.
static const ButtonDef kPs3Buttons[] = {
    {"Select", 0}, {"L3", 1}, {"R3", 2}, {"Start", 3},
    {"Up", 4}, {"Right", 5}, {"Down", 6}, {"Left", 7},
    {"L2", 8}, {"R2", 9}, {"L1", 10}, {"R1", 11},
    {"Triangle", 12}, {"Circle", 13}, {"Cross", 14}, {"Square", 15},
};
static const char* const kPs3DiscPatterns[] = {"*.iso"};
static const SystemProfile kSystemProfilePs3 = {
    "ps3", "PLAYSTATION 3", "ps3", "Disc",
    {kPs3Buttons, 16, "", NULL, NULL, 7, 0},
    {SAVE_NONE, 0, NULL},
    {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    {0, NULL}, 0,
    kPanelsDashboardCommon, kPanelsSettingsStub, kPanelsControllerCommon,
    NULL, 0,
    {kPs3DiscPatterns, 1, "PlayStation 3 disc image (.iso)"},
    NULL, 1, NULL, NULL,
};

static inline int launcher_console_is_ps3(const char* name) {
    return lps_streq_ci(name, "ps3") || lps_streq_ci(name, "playstation 3");
}

static inline void launcher_profile_apply_ps3(RecompLauncherCGameInfo* gi) {
    gi->platform = kSystemProfilePs3.platform;
    gi->theme = kSystemProfilePs3.theme;
    gi->rom_noun = kSystemProfilePs3.rom_noun;
    gi->num_players = 1;
}

#endif
