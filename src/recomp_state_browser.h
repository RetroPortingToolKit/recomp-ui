#ifndef RECOMP_STATE_BROWSER_H
#define RECOMP_STATE_BROWSER_H

/*
 * The shared save-state browser: a full-screen slot list with thumbnails,
 * times, navigation, status and Save/Load, extracted from psxrecomp's F7 menu.
 *
 * The browser draws and navigates. The engine owns everything else: where
 * states are stored, what a slot holds, whether a save or load may be asked
 * for now, and the safe point at which it actually runs. The browser never
 * captures or applies a state; it asks the engine through `request`.
 *
 * Pure C, no window, input or GPU dependency. Not internally synchronized:
 * call it from one thread at a time (see "Threads" below).
 *
 * Docs: docs/STATE_BROWSER.md.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RECOMP_STATE_BROWSER_API_VERSION 1

/* The browser's default open/close key. The engine binds it in its own key
 * map (the browser reads no keys itself). */
#define RECOMP_STATE_BROWSER_DEFAULT_KEY "F7"

/* The panel recomp_state_browser_image() returns. */
#define RECOMP_STATE_BROWSER_PANEL_W 640
#define RECOMP_STATE_BROWSER_PANEL_H 480

/* A held direction steps again after this long (poll's now_ms clock). */
#define RECOMP_STATE_BROWSER_REPEAT_MS 160

#define RECOMP_STATE_BROWSER_MAX_SLOTS 99
#define RECOMP_STATE_BROWSER_MAX_HINTS 6

typedef struct RecompStateBrowser RecompStateBrowser;

typedef enum RecompStateBrowserAction {
    RECOMP_STATE_BROWSER_PREV = 0,  /* previous slot (wraps) */
    RECOMP_STATE_BROWSER_NEXT = 1,  /* next slot (wraps) */
    RECOMP_STATE_BROWSER_LOAD = 2,
    RECOMP_STATE_BROWSER_SAVE = 3,
    RECOMP_STATE_BROWSER_BACK = 4,  /* close without acting */
    RECOMP_STATE_BROWSER_ACTION_NONE = -1
} RecompStateBrowserAction;

/* Bits of poll()'s held_mask. */
enum {
    RECOMP_STATE_BROWSER_HELD_PREV = 1u << RECOMP_STATE_BROWSER_PREV,
    RECOMP_STATE_BROWSER_HELD_NEXT = 1u << RECOMP_STATE_BROWSER_NEXT,
    RECOMP_STATE_BROWSER_HELD_LOAD = 1u << RECOMP_STATE_BROWSER_LOAD,
    RECOMP_STATE_BROWSER_HELD_SAVE = 1u << RECOMP_STATE_BROWSER_SAVE,
    RECOMP_STATE_BROWSER_HELD_BACK = 1u << RECOMP_STATE_BROWSER_BACK,
    /* The engine's own open/close binding (for example the F7 key or a pad
     * chord). Held when the browser opens, it is ignored until released;
     * pressed again after that, it closes the browser like BACK. */
    RECOMP_STATE_BROWSER_HELD_TOGGLE = 1u << 5
};

typedef enum RecompStateBrowserOp {
    RECOMP_STATE_BROWSER_OP_LOAD = 0,
    RECOMP_STATE_BROWSER_OP_SAVE = 1
} RecompStateBrowserOp;

typedef enum RecompStateBrowserCloseReason {
    RECOMP_STATE_BROWSER_CLOSED_BACK = 0,      /* BACK, or the toggle pressed again */
    RECOMP_STATE_BROWSER_CLOSED_REQUESTED = 1, /* request() accepted a save/load */
    RECOMP_STATE_BROWSER_CLOSED_HOST = 2       /* recomp_state_browser_close() */
} RecompStateBrowserCloseReason;

/* Footer button pictures. CROSS/SQUARE/CIRCLE are the PlayStation face
 * buttons; KEY draws `key` (one or two characters) in a key cap. */
typedef enum RecompStateBrowserGlyph {
    RECOMP_STATE_BROWSER_GLYPH_DPAD = 0,
    RECOMP_STATE_BROWSER_GLYPH_CROSS = 1,
    RECOMP_STATE_BROWSER_GLYPH_SQUARE = 2,
    RECOMP_STATE_BROWSER_GLYPH_CIRCLE = 3,
    RECOMP_STATE_BROWSER_GLYPH_KEY = 4
} RecompStateBrowserGlyph;

typedef struct RecompStateBrowserHint {
    RecompStateBrowserGlyph glyph;
    const char *key;     /* GLYPH_KEY only */
    const char *label;   /* e.g. "LOAD" */
    /* LOAD or SAVE greys this hint while set_unavailable() holds a reason;
     * ACTION_NONE (or any other) never greys. */
    RecompStateBrowserAction action;
} RecompStateBrowserHint;

/* What the engine reports about one slot; zeroed before each call. */
typedef struct RecompStateBrowserSlotInfo {
    int occupied;            /* 1: the slot holds a state */
    int64_t saved_unix;      /* when it was saved, seconds since 1970 UTC;
                                0 = unknown. Shown in local time. */
    char label[32];          /* "" = "SLOT 01" style */
    char detail[48];         /* optional second line, e.g. "DISC 2" */
} RecompStateBrowserSlotInfo;

