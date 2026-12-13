/* SPDX-License-Identifier: MIT */
#pragma once

/* Indices match gamecube_input::Control in the native GameCube runtime. */
static const ButtonDef kGameCubeButtons[] = {
    {"Control Stick Left", 0}, {"Control Stick Right", 1},
    {"Control Stick Up", 2}, {"Control Stick Down", 3},
    {"C Stick Left", 4}, {"C Stick Right", 5}, {"C Stick Up", 6}, {"C Stick Down", 7},
    {"L Analog", 8}, {"R Analog", 9}, {"L Click", 10}, {"R Click", 11},
    {"A", 12}, {"B", 13}, {"X", 14}, {"Y", 15}, {"Z", 16}, {"Start", 17},
    {"D-pad Left", 18}, {"D-pad Right", 19}, {"D-pad Up", 20}, {"D-pad Down", 21},
};
static const char* const kGameCubeSettings[] = {"system", NULL};
static const char* const kGameCubeDashboard[] = {"game", "controller", "save", NULL};
static const char* const kGameCubeImages[] = {"*.iso", "*.gcm"};

static const SystemProfile kSystemProfileGameCube = {
    "gamecube", "NINTENDO GAMECUBE", "gamecube", "disc image",
    {kGameCubeButtons, sizeof(kGameCubeButtons) / sizeof(kGameCubeButtons[0]),
     "pad_gamecube.png", NULL, NULL, 4, 0,
     /* binds_per_input */ 0, /* modes */ NULL, /* mode_count */ 0,
     /* has_pad_binds */ 0, /* pad_bind_order */ NULL,
     /* pad_bind_cols */ 0, /* pad_bind_rows */ 0, /* has_pak */ 0,
     /* player_tabs */ 1},
    {SAVE_HOST_MEMCARD, 2, NULL},
    {0},
    {1, NULL, 1},
    0,
    kGameCubeDashboard, kGameCubeSettings, kPanelsControllerCommon,
    NULL, 0, {kGameCubeImages, 2, "GameCube disc image"},
    NULL, 1, "", NULL,
};

static inline int launcher_console_is_gamecube(const char* name) {
    return lps_streq_ci(name,"gamecube") || lps_streq_ci(name,"gcn");
}
static inline void launcher_profile_apply_gamecube(RecompLauncherCGameInfo* gi) {
    gi->theme="gamecube";gi->platform="NINTENDO GAMECUBE";
    gi->rom_noun="disc image";gi->has_bios=1;
}
