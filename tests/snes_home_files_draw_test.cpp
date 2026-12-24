/* Home of a game that needs a file beside its ROM, through the production
 * drawer in CPU-only ImGui frames: the file has a row right below the ROM's,
 * its Browse button picks and verifies it, keyboard navigation goes ROM ->
 * file -> PLAY, nothing on Home points to Settings, the System card shows the
 * same state, and the script commands go the same way. No SDL window, GL
 * context or system dialog exists here: launcher_files.c is not linked, the
 * picker below answers for it.
 * RUI_LAYOUT_CAPTURE_DIR=<dir> also writes the frames as PNG. */
#include "../src/common/backends/imgui/launcher_imgui.cpp"
#include "../src/third_party/imgui/imgui_internal.h"
#include "../src/third_party/stb_image_write.h"
#include "launcher_profile.h"
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif
extern "C" {
#include "crc32.h"
}

static void fail(const char* what, int line) {
    std::fprintf(stderr, "FAIL snes_home_files line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(value) ((value) ? (void)0 : fail(#value, __LINE__))

// ---- the system's file dialog ----
static int s_dialogs;
static std::string s_dialog_title, s_dialog_types, s_answer;
extern "C" {
bool launcher_native_file_picker_available(void) { return true; }
int launcher_try_pick_file(const char* title, const char* const* patterns, int count, const char*, char* out, size_t cap) {
    ++s_dialogs;
    s_dialog_title = title ? title : "";
    s_dialog_types.clear();
    for (int i = 0; i < count; ++i) s_dialog_types += (i ? " " : "") + std::string(patterns[i]);
    if (s_answer.empty()) return 0;
    std::snprintf(out, cap, "%s", s_answer.c_str());
    return 1;
}
int launcher_try_pick_folder(const char*, char*, size_t) { fail("unexpected folder dialog", __LINE__); return 0; }
int launcher_try_pick_folder_in(const char*, const char*, char*, size_t) { fail("unexpected folder dialog", __LINE__); return 0; }
int launcher_try_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { fail("unexpected save dialog", __LINE__); return 0; }
bool launcher_pick_rom(char*, size_t) { return false; }
bool launcher_pick_folder(const char*, char*, size_t) { return false; }
bool launcher_pick_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_pick_save_file(const char*, const char* const*, int, const char*, char*, size_t) { return false; }
bool launcher_file_picker_selftest(void) { return true; }
}

// ---- the host's side of the file ----
static const char kLabel[] = "Fixture Hack 1.0 patch (FIXTURE_1.0.IPS)";
static std::string s_path;
static int s_files = 1;
static int file_count(void*) { return s_files; }
static bool file_ok() { return s_path == "good.ips"; }
static int file_get(void*, int index, RecompLauncherCSystemFile* out) {
    if (index < 0 || index >= s_files) return 0;
    std::memset(out, 0, sizeof *out);
    std::snprintf(out->id, sizeof out->id, "patch");
    std::snprintf(out->label, sizeof out->label, "%s", kLabel);
    std::snprintf(out->path, sizeof out->path, "%s", s_path.c_str());
    if (s_path.empty()) std::snprintf(out->status, sizeof out->status, "No %s selected.", kLabel);
    else if (file_ok()) std::snprintf(out->status, sizeof out->status, "%s verified.", kLabel);
    else if (s_path == "cut.ips")
        std::snprintf(out->status, sizeof out->status, "cut.ips is incomplete: 900 of the %s's 1130069 bytes. Download it again.", kLabel);
    else std::snprintf(out->status, sizeof out->status,
        "%s is a different patch (SHA-256 1111111111111111..., the %s is 2222222222222222...).", s_path.c_str(), kLabel);
    std::snprintf(out->file_patterns, sizeof out->file_patterns, "*.ips, *.IPS");
    std::snprintf(out->noun, sizeof out->noun, "Patch");
    out->required = 1;
    out->verified = file_ok();
    return 1;
}
static int file_set(void*, const char* id, const char* path) {
    if (std::strcmp(id, "patch")) return 0;
    s_path = path;
    return s_path.empty() || file_ok();
}

static LauncherTheme s_theme;
static float s_w = 1100, s_h = 880;      // the launcher window as it opens
static void begin_frame() {
    ImGui::GetIO().DisplaySize = ImVec2(s_w, s_h);
    ImGui::NewFrame();
}
static void frame(LauncherModel& m) {
    begin_frame();
    draw_ui(&m, s_theme, (int)s_w, (int)s_h);
    ImGui::Render();
}
/* The page's text in the order it is submitted, which is also the tab order. */
static std::string page_text(LauncherModel& m) {
    begin_frame();
    ImGui::LogToBuffer();
    ImGui::GetCurrentContext()->LogDepthToExpand = 99;
    draw_ui(&m, s_theme, (int)s_w, (int)s_h);
    const std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}
static bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

static ImGuiWindow* window(const char* part) {
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
        if (w->Active && std::strstr(w->Name, part)) return w;
    fail(part, __LINE__);
    return nullptr;
}
static ImGuiID rom_button() { return window("/game_")->GetID("Browse For ROM"); }
static ImGuiID file_button() {
    ImGuiWindow* w = window("/game_");
    return ImHashStr("Browse For Patch", 0, ImHashStr("patch", 0, w->IDStack.front()));
}
static ImGuiID play_button() { return window("/footer_")->GetID("##play"); }

static void press(LauncherModel& m, ImGuiKey key) {
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(key, true); frame(m); frame(m);
    io.AddKeyEvent(key, false); frame(m); frame(m);
}
static void press_tab(LauncherModel& m, bool back) {
    auto& io = ImGui::GetIO();
    if (back) { io.AddKeyEvent(ImGuiMod_Shift, true); frame(m); }
    press(m, ImGuiKey_Tab);
    if (back) { io.AddKeyEvent(ImGuiMod_Shift, false); frame(m); }
}
static ImGuiID focused() { return ImGui::GetCurrentContext()->NavId; }
/* The stops between two items, in the tab order. -1: `to` is not reached. */
static int tab_distance(LauncherModel& m, ImGuiID to) {
    for (int n = 1; n < 40; ++n) { press_tab(m, false); if (focused() == to) return n; }
    return -1;
}
static void focus(LauncherModel& m, ImGuiID item) {
    if (focused() != item) CHECK(tab_distance(m, item) > 0);
}

static void capture(const char* name) {
#if defined(LNG_SDL3)
    const char* folder = std::getenv("RUI_LAYOUT_CAPTURE_DIR");
    if (!folder) return;
    std::filesystem::create_directories(folder);
    ImDrawData* data = ImGui::GetDrawData();
    SDL_Surface* surface = SDL_CreateSurface((int)s_w, (int)s_h, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    CHECK(surface && renderer);
    unsigned char* atlas; int w, h;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&atlas, &w, &h);
    SDL_Surface* font = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, atlas, w * 4);
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, font);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 10, 13, 20, 255); SDL_RenderClear(renderer);
    for (int n = 0; n < data->CmdListsCount; ++n) {
        const ImDrawList* list = data->CmdLists[n];
        std::vector<SDL_Vertex> vertices;
        for (const ImDrawVert& v : list->VtxBuffer) {
            const ImVec4 c = ImGui::ColorConvertU32ToFloat4(v.col);
            vertices.push_back({{v.pos.x, v.pos.y}, {c.x, c.y, c.z, c.w}, {v.uv.x, v.uv.y}});
        }
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            SDL_Rect clip{(int)cmd.ClipRect.x, (int)cmd.ClipRect.y, (int)(cmd.ClipRect.z - cmd.ClipRect.x), (int)(cmd.ClipRect.w - cmd.ClipRect.y)};
            SDL_SetRenderClipRect(renderer, &clip);
            std::vector<int> indices;
            for (unsigned i = 0; i < cmd.ElemCount; ++i) indices.push_back(list->IdxBuffer[cmd.IdxOffset + i] + cmd.VtxOffset);
            SDL_RenderGeometry(renderer, texture, vertices.data(), (int)vertices.size(), indices.data(), (int)indices.size());
        }
    }
    SDL_RenderPresent(renderer);
    const std::string path = (std::filesystem::path(folder) / (std::string(name) + ".png")).string();
    CHECK(stbi_write_png(path.c_str(), surface->w, surface->h, 4, surface->pixels, surface->pitch));
    SDL_DestroyTexture(texture); SDL_DestroySurface(font); SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface);