typedef struct RecompStateBrowserCallbacks {
    void *context;
    /* Required. Fill *out for slot (0-based). Return 0 if the slot cannot be
     * described (shown as empty). Called while drawing, on the thread that
     * calls recomp_state_browser_image()/render_argb8888(), for every slot when
     * the browser opens or after recomp_state_browser_invalidate(). Must not
     * restore, capture or change any state. */
    int (*slot_info)(void *context, int slot, RecompStateBrowserSlotInfo *out);
    /* Optional (NULL: no pictures). Write exactly w*h pixels, row stride w,
     * format 0xAARRGGBB in native byte order (alpha ignored, drawn opaque),
     * w/h = config thumb_width/thumb_height. The buffer belongs to the browser
     * and is valid only during the call. Return 1 if a picture was written.
     * Same thread and timing as slot_info. */
    int (*read_thumbnail)(void *context, int slot, uint32_t *argb, int w, int h);
    /* Required. The player chose Save or Load on slot (0-based). Validate now
     * and queue the operation for the engine's own safe boundary (never run a
     * load from here). Return 1 when accepted: the browser then closes and
     * calls closed(REQUESTED); the engine resumes the game and the operation
     * runs at that boundary. Return 0 when refused: the browser stays open; the
     * engine reports why (set_status, a toast, an OSD line). Called on the
     * thread that calls recomp_state_browser_press()/poll(). */
    int (*request)(void *context, int slot, RecompStateBrowserOp op);
    /* Optional. The browser has just closed. Same thread as the call that
     * closed it. The engine drops its pause here. */
    void (*closed)(void *context, RecompStateBrowserCloseReason reason);
} RecompStateBrowserCallbacks;

typedef struct RecompStateBrowserConfig {
    int api_version;               /* RECOMP_STATE_BROWSER_API_VERSION */
    int slot_count;                /* 1..RECOMP_STATE_BROWSER_MAX_SLOTS */
    int thumb_width, thumb_height; /* read_thumbnail's size; 0 with no pictures */
    const char *title;             /* NULL: "SAVE STATES" */
    /* Footer buttons, left to right in fixed columns (at most MAX_HINTS). */
    const RecompStateBrowserHint *hints;
    size_t hint_count;
    /* The footer's text line (for example the keyboard keys); NULL: none.
     * Replaced by set_status() text, and by set_unavailable()'s reason. */
    const char *footer_text;
    RecompStateBrowserCallbacks callbacks;
} RecompStateBrowserConfig;

/* Copies the config, hints and strings. NULL on a bad config (version, slot
 * count, missing required callback, thumbnail size without read_thumbnail) or
 * out of memory. Starts closed on slot 0. */
RecompStateBrowser *recomp_state_browser_create(const RecompStateBrowserConfig *config);
void recomp_state_browser_destroy(RecompStateBrowser *browser);

/* Opening re-reads every slot at the next draw. The selected slot is kept
 * from the last time. */
void recomp_state_browser_open(RecompStateBrowser *browser);
/* Closes it (closed(HOST)); nothing when already closed. */
void recomp_state_browser_close(RecompStateBrowser *browser);
int  recomp_state_browser_is_open(const RecompStateBrowser *browser);
int  recomp_state_browser_selected_slot(const RecompStateBrowser *browser);

/*
 * Input. press() is one tap of an action: LOAD/SAVE/BACK act at once; a PREV/
 * NEXT tap is applied by the next poll(), so a key tap and the same key held
 * cannot step twice. poll() is called once per host iteration while open with
 * the actions (and the toggle) currently held, and the host's millisecond
 * clock: LOAD/SAVE/BACK/toggle act on press edges; a held direction steps at
 * once, then every RECOMP_STATE_BROWSER_REPEAT_MS. Ignored while closed.
 * Return 1 when the input did something.
 */
int  recomp_state_browser_press(RecompStateBrowser *browser, RecompStateBrowserAction action);
int  recomp_state_browser_select_slot(RecompStateBrowser *browser, int slot);
void recomp_state_browser_poll(RecompStateBrowser *browser, unsigned held_mask, uint32_t now_ms);

/* A visible restriction (netplay guest, a title or mode without states):
 * Load/Save hints are greyed and `reason` replaces the footer text. NULL or ""
 * clears it. Presentation only: request() is still called and decides. */
void recomp_state_browser_set_unavailable(RecompStateBrowser *browser, const char *reason);
const char *recomp_state_browser_unavailable(const RecompStateBrowser *browser); /* NULL if none */
/* Footer text from the engine (for example a refusal or a result that arrives
 * later). NULL or "" clears it. Kept until changed. */
void recomp_state_browser_set_status(RecompStateBrowser *browser, const char *text);
/* The header's "<label> MENU" (the engine's current binding); NULL or "":
 * RECOMP_STATE_BROWSER_DEFAULT_KEY. */
void recomp_state_browser_set_open_key_label(RecompStateBrowser *browser, const char *label);
/* Slots changed (a save finished, the disc changed): re-read at the next draw. */
void recomp_state_browser_invalidate(RecompStateBrowser *browser);

/*
 * The panel, RECOMP_STATE_BROWSER_PANEL_W x _H, opaque 0xAARRGGBB, row stride
 * = width. NULL (and 0 sizes) while closed. Owned by the browser; valid until
 * the next call on this browser. Redraws only what changed.
 */
const uint32_t *recomp_state_browser_image(RecompStateBrowser *browser, int *width, int *height);
/*
 * Draws the open panel over a host frame: little-endian SDL_PIXELFORMAT_ARGB8888
 * (uint32 0xAARRGGBB), the same convention as
 * recomp_runtime_ui_render_argb8888. The panel is scaled to fit with its 4:3
 * shape kept and centred; the rest of the frame takes its background. Nothing
 * while closed.
 */
void recomp_state_browser_render_argb8888(RecompStateBrowser *browser, void *pixels,
                                          int width, int height, int pitch_bytes);

#ifdef __cplusplus
}
#endif

#endif
