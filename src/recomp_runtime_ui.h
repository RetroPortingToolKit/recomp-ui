#ifndef RECOMP_RUNTIME_UI_H
#define RECOMP_RUNTIME_UI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Feature probe for hosts pinned to a submodule that may predate TEXT items.
 * A host calling recomp_runtime_ui_wants_text_input() unconditionally would
 * fail to link against an older pin, so guard on this:
 *
 *     #if defined(RECOMP_RUNTIME_UI_HAS_TEXT)
 *         if (recomp_runtime_ui_wants_text_input(ui)) return true;
 *     #endif
 */
#define RECOMP_RUNTIME_UI_HAS_TEXT 1
#define RECOMP_RUNTIME_UI_HAS_PRESENTATION_FLAGS 1
#define RECOMP_RUNTIME_UI_HAS_BACKDROP 1
#define RECOMP_RUNTIME_UI_HAS_STATUS 1
#define RECOMP_RUNTIME_UI_HAS_TOAST 1
#define RECOMP_RUNTIME_UI_HAS_CONFIRM 1
#define RECOMP_RUNTIME_UI_HAS_VIEW 1
#define RECOMP_RUNTIME_UI_HAS_POINTER 1
#define RECOMP_RUNTIME_UI_HAS_INFO 1

typedef struct RecompRuntimeUi RecompRuntimeUi;

typedef enum RecompRuntimeUiItemType {
    RECOMP_RUNTIME_UI_BOOL,
    RECOMP_RUNTIME_UI_INT,
    RECOMP_RUNTIME_UI_CHOICE,
    RECOMP_RUNTIME_UI_ACTION,
    /*
     * Free-form string, edited in place. Uses get_text/set_text instead of
     * get_value/set_value. Some settings simply are not a number or a choice --
     * a postal code, a player name, a server address -- and stepping such a
     * value with -/+ is unusable once its range is more than a few dozen wide.
     *
     * While one of these is being edited the host must stop treating arrows /
     * Return / Escape as menu navigation; see
     * recomp_runtime_ui_wants_text_input().
     */
    RECOMP_RUNTIME_UI_TEXT,
    /*
     * Read-only row: a label and an optional value read through get_text (a
     * version, a licence line, why something is unavailable). It takes the
     * selection, so its description shows, but accept, left/right and the
     * pointer do nothing, and set_text is never called for it.
     */
    RECOMP_RUNTIME_UI_INFO,
} RecompRuntimeUiItemType;

typedef enum RecompRuntimeUiInput {
    RECOMP_RUNTIME_UI_INPUT_TOGGLE,
    RECOMP_RUNTIME_UI_INPUT_BACK,
    RECOMP_RUNTIME_UI_INPUT_UP,
    RECOMP_RUNTIME_UI_INPUT_DOWN,
    RECOMP_RUNTIME_UI_INPUT_LEFT,
    RECOMP_RUNTIME_UI_INPUT_RIGHT,
    RECOMP_RUNTIME_UI_INPUT_ACCEPT,
} RecompRuntimeUiInput;

typedef enum RecompRuntimeUiViewMode {
    RECOMP_RUNTIME_UI_VIEW_NATIVE = 0,
    RECOMP_RUNTIME_UI_VIEW_FIXED_16_9 = 1,
    RECOMP_RUNTIME_UI_VIEW_ADAPTIVE = 2,
} RecompRuntimeUiViewMode;

enum {
    RECOMP_RUNTIME_UI_VIEW_MODE_NATIVE = 1u << RECOMP_RUNTIME_UI_VIEW_NATIVE,
    RECOMP_RUNTIME_UI_VIEW_MODE_FIXED_16_9 = 1u << RECOMP_RUNTIME_UI_VIEW_FIXED_16_9,
    RECOMP_RUNTIME_UI_VIEW_MODE_ADAPTIVE = 1u << RECOMP_RUNTIME_UI_VIEW_ADAPTIVE,
};

