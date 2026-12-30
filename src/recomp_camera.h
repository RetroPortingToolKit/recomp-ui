#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Feed only gameplay events. Device is the selected SDL instance, or -1
 * for no gamepad. Event data is borrowed. Call update once per frame.
 * Pixel cameras supply the configured base scale and get pixels back.
 * Other cameras pass zero and receive a percentage. */
void recomp_camera_event(const void* event, int device);
int recomp_camera_update(int active, int pixel_base);
/* Temporarily clamp percentage cameras to the space in this scene.
 * Returning to a larger room restores the preferred stop. */
int recomp_camera_update_bounded(int active, int pixel_base, int minimum_percent);
const char* recomp_camera_indicator(void);
#ifdef __cplusplus
}
#endif
