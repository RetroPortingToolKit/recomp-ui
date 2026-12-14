// Per-game color overrides on top of a console theme. A game ships an INI
// file (recomp_ui_add ... THEME <ini>, staged as assets/theme_game.ini):
//
//   [colors]
//   accent = #ECC57D        ; #RRGGBB or #RRGGBBAA, keys = LauncherTheme fields
//
// Unset tokens keep the console theme; bad lines are skipped with a warning.
#ifndef LAUNCHER_THEME_OVERRIDES_H
#define LAUNCHER_THEME_OVERRIDES_H

#include <stdint.h>

#include "launcher_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LAUNCHER_THEME_OVERRIDE_TOKENS 16

typedef struct {
    uint32_t set_mask;  // bit i set = color[i] overrides token i
    LngColor color[LAUNCHER_THEME_OVERRIDE_TOKENS];
} LauncherThemeOverrides;

// Returns the number of valid entries parsed into out.
int launcher_theme_overrides_parse(const char* text, LauncherThemeOverrides* out);
void launcher_theme_overrides_apply(const LauncherThemeOverrides* o, LauncherTheme* t);

// Process-wide game overrides. A missing file leaves them empty (returns 0).
int launcher_theme_load_game_overrides(const char* path);
const LauncherThemeOverrides* launcher_theme_game_overrides(void);
int launcher_theme_game_overrides_loaded(void);

// [ambient]: the living background behind the launcher and the in-game menu
// (ui_ambient.h). Every key is optional:
//
//   [ambient]
//   style   = canopy     ; canopy, motes, embers, snow or none (default motes)
//   density = 1.0        ; 0 to 2: how many motes, fireflies and sparks
//   mote    = #F2EAD3    ; the drifting motes   (default: the theme's text)
//   glow    = #D8E060    ; fireflies and sparks (default: the theme's accent2)
//   beam    = #F6E7B0    ; light shafts         (default: the theme's text)
//   time    = clock      ; canopy light: clock, dawn, day, dusk or night
//   motion  = full       ; full, or reduced (also when the OS turns animations off)
//
// A title without the section gets the quiet "motes" style.
#define LAUNCHER_AMBIENT_MOTE 1u
#define LAUNCHER_AMBIENT_GLOW 2u
#define LAUNCHER_AMBIENT_BEAM 4u
typedef struct {
    char style[16];
    float density;
    uint32_t set_mask;   // LAUNCHER_AMBIENT_* colors given
    LngColor mote, glow, beam;
    float hour;          // -1: follow the local clock; else the hour to hold
    int reduced_motion;  // 1: motion = reduced
} LauncherAmbient;

// Whether the OS asks for less motion (Windows: "Animation effects" off).
// Cheap after the first call; it re-reads the setting every few calls.
int launcher_os_reduced_motion(void);
// Reduced motion from either the title's [ambient] motion or the OS.
int launcher_reduced_motion(void);

// [sound]: the launcher's and menu's synthesized cues (ui_sound.h).
//
//   [sound]
//   palette = marimba    ; marimba, glass, soft or none (default soft)
//   volume  = 0.6        ; 0 to 1 (default 0.5)
typedef struct {
    char palette[16];
    float volume;
} LauncherSound;

int launcher_sound_parse(const char* text, LauncherSound* out);
const LauncherSound* launcher_theme_game_sound(void);

// Parses the [ambient] section (defaults first); returns the keys read.
int launcher_ambient_parse(const char* text, LauncherAmbient* out);
// The loaded game's ambient settings (defaults until loaded).
const LauncherAmbient* launcher_theme_game_ambient(void);

// Applies the loaded game overrides (none until a host or the launcher loads).
void launcher_theme_apply_game_overrides(LauncherTheme* t);

// Console theme by name with the game overrides on top.
LauncherTheme launcher_theme_for_game(const char* theme_name);

#ifdef __cplusplus
}
#endif

#endif
