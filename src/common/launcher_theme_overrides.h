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

// [shell]: an opt-in launcher layout drawn around the title's own art (see
// launcher_shell.inc). Off unless `style` names one; paths are relative to the
// executable's assets/ folder and may not leave it.
//
//   [shell]
//   style        = expedition                ; the only layout so far
//   scene        = img/scene.jpg             ; full-window background art
//   logo         = img/logo.png              ; the Play page's logo
//   icon         = img/icon.png              ; square mark beside the brand
//   display_font = fonts/LilitaOne-Regular.ttf
//   kicker_font  = fonts/Caveat-VariableFont_wght.ttf
//   brand        = Smashing!                 ; name in the header (default: game name)
//   kicker       = Animal Adventures · Recompiled   ; line under the brand
//   headline     = The Wild Thornberrys | Animal Adventures   ; | breaks a line
//   best_resolution = display, 4k            ; PSX: the internal resolution the Best
//                                            ; picture preset sets (default 4x); any
//                                            ; others listed also count as Best
typedef struct {
    char style[16];
    char scene[96], logo[96], icon[96], display_font[96], kicker_font[96];
    char brand[48], kicker[96], headline[128];
    char best_resolution[64];
} LauncherShell;

int launcher_shell_parse(const char* text, LauncherShell* out);
const LauncherShell* launcher_theme_game_shell(void);

// [map]: a progress map on the shell's Play page, read from the game's own
// save. Each stop is a place on the map image with the save bits that mark
// its parts done. Positions are 0 to 1 across and down the image; a flag is
// "byte.bit" of the save's data (from `offset` in the save's first block),
// optionally "=Name" for the part it stands for.
//
//   [map]
//   image  = img/map.jpg
//   save   = BASLUS-01128WILDTHRN   ; the save file's name on the card
//   offset = 0x200
//   unit   = chapters                ; what the parts are called
//   stop   = Egypt, 0.552, 0.439, 0.2=After the Nile Crocodile, 1.2=Sphinx Jinx
//
// Pictures can also come from the player's own disc (PS1: an MDEC still, see
// consoles/psx/psx_disc_art.h), read when the disc is verified and never
// stored. Each is "file, offset, WxH" plus an optional crop "x0, y0, x1, y1"
// in the frame's pixels; frames are shown at 4:3.
//
//   card       = 0.2, GAME.BAF, 0x1356190, 512x240, 14, 24, 487, 224
//                ; the picture a part earns once its flag is set
//   disc_image = GAME.BAF, 0x133C020, 512x240   ; the map itself, if found
//   disc_pos   = Egypt, 0.61, 0.40               ; a stop on the disc's map
#define LAUNCHER_MAP_STOPS 16
#define LAUNCHER_MAP_FLAGS 4
typedef struct {
    char name[24];
    float x, y;
    int flag_count;
    unsigned char byte[LAUNCHER_MAP_FLAGS], bit[LAUNCHER_MAP_FLAGS];
    char part[LAUNCHER_MAP_FLAGS][40];
} LauncherMapStop;
typedef struct {
    char file[64];
    unsigned offset;
    int w, h;
    int crop[4];   // x0, y0, x1, y1; all 0 = the whole frame
} LauncherDiscPicture;
#define LAUNCHER_MAP_CARDS 32
typedef struct {
    unsigned char byte, bit;   // the save flag that earns it
    LauncherDiscPicture pic;
} LauncherMapCard;
typedef struct {
    char image[96], save[24], unit[24];
    int offset;
    int stop_count;
    LauncherMapStop stops[LAUNCHER_MAP_STOPS];
    int card_count;
    LauncherMapCard cards[LAUNCHER_MAP_CARDS];
    int has_disc_image;
    LauncherDiscPicture disc_image;
    // Where each stop sits on the disc's map (same order as `stops`).
    unsigned char has_disc_pos[LAUNCHER_MAP_STOPS];
    float disc_x[LAUNCHER_MAP_STOPS], disc_y[LAUNCHER_MAP_STOPS];
    // disc_pos lines as read, matched to stops by name once the section is read.
    int pos_count;
    char pos_name[LAUNCHER_MAP_STOPS][24];
    float pos_x[LAUNCHER_MAP_STOPS], pos_y[LAUNCHER_MAP_STOPS];
} LauncherMap;

int launcher_map_parse(const char* text, LauncherMap* out);
const LauncherMap* launcher_theme_game_map(void);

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
