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

// An open clamshell with a wide upper screen and a smaller touch display.
inline void badge(ImDrawList* dl, ImVec2 p, float scale) {
    const auto at = [&](float x, float y) { return ImVec2(p.x + scale*x, p.y + scale*y); };
    const ImU32 shell = IM_COL32(239,248,252,255);
    const ImU32 dark = IM_COL32(20,36,50,255);
    const ImU32 red = IM_COL32(249,55,79,255);
    dl->AddRectFilled(at(0,0),at(44,21),shell,4*scale);
    dl->AddRectFilled(at(5,3),at(39,19),dark,2*scale);
    dl->AddRectFilled(at(0,22),at(44,40),shell,4*scale);
    dl->AddRectFilled(at(10,24),at(34,38),dark,scale);
    dl->AddCircleFilled(at(5,28),3*scale,dark);
    dl->AddRectFilled(at(2,34),at(8,36),dark);
    dl->AddRectFilled(at(4,32),at(6,38),dark);
    dl->AddCircleFilled(at(39,27),1.4f*scale,dark);
    dl->AddCircleFilled(at(36,30),1.4f*scale,dark);
    dl->AddCircleFilled(at(42,30),1.4f*scale,red);
    dl->AddCircleFilled(at(39,33),1.4f*scale,dark);
    dl->AddRectFilled(at(13,26),at(31,36),IM_COL32(53,204,228,255),scale);
    const float height = 15 * scale;
    const float width = ImGui::GetFont()->CalcTextSizeA(height,10000,0,"3DS").x;
    ImVec2 pen = at(22,3);
    pen.x -= width * .5f;
    dl->AddText(ImGui::GetFont(),height,pen,red,"3");
    pen.x += ImGui::GetFont()->CalcTextSizeA(height,10000,0,"3").x;
    dl->AddText(ImGui::GetFont(),height,pen,shell,"DS");
}
} // namespace handheld3ds
