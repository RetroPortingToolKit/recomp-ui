// What stands behind the whole launcher. The theme names it (LauncherTheme.background_style).
#pragma once

#include "imgui.h"
#include "launcher_theme.h"
#include "consoles/ps2/ps2_background.hpp"
#include "consoles/gamecube/gamecube_background.hpp"
#include "consoles/3ds/3ds_background.hpp"
#include <algorithm>
#include <cmath>

namespace launcher_backdrop {
inline ImU32 color(const LngColor& c, float a = 1.0f) {
    return ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, c.a * a));
}

// Vertical center-bright gradient (CRT ground), with a soft bloom behind the header.
inline void ground(ImDrawList* bg, const LauncherTheme& th, ImVec2 origin, ImVec2 size, float px) {
    const ImU32 ink = color(th.background), lift = color(th.background2);
    const float midY = origin.y + size.y * 0.42f;
    bg->AddRectFilledMultiColor(origin, ImVec2(origin.x + size.x, midY),
                                ink, ink, lift, lift);
    bg->AddRectFilledMultiColor(ImVec2(origin.x, midY), ImVec2(origin.x + size.x, origin.y + size.y),
                                lift, lift, ink, ink);
    bg->AddRectFilledMultiColor(origin, ImVec2(origin.x + size.x, origin.y + 90 * px),
                                color(th.accent, 0.10f), color(th.accent, 0.10f),
                                color(th.accent, 0.0f),  color(th.accent, 0.0f));
}

inline void psp_waves(ImDrawList* bg, ImVec2 origin, ImVec2 size, float t) {
    for (int band = 0; band < 4; ++band) {
        ImVec2 last(origin.x, origin.y + size.y * .48f);
        for (int i = 0; i <= 96; ++i) {
            const float x = (float)i / 96;
            const ImVec2 next(origin.x + x * size.x,
                origin.y + size.y * (.48f + .085f * std::sin(x * 5.4f + t * .16f + band * .35f) + band * .028f));
            if (i) bg->AddLine(last, next, IM_COL32(155, 210, 242, 48 - band * 8), 14.0f - band * 2.0f);
            last = next;
        }
    }
}

inline void dreamcast_spiral(ImDrawList* bg, const LauncherTheme& th, ImVec2 origin, ImVec2 size, float t, float px) {
    // Like the PSP's ambient waves, this is native vector presentation:
    // resolution independent, behind the UI, and independent of gameplay.
    const float phase = t * .035f;
    const float radius = std::min(size.x, size.y) * .43f;
    const ImVec2 center(origin.x + size.x * .81f, origin.y + size.y * .47f);
    for (int band = 0; band < 3; ++band) {
        ImVec2 last;
        for (int i = 0; i <= 160; ++i) {
            const float u = (float)i / 160.f;
            const float a = u * 13.4f + phase + band * .12f;
            const float r = radius * (.05f + .95f * u);
            const ImVec2 next(center.x + std::cos(a) * r, center.y + std::sin(a) * r);
            if (i) bg->AddLine(last, next, color(th.accent, .045f - band * .011f), (10.f - band * 2.f) * px);
            last = next;
        }
    }
}
}

inline void draw_launcher_backdrop(ImDrawList* bg, ImDrawList* fg, const LauncherTheme& th,
                                   ImVec2 origin, ImVec2 size, double time, float px) {
    using namespace launcher_backdrop;
    // One case for each name: two consoles with one number do not compile.
    switch ((LauncherBackdrop)th.background_style) {
    case LNG_BACKDROP_3DS_TILES:
        handheld3ds::background(bg, origin, size, time, color(th.background), color(th.background2));
        return;
    case LNG_BACKDROP_GAMECUBE_GLASS:
        draw_gamecube_background(bg, origin, size, time);
        return;
    case LNG_BACKDROP_PS2_TOWERS:
        draw_ps2_startup_background(bg, origin, size, (float)time);
        return;
    case LNG_BACKDROP_PSP_WAVES:
        ground(bg, th, origin, size, px);
        psp_waves(bg, origin, size, (float)time);
        break;
    case LNG_BACKDROP_DREAMCAST_SPIRAL:
        ground(bg, th, origin, size, px);
        dreamcast_spiral(bg, th, origin, size, (float)time, px);
        break;
    case LNG_BACKDROP_PLAIN:
        ground(bg, th, origin, size, px);
        break;
    }

    // scanlines over everything, very subtle — only for CRT-style themes (the PSX
    // theme sets scanlines = 0 for a flat, disc-era look).
    if (th.scanlines) {
        const float step = std::max(3.0f * px, 2.0f);
        const ImU32 line = color(th.scanline);
        for (float y = origin.y; y < origin.y + size.y; y += step)
            fg->AddLine(ImVec2(origin.x, y), ImVec2(origin.x + size.x, y), line, 1.0f);
    }
}
