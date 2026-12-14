// psx_menu_provider_imgui.cpp -- SDL input and Dear ImGui presentation for
// recomp-ui's psxrecomp menu provider (recomp_ui_psx_menu.h). The model and
// its wiring to the runtime live in psx_menu_provider.cpp.
#if defined(__has_include)
#if __has_include("psx_menu_host.h")
#define RUI_PSX_HAS_MENU_HOST 1
#endif
#endif

#if defined(RUI_PSX_HAS_MENU_HOST)
#include "psx_menu_provider_internal.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#if defined(LNG_SDL3)
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif

#include <cfloat>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "launcher_theme_overrides.h"   // the title's [sound] palette
#define UI_SOUND_ENGINE                 // SDL is included above
#include "backends/imgui/ui_sound.h"

namespace rui_psx {
namespace {

ImGuiContext *g_ctx = nullptr;   // GL thread
bool g_gl_ready = false;
uint64_t g_last_ns = 0;

// The menu's text: the launcher's own Lato (assets/fonts next to the exe),
// rastered at the size the menu draws it in this window, so it is sharp
// rather than ImGui's pixel font scaled up. When the window changes size class
// (windowed <-> fullscreen) the atlas is rebuilt at the new size. Without the
// font file the menu keeps ImGui's built-in font, as before.
constexpr float kMenuBodyPx = 15.0f;   // at a 720-line window (runtime_ui_imgui.cpp)
float g_font_px = 0.0f;                // GL thread; 0 = not built yet
void *g_font_data = nullptr;           // owned here (SDL_LoadFile), not by the atlas

float menu_font_px(int w, int h) {
    const float short_axis = (float)(w < h ? w : h);
    float scale = short_axis / 720.0f;
    if (scale < 1.0f) scale = 1.0f;
    if (scale > 3.0f) scale = 3.0f;
    return std::round(kMenuBodyPx * scale);
}

std::string menu_font_path() {
    std::string dir;
#if defined(LNG_SDL3)
    if (const char *base = SDL_GetBasePath()) dir = base;   // SDL keeps this one
#else
    if (char *base = SDL_GetBasePath()) { dir = base; SDL_free(base); }
#endif
    return dir + "assets/fonts/LatoLatin-Regular.ttf";
}

void build_fonts(const RecompUiPsxTitleRows *title, float px) {
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    if (g_font_data) { SDL_free(g_font_data); g_font_data = nullptr; }
    size_t size = 0;
    g_font_data = SDL_LoadFile(menu_font_path().c_str(), &size);
    if (g_font_data && size > 0) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = 2;
        cfg.OversampleV = 1;
        io.Fonts->AddFontFromMemoryTTF(g_font_data, (int)size, px, &cfg);
    }
    // Then the title's own fonts (its HUD keeps the ones it asks for).
    if (title && title->hud_setup) title->hud_setup(title->context, io.Fonts);
    g_font_px = px;
}
unsigned g_pad_held = 0;         // main thread

// Mouse, while the menu is open. Events arrive on the main thread and are
// replayed into ImGui on the GL thread (under lock()). Positions are stored
// as fractions of the window, so HiDPI drawables map correctly. The pointer
// only counts while it is being used: any keyboard or controller navigation
// parks it, so a resting cursor's hover never pulls the selection back from
// the arrow keys.
struct MouseEvent { enum Kind { POS, BUTTON, WHEEL, PARK } kind; float x, y; int button; bool down; };
std::vector<MouseEvent> g_mouse_events;  // lock()
bool g_mouse_active = false;             // lock()

void mouse_park() {
    if (g_mouse_active) g_mouse_events.push_back({MouseEvent::PARK, 0, 0, 0, false});
    g_mouse_active = false;
}

#if defined(LNG_SDL3)
constexpr unsigned kBack = 1u << SDL_GAMEPAD_BUTTON_BACK;
constexpr unsigned kL3 = 1u << SDL_GAMEPAD_BUTTON_LEFT_STICK;
#endif

int key_input(int key) {
    switch (key) {
    case SDLK_UP: return RECOMP_RUNTIME_UI_INPUT_UP;
    case SDLK_DOWN: return RECOMP_RUNTIME_UI_INPUT_DOWN;
    case SDLK_LEFT: return RECOMP_RUNTIME_UI_INPUT_LEFT;
    case SDLK_RIGHT: return RECOMP_RUNTIME_UI_INPUT_RIGHT;
    case SDLK_RETURN: case SDLK_SPACE: case SDLK_KP_ENTER: return RECOMP_RUNTIME_UI_INPUT_ACCEPT;
    case SDLK_ESCAPE: case SDLK_BACKSPACE: return RECOMP_RUNTIME_UI_INPUT_BACK;
#if defined(LNG_SDL3)
    // WASD as arrows: compact keyboards put the arrows behind Fn.
    case SDLK_W: return RECOMP_RUNTIME_UI_INPUT_UP;
    case SDLK_S: return RECOMP_RUNTIME_UI_INPUT_DOWN;
    case SDLK_A: return RECOMP_RUNTIME_UI_INPUT_LEFT;
    case SDLK_D: return RECOMP_RUNTIME_UI_INPUT_RIGHT;
#endif
    default: return -1;
    }
}

#if defined(LNG_SDL3)
// The game hides the system pointer while it is fullscreen. The menu shows it
// for as long as it is open, as the launcher does, and hides it again on the
// way out only if it was the menu that showed it. Main thread (SDL events).
bool g_cursor_shown_by_menu = false;
void sync_cursor(bool open) {
    if (open && !g_cursor_shown_by_menu && !SDL_CursorVisible()) {
        SDL_ShowCursor();
        g_cursor_shown_by_menu = true;
    } else if (!open && g_cursor_shown_by_menu) {
        SDL_HideCursor();
        g_cursor_shown_by_menu = false;
    }
}
#endif

int sdl_event_locked(const SDL_Event &e, RecompRuntimeUi *ui, bool open);

}  // namespace

