// SPDX-License-Identifier: MIT
#pragma once

#include "imgui.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace gamecube_background {
using Outline = std::array<ImVec2, 8>;

// A near-frontal glass face, with an offset second face showing the depth of
// the cube. The local shape and perspective are constant for the whole idle.
inline Outline face(ImVec2 center, float radius, float inset) {
    constexpr std::array<ImVec2, 8> bevel{{
        {-.89f, -1}, {.89f, -1}, {1, -.89f}, {1, .89f},
        {.89f, 1}, {-.89f, 1}, {-1, .89f}, {-1, -.89f},
    }};
    Outline result;
    for (size_t i = 0; i < bevel.size(); ++i) {
        const auto [x, y] = bevel[i];
        const float extent = radius * (1 - inset);
        result[i] = {center.x + extent * (.93f * x - .10f * y),
                     center.y + extent * (.085f * x + y)};
    }
    return result;
}

inline void glass(ImDrawList* draw, const Outline& outline, ImU32 light, ImU32 dark) {
    const int first = draw->VtxBuffer.Size;
    draw->AddConvexPolyFilled(outline.data(), static_cast<int>(outline.size()), light);
    const ImVec2 from = outline[0], to = outline[4];
    const ImVec2 axis(to.x - from.x, to.y - from.y);
    const float length_squared = axis.x * axis.x + axis.y * axis.y;
    if (length_squared <= 0)
        return;
    const ImVec4 start = ImGui::ColorConvertU32ToFloat4(light);
    const ImVec4 end = ImGui::ColorConvertU32ToFloat4(dark);
    for (int i = first; i < draw->VtxBuffer.Size; ++i) {
        ImDrawVert& vertex = draw->VtxBuffer[i];
        const float distance = (vertex.pos.x - from.x) * axis.x + (vertex.pos.y - from.y) * axis.y;
        const float t = std::clamp(distance / length_squared, 0.0f, 1.0f);
        const ImVec4 color(start.x + (end.x - start.x) * t, start.y + (end.y - start.y) * t,
                          start.z + (end.z - start.z) * t, 0);
        vertex.col = ImGui::ColorConvertFloat4ToU32(color) | (vertex.col & IM_COL32_A_MASK);
    }
}

inline void edge(ImDrawList* draw, const Outline& outline, ImU32 color, float thickness) {
    draw->AddPolyline(outline.data(), static_cast<int>(outline.size()), color, thickness,
                      ImDrawFlags_Closed);
}
}

inline void draw_gamecube_background(ImDrawList* draw, ImVec2 origin, ImVec2 size, double time) {
    using namespace gamecube_background;
    const ImVec2 corner(origin.x + size.x, origin.y + size.y);
    draw->AddRectFilledMultiColor(origin, corner, IM_COL32(13, 10, 29, 255),
        IM_COL32(28, 18, 56, 255), IM_COL32(17, 12, 37, 255), IM_COL32(9, 7, 20, 255));

    const float radius = std::min(size.y * .42f, .70f * std::max(size.x * .40f, size.y * .46f));
    const ImVec2 anchor(origin.x + size.x * .50f, origin.y + size.y * .50f);
    for (int ring = 1; ring <= 16; ++ring) {
        const float glow_radius = radius * (.30f + ring * .064f);
        draw->AddCircleFilled(anchor, glow_radius, IM_COL32(84, 64, 166, 4), 64);
    }

    const float bob = size.y * .017f * static_cast<float>(std::sin(time * .90));
    const ImVec2 center(anchor.x, anchor.y + bob);
    const ImVec2 back(center.x + radius * .053f, center.y - radius * .069f);
    const Outline rear = face(back, radius, 0);
    glass(draw, rear, IM_COL32(56, 94, 112, 122), IM_COL32(33, 28, 81, 122));
    edge(draw, rear, IM_COL32(114, 141, 176, 154), 1.5f);

    const Outline outer = face(center, radius, 0);
    const Outline polished = face(center, radius, .025f);
    const Outline bevel = face(center, radius, .064f);
    const Outline panel = face(center, radius, .095f);
    glass(draw, outer, IM_COL32(89, 126, 126, 190), IM_COL32(36, 27, 100, 190));
    glass(draw, polished, IM_COL32(139, 167, 172, 149), IM_COL32(66, 56, 147, 149));
    glass(draw, bevel, IM_COL32(34, 53, 76, 220), IM_COL32(23, 17, 61, 220));
    glass(draw, panel, IM_COL32(77, 113, 110, 185), IM_COL32(33, 23, 82, 185));

    edge(draw, outer, IM_COL32(181, 181, 228, 145), 1.35f);
    edge(draw, panel, IM_COL32(149, 161, 201, 92), 1.3f);
    draw->AddLine(polished[0], polished[1], IM_COL32(210, 236, 226, 162), 2.0f);
    draw->AddLine(polished[7], polished[0], IM_COL32(194, 221, 219, 140), 1.7f);
    draw->AddLine(polished[4], polished[5], IM_COL32(133, 114, 224, 147), 2.0f);
}
