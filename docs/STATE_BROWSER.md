# Save-state browser

`src/recomp_state_browser.h` is the full-screen save-state slot browser every
engine shares: a list of slots with a thumbnail, the save time and an optional
detail line, a header with the open key, footer buttons, and Save / Load /
Back. It was psxrecomp's F7 menu; psxrecomp now uses this component and keeps
the same look.

## Who owns what

| The browser | The engine |
|---|---|
| Selected slot, wrap-around, held-direction repeat, button edges | Where states live, what each slot holds |
| The panel (640x480, opaque ARGB) and its layout | Whether a save or load may be asked for now |
| Calling `request` on Save/Load and closing when it is accepted | Queuing it and running it at its own safe boundary |
| Footer text: unavailable reason, status, key hint line | Pausing the game while the browser is open |
| | Turning keys, pad buttons and its key map into actions; binding F7 |

The browser never captures or restores a state, never reads files and never
pauses anything. It adds no state format.

## Using it

```c
#include "recomp_state_browser.h"

static const RecompStateBrowserHint hints[] = {
    {RECOMP_STATE_BROWSER_GLYPH_DPAD,  NULL, "SLOT", RECOMP_STATE_BROWSER_ACTION_NONE},
    {RECOMP_STATE_BROWSER_GLYPH_KEY,   "A",  "LOAD", RECOMP_STATE_BROWSER_LOAD},
    {RECOMP_STATE_BROWSER_GLYPH_KEY,   "X",  "SAVE", RECOMP_STATE_BROWSER_SAVE},
    {RECOMP_STATE_BROWSER_GLYPH_KEY,   "B",  "BACK", RECOMP_STATE_BROWSER_BACK},
};
RecompStateBrowserConfig c = {0};
c.api_version = RECOMP_STATE_BROWSER_API_VERSION;
c.slot_count = 10;
c.hints = hints; c.hint_count = 4;
c.footer_text = "KEYS: ARROWS SLOT  ENTER LOAD  SHIFT+ENTER SAVE  ESC BACK";
c.callbacks = (RecompStateBrowserCallbacks){ctx, slot_info, NULL, request, closed};
RecompStateBrowser *b = recomp_state_browser_create(&c);
```

- **Open/close:** the engine's binding (default `RECOMP_STATE_BROWSER_DEFAULT_KEY`,
  F7) calls `recomp_state_browser_open`; while open it pauses the game, feeds
  input, and draws. `closed` tells it to resume.
- **Input:** `press(PREV|NEXT|LOAD|SAVE|BACK)` for taps (key events),
  `select_slot(n)` for direct choice (number keys), and
  `poll(held_mask, now_ms)` once per loop with what is held, including
  `RECOMP_STATE_BROWSER_HELD_TOGGLE` for the open binding. A tap of PREV/NEXT
  is applied by the next `poll`.
- **Draw:** `recomp_state_browser_image()` gives the 640x480 panel for a host
  that scales its own overlays; `recomp_state_browser_render_argb8888()` draws
  it, aspect-kept, into a host frame (same pixel convention as
  `recomp_runtime_ui_render_argb8888`).
- **Metadata:** `slot_info` and `read_thumbnail` run while drawing, on the
  drawing thread, for every slot when the browser opens and after
  `recomp_state_browser_invalidate()` (call it when a save finishes or the set
  of slots changes). Thumbnails are `thumb_width` x `thumb_height` pixels,
  0xAARRGGBB, written into a buffer the browser owns for the duration of the
  call.
- **Requests:** `request(slot, op)` validates and queues; return 1 and the
  browser closes (`closed(REQUESTED)`), 0 and it stays open. Report refusals
  and late results with `set_status` (or the engine's own notices).
- **Threads:** one thread at a time. Input, open/close and `request` run on
  the caller's thread; metadata callbacks on the drawing caller's thread.

## Building it

`recomp_target_launcher_ui()` already compiles it into the launcher target. A
target without the launcher calls:

```cmake
include(${RECOMP_UI_ROOT}/cmake/recomp_state_browser.cmake)
recomp_target_state_browser(<target>)
```

Test: `recomp-state-browser`.

## Not provided

Deleting or renaming slots, rewind, a key-binding store (engines bind F7 in
their own key maps; recomp-ui's launcher Hotkeys table, `[KeyMap]
SaveStateMenu`, uses the same default constant), and any state storage.
