/* The DISPLAY card of a profile that hides the rows every card has, through
 * the production drawer in CPU-only ImGui frames: PSP shows the renderers its
 * host offers and nothing else, no card when there is no choice, and another
 * console's card keeps its rows. No SDL window, GL context or system dialog
 * exists here: launcher_files.c is not linked. */
#include "../src/common/backends/imgui/launcher_imgui.cpp"
#include "launcher_profile.h"

static void fail(const char* what, int line) {
    std::fprintf(stderr, "FAIL psp_settings line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(value) ((value) ? (void)0 : fail(#value, __LINE__))

extern "C" {
bool launcher_native_file_picker_available(void) { return true; }
int launcher_try_pick_file(const char*, const char* const*, int, const char*, char*, size_t) { return 0; }
int launcher_try_pick_folder(const char*, char*, size_t) { return 0; }
int launcher_try_pick_folder_in(const char*, const char*, char*, size_t) { return 0; }
int launcher_try_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { return 0; }
bool launcher_pick_rom(char*, size_t) { return false; }
bool launcher_pick_folder(const char*, char*, size_t) { return false; }
bool launcher_pick_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_file_picker_selftest(void) { return true; }
}

static LauncherTheme s_theme;
static LauncherModel m;

/* The Settings page's text. A new window draws from its second frame. */
static std::string settings(const char* system, const char* const* ids, const char* const* labels, int count) {
    RecompLauncherCGameInfo game{};
    CHECK(launcher_profile_apply(system, &game));
    game.name = "FIXTURE";
    if (ids) {
        game.has_renderer = 1; game.renderer_ids = ids; game.renderer_labels = labels; game.num_renderers = count;
        game.renderer_note = "Applies the next time the game starts.";
    }
    RecompLauncherCSettings stored{};
    std::snprintf(stored.renderer_id, sizeof stored.renderer_id, "two");
    launcher_model_init(&m, &stored, &game, nullptr);
    m.view = LNG_VIEW_SETTINGS;
    std::string text;
    for (int i = 0; i < 3; ++i) {
        ImGui::GetIO().DisplaySize = ImVec2(1100, 880);
        ImGui::NewFrame();
        ImGui::LogToBuffer();
        ImGui::GetCurrentContext()->LogDepthToExpand = 99;
        draw_ui(&m, s_theme, 1100, 880);
        text = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::Render();
    }
    return text;
}
static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

int main() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DeltaTime = 1.0f / 60.0f;
    s_theme = launcher_theme_default();
    g_th = &s_theme;
    apply_theme_style(s_theme);
    ImFontConfig font;
    font.SizePixels = s_theme.font_body;
    io.Fonts->AddFontDefault(&font);
    unsigned char* pixels; int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    static const char* const ids[] = {"one", "two"};
    static const char* const labels[] = {"First renderer", "Second renderer"};
    std::string psp = settings("psp", ids, labels, 2);
    CHECK(avail_video(&m) && has(psp, "Renderer") && has(psp, "Second renderer"));
    CHECK(has(psp, "Applies the next time the game starts."));
    for (const char* row : {"Window scale", "Fullscreen", "Filter", "filter", "Internal resolution", "VSync"}) CHECK(!has(psp, row));
    CHECK(has(psp, "Volume"));

    // Nothing to choose from: no card, and the rest of the page as before.
    psp = settings("psp", nullptr, nullptr, 0);
    CHECK(!avail_video(&m) && !has(psp, "Renderer") && has(psp, "Volume"));

    // A profile that hides nothing.
    const std::string snes = settings("snes", nullptr, nullptr, 0);
    CHECK(avail_video(&m) && has(snes, "Window scale") && has(snes, "Fullscreen"));

    ImGui::DestroyContext();
    std::puts("PASS: a profile's own Display rows");
    return 0;
}