int sdl_event(const void *p) {
    if (!p) return 0;
    const SDL_Event &e = *static_cast<const SDL_Event *>(p);
    std::lock_guard<std::mutex> lk(lock());
    RecompRuntimeUi *ui = model();
    if (!ui) return 0;
    const int handled = sdl_event_locked(e, ui, recomp_runtime_ui_is_open(ui) != 0);
#if defined(LNG_SDL3)
    // After the event: it may have opened or closed the menu.
    sync_cursor(recomp_runtime_ui_is_open(ui) != 0);
#endif
    return handled;
}

namespace {
int sdl_event_locked(const SDL_Event &e, RecompRuntimeUi *ui, bool open) {
#if defined(LNG_SDL3)
    if (e.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Keycode k = e.key.key;
        const bool ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
        if (!e.key.repeat && (k == SDLK_F10 || (ctrl && k == SDLK_L))) {
            input(RECOMP_RUNTIME_UI_INPUT_TOGGLE);
            return 1;
        }
        if (!open) return 0;
        // (WASD is safe here: this provider forwards no typed text to ImGui,
        // so the menu has no text field for the letters to land in.)
        const int in = key_input((int)k);
        if (in >= 0) {
            mouse_park();
            recomp_runtime_ui_handle_input(ui, (RecompRuntimeUiInput)in, 1, e.key.repeat ? 1 : 0);
        }
        return 1;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        const unsigned bit = 1u << e.gbutton.button;
        const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const unsigned before = g_pad_held;
        g_pad_held = down ? (g_pad_held | bit) : (g_pad_held & ~bit);
        if (down && (g_pad_held & (kBack | kL3)) == (kBack | kL3) && (before & (kBack | kL3)) != (kBack | kL3)) {
            input(RECOMP_RUNTIME_UI_INPUT_TOGGLE);
            return 1;
        }
        if (!open) return 0;
        if (down) {
            mouse_park();
            int in = -1;
            switch (e.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP: in = RECOMP_RUNTIME_UI_INPUT_UP; break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: in = RECOMP_RUNTIME_UI_INPUT_DOWN; break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: in = RECOMP_RUNTIME_UI_INPUT_LEFT; break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: in = RECOMP_RUNTIME_UI_INPUT_RIGHT; break;
            case SDL_GAMEPAD_BUTTON_SOUTH: in = RECOMP_RUNTIME_UI_INPUT_ACCEPT; break;
            case SDL_GAMEPAD_BUTTON_EAST: in = RECOMP_RUNTIME_UI_INPUT_BACK; break;
            default: break;
            }
            if (in >= 0) recomp_runtime_ui_handle_input(ui, (RecompRuntimeUiInput)in, 1, 0);
        }
        return 1;
    }
    if (!open) {
        if (!g_mouse_events.empty() || g_mouse_active) { g_mouse_events.clear(); g_mouse_active = false; }
        return 0;
    }
    // Mouse: point, click, scroll; right-click or the mouse's back button
    // goes back a level, like Escape.
    if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
        e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL) {
        const SDL_WindowID id = e.type == SDL_EVENT_MOUSE_MOTION ? e.motion.windowID
                              : e.type == SDL_EVENT_MOUSE_WHEEL  ? e.wheel.windowID
                                                                 : e.button.windowID;
        int ww = 0, wh = 0;
        SDL_Window *win = SDL_GetWindowFromID(id);
        if (!win || !SDL_GetWindowSize(win, &ww, &wh) || ww <= 0 || wh <= 0) return 1;
        if (e.type == SDL_EVENT_MOUSE_WHEEL) {
            if (g_mouse_active) g_mouse_events.push_back({MouseEvent::WHEEL, 0, e.wheel.y, 0, false});
            return 1;
        }
        const bool button = e.type != SDL_EVENT_MOUSE_MOTION;
        const bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (button && (e.button.button == SDL_BUTTON_RIGHT || e.button.button == SDL_BUTTON_X1)) {
            // Back. Park the pointer too, or its resting hover would step
            // straight back into the row it is sitting on next frame.
            if (down) {
                recomp_runtime_ui_handle_input(ui, RECOMP_RUNTIME_UI_INPUT_BACK, 1, 0);
                mouse_park();
            }
            return 1;
        }
        const float mx = button ? e.button.x : e.motion.x;
        const float my = button ? e.button.y : e.motion.y;
        g_mouse_active = true;
        g_mouse_events.push_back({MouseEvent::POS, mx / (float)ww, my / (float)wh, 0, false});
        if (button && e.button.button == SDL_BUTTON_LEFT)
            g_mouse_events.push_back({MouseEvent::BUTTON, 0, 0, ImGuiMouseButton_Left, down});
        if (g_mouse_events.size() > 256)  // a long stall: keep only the newest
            g_mouse_events.erase(g_mouse_events.begin(), g_mouse_events.end() - 64);
        return 1;
    }
    switch (e.type) {  // the game sees no input while the menu is open
    case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT: case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return 1;
    default:
        return 0;
    }
#else
    (void)e; (void)ui; (void)open;
    return 0;  // SDL2 hosts: drive it with recomp_ui_psx_menu_input()
#endif
}
}  // namespace

