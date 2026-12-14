// ui_motion.h -- small, frame-rate independent motion helpers for the Dear
// ImGui launcher and in-game menu.
//
// Everything here is eased toward a target with an exponential approach, so
// a fade or a slide reads the same at 30, 60 or 144 frames a second and never
// overshoots. Any value still moving marks the frame "busy"; the launcher's
// event loop reads that to keep drawing at the display's rate until the
// motion settles, instead of idling between events.
//
// Public ImGui API only. Two extras come from the vendored ImGui when it has
// them: eased frame colours and gliding wheel scroll.
#pragma once

#include "imgui.h"

#include <cmath>
#include <unordered_map>

namespace ui_motion {

// How quickly things settle: the rate is 1 / time-constant, so a value covers
// about 95% of the way in 3 / rate seconds.
constexpr float kFast  = 26.0f;   // hover fills, ticks (~115 ms)
constexpr float kMed   = 16.0f;   // selection slides, page fades (~190 ms)
constexpr float kSlow  = 10.0f;   // backdrops (~300 ms)

inline bool& busy_slot() { static bool busy = false; return busy; }

// Reduced motion (accessibility): fades and slides land at once, and the
// living background holds still. Set by the host each frame from the player's
// choice and the OS's "show animations" switch.
inline bool& reduced_slot() { static bool reduced = false; return reduced; }
inline void set_reduced(bool reduced) { reduced_slot() = reduced; }
inline bool reduced() { return reduced_slot(); }
inline bool& was_busy_slot() { static bool busy = false; return busy; }

// Something is still moving this frame.
inline void mark_busy() { busy_slot() = true; }

// Call once per frame before drawing: remembers whether the previous frame
// had anything in motion, and starts this one at rest.
inline void begin_frame() {
    was_busy_slot() = busy_slot();
    busy_slot() = false;
}

// Whether the last drawn frame had anything in motion (for the event loop).
inline bool was_busy() { return was_busy_slot(); }

// Whether to keep drawing at the display's rate: something moved in the frame
// just drawn or the one before, or an ImGui frame is still easing its colours.
inline bool moving() {
    bool m = busy_slot() || was_busy_slot();
#if defined(IMGUI_HAS_RECOMP_EASED_FRAMES)
    m = m || ImGui::RecompFramesEasing();
#endif
    return m;
}

inline float dt() {
    const float d = ImGui::GetIO().DeltaTime;
    return d <= 0.0f ? 0.0f : (d > 0.1f ? 0.1f : d);
}

// One step of an exponential approach. eps is the distance at which the value
// snaps onto its target (0.002 suits 0..1 values, 0.5 suits pixels).
inline float approach(float current, float target, float rate, float eps = 0.002f) {
    if (reduced()) return target;
    const float k = 1.0f - std::exp(-rate * dt());
    const float next = current + (target - current) * k;
    if (std::fabs(target - next) <= eps) return target;
    mark_busy();
    return next;
}

// Per-ID animated values, keyed by an ImGui ID. A value seen for the first
// time starts at `initial`, so nothing animates in on the first frame unless
// asked to.
inline std::unordered_map<ImGuiID, float>& store() {
    static std::unordered_map<ImGuiID, float> values;
    return values;
}

inline float& value(ImGuiID id, float initial) {
    auto& s = store();
    auto it = s.find(id);
    if (it == s.end()) it = s.emplace(id, initial).first;
    return it->second;
}

// 0..1 that follows `on`, e.g. a hover fill.
inline float fade(ImGuiID id, bool on, float rate = kFast) {
    float& v = value(id, on ? 1.0f : 0.0f);
    v = approach(v, on ? 1.0f : 0.0f, rate);
    return v;
}

// A position or size that glides toward `target`; `snap` jumps straight there
// (first frame, a page that just appeared).
inline float glide(ImGuiID id, float target, bool snap = false, float rate = kMed) {
    float& v = value(id, target);
    v = snap ? target : approach(v, target, rate, 0.25f);
    return v;
}

// 0..1 that restarts from 0 whenever `key` changes, and runs to 1. Used for a
// page that fades in when the section, view or folder changes.
inline float intro(ImGuiID id, ImGuiID key, float rate = kMed) {
    static std::unordered_map<ImGuiID, ImGuiID> keys;
    float& v = value(id, 1.0f);
    auto it = keys.find(id);
    if (it == keys.end()) keys.emplace(id, key);        // first sight: already in
    else if (it->second != key) { it->second = key; v = 0.0f; }
    v = approach(v, 1.0f, rate);
    return v;
}

inline float ease_out(float t) { const float u = 1.0f - t; return 1.0f - u * u * u; }

inline ImU32 with_alpha(ImU32 c, float a) {
    const unsigned alpha = (unsigned)((float)((c >> IM_COL32_A_SHIFT) & 0xFF) * a + 0.5f);
    return (c & ~IM_COL32_A_MASK) | ((alpha > 255u ? 255u : alpha) << IM_COL32_A_SHIFT);
}

// Mouse-wheel scrolling that glides instead of jumping. Call right after
// NewFrame(). The work is done inside the vendored ImGui
// (RecompSmoothWheelScroll in imgui_widgets.cpp), so this header needs only
// the public API; with an ImGui that lacks it, the wheel scrolls as before.
inline void smooth_wheel_scroll() {
#if defined(IMGUI_HAS_RECOMP_SMOOTH_SCROLL)
    if (!reduced()) ImGui::RecompSmoothWheelScroll();
#endif
}

} // namespace ui_motion
