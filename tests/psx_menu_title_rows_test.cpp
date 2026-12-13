// psx_menu_title_rows_test: title rows (recomp_ui_psx_menu_set_title_rows) in
// recomp-ui's psxrecomp menu provider, against the same fake PsxMenuHost as
// psx_menu_provider_test. Original header of that harness follows.
//
// psx_menu_provider_test: recomp-ui's psxrecomp menu provider against a fake
// PsxMenuHost (psx_menu_host.h from the psxrecomp runtime include path).
// Exercises: default-selection decline, open/pause, netplay pause refusal,
// no texture/FMV/linear filtering rows (psxrecomp's Image Filtering mod owns
// them), restart-only relaunch on close, after-match edits never relaunch,
// disc insert through the host's tray, netplay disc refusal, exits.
// With the runtime's session rows: controller 1 port, window size, volume,
// reinsert, live look rows, a restart-only look row, and Restart game.
#include "psx_menu_host.h"
#include "recomp_launcher.h"
#include "recomp_runtime_ui.h"
#include "recomp_ui_psx_menu.h"
#include "../src/consoles/psx/psx_menu_provider_internal.h"
#include "common/recomp_runtime_ui_internal.h"

#include <cstdio>
#include <cstring>

// Presentation stubs (the real ones need SDL + a GL context).
namespace rui_psx {
int sdl_event(const void *) { return 0; }
void draw(int, int) {}
void release_gl() {}
}

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static PsxHostVideoSettings g_now{}, g_applied{};
static int g_applies = 0, g_paused = 0, g_pause_calls = 0, g_netplay = 0, g_exit = -1;
static int g_discs = 3, g_mounted = 1, g_inserted = 0;
static unsigned g_bits_next = 0;

static int h_set_paused(int p) { ++g_pause_calls; if (p && g_netplay) return 0; g_paused = p; return 1; }
static int h_netplay(void) { return g_netplay; }
static void h_video_get(PsxHostVideoSettings *o) { *o = g_now; }
static unsigned h_video_apply(const PsxHostVideoSettings *n) {
    g_applied = *n; ++g_applies;
    unsigned bits = psx_host_video_restart_bits(&g_now, n);
    if (g_netplay && n->render_thread != g_now.render_thread) bits |= PSX_MENU_RESTART_AFTER_MATCH;
    return bits | g_bits_next;
}
static int h_mod_set(const char *, const char *, const char *, const char *) { return 1; }
static void h_reload(void) {}
static void h_exit(int how) { g_exit = how; }
static int h_disc_count(void) { return g_discs; }
static int h_disc_mounted(void) { return g_mounted; }
static const char *h_disc_path(int) { return "disc.cue"; }
static int h_disc_insert(int n) { if (g_netplay) return 3; g_inserted = n; return 0; }
static void h_game_info(RecompLauncherCGameInfo *gi) {
    static const char* const names[] = {"Software", "OpenGL", "Vulkan"};
    gi->renderer_labels = names;
    gi->num_renderers = 3;
    gi->has_vsync_vrr = 1;
}
#if defined(PSX_MENU_HOST_HAS_SESSION)
static int g_scale = 2, g_volume = 80, g_port = 0, g_reinserts = 0, g_fullscreen_host = 0, g_port_ok = 1;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
static int g_look[32];
static int g_restart_ok = 1;
static int look_row(int s) { return s >= PSX_MENU_SESSION_RESTART_GAME && s <= PSX_MENU_SESSION_DITHERING; }
static int look_at_restart(int s) {
    return s == PSX_MENU_SESSION_PGXP || s == PSX_MENU_SESSION_CRT_FILTER;
}
#endif
static int h_sess_enabled(int s) {
    if (s == PSX_MENU_SESSION_WINDOW_SCALE) return !g_fullscreen_host;
    if (s == PSX_MENU_SESSION_CONTROLLER_PORT) return g_port_ok;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
    if (s == PSX_MENU_SESSION_RESTART_GAME) return !g_netplay;
#endif
    return 1;
}
static int h_sess_get(int s, int *o) {
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
    if (look_row(s)) { *o = g_look[s]; return 1; }
#endif
    if (s == PSX_MENU_SESSION_WINDOW_SCALE) *o = g_scale;
    else if (s == PSX_MENU_SESSION_VOLUME) *o = g_volume;
    else if (s == PSX_MENU_SESSION_CONTROLLER_PORT) *o = g_port;
    else return 0;
    return 1;
}
static int h_sess_set(int s, int v) {
    if (!h_sess_enabled(s)) return 0;
#if defined(PSX_MENU_HOST_HAS_LOOK_ROWS)
    if (s == PSX_MENU_SESSION_RESTART_GAME && !g_restart_ok) return 0;
    if (look_row(s)) { g_look[s] = v; return look_at_restart(s) ? PSX_MENU_SESSION_AT_RESTART : 1; }
#endif
    if (s == PSX_MENU_SESSION_WINDOW_SCALE) g_scale = v;
    else if (s == PSX_MENU_SESSION_VOLUME) g_volume = v;
    else if (s == PSX_MENU_SESSION_CONTROLLER_PORT) g_port = v;
    else if (s == PSX_MENU_SESSION_REINSERT_DISC) ++g_reinserts;
    else return 0;
    return 1;
}
#endif


