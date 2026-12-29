// launcher_debug.h — scriptable UI automation + screenshot capture.
//
// Lets an agent (or CI) drive the launcher headlessly-ish and SEE the result,
// instead of guessing at layout from source. Shared by both backends so a
// single script exercises either one identically.
//
// Driven by the LNG_SCRIPT env var: a ';'-separated command list, executed one
// command per frame.
//
//   view:dashboard|settings|controller|assist_tools|credits
//                                          switch view (no clicking required)
//   mod-select:N                          select a provider feature by index
//   mod-option:ID:VALUE                    set the selected feature's option
//   resource-import:ID:PATH                import a selected feature resource
//   rom:PATH                              select the ROM, no OS dialog
//   system-file:ID|PATH                    select a host system file, no OS dialog
//   home-file:ID|PATH                      a pick with Home's own Browse button of file ID
//                                          ("rom" or a required system file), no OS dialog
//   home-files                            report Home's file rows and why Play is off (stderr)
//   companion-file:PATH                   the pick in that prompt, without its file dialog
//   companion-cancel                      Cancel in the prompt for a file the picked image needs
//   wait-ready                            wait for an owned preparation job
//   play                                  press PLAY through its normal launch gate
//   import-save:PATH                      preview selected game's native save (legacy: import SRAM)
//   import-save-source:N                  select Home game tab N (0-based)
//   import-save-file:N                    choose valid host-listed native source N
//   import-save-review                    open the normal import confirmation
//   import-save-confirm                   confirm replacement of the selected destination save
//   import-save-cancel                    cancel confirmation without changing progress
//   view:custom_content                  requires host content-provider opt-in
//   player:0|1                           which player the controller view edits
//   tab:N                                open player N's tab on the dashboard (0-based)
//   cardtab:N                            open memory card N's tab on the dashboard (0-based)
//   start:N                              choose entry N of "Start from" (0-based; -1 = Power on)
//   disc:N                               choose the disc to boot of a multi-disc title (0-based)
//   netplay:host=IP:PORT                 create a private LAN room
//   netplay:join=IP:PORT,BINDIP:PORT      join a real LAN host
//   netplay:wait-rtt=MS                  wait for a seated peer's measured RTT
//   netplay:wait-players=N               wait for the exact seated player count
//   netplay:play                         use the normal host Play action/gate
//   netplay:wait-start                   await the host's normal launch
//   netplay:leave                        leave through the normal room action
//   dlc:PATH                             import a prefilled optional DLC pack
//   size:WxH                             resize the window (tests live reflow)
//   click:X,Y[,BUTTON]                   synthetic SDL click (default left)
//   hover:X,Y                            moves the pointer there
//   vpad:BUTTON,0|1                      a virtual controller's button, up or down (SDL3)
//   mod-install:PATH, mods                a package from a file; prints the features
//   mod-enable:0|1                       the feature that mod-select:N chose
//   key:escape                           synthetic key press
//   capassist:ACTION,PAD                 capture named host shortcut (PAD=0/1)
//   padbutton:BUTTON                     synthetic gamepad button press
//   padaxis:AXIS,VALUE                   synthetic gamepad axis event
//   wait:N                               idle N frames (let layout settle)
//   content-import:TYPE|PATH|TITLE        import through host API, no OS picker
//   content-submit / content-cancel       confirm or cancel the review
//   shot:PATH                            write a PNG of the current frame
//   quit                                 exit the launcher
//
// Example:
//   LNG_SCRIPT="wait:5;shot:a.png;view:settings;wait:5;shot:b.png;quit"
//
// Screenshots capture the real framebuffer (glReadPixels), so what lands in the
// PNG is exactly what a user would see, at whatever DPI scale is in effect.
//
// LNG_TEST_HIDDEN=1 (with LNG_SCRIPT) creates the window hidden on both the
// SDL2 and SDL3 backends, so automated runs never appear on the desktop or
// take focus; shot: still captures the rendered frame. The system's file
// dialogs, links and folders stay closed too (launcher_test_hidden.h).

#ifndef LAUNCHER_NG_DEBUG_H
#define LAUNCHER_NG_DEBUG_H

#include "launcher_model.h"
#include "launcher_platform.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// True when LNG_SCRIPT is set (script mode active).
bool launcher_debug_active(void);

// Parse LNG_SCRIPT, or continue the existing script after a game launch returns.
// Safe to call when unset (script mode simply stays off).
void launcher_debug_init(void);
/* Same driver for an app's loading surface; commands never borrow a model. */
void launcher_debug_init_script(const char* script);
/* ImGui's semantic LAN commands use its normal lobby callbacks and Play gate.
 * Return 0 while the real room is pending, 1 when done, -1 on invalid/refused.
 * This is only consulted for netplay: commands in an explicit LNG_SCRIPT. */
void launcher_debug_set_netplay_handler(int (*handler)(LauncherModel*, const char*));
/* Same action as the backend's PLAY button. Nonzero means accepted. */
void launcher_debug_set_play_handler(int (*handler)(LauncherModel*));
/* Also called when asynchronous preparation completes between debug steps. */
void launcher_debug_note_launch(void);

// Advance the script by one frame. Call once per frame AFTER rendering and
// BEFORE presenting, so `shot:` captures the completed frame. Sets
// m->action = LNG_ACTION_QUIT when the script ends or hits `quit`.
void launcher_debug_step(LauncherPlatform* p, LauncherModel* m);
/* While an owned provider job is pending, allow window/event/wait/screenshot
 * commands, defer direct model commands, and return true for quit/exhaustion.
 * Never reads or mutates the model; the backend queues the close until join. */
bool launcher_debug_step_pending(LauncherPlatform* p);

// Write the current GL framebuffer to a PNG (RGB, row-flipped).
bool launcher_capture_png(const char* path, int w, int h);

#ifdef __cplusplus
}
#endif

#endif // LAUNCHER_NG_DEBUG_H