#else
    (void)name;
#endif
}

static void write_rom(const char* path, unsigned char fill) {
    static unsigned char bytes[0x8000];
    std::memset(bytes, fill, sizeof bytes);
    FILE* f = std::fopen(path, "wb");
    CHECK(f && std::fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes);
    std::fclose(f);
}

/* One script command, as LNG_SCRIPT runs it, and what it reports. */
static std::string run_script(LauncherModel& m, const char* commands, int steps) {
    static const char log[] = "snes_home_files_script.txt";
    std::fflush(stderr);
    const int saved = dup(fileno(stderr));
    CHECK(std::freopen(log, "wb", stderr));
    launcher_debug_init_script(commands);
    LauncherPlatform platform{};
    for (int i = 0; i < steps; ++i) launcher_debug_step(&platform, &m);
    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
    std::string text;
    if (FILE* f = std::fopen(log, "rb")) {
        char buffer[4096]; size_t n;
        while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) text.append(buffer, n);
        std::fclose(f);
    }
    std::remove(log);
    return text;
}

/* What a greyed PLAY says under the mouse; "" when it is on. */
static std::string play_reason(LauncherModel& m) {
    auto& io = ImGui::GetIO();
    const ImRect footer = window("/footer_")->Rect();
    for (int i = 0; i < 3; ++i) {                       // a moving mouse takes over from the focus ring
        io.AddMousePosEvent(footer.Max.x - 24 - 105 + i, footer.Min.y + 46);
        frame(m);
    }
    std::string text = page_text(m);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    frame(m); frame(m);
    const size_t at = text.find("Select ");
    return at == std::string::npos ? "" : text.substr(at);
}