/* Stable semantic keys used by the standard settings builder and host hooks. */
#define RECOMP_RUNTIME_UI_KEY_FULLSCREEN       "display.fullscreen"
#define RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE     "display.window_scale"
#define RECOMP_RUNTIME_UI_KEY_VIEW_MODE        "display.view_mode"
#define RECOMP_RUNTIME_UI_KEY_WIDESCREEN_HUD   "display.widescreen_hud"
#define RECOMP_RUNTIME_UI_KEY_MENU_DIM         "display.menu_dim"
#define RECOMP_RUNTIME_UI_KEY_MENU_OPACITY     "display.menu_opacity"
#define RECOMP_RUNTIME_UI_KEY_INTEGER_SCALE    "graphics.integer_scale"
#define RECOMP_RUNTIME_UI_KEY_LINEAR_FILTER    "graphics.linear_filter"
#define RECOMP_RUNTIME_UI_KEY_TEXTURE_FILTER   "graphics.texture_filter"
#define RECOMP_RUNTIME_UI_KEY_FMV_FILTER       "graphics.fmv_filter"
#define RECOMP_RUNTIME_UI_KEY_RESOLUTION_SCALE "graphics.resolution_scale"
#define RECOMP_RUNTIME_UI_KEY_COLOR_CORRECTION "graphics.color_correction"
#define RECOMP_RUNTIME_UI_KEY_LCD_GHOSTING     "graphics.lcd_ghosting"
#define RECOMP_RUNTIME_UI_KEY_AUDIO            "audio.enabled"
#define RECOMP_RUNTIME_UI_KEY_VOLUME           "audio.volume"
#define RECOMP_RUNTIME_UI_KEY_GYRO_SENSITIVITY "input.gyro_sensitivity"
#define RECOMP_RUNTIME_UI_KEY_RESUME            "system.resume"
#define RECOMP_RUNTIME_UI_KEY_STATE_SLOT        "system.state_slot"
#define RECOMP_RUNTIME_UI_KEY_SAVE_STATE        "system.save_state"
#define RECOMP_RUNTIME_UI_KEY_LOAD_STATE        "system.load_state"
#define RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU     "system.pause_in_menu"
#define RECOMP_RUNTIME_UI_KEY_RESET             "system.reset"
#define RECOMP_RUNTIME_UI_KEY_RETURN_TO_LAUNCHER "system.return_to_launcher"
#define RECOMP_RUNTIME_UI_KEY_QUIT              "system.quit"

/* RecompRuntimeUiItem.flags */
enum {
    /* An ACTION that runs in place (resume, save, quit) rather than opening a
     * page: it shows no ">" value. */
    RECOMP_RUNTIME_UI_ITEM_NO_CHEVRON = 1u << 0,
};

typedef struct RecompRuntimeUiItem {
    const char *key;
    const char *section;
    const char *label;
    const char *description;
    RecompRuntimeUiItemType type;
    int minimum;
    int maximum;
    int step;
    const char *const *choices;
    size_t choice_count;
    /* Optional stable values for sparse choices. NULL means minimum + index. */
    const int *choice_values;
    /* RECOMP_RUNTIME_UI_ITEM_* bits; zero keeps the default look. */
    unsigned flags;
} RecompRuntimeUiItem;

typedef struct RecompRuntimeUiCallbacks {
    void *context;
    int (*get_value)(void *context, const RecompRuntimeUiItem *item,
                     int *value_out);
    int (*set_value)(void *context, const RecompRuntimeUiItem *item,
                     int value);
    int (*run_action)(void *context, const RecompRuntimeUiItem *item);
    int (*is_enabled)(void *context, const RecompRuntimeUiItem *item);
    void (*save)(void *context);
    void (*visibility_changed)(void *context, int open);
    /*
     * RECOMP_RUNTIME_UI_TEXT items (get_text also for
     * RECOMP_RUNTIME_UI_INFO). get_text fills buf with a
     * NUL-terminated value and returns non-zero; set_text commits an edited
     * value and returns non-zero if it was accepted (a rejected value leaves
     * the row showing whatever get_text reports).
     */
    int (*get_text)(void *context, const RecompRuntimeUiItem *item, char *buf,
                    size_t buf_size);
    int (*set_text)(void *context, const RecompRuntimeUiItem *item,
                    const char *value);
    /*
     * Optional footer help for the focused row in the software presentation
     * (not its touch layout, whose footer is buttons), for a host whose keys
     * do something other than the built-in text says.
     * item is the row's item, or NULL on a folder or section row; path is the
     * open page for an item row, or the row's own path ("Home/Credits") for a
     * folder or section row, always in full (a path longer than 511 bytes
     * is not passed, and the built-in text stays). Return NULL to keep the
     * built-in text. The string is drawn at once and not kept.
     */
    const char *(*footer_hint)(void *context, const RecompRuntimeUiItem *item,
                               const char *path);
} RecompRuntimeUiCallbacks;

