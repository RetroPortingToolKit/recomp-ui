/* The Wii U pages through the production drawer in CPU-only ImGui frames: the
 * Game card without a game, with one and with a long refusal of a save, the
 * Screen layout row beside its neighbours and without a GamePad, and the two
 * Settings cards at one height. No SDL window, GL context or system dialog
 * exists here: launcher_files.c is not linked, and a dialog is a failure. */
#include "../src/common/backends/imgui/launcher_imgui.cpp"
#include "../src/third_party/imgui/imgui_internal.h"
#include "launcher_profile.h"
#include "sha256.h"
#include <cmath>

static void fail(const char* what, int line) {
    std::fprintf(stderr, "FAIL wiiu_page_draw line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(value) ((value) ? (void)0 : fail(#value, __LINE__))

extern "C" {
bool launcher_native_file_picker_available(void) { return true; }
int launcher_try_pick_file(const char*, const char* const*, int, const char*, char*, size_t) { fail("file dialog", __LINE__); return 0; }
int launcher_try_pick_folder(const char*, char*, size_t) { fail("folder dialog", __LINE__); return 0; }
int launcher_try_pick_folder_in(const char*, const char*, char*, size_t) { fail("folder dialog", __LINE__); return 0; }
int launcher_try_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { fail("save dialog", __LINE__); return 0; }
bool launcher_pick_rom(char*, size_t) { return false; }
bool launcher_pick_folder(const char*, char*, size_t) { return false; }
bool launcher_pick_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_file_picker_selftest(void) { return true; }
}

static LauncherTheme s_theme;
static const float kW = 1280, kH = 720;
static const unsigned kCover = 77;              // no texture is behind it

static void frame(LauncherModel& m) {
    ImGui::NewFrame();
    draw_ui(&m, s_theme, (int)kW, (int)kH);
    ImGui::Render();
}
static void settle(LauncherModel& m) { for (int i = 0; i < 4; ++i) frame(m); }
static std::string page_text(LauncherModel& m) {
    settle(m);
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    ImGui::GetCurrentContext()->LogDepthToExpand = 99;
    draw_ui(&m, s_theme, (int)kW, (int)kH);
    const std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}
static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
static ImGuiWindow* window(const char* part) {
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        if (w->Active && std::strstr(w->Name, part)) return w;
    fail(part, __LINE__);
    return nullptr;
}
static bool cover_drawn() {
    for (const ImDrawCmd& cmd : window("/game_")->DrawList->CmdBuffer)
        if (cmd.ElemCount && cmd.GetTexID() == tid(g_boxart)) return true;
    return false;
}
static bool nothing_cut() {
    return window("/game_")->ScrollMax.y == 0 && ImGui::FindWindowByName("##launcher")->ScrollMax.y == 0;
}

struct Row { ImRect box; bool greyed; };
static bool same(float a, float b) { return std::fabs(a - b) < 1.0f; }
static Row row(LauncherModel& m, void (*draw)(LauncherModel*, const LauncherTheme&)) {
    draw(&m, s_theme);
    const ImGuiLastItemData& last = ImGui::GetCurrentContext()->LastItemData;
    return {last.Rect, (last.ItemFlags & ImGuiItemFlags_Disabled) != 0};
}

int main() {
    static const char game_file[] = "wiiu_page_draw.rpx";
    { FILE* f = std::fopen(game_file, "wb"); CHECK(f && std::fwrite("abc", 1, 3, f) == 3); std::fclose(f); }
    static uint8_t known[1][32];
    recompui_sha256_compute((const uint8_t*)"abc", 3, known[0]);
    static const RecompLauncherCControllerType types[] = {
        {1, 1u, 0, "Wii U GamePad", nullptr, nullptr, 1, 1}, {2, 1u, 0, "Wii U Pro Controller", nullptr, nullptr, 0, 0}};
    static const char* const layouts[] = {"Side by side", "Stacked window", "Separate windows"};

    RecompLauncherCGameInfo game{};
    launcher_profile_apply("wiiu", &game);
    game.name = "FIXTURE GAME";
    game.region = "USA";
    game.known_sha256 = known;
    game.num_known_sha256 = 1;
    game.controller_types = types;
    game.controller_type_count = 2;
    game.display_layout_labels = layouts;
    game.num_display_layouts = 3;
    game.linear_filter_hidden = 1;
    game.sram_path = "wiiu_page_draw_none.sav";
    game.host_persists_paths = 1;
    RecompLauncherCSettings settings{};
    settings.pad_mode[0] = 1;
    settings.player_src[0] = 1;
    settings.volume = 100;
    settings.window_scale = 2;
    static LauncherModel m;
    launcher_model_init(&m, &settings, &game, "");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DeltaTime = 1.0f / 60.0f;
    io.DisplaySize = ImVec2(kW, kH);
    s_theme = launcher_theme_by_name("wiiu");
    g_th = &s_theme;
    apply_theme_style(s_theme);
    ImFontConfig font;
    font.SizePixels = s_theme.font_body;
    io.Fonts->AddFontDefault(&font);
    unsigned char* pixels; int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    g_boxart.id = kCover; g_boxart.w = 457; g_boxart.h = 640;

    // ---- no game: what the other consoles say, and nothing of the title's own ----
    m.view = LNG_VIEW_DASHBOARD;
    std::string text = page_text(m);
    CHECK(has(text, "No Game loaded") && has(text, "Region") && has(text, "\xE2\x80\x94") && has(text, "(none)"));
    CHECK(!has(text, "USA") && !has(text, "unreadable") && !has(text, "Copy details"));
    CHECK(cover_drawn() && nothing_cut());

    // ---- its game ----
    launcher_model_set_rom(&m, game_file);
    text = page_text(m);
    CHECK(has(text, "Game verified") && has(text, "USA") && has(text, game_file) && has(text, "Browse For Game"));
    CHECK(cover_drawn() && nothing_cut());

    // ---- what the last import said has its place: the cover yields to a long refusal, not to a short line ----
    std::snprintf(m.sram_status, sizeof m.sram_status, "Imported 10338 native save bytes.");
    text = page_text(m);
    CHECK(has(text, "Imported 10338") && cover_drawn() && nothing_cut());
    std::snprintf(m.sram_status, sizeof m.sram_status, "Save import rejected: %s.",
                  "the folder has a file that the game does not read, and only the files that it reads itself can be taken in, "
                  "each of them with exactly the size that it has there; nothing of the save in the profile was changed");
    text = page_text(m);
    CHECK(has(text, "was changed.") && has(text, "Import") && !cover_drawn() && nothing_cut());
    m.sram_status[0] = 0;
    settle(m);
    CHECK(cover_drawn());

    // ---- Screen layout is a list like the two above it, and greyed while nobody has the GamePad ----
    for (int pro = 0; pro < 2; ++pro) {
        m.s.pad_mode[0] = pro ? 2 : 1;
        Row scale{}, full{}, layout{};
        for (int i = 0; i < 2; ++i) {           // a new window draws from its second frame
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImVec2(600, 400));
            ImGui::Begin("rows", nullptr, ImGuiWindowFlags_NoFocusOnAppearing);
            scale = row(m, row_window_scale); full = row(m, row_fullscreen); layout = row(m, row_screen_layout);
            ImGui::End();
            ImGui::Render();
        }
        CHECK(same(scale.box.Max.x, layout.box.Max.x) && same(full.box.Max.x, layout.box.Max.x));
        CHECK(same(scale.box.Min.x, layout.box.Min.x) && same(full.box.Min.x, layout.box.Min.x));
        CHECK(same(scale.box.GetHeight(), layout.box.GetHeight()));
        CHECK(!scale.greyed && !full.greyed && layout.greyed == (pro == 1));
    }
    m.s.pad_mode[0] = 1;

    // ---- both cards of Settings end at one line ----
    launcher_model_set_view(&m, LNG_VIEW_SETTINGS);
    text = page_text(m);
    CHECK(has(text, "Screen layout") && has(text, "Side by side") && has(text, "Volume"));
    const ImRect display = window("/disp_")->Rect(), audio = window("/audio_")->Rect();
    CHECK(same(display.Min.y, audio.Min.y) && same(display.Max.y, audio.Max.y));
    CHECK(window("/disp_")->ContentSize.y <= window("/disp_")->InnerRect.GetHeight());   // and all rows are in it

    // ---- the motion rows stand on the controller page of the GamePad, and of nothing else ----
    for (int pro = 0; pro < 2; ++pro) {
        m.s.pad_mode[0] = pro ? 2 : 1;
        launcher_model_open_config(&m, 0);
        text = page_text(m);
        CHECK(has(text, "Deadzone"));
        for (const char* part : {"Motion controls", "Sensitivity (percent)", "Needs a controller with a gyroscope.",
                                 "100 is as far as the controller itself."})
            CHECK(has(text, part) == (pro == 0));
        CHECK(!has(text, "Gyro sensitivity") && ImGui::FindWindowByName("##launcher")->ScrollMax.x == 0);
    }
    m.s.pad_mode[0] = 1;

    launcher_model_release(&m);
    ImGui::DestroyContext();
    std::remove(game_file);
    std::puts("PASS: Wii U game card, save refusal, Screen layout row, Settings cards, motion rows");
    return 0;
}
