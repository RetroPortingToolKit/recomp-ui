/* SPDX-License-Identifier: MIT */
#pragma once

static inline LauncherTheme launcher_theme_3ds(void) {
    LauncherTheme t = launcher_theme_default();
    t.background      = lng_rgba(.045f,.060f,.080f,1);
    t.background2     = lng_rgba(.075f,.160f,.210f,1);
    t.panel           = lng_rgba(.065f,.100f,.135f,.91f);
    t.panel_hovered   = lng_rgba(.095f,.160f,.215f,.96f);
    t.control         = lng_rgba(.125f,.195f,.245f,.98f);
    t.control_hovered = lng_rgba(.160f,.265f,.335f,1);
    t.border          = lng_rgba(.490f,.740f,.810f,.29f);
    t.accent          = lng_rgba(.255f,.860f,.950f,1);
    t.accent_dim      = lng_rgba(.130f,.675f,.800f,1);
    t.accent_text     = lng_rgba(.018f,.080f,.110f,1);
    t.accent2         = lng_rgba(.635f,.895f,.940f,1);
    t.text            = lng_rgba(.950f,.975f,1,1);
    t.text_muted      = lng_rgba(.675f,.770f,.820f,1);
    t.focus_ring      = lng_rgba(.510f,.940f,1,1);
    t.scanlines = 0;
    t.radius_sm = 6;
    t.radius_lg = 13;
    t.background_style = LNG_BACKDROP_3DS_TILES;
    return t;
}