typedef struct RecompRuntimeUiConfig {
    const char *title;
    const char *subtitle;
    const RecompRuntimeUiItem *items;
    size_t item_count;
    RecompRuntimeUiCallbacks callbacks;

    /*
     * Uses the same built-in theme vocabulary as the launcher ("snes",
     * "n64", "gba", "genesis", ...). NULL selects the neutral default.
     * Presentation backends consume this value; game logic never needs to.
     */
    const char *theme;

    /* Optional platform/input vocabulary for the footer. */
    const char *accept_label;
    const char *back_label;

    /*
     * Opt-in presentation policy. The default remains the desktop/TV layout;
     * hosts running on a physically small, high-density touch display can
     * request larger hit targets and a near-full-screen surface without
     * coupling the shared UI to a particular operating system.
     */
    uint32_t presentation_flags;

    /*
     * Opt-in navigation policy (RECOMP_RUNTIME_UI_NAVIGATION_*). Zero keeps
     * the default, where every row can take the selection.
     */
    uint32_t navigation_flags;
} RecompRuntimeUiConfig;

enum {
    RECOMP_RUNTIME_UI_PRESENTATION_TOUCH_FRIENDLY = UINT32_C(1) << 0,
};

enum {
    /*
     * Up/Down pass over item rows whose is_enabled callback reports 0, and
     * entering a page selects its first enabled row, so a disabled setting is
     * shown but never highlighted. Section and folder rows stay selectable.
     */
    RECOMP_RUNTIME_UI_NAVIGATION_SKIP_DISABLED = UINT32_C(1) << 0,
};

typedef uint64_t RecompRuntimeUiStandardFeatures;
enum {
    RECOMP_RUNTIME_UI_STANDARD_FULLSCREEN       = UINT64_C(1) << 0,
    RECOMP_RUNTIME_UI_STANDARD_WINDOW_SCALE     = UINT64_C(1) << 1,
    RECOMP_RUNTIME_UI_STANDARD_VIEW_MODE        = UINT64_C(1) << 2,
    RECOMP_RUNTIME_UI_STANDARD_WIDESCREEN_HUD   = UINT64_C(1) << 3,
    RECOMP_RUNTIME_UI_STANDARD_INTEGER_SCALE    = UINT64_C(1) << 4,
    RECOMP_RUNTIME_UI_STANDARD_LINEAR_FILTER    = UINT64_C(1) << 5,
    RECOMP_RUNTIME_UI_STANDARD_TEXTURE_FILTER   = UINT64_C(1) << 6,
    RECOMP_RUNTIME_UI_STANDARD_RESOLUTION_SCALE = UINT64_C(1) << 7,
    RECOMP_RUNTIME_UI_STANDARD_COLOR_CORRECTION = UINT64_C(1) << 8,
    RECOMP_RUNTIME_UI_STANDARD_LCD_GHOSTING     = UINT64_C(1) << 9,
    RECOMP_RUNTIME_UI_STANDARD_AUDIO            = UINT64_C(1) << 10,
    RECOMP_RUNTIME_UI_STANDARD_VOLUME           = UINT64_C(1) << 11,
    RECOMP_RUNTIME_UI_STANDARD_RESUME            = UINT64_C(1) << 12,
    RECOMP_RUNTIME_UI_STANDARD_SAVE_STATE        = UINT64_C(1) << 13,
    RECOMP_RUNTIME_UI_STANDARD_LOAD_STATE        = UINT64_C(1) << 14,
    RECOMP_RUNTIME_UI_STANDARD_RESET             = UINT64_C(1) << 15,
    RECOMP_RUNTIME_UI_STANDARD_FMV_FILTER        = UINT64_C(1) << 16,
    /*
     * Leaving the game. The model asks for a second press (see
     * recomp_runtime_ui_confirm) before it calls run_action, so the host's
     * run_action only has to leave.
     */
    RECOMP_RUNTIME_UI_STANDARD_RETURN_TO_LAUNCHER = UINT64_C(1) << 17,
    RECOMP_RUNTIME_UI_STANDARD_QUIT              = UINT64_C(1) << 18,
    /*
     * Two Display rows, MENU_DIM and MENU_OPACITY, both percents (0-100 in
     * steps of 10). The host stores and persists them like any setting and
     * hands them to recomp_runtime_ui_set_backdrop(ui, dim / 100.0f,
     * opacity / 100.0f); RECOMP_RUNTIME_UI_DEFAULT_DIM_PERCENT and 100 are
     * the menu's own look.
     */
    RECOMP_RUNTIME_UI_STANDARD_MENU_BACKDROP     = UINT64_C(1) << 19,
    /* Whether an open menu holds the game. The menu never pauses anything
     * itself; this is the host's policy, offered to the player. */
    RECOMP_RUNTIME_UI_STANDARD_PAUSE_IN_MENU     = UINT64_C(1) << 20,
    /* The slot Save state / Load state use, 1 to state_slot_count. */
    RECOMP_RUNTIME_UI_STANDARD_STATE_SLOT        = UINT64_C(1) << 21,
};

