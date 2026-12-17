// Xbox 360 identity. Hosts provide their binding adapter and assets;
// selecting this profile does not advertise unimplemented runtime features.
#ifndef RUI_CONSOLE_XBOX360_PROFILE_H
#define RUI_CONSOLE_XBOX360_PROFILE_H

#include "launcher_system_types.h"

#ifdef __cplusplus
extern "C" {
#endif

// Xbox 360 controller actions in host order: XINPUT_GAMEPAD digital buttons
// (D-pad, Start, Back, sticks, bumpers, A/B/X/Y), then the two triggers.
// Stick axes remain the host's analog input contract, not digital bindings.
static const ButtonDef kXbox360PadButtons[] = {
    { "Up", 0 }, { "Down", 1 }, { "Left", 2 }, { "Right", 3 },
    { "Start", 4 }, { "Back", 5 }, { "Left Stick", 6 }, { "Right Stick", 7 },
    { "LB", 8 }, { "RB", 9 }, { "A", 10 }, { "B", 11 }, { "X", 12 }, { "Y", 13 },
    { "Left Trigger", 14 }, { "Right Trigger", 15 },
};
#define LNG_XBOX360_PAD_BUTTON_COUNT \
    ((int)(sizeof(kXbox360PadButtons) / sizeof(kXbox360PadButtons[0])))
static const char* const kXbox360MediaPatterns[] = { "*.iso", "*.xex" };

static const SystemProfile kSystemProfileXbox360 = {
    /* identity */ "xbox360", "XBOX 360", "xbox360", "Disc",
    /* controller: no substitute art from another console */ {
        kXbox360PadButtons, LNG_XBOX360_PAD_BUTTON_COUNT, "pad_xbox360.tga", NULL, NULL, 4, 0,
    },
    /* Storage-device saves are host-managed; no foreign SRAM/memory-card UI. */
    { SAVE_NONE, 0, NULL },
    /* Only basic host window/presentation controls by default. */
    { 1, 1, 0, 0, 0,0,0,0,0, 0,0,0,0,0, 0,0 },
    { 0, NULL },
    /* Hotkey capabilities must be supplied by the Xbox 360 host. */ 0,
    kPanelsDashboardCommon, kPanelsSettingsStub, kPanelsControllerCommon,
    NULL, 0,
    { kXbox360MediaPatterns, 2, "Xbox 360 disc image or executable (.iso, .xex)" },
    NULL, 0, NULL, NULL,
};

static inline int launcher_console_is_xbox360(const char* name) {
    return lps_streq_ci(name, "xbox360") || lps_streq_ci(name, "x360") ||
           lps_streq_ci(name, "xbox 360");
}

static inline void launcher_profile_apply_xbox360(RecompLauncherCGameInfo* gi) {
    gi->theme = "xbox360";
    gi->platform = "XBOX 360";
    gi->rom_noun = "Disc";
    gi->num_players = 4;
}

#ifdef __cplusplus
}
#endif
#endif
