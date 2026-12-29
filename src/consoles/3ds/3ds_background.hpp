// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>

namespace handheld3ds {
// Floating tiles on two offset planes, with a quiet center for the controls.
inline void background(ImDrawList* dl, ImVec2 p, ImVec2 size, double time,
                       ImU32 ink, ImU32 light) {
    if (size.x < 1 || size.y < 1) return;
    const ImVec2 end(p.x + size.x, p.y + size.y);
    dl->AddRectFilledMultiColor(p, end, light, ink, light, ink);
    dl->PushClipRect(p, end, true);
    for (int layer = 0; layer != 2; ++layer) {
        const float step = size.y / (layer ? 7.f : 11.f);
        const float sway = float(std::sin(time * (layer ? 0.19 : 0.12))) * step * .13f;
        for (int row = -1; row < (layer ? 8 : 12); ++row) {
            for (int col = -1; col * step < size.x + step; ++col) {
                const float x = (col + .46f * (row & 1)) * step + sway;
                const float edge = std::abs(x * 2.f / size.x - 1.f);
                if (edge < .35f) continue;
                const float y = row * step + (layer ? -sway : sway);
                const float r = step * (layer ? .37f : .25f);
                const int alpha = int((edge - .35f) * (layer ? 22.f : 14.f));
                const ImVec2 a(p.x+x-r,p.y+y-r), b(p.x+x+r,p.y+y+r);
                if ((col + 3 * row + layer) % 5 == 0)
                    dl->AddRectFilled(a,b,IM_COL32(73,212,244,alpha/2),r*.31f);
                dl->AddRect(a,b,IM_COL32(135,224,251,alpha),r*.31f);
            }
        }
    }
    dl->PopClipRect();
}
} // namespace handheld3ds
