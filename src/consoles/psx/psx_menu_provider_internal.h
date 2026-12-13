/* psx_menu_provider_internal.h -- shared between the provider's model logic
 * (psx_menu_provider.cpp, no SDL/ImGui) and its SDL+ImGui presentation
 * (psx_menu_provider_imgui.cpp). */
#pragma once

#include "recomp_runtime_ui.h"
#include "recomp_ui_psx_menu.h"

#include <mutex>

struct PsxMenuHost;

namespace rui_psx {

std::mutex &lock();
RecompRuntimeUi *model();           // NULL when not attached
void input(int recomp_runtime_ui_input);  // caller holds lock()

// The title's rows and HUD (recomp_ui_psx_menu_set_title_rows), or nullptr.
// Call with lock() held; the pointer is valid until the lock is released.
const RecompUiPsxTitleRows *title_rows_locked();

// Presentation side (psx_menu_provider_imgui.cpp; tests stub these).
int  sdl_event(const void *sdl_event);      // main thread
void draw(int framebuffer_w, int framebuffer_h);  // GL thread
void release_gl();                          // detach, GL current

}  // namespace rui_psx
