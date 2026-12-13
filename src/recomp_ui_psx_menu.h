/* recomp_ui_psx_menu.h -- recomp-ui as a psxrecomp in-game menu provider.
 *
 * psxrecomp owns the provider contract (runtime/include/psx_menu_host.h):
 * the runtime keeps every policy (pause, live settings, mod changes,
 * disc/tray, netplay session start and exit) and offers it to any provider
 * through PsxMenuHost. recomp-ui implements PsxMenuProvider with its shared
 * runtime-UI model (recomp_runtime_ui.h) and ImGui presentation:
 *
 *   - Display: fullscreen; Graphics: render thread (restart-only: applied
 *     by a quick relaunch when the menu closes); System: pause in menu,
 *     resume, return to launcher, quit. (Texture, FMV and linear filtering
 *     are psxrecomp's Image Filtering mod now, not menu rows.)
 *     Disc: selected disc and Insert disc and resume (multi-disc titles,
 *     through the runtime's tray policy).
 *   - Title rows: a title may add its own rows after these
 *     (recomp_ui_psx_menu_set_title_rows, below).
 *   - Opens with F10 or Ctrl+L, or Select + L3 on a controller; arrows,
 *     Enter/Space, Esc/Backspace, D-pad, Cross/Circle navigate.
 *
 * psxrecomp uses this provider when the title registers none (recomp-ui is
 * the default). Chosen that way (PsxMenuHost.default_selection) it keeps the
 * title's default presentation: it attaches only for multi-disc titles,
 * which is where recomp-ui's game menu appears today.
 *
 * Built only inside a psxrecomp title build (the runtime's include path has
 * psx_menu_host.h); declared here so the runtime can find it with
 * __has_include. */
#ifndef RECOMP_UI_PSX_MENU_H
#define RECOMP_UI_PSX_MENU_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct PsxMenuProvider;
struct RecompRuntimeUiItem;
const struct PsxMenuProvider *recomp_ui_psx_menu_provider(void);

/* For hosts and tests without SDL events: one RecompRuntimeUiInput press
 * (RECOMP_RUNTIME_UI_INPUT_TOGGLE opens/closes). Main thread. */
void recomp_ui_psx_menu_input(int recomp_runtime_ui_input);

/* Title rows: a title's own rows in the game menu, after the provider's.
 * The title owns their values and any persistence: get/set/run/enabled are
 * called with the title's own item (a pointer into `items`), from the main
 * thread or the GL thread, so they must be thread-safe (atomics are enough).
 * set_value returns non-zero when it accepted the value; run_action returns
 * non-zero for the generic "Done" status. is_enabled may be NULL (always on).
 *
 * Register before the game window opens -- the provider reads the table when
 * it attaches -- for example from a static initializer in the title's code.
 * The table and every string it points to must outlive the session; NULL
 * clears. Keys must start with "title." ("title.discord"), so a title row
 * can never shadow a provider or standard row; other keys, repeated keys and
 * rows past RECOMP_UI_PSX_MENU_MAX_TITLE_ROWS are left out. The section may
 * be the title's own or an existing one. */
#define RECOMP_UI_PSX_MENU_HAS_TITLE_ROWS 1
#define RECOMP_UI_PSX_MENU_MAX_TITLE_ROWS 16
typedef struct RecompUiPsxTitleRows {
    const struct RecompRuntimeUiItem *items;
    size_t count;
    void *context;
    int (*get_value)(void *context, const struct RecompRuntimeUiItem *item, int *value_out);
    int (*set_value)(void *context, const struct RecompRuntimeUiItem *item, int value);
    int (*run_action)(void *context, const struct RecompRuntimeUiItem *item);
    int (*is_enabled)(void *context, const struct RecompRuntimeUiItem *item);
    /* Optional title HUD, drawn with the provider's Dear ImGui context on the
     * GL thread (RECOMP_UI_PSX_MENU_HAS_TITLE_HUD). hud_setup runs once per
     * context, before its font atlas is built (imgui_font_atlas is an
     * ImFontAtlas*): add the default font first so the menu keeps it, then
     * any of the title's own. While hud_active returns non-zero, hud_draw
     * runs every presented frame inside the provider's ImGui frame, before
     * (under) the menu, with the drawable size. ImGui calls only -- no
     * NewFrame/Render -- and never call back into the provider from them.
     * The overlay layer is left out of screenshots. Any may be NULL. */
    void (*hud_setup)(void *context, void *imgui_font_atlas);
    int (*hud_active)(void *context);
    void (*hud_draw)(void *context, int width, int height);
} RecompUiPsxTitleRows;
#define RECOMP_UI_PSX_MENU_HAS_TITLE_HUD 1
void recomp_ui_psx_menu_set_title_rows(const RecompUiPsxTitleRows *rows);

#ifdef __cplusplus
}
#endif
#endif