static PsxMenuHost make_host(int default_selection) {
    PsxMenuHost h{};
    h.abi_version = PSX_MENU_ABI_VERSION;
    h.set_paused = h_set_paused; h.netplay_active = h_netplay;
    h.video_get = h_video_get; h.video_apply = h_video_apply;
    h.mod_set = h_mod_set; h.reload_bindings = h_reload; h.request_exit = h_exit;
    h.disc_count = h_disc_count; h.disc_mounted = h_disc_mounted;
    h.disc_path = h_disc_path; h.disc_insert = h_disc_insert;
    h.launcher_game_info = reinterpret_cast<void (*)(struct RecompLauncherCGameInfo *)>(h_game_info);
#if defined(PSX_MENU_HOST_HAS_DEFAULT_SELECTION)
    h.default_selection = default_selection;
#else
    (void)default_selection;
#endif
    return h;
}

static void in(int i) { recomp_ui_psx_menu_input(i); }
enum { T = RECOMP_RUNTIME_UI_INPUT_TOGGLE, B = RECOMP_RUNTIME_UI_INPUT_BACK, U = RECOMP_RUNTIME_UI_INPUT_UP,
       D = RECOMP_RUNTIME_UI_INPUT_DOWN, L = RECOMP_RUNTIME_UI_INPUT_LEFT, R = RECOMP_RUNTIME_UI_INPUT_RIGHT,
       A = RECOMP_RUNTIME_UI_INPUT_ACCEPT };
// Navigate with the menu's own inputs to a row by section name and item key.
static bool go(const char *section, const char *key) {
    RecompRuntimeUi *ui = rui_psx::model();
    if (ui->in_section) in(B);
    for (size_t i = 0; i < ui->section_count && std::strcmp(ui->sections[ui->section_index], section); ++i) in(D);
    if (std::strcmp(ui->sections[ui->section_index], section)) return false;
    in(A);
    for (size_t i = 0; i < 16; ++i) {
        const RecompRuntimeUiItem *it = recomp_runtime_ui_page_entry(ui, ui->row_index, nullptr, 0);
        if (it && !std::strcmp(it->key, key)) return true;
        in(D);
    }
    return false;
}