typedef struct RecompRuntimeUiStandardConfig {
    RecompRuntimeUiConfig menu;
    RecompRuntimeUiStandardFeatures features;
    unsigned view_modes;
    const char *native_view_label;   /* default: Native */
    const char *fixed_view_label;    /* default: 16:9 fixed */
    const char *adaptive_view_label; /* default: Adaptive */
    int window_scale_max;            /* default: 8 */
    int resolution_scale_max;        /* default: 8 */
    const RecompRuntimeUiItem *extra_items;
    size_t extra_item_count;
    int state_slot_count;            /* default: 10 */
    int volume_max_percent;          /* default: 100 */
} RecompRuntimeUiStandardConfig;
#define RECOMP_RUNTIME_UI_HAS_VOLUME_MAX 1

/*
 * Creates a host-owned in-game menu. The descriptor and all strings referenced
 * by it must outlive the returned object. The menu does not own or advance the
 * game: the host decides whether an open menu pauses simulation.
 */
RecompRuntimeUi *recomp_runtime_ui_create(const RecompRuntimeUiConfig *config);
/* Builds the common cross-ecosystem settings surface, then appends extras. */
RecompRuntimeUi *recomp_runtime_ui_create_standard(
    const RecompRuntimeUiStandardConfig *config);
void recomp_runtime_ui_destroy(RecompRuntimeUi *ui);

int recomp_runtime_ui_is_open(const RecompRuntimeUi *ui);
void recomp_runtime_ui_open(RecompRuntimeUi *ui);
void recomp_runtime_ui_close(RecompRuntimeUi *ui);

/* Returns non-zero when the input belongs to the menu. */
int recomp_runtime_ui_handle_input(RecompRuntimeUi *ui,
                                   RecompRuntimeUiInput input,
                                   int pressed, int repeat);

/* Software ARGB presentation, in the same pixel coordinates as render_argb8888.
 * pressed: 1 begins a pointer press, 0 releases it, -1 cancels it. An action
 * runs only when press and release hit the same visible control. The host owns
 * the primary pointer and must suppress duplicate synthetic mouse events.
 * All pointer events belong to an open menu, including those outside it. */
int recomp_runtime_ui_handle_pointer(RecompRuntimeUi *ui, int width, int height,
                                     int x, int y, int pressed);

/*
 * Non-zero while a RECOMP_RUNTIME_UI_TEXT row has keyboard focus. The host must
 * then stop mapping arrows / Return / Escape to menu navigation and let its
 * ImGui backend consume them, or typing would move the selection instead of
 * entering characters. The keys should still be withheld from the game.
 */
int recomp_runtime_ui_wants_text_input(const RecompRuntimeUi *ui);

/*
 * How the open menu covers the game, so a player can see a picture setting's
 * effect through it: `dim` is how dark the game behind the menu gets, 0 (not
 * at all) to 1 (black), RECOMP_RUNTIME_UI_DEFAULT_DIM by default; `opacity`
 * scales the panel's own background, 0 (text and controls only) to 1 (the
 * default).
 */
#define RECOMP_RUNTIME_UI_DEFAULT_DIM (150.0f / 255.0f)
/* The step of RECOMP_RUNTIME_UI_STANDARD_MENU_BACKDROP's dimming row nearest
 * RECOMP_RUNTIME_UI_DEFAULT_DIM. */
#define RECOMP_RUNTIME_UI_DEFAULT_DIM_PERCENT 60
void recomp_runtime_ui_set_backdrop(RecompRuntimeUi *ui, float dim, float opacity);

/*
 * Shows `text` in the footer's status slot for about three seconds, as the
 * menu does for "Saved" -- e.g. "Press again to quit" from a run_action that
 * wants a second press (return 0 from it, or "Done" replaces the text).
 */
