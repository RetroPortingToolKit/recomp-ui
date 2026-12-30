/* The launcher's own backdrop drawer, without a window: each console's theme
 * gives its own picture, and the PSP's is the waves. */
#include "backends/imgui/launcher_backdrop.hpp"
#include <cassert>
#include <cstring>
#include <vector>

using Vertices = std::vector<ImDrawVert>;

static Vertices drawn(const char* console) {
    ImDrawList list(ImGui::GetDrawListSharedData());
    list._ResetForNewFrame(); list.PushClipRectFullScreen(); list.PushTextureID(ImTextureID());
    const LauncherTheme theme = launcher_theme_by_name(console);
    draw_launcher_backdrop(&list, &list, theme, ImVec2(0, 0), ImVec2(1100, 880), 3.0, 1.0f);
    return Vertices(list.VtxBuffer.begin(), list.VtxBuffer.end());
}
static bool same(const Vertices& a, const Vertices& b) {
    return a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * sizeof(ImDrawVert));
}
static int with_color(const Vertices& list, ImU32 color) {
    int count = 0;
    for (const ImDrawVert& v : list) count += v.col == color;
    return count;
}

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; io.DisplaySize = ImVec2(1100, 880); io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels; int w, h; io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    ImGui::NewFrame();

    const char* const consoles[] = {"ps2", "psp", "dreamcast", "3ds", "gamecube", "psx"};
    std::vector<Vertices> pictures;
    for (const char* console : consoles) {
        pictures.push_back(drawn(console));
        assert(!pictures.back().empty());
        for (size_t i = 0; i + 1 < pictures.size(); ++i) assert(!same(pictures[i], pictures.back()));
    }
    const ImU32 wave = IM_COL32(155, 210, 242, 48);
    assert(with_color(pictures[1], wave) >= 96 * 2);
    assert(!with_color(pictures[4], wave));

    ImDrawList glass(ImGui::GetDrawListSharedData());
    glass._ResetForNewFrame(); glass.PushClipRectFullScreen(); glass.PushTextureID(ImTextureID());
    draw_gamecube_background(&glass, ImVec2(0, 0), ImVec2(1100, 880), 3.0);
    assert(same(pictures[4], Vertices(glass.VtxBuffer.begin(), glass.VtxBuffer.end())));

    ImGui::EndFrame();
    ImGui::DestroyContext();
}