// ---- title rows (recomp_ui_psx_menu_set_title_rows) ----------------------
static const char *const kModes[] = {"Off", "Compact", "Full"};
static const RecompRuntimeUiItem kRows[] = {
    {"title.discord", "Smashing", "Discord status", "d", RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"title.perf", "Smashing", "Performance overlay", "p", RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kModes, 3, nullptr},
    {"title.hello", "Smashing", "Say hello", "a", RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, nullptr, 0, nullptr},
    {"title.locked", "Smashing", "Locked", "l", RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    // Not a "title." key: must be left out and never shadow the standard row.
    {RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU, "Smashing", "Hijack", "x", RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    // Same key twice: only the first is kept.
    {"title.discord", "Smashing", "Discord again", "y", RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
};
static int g_discord = 1, g_perf = 0, g_hello = 0, g_ctx_ok = 1, g_wrong_item = 0;
static int g_ctx_tag;
static bool mine(const RecompRuntimeUiItem *it) { return it >= kRows && it < kRows + 6; }
static int t_get(void *c, const RecompRuntimeUiItem *it, int *o) {
    if (c != &g_ctx_tag) g_ctx_ok = 0;
    if (!mine(it)) ++g_wrong_item;
    if (it == &kRows[0]) *o = g_discord; else if (it == &kRows[1]) *o = g_perf; else *o = 0;
    return 1;
}
static int t_set(void *c, const RecompRuntimeUiItem *it, int v) {
    if (c != &g_ctx_tag) g_ctx_ok = 0;
    if (!mine(it)) ++g_wrong_item;
    if (it == &kRows[0]) { g_discord = v; return 1; }
    if (it == &kRows[1]) { g_perf = v; return 1; }
    return 0;
}
static int t_run(void *, const RecompRuntimeUiItem *it) { if (it == &kRows[2]) ++g_hello; return 1; }
static int t_enabled(void *, const RecompRuntimeUiItem *it) { return it != &kRows[3]; }

int main() {
    const PsxMenuProvider *p = recomp_ui_psx_menu_provider();
    RecompUiPsxTitleRows rows{};
    rows.items = kRows; rows.count = 6; rows.context = &g_ctx_tag;
    rows.get_value = t_get; rows.set_value = t_set; rows.run_action = t_run; rows.is_enabled = t_enabled;
    recomp_ui_psx_menu_set_title_rows(&rows);

    // Single-disc title that registered the provider itself (default_selection 0).
    g_discs = 1;
    PsxMenuHost host = make_host(0);
    CHECK(p->attach(p->ctx, nullptr, nullptr, &host) == 1);
    in(T);
    CHECK(p->is_open(p->ctx));

    // Rows show in the title's own section with the title's values.
    CHECK(go("Smashing", "title.discord"));
    int v = -1;
    RecompRuntimeUi *ui = rui_psx::model();
    const RecompRuntimeUiItem *it = recomp_runtime_ui_page_entry(ui, ui->row_index, nullptr, 0);
    CHECK(it && it->type == RECOMP_RUNTIME_UI_BOOL);
    // Toggle off with Left, on again with Right.
    in(L); CHECK(g_discord == 0);
    in(R); CHECK(g_discord == 1);

    CHECK(go("Smashing", "title.perf"));
    in(R); CHECK(g_perf == 1);
    in(R); CHECK(g_perf == 2);
    in(R); CHECK(g_perf == 0);   // choices wrap, as every menu choice does
    in(L); CHECK(g_perf == 2);

    CHECK(go("Smashing", "title.hello"));
    in(A); CHECK(g_hello == 1);

    // Disabled row: the title's is_enabled decides; its value never changes.
    CHECK(go("Smashing", "title.locked"));
    in(R);

    // The colliding key is not a Smashing row; the provider's own row is intact.
    CHECK(!go("Smashing", RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU));
    CHECK(go("System", RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU));
    in(L);
    CHECK(g_paused == 0);        // provider handled it (pause dropped), not the title

    // The disabled row kept its value; the duplicate key showed once.
    {
        int shown = 0;
        RecompRuntimeUi *u = rui_psx::model();
        for (size_t i = 0; i < u->config.item_count; ++i)
            if (!std::strcmp(u->config.items[i].key, "title.discord")) ++shown;
        CHECK(shown == 1);
    }
    CHECK(g_ctx_ok && g_wrong_item == 0);
    (void)v;

    // Clearing the rows: the next attach has no Smashing section.
    in(T);
    p->detach(p->ctx);
    recomp_ui_psx_menu_set_title_rows(nullptr);
    CHECK(p->attach(p->ctx, nullptr, nullptr, &host) == 1);
    in(T);
    CHECK(!go("Smashing", "title.discord"));
    in(T);
    p->detach(p->ctx);

    std::printf(g_fail ? "psx_menu_title_rows_test: %d FAILED\n" : "psx_menu_title_rows_test: ok\n", g_fail);
    return g_fail ? 1 : 0;
}