void recomp_runtime_ui_set_status(RecompRuntimeUi *ui, const char *text);

/*
 * A second press for an action that is hard to undo -- restart, quit, return
 * to the launcher. Call it from run_action and return 0 while it does:
 *
 *     if (!recomp_runtime_ui_confirm(ui, item, "Press again to quit"))
 *         return 0;
 *
 * The first press shows `prompt` in the footer (NULL: "Press again to
 * confirm") and returns 0; pressing the same row again while that prompt is
 * still up returns 1. The prompt lasts as long as any status (about three
 * seconds; the model keeps no clock of its own), and any other status or
 * closing the menu withdraws it. A held button cannot confirm: the menu does
 * not run actions on repeat.
 */
int recomp_runtime_ui_confirm(RecompRuntimeUi *ui,
                              const RecompRuntimeUiItem *item,
                              const char *prompt);

/*
 * A toast: a small notice over the game that shows whether or not the menu is
 * open -- the answer to a host shortcut, e.g. what a drive holds after the
 * player pressed its button. `title` is one line; `body` may hold several,
 * separated by '\n' (either may be NULL). Both are copied. The host owns the
 * toast's life: it sets it, updates it, and clears it with
 * recomp_runtime_ui_set_toast(ui, NULL, NULL); the model keeps no clock of its
 * own, so the host decides how long a notice stays and what a press means
 * while one is up. Both presentations draw it (render_imgui near the top of
 * the display, render_argb8888 in the frame's top rows).
 *
 * Like the menu, a toast is presentation only: draw it after the game's
 * picture is captured for anything that must be the game alone.
 */
void recomp_runtime_ui_set_toast(RecompRuntimeUi *ui, const char *title, const char *body);
int  recomp_runtime_ui_toast_visible(const RecompRuntimeUi *ui);

/*
 * Opens the menu inside `section`, so a one-page menu skips the section list.
 * Back at that page's root climbs to the section list as usual. Returns 0, and
 * changes nothing, when no section has that name.
 */
int recomp_runtime_ui_open_section(RecompRuntimeUi *ui, const char *section);

/*
 * Read-only view of the open page, for a host that draws the menu in its own
 * style (a panel built into a game's own screens, a different UI toolkit)
 * while the model keeps navigation, enabled state and persistence. The rows
 * are the ones the built-in presentations list: the section names until a
 * section is entered, then the page's items and folder rows.
 */
typedef struct RecompRuntimeUiRowView {
    const RecompRuntimeUiItem *item; /* NULL for a section or folder row */
    char label[96];   /* the item's label, or the section/folder name */
    /* The value as the built-in presentations format it ("On", a choice
     * label, a number, ">" for an action, "" for an action with
     * RECOMP_RUNTIME_UI_ITEM_NO_CHEVRON, the get_text value for an info row);
     * "" for a section or folder row. */
    char value[96];
    int enabled;
} RecompRuntimeUiRowView;

size_t recomp_runtime_ui_view_row_count(const RecompRuntimeUi *ui);
size_t recomp_runtime_ui_view_selected_row(const RecompRuntimeUi *ui);
/* Fills *out for `row`; returns 0 for a row past the end. */
int recomp_runtime_ui_view_row(RecompRuntimeUi *ui, size_t row,
                               RecompRuntimeUiRowView *out);

/*
 * Composites the menu over a little-endian SDL_PIXELFORMAT_ARGB8888/BGRA frame.
 * The frame remains owned by the host and may be presented by SDL, OpenGL, or
 * another backend after this call. No renderer/context dependency is required.
 */
void recomp_runtime_ui_render_argb8888(RecompRuntimeUi *ui, void *pixels,
                                       int width, int height, int pitch_bytes);

/*
 * Draws the menu into the caller's active Dear ImGui frame. This is the
 * preferred presentation for GPU-backed and high-resolution hosts (including
 * RT64). It does not create an ImGui context, begin/end a frame, or submit draw
 * data; the host keeps ownership of those renderer-specific operations.
 *
 * The symbol is available when recomp-ui's ImGui backend is compiled. Keeping
 * ImGui types out of this C ABI lets C games and hosts with a different ImGui
 * version consume the same runtime model.
 */
void recomp_runtime_ui_render_imgui(RecompRuntimeUi *ui);

#ifdef __cplusplus
}
#endif

#endif