/* Home at this state: the file's row is right below the ROM's, never sends
 * the player to Settings, fits the card, and the System card says the same. */
static void check_state(LauncherModel& m, const char* name, const char* headline, const char* detail, const char* file) {
    m.view = LNG_VIEW_DASHBOARD;
    frame(m); frame(m);
    const std::string home = page_text(m);
    if (std::getenv("RUI_LAYOUT_CAPTURE_DIR")) std::fprintf(stderr, "---- %s\n%s\n", name, home.c_str());
    capture(name);
    const size_t rom = home.find("Browse For ROM"), row = home.find(headline, rom), browse = home.find("Browse For Patch", rom);
    CHECK(rom != std::string::npos && row != std::string::npos && browse != std::string::npos);
    CHECK(rom < row && row < browse);
    CHECK(home.find("Browse For Patch", browse + 1) == std::string::npos);
    CHECK(!detail[0] || (home.find(detail, row) != std::string::npos && home.find(detail, row) < browse));
    CHECK(home.find(file, row) < browse);
    CHECK(!has(home, "Settings >") && !has(home, "in Settings"));
    CHECK(ImGui::FindWindowByName("##launcher")->ScrollMax.y == 0);   // the page itself never scrolls
    CHECK(s_h < 880 || window("/game_")->ScrollMax.y == 0);           // nor does the card, at the usual size

    LngFileRow a, b;
    CHECK(launcher_model_home_file_get(&m, 1, &a) && launcher_model_system_file_row(&m, 0, &b));
    if (a.state == LNG_FILE_READY) {                    // Home's is shorter; Settings keeps the host's words
        CHECK(std::string(b.headline) == std::string(kLabel) + " verified.");
        std::memcpy(a.headline, b.headline, sizeof a.headline);
        std::memcpy(a.detail, b.detail, sizeof a.detail);
    }
    CHECK(!std::memcmp(&a, &b, sizeof a));
    m.view = LNG_VIEW_SETTINGS;
    std::string card;
    for (int i = 0; i < 2; ++i) {                       // a new window draws from its second frame
        begin_frame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(s_w, s_h));
        ImGui::Begin("system-card", nullptr, ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::LogToBuffer();
        draw_system_controls(&m, s_theme);
        card = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::End();
        ImGui::Render();
    }
    CHECK(has(card, a.label) && has(card, a.status) && has(card, a.path[0] ? a.path : "Not selected"));
    m.view = LNG_VIEW_DASHBOARD;
    frame(m); frame(m);                                 // the page appears anew
    LngFileRow rom_row;
    CHECK(launcher_model_home_file_get(&m, 0, &rom_row));
    CHECK(focused() == (rom_row.state != LNG_FILE_READY ? rom_button() : a.state != LNG_FILE_READY ? file_button() : play_button()));
}

