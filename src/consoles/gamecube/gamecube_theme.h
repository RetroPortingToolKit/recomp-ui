/* SPDX-License-Identifier: MIT */
#pragma once
#include <string.h>

static inline LauncherTheme launcher_theme_gamecube(void) {
    LauncherTheme t = launcher_theme_default();
    t.background = lng_rgba(.039f, .028f, .083f, 1);
    t.background2 = lng_rgba(.111f, .071f, .205f, 1);
    t.panel = lng_rgba(.074f, .057f, .130f, .74f);
    t.panel_hovered = lng_rgba(.137f, .103f, .230f, .94f);
    t.control = lng_rgba(.145f, .105f, .244f, .92f);
    t.control_hovered = lng_rgba(.222f, .163f, .342f, .95f);
    t.accent = lng_rgba(.71f, .63f, 1.0f, 1);
    t.accent_dim = lng_rgba(.42f, .33f, .75f, 1);
    t.accent_text = lng_rgba(.07f, .04f, .14f, 1);
    t.accent2 = lng_rgba(.47f, .77f, .85f, 1);
    t.focus_ring = t.accent;
    t.border = lng_rgba(.56f, .46f, .78f, .31f);
    t.scanlines = 0;
    t.background_style = LNG_BACKDROP_GAMECUBE_GLASS;
    return t;
}