void draw(int w, int h) {
    std::lock_guard<std::mutex> lk(lock());
    RecompRuntimeUi *ui = model();
    if (!ui || w <= 0 || h <= 0) return;
    const bool open = recomp_runtime_ui_is_open(ui) != 0;
    // The title's HUD draws in the same frame, under the menu, while it asks to.
    const RecompUiPsxTitleRows *title = title_rows_locked();
    const bool hud = title && title->hud_draw &&
                     (!title->hud_active || title->hud_active(title->context));
    // The game fades up from black over its first moments, where the
    // launcher's PLAY transition left off. Timed from the first frame drawn.
    static uint64_t boot_ns = 0;
    const uint64_t frequency_now = SDL_GetPerformanceFrequency();
    if (!boot_ns) boot_ns = SDL_GetPerformanceCounter();
    const double since_boot = frequency_now
        ? (double)(SDL_GetPerformanceCounter() - boot_ns) / (double)frequency_now : 10.0;
    const float boot_fade = since_boot < 0.9 ? (float)(1.0 - since_boot / 0.9) : 0.0f;
    // The menu breathes in when it opens and out when it closes.
    static bool was_open = false;
    if (open != was_open) {
        static bool sound_ready = false;
        if (!sound_ready) {
            sound_ready = true;
            const LauncherSound *snd = launcher_theme_game_sound();
            ui_sound::install(ui_sound::palette_from_name(snd->palette), snd->volume);
        }
        ui_sound::emit(open ? ui_sound::Cue::Open : ui_sound::Cue::Close);
        was_open = open;
    }
    if (!open && !hud && boot_fade <= 0.0f) return;
    ImGuiContext *prev = ImGui::GetCurrentContext();
    if (!g_ctx) {
        g_ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(g_ctx);
        ImGui::GetIO().IniFilename = nullptr;
        g_font_px = 0.0f;
    }
    ImGui::SetCurrentContext(g_ctx);
    if (!g_gl_ready) g_gl_ready = ImGui_ImplOpenGL3_Init(nullptr);
    if (!g_gl_ready) { ImGui::SetCurrentContext(prev); return; }
    {   // Fonts before the atlas is built (NewFrame builds it when missing).
        const float want = menu_font_px(w, h);
        if (g_font_px == 0.0f || std::fabs(want - g_font_px) > 0.5f) {
            if (g_font_px != 0.0f) ImGui_ImplOpenGL3_DestroyFontsTexture();
            build_fonts(title, want);
        }
    }
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
    io.DisplayFramebufferScale = ImVec2(1, 1);
    // Mouse events since the last frame, in order; with no pointer in use the
    // position stays parked, so hover never moves the selection under the
    // keyboard or controller.
    for (const MouseEvent &m : g_mouse_events) {
        switch (m.kind) {
        case MouseEvent::POS: io.AddMousePosEvent(m.x * (float)w, m.y * (float)h); break;
        case MouseEvent::BUTTON: io.AddMouseButtonEvent(m.button, m.down); break;
        case MouseEvent::WHEEL: io.AddMouseWheelEvent(0.0f, m.y); break;
        case MouseEvent::PARK: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        }
    }
    g_mouse_events.clear();
    if (!g_mouse_active) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    const uint64_t now = SDL_GetPerformanceCounter();
    const uint64_t frequency = SDL_GetPerformanceFrequency();
    io.DeltaTime = g_last_ns && now > g_last_ns && frequency
        ? (float)((double)(now - g_last_ns) / (double)frequency) : 1.0f / 60.0f;
    g_last_ns = now;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
#if defined(IMGUI_HAS_RECOMP_SMOOTH_SCROLL)
    ImGui::RecompSmoothWheelScroll();   // the wheel glides, as in the launcher
#endif
    if (hud) title->hud_draw(title->context, w, h);
    if (open) recomp_runtime_ui_render_imgui(ui);
    if (boot_fade > 0.0f) {
        const float a = boot_fade * boot_fade * (3.0f - 2.0f * boot_fade);
        ImGui::GetForegroundDrawList()->AddRectFilled(
            ImVec2(0.0f, 0.0f), ImVec2((float)w, (float)h),
            IM_COL32(0, 0, 0, (int)(255.0f * a)));
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ImGui::SetCurrentContext(prev);
}

void release_gl() {
    std::lock_guard<std::mutex> lk(lock());
    if (!g_ctx) return;
    ImGuiContext *prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g_ctx);
    if (g_gl_ready) ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext(g_ctx);
    ImGui::SetCurrentContext(prev == g_ctx ? nullptr : prev);
    g_ctx = nullptr;
    g_gl_ready = false;
    g_last_ns = 0;
    g_font_px = 0.0f;
    if (g_font_data) { SDL_free(g_font_data); g_font_data = nullptr; }
}

}  // namespace rui_psx

#endif  // RUI_PSX_HAS_MENU_HOST