int main() {
    write_rom("home_files_good.sfc", 0x11);
    write_rom("home_files_wrong.sfc", 0x22);
    static unsigned char good[0x8000];
    std::memset(good, 0x11, sizeof good);

    RecompLauncherCGameInfo game{};
    launcher_profile_apply("snes", &game);
    game.name = "FIXTURE HACK";
    game.region = "JPN";
    game.expected_crc = recompui_crc32_compute(good, sizeof good);
    game.has_expected_crc = 1;
    static RecompLauncherCSystemFiles files = {nullptr, file_count, file_get, file_set};
    game.system_files = &files;
    RecompLauncherCSettings settings{};
    static LauncherModel m;
    launcher_model_init(&m, &settings, &game, nullptr);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DeltaTime = 1.0f / 60.0f;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigNavCursorVisibleAlways = true;             // else the first key only shows the ring
    io.DisplaySize = ImVec2(s_w, s_h);
    s_theme = launcher_theme_default();
    g_th = &s_theme;
    apply_theme_style(s_theme);
    ImFontConfig font;
    font.SizePixels = s_theme.font_body;
    if (const char* path = std::getenv("RUI_LAYOUT_FONT")) io.Fonts->AddFontFromFileTTF(path, s_theme.font_body, &font);
    else io.Fonts->AddFontDefault(&font);
    unsigned char* pixels; int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    // ---- first run, and both rows reached and used by keyboard ----
    const std::string none = std::string("No ") + kLabel + " selected.";
    check_state(m, "home-1-nothing", none.c_str(), "", "(none)");
    focus(m, rom_button());
    CHECK(tab_distance(m, file_button()) == 1);
    focus(m, rom_button());
    press(m, ImGuiKey_DownArrow);
    CHECK(focused() == file_button());

    CHECK(has(play_reason(m), std::string("Select a valid ROM and the ") + kLabel + " first"));

    s_answer = "home_files_good.sfc";
    focus(m, rom_button());
    press(m, ImGuiKey_Enter);
    CHECK(s_dialogs == 1 && launcher_model_rom_verified(&m) && s_path.empty());
    CHECK(!launcher_model_can_launch(&m));
    check_state(m, "home-2-rom-only", none.c_str(), "", "(none)");

    CHECK(has(play_reason(m), std::string("Select the ") + kLabel + " first") && !has(play_reason(m), "Settings"));

    s_answer = "wrong.ips";
    focus(m, file_button());
    press(m, ImGuiKey_Enter);
    CHECK(s_dialogs == 2 && s_dialog_types == "*.ips *.IPS" && s_dialog_title == std::string("Select ") + kLabel);
    CHECK(!launcher_model_can_launch(&m));
    check_state(m, "home-3-wrong-patch", kLabel, "wrong.ips is a different patch (SHA-256 1111111111111111", "wrong.ips");
    CHECK(has(play_reason(m), "wrong.ips is a different patch"));
    s_answer.clear();                                   // cancelled: nothing changes
    focus(m, file_button());
    press(m, ImGuiKey_Enter);
    CHECK(s_dialogs == 3 && s_path == "wrong.ips");
    s_answer = "cut.ips";
    press(m, ImGuiKey_Enter);
    check_state(m, "home-4-incomplete-patch", kLabel, "cut.ips is incomplete: 900 of the", "cut.ips");
    s_answer = "good.ips";
    focus(m, file_button());
    press(m, ImGuiKey_Enter);
    CHECK(file_ok() && launcher_model_can_launch(&m));
    check_state(m, "home-5-both", "Patch verified.", "", "good.ips");
    /* Short: the label is not repeated, the name is in the File line only. */
    { const std::string text = page_text(m); const size_t name = text.find("good.ips");
      CHECK(!has(text, kLabel) && name != std::string::npos && text.find("good.ips", name + 1) == std::string::npos); }
    CHECK(play_reason(m).empty());
    /* PLAY is a stop now. Down and right from the file is PLAY; and so is
     * the end of the tab order. */
    focus(m, file_button());
    press(m, ImGuiKey_DownArrow);                       // the footer: its checkbox is straight below
    press(m, ImGuiKey_RightArrow);
    CHECK(focused() == play_button());
    focus(m, rom_button());
    CHECK(tab_distance(m, file_button()) == 1 && tab_distance(m, play_button()) > 0);

    // ---- a wrong ROM, both files wrong, a small window ----
    launcher_model_pick_home_file(&m, "rom", "home_files_wrong.sfc");
    check_state(m, "home-6-wrong-rom", "Patch verified.", "", "good.ips");
    s_w = 640; s_h = 480;
    launcher_model_pick_home_file(&m, "patch", "wrong.ips");
    check_state(m, "home-7-both-wrong-640x480", kLabel, "wrong.ips is a different patch", "wrong.ips");
    s_w = 1100; s_h = 880;

    // ---- locked while a launch is announced: greyed, and no pick ----
    m.launch_pending = 1;
    CHECK(launcher_model_system_files_locked(&m) && !launcher_model_pick_home_file(&m, "patch", "good.ips"));
    frame(m); frame(m);
    m.launch_pending = 0;

    // ---- the script goes the way of the click ----
    s_path.clear();
    launcher_model_set_rom(&m, "");
    std::string said = run_script(m, "home-files", 1);
    CHECK(has(said, "[dbg] home file 0 rom missing | No ROM loaded |  | (none) | [ROM]"));
    CHECK(has(said, "[dbg] home file 1 patch missing | " + none + " |  | (none) | [Patch]"));
    CHECK(has(said, std::string("[dbg] play: blocked: Select a valid ROM and the ") + kLabel + " first\n"));
    said = run_script(m, "home-file:rom|home_files_good.sfc;home-file:patch|wrong.ips;home-files", 3);
    CHECK(has(said, "[dbg] Home file refused: patch") && !has(said, "refused: rom"));
    CHECK(has(said, "[dbg] home file 0 rom verified | ROM verified |  | home_files_good.sfc | [ROM]"));
    CHECK(has(said, std::string("[dbg] home file 1 patch refused | ") + kLabel + " | wrong.ips is a different patch"));
    CHECK(has(said, std::string("[dbg] play: blocked: Select the ") + kLabel + " first wrong.ips is a different patch"));
    said = run_script(m, "home-file:patch|good.ips;home-files;home-file:bios|good.ips;home-file:patch", 4);
    CHECK(file_ok() && has(said, "[dbg] home file 1 patch verified | Patch verified. |  | good.ips | [Patch]"));
    CHECK(has(said, "[dbg] play: ready") && has(said, "[dbg] Home file refused: bios") && has(said, "[dbg] Invalid home-file selection"));

    // ---- a game with several ROMs: below them, whichever is shown ----
    static const char* const types[] = {"*.sfc"};
    static RecompLauncherCRomSourceProvider sources{};
    sources.count = [](void*) { return 2; };
    sources.get = [](void*, int index, RecompLauncherCRomSource* out) {
        *out = {};
        std::snprintf(out->label, sizeof out->label, "Cartridge %d", index + 1);
        std::snprintf(out->path, sizeof out->path, "home_files_good.sfc");
        out->required = 1; out->primary = index == 0; out->status = RECOMP_LAUNCHER_ROM_SOURCE_VERIFIED;
        out->patterns = types; out->num_patterns = 1;
        return 1;
    };
    sources.set_path = [](void*, int, const char*) { return 1; };
    m.rom_sources = &sources;
    for (m.rom_source_selected = 0; m.rom_source_selected < 2; ++m.rom_source_selected) {
        const std::string text = page_text(m);
        const size_t row = text.find("Browse For Patch");
        CHECK(row != std::string::npos && text.find("[ Browse For ROM ] [ Clear ]") < row && text.find("Browse For Patch", row + 1) == std::string::npos);
    }
    m.rom_sources = nullptr;
    m.rom_source_selected = 0;

    // ---- a game that needs only its ROM: Home as it was ----
    s_files = 0;
    const std::string empty_list = page_text(m);
    m.system_files = nullptr;
    const std::string plain = page_text(m);
    CHECK(empty_list == plain && has(plain, "Browse For ROM") && !has(plain, "Browse For Patch"));
    // A console that has not opted in keeps its files in Settings.
    s_files = 1;
    m.system_files = &files;
    CHECK(has(page_text(m), "Browse For Patch"));
    static SystemProfile elsewhere = *m.profile;
    elsewhere.home_system_files = 0;
    m.profile = &elsewhere;
    CHECK(page_text(m) == plain);

    ImGui::DestroyContext();
    std::remove("home_files_good.sfc");
    std::remove("home_files_wrong.sfc");
    std::puts("PASS: Home file rows, order, picking, navigation, System card agreement, script commands");
    return 0;
}
