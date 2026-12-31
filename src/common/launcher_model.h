// launcher_model.h — game-agnostic view-model for the next-gen launcher.
//
// This is the DRY heart of the new launcher: it owns all launcher STATE and
// BEHAVIOR (which panels exist, what a control does, how a rebind is captured)
// and is completely free of any UI toolkit, SDL, or OpenGL. Both prototype
// render backends (Dear ImGui and Clay) draw this same model and call the same
// mutators, so behavior is identical across backends and — because it is built
// purely from the existing C ABI structs (RecompLauncherCSettings /
// RecompLauncherCGameInfo) — identical across every game in the ecosystem.
//
// The surface mirrors the shipping legacy MMX launcher so the
// prototype is a faithful parity check of what we offer the end user:
//   Dashboard  : game/ROM info + CRC/SHA badges + Change ROM + controllers
//   Settings   : window scale, linear filter, sample rate, volume, hotkeys
//   Controller : input source, deadzone, keyboard rebinds
//   Footer     : Skip-on-Boot (+confirm modal), Settings/Back, PLAY
// Per-game gating (widescreen/MSU-1/saves) hides panels exactly as today.

#ifndef LAUNCHER_NG_MODEL_H
#define LAUNCHER_NG_MODEL_H

#include "recomp_launcher.h"   // RecompLauncherCSettings, RecompLauncherCGameInfo

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LNG_NETPLAY_MAX_LOCAL_ADDRESSES 8

#ifdef __cplusplus
extern "C" {
#endif

// Opaque forward decl: the model carries a pointer to its inferred
// SystemProfile (launcher_system.h) so panels can read per-system specs
// (pad art, save kind, hotkeys mask, panel composition) without every TU that
// touches LauncherModel needing the full SystemProfile definition.
struct SystemProfile;

typedef enum {
    LNG_VIEW_DASHBOARD = 0,
    LNG_VIEW_SETTINGS,
    LNG_VIEW_CONTROLLER,
    LNG_VIEW_NETPLAY,
    LNG_VIEW_MODS,
    LNG_VIEW_ASSIST_TOOLS,
    LNG_VIEW_CREDITS,
    /* The netplay room, full screen. Entered and left by SEAT STATE, not by
     * a button: the frame switches here whenever the backend reports the
     * local player seated in a lobby, and back to Netplay when it does not.
     * Every profile that opens a lobby goes through it. */
    LNG_VIEW_LOBBY,
    /* The fork the NETPLAY button lands on: LAN / Direct IP, or online. Its
     * own view rather than a modal because the choice decides what the whole
     * netplay page then means, and because a controller has to be able to
     * make it. */
    LNG_VIEW_NETPLAY_MODE,
    /* Signing in, full screen. Only reached on the way to ONLINE play, and
     * skipped entirely when this client is already signed in or when the
     * server offers no logins -- see draw_netplay_mode_page. */
    LNG_VIEW_NETPLAY_SIGNIN,
    /* Only offered when this game supplies its custom-content provider. */
    LNG_VIEW_CUSTOM_CONTENT,
    /* Keep last. launcher_model_set_view validates against this rather than
     * against the last real view, which is what silently swallowed the two
     * views above when they were first added. */
    LNG_VIEW__COUNT,
} LngView;

typedef enum {
    LNG_ACTION_NONE = 0,   // still running
    LNG_ACTION_LAUNCH,     // boot the game with committed settings
    LNG_ACTION_QUIT,       // user quit
    LNG_ACTION_RELAUNCH    // quit + host should exec rebuilt binary
} LngAction;

// What the launcher concluded about the picked cartridge ROM (verify.mode==0
// consoles). Disc systems use VerifyResult instead and stay at NONE.
typedef enum {
    LNG_ROM_NONE = 0,          // nothing picked (or a disc system)
    LNG_ROM_VERIFIED,          // matches a fingerprint this build accepts
    LNG_ROM_UNCHECKED,         // readable, but the game gives no fingerprint
    LNG_ROM_WRONG,             // a catalogued dump this build does not run
    LNG_ROM_UNRECOGNIZED,      // matches nothing the game knows
    LNG_ROM_ARCHIVE,           // a ZIP/7z/RAR/gzip archive, not a ROM
    LNG_ROM_UNREADABLE,        // missing, empty or unreadable file
} LngRomVerdict;

// Representative subset of the SNES pad for the rebind UI. This enum is the
// SNES-specific naming still used for keybinds.ini's engine-side defaults
// (kP1Defaults/kButtonNames in launcher_model.c, kKbIndexSnes in
// launcher_binds.c) — indices 0..11 are byte-identical to before this enum
// was joined by per-system rebind vocab. The rebind PAGE itself no longer
// walks this enum: it walks the active SystemProfile's ControllerSpec.buttons
// (launcher_system.h), addressing buttons by a generic 0..button_count-1
// index (see LNG_MAX_BUTTONS) so non-SNES systems (PSX: 16 buttons) render
// their own vocabulary instead of this SNES catalog.
typedef enum {
    LNG_BTN_UP = 0, LNG_BTN_DOWN, LNG_BTN_LEFT, LNG_BTN_RIGHT,
    LNG_BTN_A, LNG_BTN_B, LNG_BTN_X, LNG_BTN_Y,
    LNG_BTN_L, LNG_BTN_R, LNG_BTN_START, LNG_BTN_SELECT,
    LNG_BTN_COUNT
} LngButton;

// Upper bound on a SystemProfile's ControllerSpec.button_count — sizes the
// generic per-player bind-label storage below. SNES uses 12 (LNG_BTN_COUNT),
// PSX uses 24 (LNG_PSX_PAD_BUTTON_COUNT, launcher_system.h: 16 physical
// DualShock inputs + 8 keyboard->analog-stick direction binds); this leaves
// headroom for future systems without another struct-layout change.
#define LNG_MAX_BUTTONS 24

// ---- "Start from" entries ----------------------------------------------------
// Most entries the dashboard lists; a lister keeps the newest.
#define LNG_START_MAX 48
enum { LNG_START_POWER_ON = 0, LNG_START_STATE = 1, LNG_START_REPLAY = 2 };
// Whether an entry was made by the build that runs: not known, yes, or no. A
// save state of another build is refused by the host; a replay of another
// build plays, with a warning, and may not stay in sync.
enum { LNG_START_BUILD_UNKNOWN = 0, LNG_START_BUILD_SAME = 1, LNG_START_BUILD_OTHER = 2 };
typedef struct {
    int      kind;        // LNG_START_STATE or LNG_START_REPLAY
    int      slot;        // state: the slot the host loads, 0-based. Replay: -1
    int      disc;        // the disc of the set it was made on, 1-based; 0 = one
                          // disc, or the entry names none (a replay names none)
    int      build;       // LNG_START_BUILD_*
    int      power_on;    // replay: it starts at power-on (else at the save state it carries)
    uint32_t frames;      // replay: frames recorded
    int64_t  when;        // file time, seconds since the Unix epoch
    char     label[96];   // "Slot 3", or the replay's name
    char     path[512];   // the file; a replay's is handed to the host as it is
    // The entry's picture, when it has one: thumb_w x thumb_h pixels of four
    // bytes each (blue, green, red, alpha) at thumb_offset of thumb_path.
    char     thumb_path[512];
    uint32_t thumb_offset;
    int      thumb_w, thumb_h;
} LauncherStartEntry;
// What the lister found beside the entries.
typedef struct {
    int build_known;       // the running build's identity was found, so entries carry a mark
    int states_elsewhere;  // save states of the other BIOS or of another program: not listed
    int states_unlisted;   // older save states than the list holds
    int replays_unlisted;  // older replays than the list holds
} LauncherStartNotes;

// Upper bound on a multi-image title's disc roster (GameInfo.num_discs).
// The largest shipped PS1 sets are 4 discs (Final Fantasy IX, Xenogears is
// 2); 8 leaves headroom without making the model struct meaningfully bigger.
// A host that publishes more discs than this has its roster clamped, and the
// discs past the cap simply do not appear in the dropdown.
#define LNG_MAX_DISCS 8

// Upper bound on a SystemProfile's ControllerSpec.max_players — sizes the
// per-player state below. Mirrors RECOMP_LAUNCHER_MAX_PLAYERS (the ABI
// player-array width, recomp_launcher.h): N64 exposes 4 controller ports.
#define LNG_MAX_PLAYERS RECOMP_LAUNCHER_MAX_PLAYERS

// Bytes of the setup wizard's error text (setup_error), and of the buffer a
// host's prepare, rebuild or toolchain callback writes its reason into. The
// wizard draws the text wrapped, so its length costs lines, not width. It was
// 256: a host sentence that names the disc image a build needs and the file
// that was selected runs to about 480 bytes, and its last sentence was cut.
#define LNG_SETUP_ERROR_CAP 640
// Frames for which a new setup error asks the wizard to scroll to its end. Two:
// a window that has just reopened does not know its content height in its first
// frame.
#define LNG_SETUP_ERROR_REVEAL_FRAMES 2

// System hotkeys — mirrors the engine's config.ini [KeyMap] keys exactly, so
// editing them here surgically rewrites the same lines config.c parses.
typedef enum {
    LNG_HK_FULLSCREEN = 0, LNG_HK_RESET, LNG_HK_PAUSE, LNG_HK_PAUSE_DIMMED,
    LNG_HK_TURBO, LNG_HK_WINDOW_BIGGER, LNG_HK_WINDOW_SMALLER,
    LNG_HK_VOLUME_UP, LNG_HK_VOLUME_DOWN, LNG_HK_DISPLAY_PERF, LNG_HK_TOGGLE_RENDERER,
    LNG_HK_SOLAR_BRIGHTER, LNG_HK_SOLAR_DIMMER, LNG_HK_SOLAR_LIVE,
    LNG_HK_REWIND, /* PSX local rewind filmstrip → [KeyMap] Rewind */
    LNG_HK_SAVE_STATE_MENU, /* PSX save-state slot menu → [KeyMap] SaveStateMenu */
    LNG_HK_OPEN_LAUNCHER, /* this launcher, mid-game → [KeyMap] OpenLauncher;
                           * shown only when GameInfo.has_open_launcher_hotkey */
    LNG_HK_TURBO_TOGGLE, /* PSX press-to-latch fast-forward → [KeyMap] TurboToggle */
    LNG_HK_QUICK_SAVE,
    LNG_HK_QUICK_LOAD,
    LNG_HK_SCREENSHOT, /* host capture action -> [KeyMap] Screenshot */
    LNG_HK_COUNT
} LngHotkey;

enum {
    LNG_CAMERA_LOOK_UP = 0,
    LNG_CAMERA_LOOK_DOWN,
    LNG_CAMERA_LOOK_LEFT,
    LNG_CAMERA_LOOK_RIGHT,
    LNG_CAMERA_ROLL_LEFT,
    LNG_CAMERA_ROLL_RIGHT,
    LNG_CAMERA_ZOOM_IN,
    LNG_CAMERA_ZOOM_OUT,
    LNG_CAMERA_SPRITE_SMALLER,
    LNG_CAMERA_SPRITE_LARGER,
    LNG_CAMERA_RESET,
    LNG_CAMERA_TOGGLE,
    LNG_CAMERA_BIND_COUNT
};

// Disc-verdict result (SystemProfile.verify.mode == 1 systems, e.g. PSX).
// Populated by the profile's VerifyProbeFn (launcher_system.h) — or
// synthesized from available facts when the probe is NULL — every time the
// ROM/disc path changes (see launcher_model_set_rom() in launcher_model.c).
// Kept intentionally minimal: just enough for the checklist UI (Serial /
// Region / ISO header) plus one overall verdict panels key their icon on.
typedef struct {
    char serial[16];   // e.g. "SCUS-94423"; "" => unknown/unread
    char region[8];    // e.g. "NTSC-U"; "" => unknown/unread
    bool iso_ok;        // ISO9660/system header sanity check passed
    int  verdict;       // 0 none, 1 ok, 2 warn, 3 bad
    int  track_count;   // mounted TOC track count (0 if unknown)
    int  netplay_ok;    // 1 = OK for online; 0 = TOC/cue policy failed
    char disc_fp[65];   // TOC fingerprint for lobby peer matching
    char netplay_detail[160];
    int sbi_status; // RECOMP_SBI_* for the selected disc; zero for legacy hosts.
    int serial_status;          // RECOMP_SERIAL_*; zero for a host that does not say
    char expected_serials[96];  // what the build lists; "" if the host did not say
} VerifyResult;

typedef struct {
    // ---- static game facts (borrowed from RecompLauncherCGameInfo) ----
    const char* game_name;          // e.g. "Mega Man X"
    const char* region;             // e.g. "USA"
    const char* platform;           // console subtitle, e.g. "PLAYSTATION" (NULL => none)
    const char* rom_cache_path;     // borrowed; NULL => rom.cfg beside cwd/exe
    bool        widescreen_supported;
    bool        msu1_supported;      // sram-like: show the MSU-1 module when true
    const char* msu1_note;           // borrowed; which patch, shown in the card
    const RecompLauncherCMsuPack* msu1_packs;
    int num_msu1_packs;
    bool msu1_managed;              // host discovers music, no manual picker
    const RecompLauncherCMusicProvider* managed_music;
    // ---- MSU-1 IPS auto-patching (dashboard "Patch ROM"/"Skip" flow) ----
    // Borrowed IPS file path; NULL => this game has no auto-patch (msu1_note-only
    // games still show the Settings->Audio MSU-1 toggle, just no dashboard prompt).
    const char* msu1_patch_path;
    // Computed each time the ROM changes (launcher_model_set_rom): true iff
    // msu1_supported && msu1_patch_path && the loaded ROM verifies against the
    // game's vanilla CRC && the user hasn't dismissed the prompt this session.
    // Mirrors the legacy launcher's `msu1_patch_available` predicate exactly.
    bool        msu1_patch_available;
    bool        msu1_patch_skipped;  // session-only "Play Unpatched" dismissal
    bool        saves_supported;     // sram_path != NULL -> show the SAVES panel
    const char* sram_path;           // borrowed; NULL when the game has no SRAM
    const char* (*native_save_path_cb)(void* ctx, const char* rom_path);
    void* native_save_path_ctx;
    const char* (*native_save_warning)(const char* path, int confirmed);
    char pending_save_warning[512];
    size_t native_save_bytes;        // 0 = any nonempty raw save may be imported
    const RecompLauncherCNativeSaveHost* native_save_host; // borrowed; NULL = raw file copy
    char sram_status[512];           // result of the last import, shown on the save row; a host says why in a whole sentence

    // ---- NES-style capabilities (borrowed from RecompLauncherCGameInfo) ----
    bool        has_solar_sensor;    // Solar sensor panel in Settings
    bool        in_session;          // opened from a running game (RESUME, not PLAY)
    bool        has_mouse_button_binds;
    bool        has_open_launcher_hotkey; // [KeyMap] OpenLauncher row in Hotkeys
    bool        has_screenshot_hotkey; // host implements [KeyMap] Screenshot
    bool        has_integer_scale;   // Integer-scale checkbox in Display settings
    bool        hdpack_supported;    // HD-texture-pack toggle + folder picker
    // Password/mantra save (e.g. Faxanadu): non-NULL path swaps the SAVES row
    // for a password-text UI (read + edit-with-confirm of a 1-line file).
    const char* password_save_path;
    const char* password_save_label; // e.g. "Password" / "Mantra"; NULL => "Password"
    const char* password_sram_path;
    const char* password_sram_label; // e.g. "Last Password"; NULL => password_save_label/"Password"
    int         password_sram_size;
    int         password_sram_offset;
    char        password_text[128];  // current file contents (reloaded on init/commit)
    // Light-gun (NES Zapper) game: controller pages add a Zapper block whose
    // two switches persist to the engine's keybinds.ini [zapper] section via
    // launcher_binds (surgical writes — the rest of the file is preserved).
    bool        zapper;
    bool        zapper_mouse;        // mouse acts as the light gun
    bool        zapper_crosshair;    // draw a crosshair at the aim point

    // ---- PSX memory-card block usage (SAVE_MEMCARD; see launcher_system.h) ----
    // Per-slot bitmask over the 15 PS1 card blocks (bit i = block i occupied).
    // Populated by the host memcard_inspect callback (lm_inspect_memcard) or a
    // SystemProfile's SaveSpec.probe hook (SaveProbeFn). Read through
    // launcher_model_memcard_blocks_used(), which decides when this field is
    // authoritative and when the panel shows blank / a proto placeholder.
    uint16_t    memcard_blocks_used[2];
    // Set true by launcher_model_new_memcard() right after it formats+adopts
    // a blank card for that slot, cleared as soon as the slot's path changes
    // again (browse-in, or the model is re-initialized). While no real
    // SaveProbeFn is wired (memcard_blocks_used stays unpopulated), this lets
    // the panel show "0 / 15 blocks" for a card it just knows is blank,
    // instead of falling back to the representative placeholder count.
    bool        memcard_freshly_formatted[2];
    bool        memcard_valid[2];      // last inspect: image is a valid 128KB "MC" card
    bool        memcard_inspected[2];  // a host memcard_inspect callback populated blocks/valid

    // ---- host verification/inspection callbacks (borrowed from GameInfo) ----
    // When non-NULL these drive the REAL disc verdict + memcard block usage
    // (re-run on every disc/card change) instead of the placeholder synthesis.
    int (*disc_verify_cb)(const char* disc_path, RecompLauncherCDiscVerify* out);
    int (*import_sbi_cb)(const char*, const char*, char*, size_t, char*, size_t);
    const RecompCardManager* card_manager;
    const RecompLauncherCCardPaths* card_paths;
    char        card_path_error[2][256];
    /* Last host inspection of each host-card slot (card_paths->inspect);
     * host_card_inspected false = nothing reported (no inspector, no path,
     * or the host declined). */
    RecompLauncherCCardInfo host_card_info[2];
    bool        host_card_inspected[2];
    int (*import_dlc_cb)(void* ctx, const char* path, char* error, size_t error_cap);
    void* dlc_ctx;
    const char* const* dlc_patterns;
    int num_dlc_patterns;
    const char* dlc_filter_desc;
    char dlc_path[512];
    const char* dlc_path_source;
    size_t dlc_file_count;
    const size_t* dlc_file_count_source;
    char dlc_status[256];
    const char* dlc_status_source;
    const char* system_media_title;
    const char* system_media_status;
    const char* system_media_note;
    void (*system_media_imported)(const char* boot_path);
    bool system_media_folders;
    char* system_media_keys_path;
    size_t system_media_keys_capacity;
    const char* system_media_keys_name;
    const char* system_media_keys_note;
    const char* const* system_media_keys_patterns;
    int num_system_media_keys_patterns;
    const char* system_media_keys_filter_desc;
    bool system_media_keys_required;
    bool system_media_keys_ready;
    int (*system_media_keys_set)(const char*,char*,size_t);
    char system_media_keys_error[256];
    char system_media_pending[512];
    char system_media_source[512];
    const char* system_media_source_path;
    int* system_media_advanced;
    int (*system_media_advanced_set)(int);
    bool system_media_advanced_error;
    char* dlc_report;
    bool channel_grid_art;
    const char* peripherals_title;
    RecompLauncherCPeripheral* peripherals;
    int num_peripherals;
    int (*peripheral_apply_cb)(void*, int,
                              const RecompLauncherCPeripheralConfig*, char*, size_t);
    void* peripheral_ctx;
    bool dlc_importing;
    bool dlc_failed;
    int (*memcard_inspect_cb)(const char* card_path, RecompLauncherCMemcard* out);
    int (*bios_verify_cb)(const char* bios_path, RecompLauncherCBiosVerify* out);
    /* GameInfo.bios_verify_for_rom: preferred over bios_verify_cb, and also
     * given the selected image (re-run when it changes). */
    int (*bios_verify_for_rom_cb)(void* ctx, const char* bios_path, const char* rom_path,
                                  RecompLauncherCBiosVerify* out);
    void*       bios_verify_ctx;
    /* GameInfo.host_persists_paths: no rom.cfg/disc.cfg/bios.cfg sidecars. */
    bool        host_persists_paths;
    const RecompLauncherCSystemFiles* system_files;
    char system_file_error[512];
    /* Optional host flush for first-run picks (project-root bios.cfg / disc.cfg). */
    int (*persist_setup_cb)(void* ctx, const char* rom_path, const char* bios_path);
    /* Multi-disc flush. Used INSTEAD of persist_setup_cb when non-NULL and the
     * title has a roster (num_discs > 1), so every located image is written,
     * not just the selected one. See RecompLauncherCGameInfo.persist_setup_discs. */
    int (*persist_setup_discs_cb)(void* ctx, const char* const* disc_paths,
                                  int disc_count, const char* bios_path);
    void*       persist_setup_ctx;
    int (*prepare_disc_cb)(const char* source_path, char* out_disc_path, size_t out_cap,
                           char* err_msg, size_t err_cap);
    int (*prepare_with_progress_cb)(const char* source_path,
                                    char* out_path, size_t out_cap,
                                    char* err_msg, size_t err_cap,
                                    RecompLauncherCPrepareProgressFn on_progress,
                                    void* progress_ctx);
    int (*prepare_with_cancel_cb)(const char* source_path,
                                  char* out_path, size_t out_cap,
                                  char* err_msg, size_t err_cap,
                                  RecompLauncherCPrepareReportFn report,
                                  void* report_ctx);
    bool prepare_on_select;
    bool prepare_selection_pending;
    char prepare_selection_source[1024];
    const char* rom_directory_entry;
    const char* rom_directory_label;
    const char* rom_browse_help;
    const char* rom_directory_help;
    /* Host BIOS prepare (RecompLauncherCGameInfo.bios_prepare_with_progress):
     * resolves a needs_regen pick without Generate & rebuild. */
    int (*bios_prepare_with_progress_cb)(const char* bios_path,
                                         char* err_msg, size_t err_cap,
                                         RecompLauncherCPrepareProgressFn on_progress,
                                         void* progress_ctx);
    const char* bios_prepare_title;
    const char* bios_prepare_note;
    const char* bios_prepare_button;
    const char* bios_prepare_busy_status;
    const char* bios_prepare_success_status;
    int (*rebuild_with_progress_cb)(const char* rom_path,
                                    char* out_exe_path, size_t out_cap,
                                    char* err_msg, size_t err_cap,
                                    RecompLauncherCPrepareProgressFn on_progress,
                                    void* progress_ctx);
    int (*pgo_optimize_with_progress_cb)(const char* rom_path,
                                         char* out_exe_path, size_t out_cap,
                                         char* err_msg, size_t err_cap,
                                         RecompLauncherCPrepareProgressFn on_progress,
                                         void* progress_ctx);
    int (*fmv_timing_optimize_with_progress_cb)(const char* rom_path,
                                                char* out_exe_path, size_t out_cap,
                                                char* err_msg, size_t err_cap,
                                                RecompLauncherCPrepareProgressFn on_progress,
                                                void* progress_ctx);
    const char* prepare_disc_label;   // borrowed; NULL => default button text
    const char* prepare_disc_note;    // borrowed; NULL => default help
    const char* prepare_section_title;   // borrowed; NULL => "Convert raw dump…"
    const char* prepare_busy_status;     // borrowed; NULL => "Preparing disc image…"
    const char* prepare_success_status;  // borrowed; NULL => "Disc ready."
    const char* rebuild_busy_status;     // borrowed; NULL => "Building game…"
    const char* rebuild_success_status;  // borrowed; NULL => "Build complete."
    const char* pgo_busy_status;         // borrowed; NULL => "Optimizing FMV…"
    const char* pgo_success_status;      // borrowed; NULL => "FMV optimize complete."
    const char* fmv_timing_busy_status;  // borrowed; NULL => "Applying FMV timing…"
    const char* fmv_timing_success_status; // borrowed; NULL => "FMV timing applied."
    bool        prepare_use_selected_rom; // button uses current ROM (no 2nd picker)
    bool        rebuild_after_prepare;
    bool        relaunch_after_rebuild;
    bool        prepare_required_before_continue;
    bool        setup_prepare_satisfied; // prepare (+ rebuild if chained) succeeded
    // The disc check answers "bad" for the selected file because setup
    // refused it, not because of its header or serial. Set when a failed
    // prepare turned the verdict to "bad"; cleared by another file and by a
    // verdict that is no longer "bad". See launcher_model_disc_refused_by_setup().
    bool        disc_refused_by_setup;
    char        relaunch_exe[512];       // set when rebuild requests relaunch
    bool        profile_handoff;
    // Box-art path relative to the assets dir (GameInfo.boxart_path);
    // NULL => the default "assets/img/boxart.tga".
    const char* boxart_path;
    // The title's own writable folder, with its last separator: the folder of
    // the host's settings file (GameInfo.config_path). See
    // launcher_model_user_dir(); "" = unknown.
    char        user_dir[512];
    // GameInfo.cover_url_template (borrowed; NULL = no cover source, no button).
    const char* cover_url_template;

    // ---- N64 Transfer Pak --------------------------------------------------
    // Per-slot facts refreshed via tpak_inspect_cb (the HOST's cartridge
    // brain — see recomp_launcher.h) on init and on every ROM/save change.
    // A NULL callback leaves tpak_inspected false and the card shows the
    // bare file name with the neutral cartridge tint.
    const RecompLauncherCCartridgeLibrary *cartridge_library;
    int  tpak_slots;                 // borrowed; 0 => "tpak" panel never composes
    int (*tpak_inspect_cb)(const char* rom_path, const char* save_path,
                           RecompLauncherCTpak* out);
    RecompLauncherCTpak tpak_info[RECOMP_LAUNCHER_MAX_TPAKS];
    bool tpak_inspected[RECOMP_LAUNCHER_MAX_TPAKS];
    // The last cartridge or save the host refused for this slot (kept file unchanged); "" none.
    char tpak_refusal[RECOMP_LAUNCHER_MAX_TPAKS][192];
    bool require_tpak_files;
    bool tpak_rom_readable[RECOMP_LAUNCHER_MAX_TPAKS];
    bool tpak_save_readable[RECOMP_LAUNCHER_MAX_TPAKS];

    // ---- audio output device picker (GameInfo.audio_device_labels) --------
    const char* const* audio_device_labels;   // borrowed; NULL/0 => no device row
    int  num_audio_devices;

    // ---- renderer vocabulary override (GameInfo.renderer_labels) ----------
    // When set, launcher_model_toggle_renderer() cycles 0..num_renderers-1
    // and launcher_model_renderer_label() speaks these labels instead of the
    // built-in Software/OpenGL pair.
    const char* const* renderer_labels;
    int  num_renderers;
    // Host-supplied engine names for those labels, and the one-line note the
    // host wants drawn under the dropdown (GameInfo.renderer_ids /
    // .renderer_note). Both borrowed, both NULL for every legacy host. When
    // renderer_ids is set, num_renderers is authoritative -- 0 means the
    // control does not compose.
    const char* const* renderer_ids;
    const char* renderer_note;

    // ---- internal-resolution vocabulary (GameInfo.internal_resolution_*) ---
    // Borrowed. When offered (see launcher_model_internal_resolution_offered)
    // the has_supersampling row becomes an "Internal resolution" dropdown
    // storing m->s.internal_resolution; otherwise the legacy 1x..4x cycle.
    const char* const* internal_resolution_labels;
    const int*         internal_resolution_values;
    int                num_internal_resolutions;
    const char*        internal_resolution_note;
    bool               has_render_pipeline;   // GameInfo.has_render_pipeline
    bool               frame_generation_hidden;
    // GameInfo.linear_filter_hidden: no legacy "Linear filtering" row.
    bool               linear_filter_hidden;

    // ---- rebind-page opt-out (GameInfo.hide_rebind) ------------------------
    bool hide_rebind;
    // ---- mouse controls (GameInfo.has_mouse_controls; Snap) ----------------
    // Borrowed capability flag: when true the source dropdown offers a
    // "Keyboard + Mouse" entry and the Controller page shows a MOUSE card.
    // The editable state itself lives in m->s (mouse_enabled / _sensitivity /
    // _invert_x / _invert_y / _bind[]), like audio_device. False => none of
    // the mouse surface composes and behavior is unchanged for every game.
    bool has_mouse_controls;
    bool has_native_mouse;
    bool combined_input_supported;
    int volume_max_percent;
    bool has_native_guncon;
    bool has_native_negcon;
    bool has_analog_hold_mode;
    bool has_gyro_controls;
    bool has_sharp_filter;
    bool has_affine_filter;
    bool has_frame_blend;
    bool has_run_ahead;
    bool has_start_from;      /* SystemProfile.start_from: the dashboard's "Start from" block */
    char* replay_input_path;
    size_t replay_input_capacity;
    int* replay_show_inputs; /* Optional one-launch playback overlay. */
    bool has_record_replay;   /* GameInfo.has_record_replay: footer checkbox */
    const char* record_replay_tooltip;   /* GameInfo.record_replay_tooltip, borrowed; NULL/empty = default */
    bool has_shader;
    bool netplay_supported;
    bool netplay_policy_active;
    void (*netplay_mode_changed)(int enabled);
    const char* const* netplay_view_labels;
    int num_netplay_view_labels;
    /* Host opted into first-run wizard + Generate & rebuild (GameInfo). */
    bool setup_wizard_supported;
    const RecompLauncherCNetplayCallbacks* netplay;
    const RecompLauncherCModProvider* mods;
    RecompLauncherCModFeature pending_mod_toggle;
    bool mod_toggle_confirm_open;
    bool pending_mod_enable;
    int (*verified_rom_changed_cb)(const char* path);
    const RecompLauncherCCustomContentProvider* custom_content;
    char      content_pending_type[RECOMP_LAUNCHER_CONTENT_ID_MAX];
    char      content_pending_source[RECOMP_LAUNCHER_CONTENT_PATH_MAX];
    char      content_pending_name[128];
    bool      content_import_open;
    char      content_error[256];
    RecompLauncherCCustomContentStatus content_status;
    bool      content_review_initialized;
    int       content_review_count;
    /* Heap storage of content_review_count entries, allocated only while a
     * review is loaded and freed when it ends (launcher_model_release frees
     * it at teardown). NULL for hosts that never review content. */
    RecompLauncherCCustomContentField* content_review_fields;
    RecompLauncherCCustomContentValue* content_review_values;
    int       mod_selected;
    int       mod_package_selected;
    bool      mod_show_packages;
    char      mod_search[96];
    char      mod_status[256];
    bool      rom_patch_supported;
    const char* rom_patch_note;
    const char* rom_patch_cache_dir;
    const char* rom_patch_required_sha1;
    char      rom_patch_status[256];
    char      rom_patch_prepared_path[512];
    char      rom_patch_prepared_sha1[41];
    // Game-supplied aspect vocabulary (GameInfo.aspect_labels): when set,
    // the aspect cycle walks these 0..num_aspect_labels-1 instead of the
    // built-in 4:3/16:9/21:9 mask set; aspect_experimental tags the row.
    const char* const* aspect_labels;
    int  num_aspect_labels;
    bool aspect_experimental;
    const char* aspect_setting_label;
    const char* aspect_setting_help;
    bool adaptive_view_supported;
    const char* const* display_layout_labels;
    int  num_display_layouts;
    bool has_assist_tools;
    const char* assist_tools_note;
    bool has_virtual_stylus;
    bool settings_bindings;
    /* GameInfo.virtual_button_*: extra per-player gameplay rows after the
     * profile's buttons (settings_bindings, mode-less profiles only). */
    const char* const* virtual_button_labels;
    int virtual_button_count;
    const char* const* assist_binding_labels;
    int assist_binding_count;
    bool assist_pad_only;
    unsigned assist_key_disabled_mask;
    int assist_direct_pad_bind_action;
    const char* credits_text;
    int assist_fast_forward_min;
    int assist_fast_forward_max;
    int assist_fast_forward_divisor;
    /* Resolved defaults for the assist bindings, seeded from
     * GameInfo.assist_default_{key,pad}_bind when the host supplies them and
     * from the incoming settings otherwise. The Controller page's reset
     * affordance restores these rather than zeroing a binding. */
    int default_assist_key_bind[RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS];
    int default_assist_pad_bind[RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS];
    // Number of players the GAME actually supports. Mega Man X is 1-player, so
    // the launcher must not show a dead Player 2 row. Games that support 2
    // report 2 and the second row appears. Driven by data, never hardcoded.
    // Netplay host Max Players and lobby ceilings use this full capability.
    // Dashboard controller cards use launcher_model_visible_player_count()
    // (PSX multitap may hide seats 5+).
    int         player_count;
    unsigned    controller_port_mask;
    int (*local_player_limit)(void* context);
    void* local_player_context;
    int (*missing_local_controller)(void* context, unsigned connected);
    /* Optional local multi-console labels and full missing-port advice.
     * Player indices are zero-based. Write empty text for ordinary layouts. */
    void (*local_port_label)(void* context, int player, char* text, size_t size);
    void (*local_port_help)(void* context, unsigned connected, char* text, size_t size);
    const RecompLauncherCControllerType* controller_types;
    int controller_type_count;
    const RecompLauncherCFixedController* fixed_controller;
    // Memory-card slots the GAME uses (GameInfo.memcard_slots; 0 = profile
    // default). Read through launcher_model_memcard_slot_count().
    int         memcard_slots;

    // ---- ROM verification ----
    const RecompLauncherCRomSourceProvider* rom_sources;
    int rom_source_selected;
    const RecompLauncherCSaveImportProvider* save_imports;
    int save_import_file[RECOMP_LAUNCHER_MAX_ROM_SOURCES];
    int save_import_request;     // 1 preview, 2 confirmed import; backend owns job
    int save_import_source;
    int save_import_confirm_file;
    bool save_import_confirm_open;
    bool save_import_reveal;    // show the selected save's controls/result after a job
    char save_import_path[1024];
    char save_import_error[1024];
    // Expected fingerprint, borrowed from the game's C-ABI struct.
    uint32_t        expected_crc;
    int             has_expected_crc;
    const uint8_t (*known_sha256)[32];
    size_t          num_known_sha256;
    const char* const* known_sha1_hex;   // accepted SHA-1 (40-hex), cartridge gate
    size_t          num_known_sha1;
    // GameInfo.rom_revisions / rom_help / rom_describe, borrowed.
    const RecompLauncherCRomRevision* rom_revisions;
    int             num_rom_revisions;
    const char*     rom_help;
    int (*rom_describe)(void* ctx, const uint8_t* image, size_t len,
                        char* out, size_t out_size);
    void*           rom_describe_ctx;
    int (*rom_read)(void* ctx, const char* path, uint8_t** bytes, size_t* len,
                    char* error, size_t error_size);
    void (*rom_read_free)(void* ctx, uint8_t* bytes);
    void* rom_read_ctx;

    // ---- controller pad-mode caps (PlayStation-style analog/digital) ----
    bool     pad_mode_supported;    // false => no selector/art swap; generic pad.tga
    bool     pad_mode_selectable;   // false => selector hidden, mode forced to locked_pad_mode
    int      locked_pad_mode;       // forced mode when !pad_mode_selectable
    bool     lock_device;           // true => hide the player controller cards entirely

    // ---- aspect ratio caps ----
    // bit0 = 4:3 (implied/always), bit1 = 16:9, bit2 = 21:9. 0 => legacy
    // widescreen_supported bool drives display settings instead.
    const char* const* base_aspect_presets;
    int (*valid_base_aspect)(const char*);
    const char* base_aspect_hint;
    char aspect_draft[32];
    bool editing_base_aspect;
    int      aspect_mask;

    // ---- deeper PSX-style settings capability flags (0 => control hidden) ----
    bool     has_window_size;
    bool     has_renderer;
    bool     has_supersampling;
    bool     has_automatic_quality;
    bool     has_antialiasing;
    bool     has_texture_filter;
    const char* const* texture_filter_labels;   /* host catalog (game info), or NULL */
    const int*         texture_filter_values;
    int                num_texture_filters;
    bool     has_fmv_filter;
    bool     has_screen_kind;
    bool     has_scanlines;      // present-time scanline post-process (PSX)
    // GameInfo.rom_patterns: the ROM picker's file types when they are not
    // the profile's (the backend's active_rom_filter() picks); borrowed.
    const char* const* rom_patterns;
    int         num_rom_patterns;
    const char* rom_filter_desc;
    bool     has_frame_interp;
    int      interp_fps_count;
    bool     has_spu_hq;
    bool     has_rewind_depth;
    bool     has_vsync;
    bool     has_vsync_vrr;
    bool     has_skip_fmv;
    bool     has_turbo_loads;
    // (GameInfo.has_geometry_precision is not read: psxrecomp's PGXP
    // Precision mod owns perspective textures, so there is no row.)
    // (no has_fullscreen_toggle: the Fullscreen row is universal — every
    // console draws it; the ABI flag of that name is deprecated/ignored.)
    bool     has_bios;
    // GameInfo.bios_name / bios_patterns: a required system file's name and
    // the BIOS picker's file types (NULL/0: the PSX/GBA wording, *.bin *.rom).
    const char*        bios_name;
    const char* const* bios_patterns;
    int                num_bios_patterns;
    const char*        bios_filter_desc;
    bool     has_deadzone_pct;
    // Online identity (opt-in; see GameInfo.has_player_name): dashboard
    // IDENTITY card with the persistent display name + optional host-owned
    // read-only detail line (borrowed string, e.g. a console MAC).
    bool     has_player_name;
    const char* identity_detail;
    const char* rom_noun;             // "ROM" default; e.g. "Disc" for PSX
    const char* const* language_labels;  // borrowed; NULL/num_languages==0 => no Localization menu
    int      num_languages;

    // ---- inferred SystemProfile (launcher_system.h) ----
    // Derived once in launcher_model_init() from the ABI GameInfo's `platform`
    // field (falling back to a capability-flag heuristic) — see
    // launcher_system_infer(). Drives which panels compose into each view and
    // supplies per-system specs (pad art, save kind, hotkeys mask). Never
    // NULL after init.
    const struct SystemProfile* profile;

    bool     rom_present;
    char     rom_full[1024];          // absolute path (what we hand to the game)
    char     rom_sha1_hex[41];       // complete stock-image identity
    char     rom_file[128];          // basename for display, e.g. "mmx.sfc"
    char     rom_size[48];           // "1.50 MB"
    char     rom_header[24];         // "LoROM"
    char     rom_crc_str[16];        // "1B4B2E9C"
    char     rom_sha_str[24];        // "9c2e…d41f"
    bool     crc_match;
    bool     sha_match;      // any known_sha256 matched
    bool     sha1_match;     // any known_sha1_hex matched
    // Identification of the picked ROM, rebuilt by launcher_model_set_rom.
    LngRomVerdict rom_verdict;
    char     rom_sha256_hex[65];     // header-stripped image digests
    char     rom_crc32_hex[9];
    char     rom_identified[128];    // catalog label it matched ("" if none)
    char     rom_headline[64];       // the host's words for the marked line ("" = ours)
    int (*rom_identify_cb)(void* ctx, const char* path, RecompLauncherCRomIdentity* out);
    void*    rom_identify_ctx;
    char     companion[64];          // the system file asked for with the picked image ("" = nothing asked)
    char     companion_ask[512];
    char     companion_before[1024]; // the image that Cancel brings back ("" = none)
    char     rom_detail[1024];       // player-facing explanation ("" if verified)

    // ---- multi-image disc roster (GameInfo.discs) ----
    // Borrowed build roster: which discs this game was compiled against.
    // num_discs <= 1 means a single-image title and none of the disc-selection
    // UI composes. disc_selected is a 0-based index into discs[]; it tracks
    // rom_full, so a browse-in rebinds the SELECTED slot rather than silently
    // becoming "the disc" for a set the build still expects N images of.
    const RecompLauncherCDisc* discs;
    int      num_discs;
    int      disc_selected;
    // Session-only per-slot browse-in. The roster path is what the build was
    // made against; when a player points slot i somewhere else this run, that
    // path lives here and shadows discs[i].path. Only the SELECTED slot's
    // path is persisted (settings disc path + disc_index), so an override on
    // an unselected slot is deliberately not remembered across runs.
    char     disc_path_override[LNG_MAX_DISCS][1024];
    // Formatted "Disc N" fallback text for a host that supplied no label.
    // One slot per disc rather than one shared buffer, so a caller may hold
    // two rows' labels at once (the combo does: preview plus the row it is
    // drawing) without the second overwriting the first.
    char     disc_label_scratch[LNG_MAX_DISCS][32];

    // ---- disc-verdict result (verify.mode==1 systems only; PSX today) ----
    // See VerifyResult above. Untouched (all-zero) for verify.mode==0 systems
    // (SNES) — panels branch on m->profile->verify.mode, never on this alone.
    VerifyResult verify;
    // From GameInfo (RECOMP_LAUNCHER_HAS_ARTWORK_GALLERY): the host chose the
    // disc already; cover folder root (borrowed, NULL = default); Quick cards.
    bool disc_selection_locked;
    const char* artwork_root;
    bool dashboard_quick_controls;
    // The wrong-disc sentence the dashboard has already brought into view, and
    // how many frames it still has to do so (launcher_model_disc_note_reveal).
    char     disc_note_revealed[256];
    int      disc_note_reveal_frames;

    // ---- editable settings (working copy of the C ABI struct) ----
    RecompLauncherCSettings s;
    RecompLauncherCSettings default_settings;
    bool      has_default_settings;
    bool      settings_saved_on_exit; // C entry point owns persistence for this profile

    // ---- transient UI state ----
    LngView   view;
    LngAction action;
    int       cfg_player;            // 0..LNG_MAX_PLAYERS-1 — which player the Controller view edits
    int       player_tab;            // which player's card the dashboard shows when the cards are tabs (launcher_model_player_tab)
    int       card_tab;              // which memory card the dashboard shows when the cards are tabs (launcher_model_card_tab)
    // ---- "Start from" (launcher_model_set_start_entries) ----
    LauncherStartEntry start_entries[LNG_START_MAX];
    int       start_count;
    int       start_selected;        // index into start_entries; -1 = Power on
    LauncherStartNotes start_notes;
    bool      skip_modal_open;       // "Skip the launcher on boot?" confirm
    bool      pgo_confirm_open;      // SYSTEM → VIDEO → Optimize FMV confirm
    bool      fmv_timing_confirm_open; // SYSTEM → VIDEO → Apply FMV Timing confirm
    bool      setup_wizard_open;     // first-run BIOS/ROM setup (blocking)
    int       setup_page;            // BIOS/ROM confirmation
    bool      setup_bios_ok;         // last bios_verify_cb result (or path-only ok)
    bool      setup_bios_warn;
    bool      setup_bios_needs_regen; // valid dump but not linked in this binary
    bool      bundled_bios_offered;  // empty-path verdict cached before the chosen BIOS
    char      setup_bios_detail[256];
    bool      bios_not_needed;       // host: the selected image needs no BIOS
    bool      bios_pick_rejected;    // the last pick failed verification (detail says why)
    /* Confirm before persisting a BIOS switch that requires Generate & rebuild. */
    bool      bios_confirm_open;
    char      bios_pending_path[512]; // "" = OpenBIOS; absolute otherwise
    /* First-run wizard was open when Switch BIOS? opened — keep it closed so
     * ImGui does not nest two PopupModals (soft-lock). Restored on cancel or
     * after a failed prepare/rebuild kicked from that confirm. */
    bool      setup_wizard_suspended_for_bios;
    /* Staged BIOS switch: sidecars updated for the generate CLI, but reverted
     * if prepare/rebuild fails so a failed job does not stick the new pick. */
    bool      bios_switch_uncommitted;
    char      bios_revert_path[512];
    /* Play blocked because saved BIOS is not linked — offer Generate / OpenBIOS. */
    bool      bios_play_modal_open;
    bool      setup_preparing;       // prepare/rebuild/toolchain job in flight
    /* PLAY was pressed and the launch work has not run yet (LngLaunchPending).
     * The work (image preparation, the mod commit) blocks the frame it runs
     * in, for seconds on some hosts, so it runs one frame after the button
     * was drawn greyed as "Launching...". */
    int       launch_pending;
    float     setup_prepare_pulse;   // 0..1 animation phase while preparing
    float     setup_prepare_fraction; // 0..1 real progress, or <0 for pulse-only
    char      setup_progress_title[128]; // progress modal title override
    char      setup_status[256];     // busy / result line under the wizard
    char      setup_error[LNG_SETUP_ERROR_CAP];
    // The error text the wizard last scrolled into view, and the frames it
    // still has to do so (launcher_model_setup_error_reveal).
    char      setup_error_revealed[LNG_SETUP_ERROR_CAP];
    int       setup_error_reveal_frames;
    bool      netplay_name_modal_open;
    bool      netplay_name_prompted;
    /* Why the last name was refused, shown inside the Player Name modal and
     * cleared as soon as the player edits the field. Set by the local check
     * (np->name_rejected) or by the server's `name_rejected` error. */
    char      netplay_name_error[128];
    /* The same, for the room title in the Host Lobby modal: a lobby name sits
     * in the browser in front of everyone shopping for a game, so it is
     * refused like a player name rather than masked. */
    char      netplay_host_name_error[128];
    bool      netplay_host_modal_open;
    bool      netplay_network_modal_open;
    bool      netplay_password_modal_open;
    bool      netplay_moderation_modal_open;
    /* The report dialog: which line, who said it, and what the reporter
     * chose. The mid is the whole referent -- the text is never carried. */
    bool      netplay_report_modal_open;
    char      netplay_report_mid[40];
    char      netplay_report_who[64];
    int       netplay_report_reason;
    char      netplay_report_note[512];
    char      netplay_report_status[160];
    bool      netplay_local_room;
    /* Which kind of netplay the player picked on LNG_VIEW_NETPLAY_MODE.
     * 0 = not chosen yet, 1 = LAN / Direct IP, 2 = online. The netplay page
     * reads it to decide whether the lobby-server half of itself is drawn at
     * all: a LAN player should not be looking at an online lobby list. */
    int       netplay_mode;
    int       netplay_selected_lobby;
    char      netplay_name_edit[64];
    char      netplay_lobby_url[256];
    char      netplay_host_name[96];
    char      netplay_host_password[64];
    char      netplay_host_port[16];
    char      netplay_host_ip[64];
    char      netplay_host_local_ip[64];
    int       netplay_local_address_count;
    RecompLauncherCNetplayLocalAddress
              netplay_local_addresses[LNG_NETPLAY_MAX_LOCAL_ADDRESSES];
    char      netplay_host_endpoint[96];
    bool      netplay_lan_only;   /* "LAN/Direct IP Only"; false = online / ICE path */
    bool      netplay_list_fresh; /* false → refresh lobby list on next Netplay draw */
    bool      netplay_direct_modal_open;
    /* Automatch. The accept gate is NOT a flag the UI owns -- it opens and
     * closes off automatch_state, so a peer's decline or a lapsed deadline
     * takes the modal down without the launcher having to be told twice.
     * This only tracks whether the popup has been opened for the current
     * gate, so ImGui::OpenPopup is called once rather than every frame. */
    bool      netplay_automatch_gate_open;
    /* The queue-type picker, drawn only when the server offers more than one. */
    bool      netplay_automatch_picker_open;
    char      netplay_direct_ip[64];
    char      netplay_direct_port[16];
    char      netplay_password[64];
    char      netplay_status[160];
    bool      netplay_lobby_settings_open;
    /* Host-authoritative mod picker for the open lobby (compact mods page). */
    bool      netplay_lobby_mods_open;
    int       netplay_lobby_input_delay; /* UI cache; engine clamps 2..20 */
    /* When false (default), host picks delay from max peer RTT at match start.
     * When true, netplay_lobby_input_delay is used as-is. */
    bool      netplay_manual_input_delay;
    /* Invent runway P (rollback). Engine clamps 2..16. */
    int       netplay_lobby_input_prediction;
    /* When false (default), host picks P from RTT at match start (rollback). */
    bool      netplay_manual_input_prediction;
    /* STUN / host external_ip cache for LAN lobby Public IP field. */
    char      netplay_public_ip[64];
    bool      netplay_public_ip_resolved;
    /* Lobby UDP SFU (online default). Not exposed in Lobby Settings; LAN clears. */
    bool      netplay_force_input_relay;
    bool      netplay_force_turn;
    /* One line of live host-relay state from the backend, for the ROOM panel. */
    char      netplay_relay_status[200];
    /* True = rollback invent path. The title may set the initial room mode. */
    bool      netplay_rollback;
    /* Host Lobby: desired max seats, 2..launcher_model_netplay_room_max_players. */
    int       netplay_host_max_players;
    /* Active room seat ceiling after create/join (0 = use
     * launcher_model_netplay_room_max_players). */
    int       netplay_lobby_max_slots;
    /* Lobby chat: the line being typed, and the seq of the newest line the
     * chat panel has scrolled to (so a new line scrolls the list once). */
    char      netplay_chat_edit[256];
    uint32_t  netplay_chat_seen_seq;
    uint32_t  netplay_chat_latest_seq; /* detects a cleared/restarted room log */
    int       netplay_room_tab;       /* 0 cartridges, 1 chat; title opt-in */
    bool      netplay_chat_focus; /* refocus the input after Enter sends */
    /* Server chat (per-game, on the lobby browser page): same three. */
    char      netplay_schat_edit[256];
    uint32_t  netplay_schat_seen_seq;
    bool      netplay_schat_focus;
    bool      defaults_modal_open;   // confirmed full-settings reset

    // Selected gamepad per player (when player_src == 2). pad_id is the live
    // SDL_JoystickID; name is cached for display if the device disconnects.
    uint32_t  player_pad_id[LNG_MAX_PLAYERS];
    char      player_pad_name[LNG_MAX_PLAYERS][64];
    // The pointer Type (RECOMP_LAUNCHER_SRC_MOUSE / _GUNCON) a seat chose, so
    // the Type list keeps it while the seat's Input is None. A seat whose
    // Input is the Mouse carries it in player_src itself; 0 = a pad Type.
    // Session state: a saved None seat has nothing in its port.
    int       port_pointer_type[LNG_MAX_PLAYERS];

    // rebind capture state machine
    bool      capturing;         // capturing a player button
    int       capture_btn;       // generic index into the active profile's ControllerSpec.buttons[] (0..button_count-1)
    int       capture_slot;      // alternate-bind slot being captured (0 always;
                                 // 1 only for consoles with two bind slots per
                                 // input — N64 input.cfg and PSX keybinds.ini)
    // When capturing, whether the GAMEPAD bind (button/axis) is being captured
    // instead of the keyboard scancode — Genesis has_pad_binds, and PSX's
    // Gamepad Bindings panel (per selected GUID).
    bool      capture_pad;
    // PSX Gamepad Bindings: sequential Map All Bindings walk (column-major
    // order in kPsxGamepadBindOrder). map_all_step indexes that order array.
    // map_all_wait_release ignores further presses until the whole pad is at
    // rest (all buttons up, all axes near center) so a held stick/button
    // cannot auto-bind the next slot on every AXIS_MOTION.
    bool      map_all_active;
    bool      map_all_wait_release;
    int       map_all_step;
    // A mouse button may be BOUND on stores that keep alternates (PSX). ImGui
    // opens capture on release, so the next down event is a deliberate bind.
    bool      capture_mouse_armed;
    bool      camera_capturing;  // capturing an enabled Voxel camera key
    int       capture_camera;    // LNG_CAMERA_* index
    bool      capture_assist;      // capture_btn indexes assist bindings
    bool      hk_capturing;      // capturing a system hotkey
    LngHotkey capture_hk;
    bool      hk_capture_pad;    // ...its controller shortcut, not its key
    uint32_t  hk_capture_buttons; // pressed so far, RECOMP_PAD_HOTKEY bits
    uint32_t  hk_capture_which;  // the pad they came from
    // Per-player bind-label display strings, indexed like capture_btn.
    // binds[] is slot 0 (the primary bind — every console); binds_alt[] is
    // slot 1, filled only by bind bridges with two slots per input (N64).
    char      binds[LNG_MAX_PLAYERS][LNG_MAX_BUTTONS][32];
    char      binds_alt[LNG_MAX_PLAYERS][LNG_MAX_BUTTONS][32];
    // Per-player GAMEPAD binding labels (has_pad_binds consoles only; e.g.
    // "dpup", "a", "leftx+", "(unbound)"). Parallel to binds[], filled by
    // launcher_binds.c's per-console bridge alongside the keyboard labels.
    char      pad_binds[LNG_MAX_PLAYERS][LNG_MAX_BUTTONS][32];
    char      pad_binds_alt[LNG_MAX_PLAYERS][LNG_MAX_BUTTONS][32];
    char      camera_binds[LNG_CAMERA_BIND_COUNT][32];
    char      hotkeys[LNG_HK_COUNT][32];    // [KeyMap] value strings, e.g. "Ctrl+R"
    const char* const* pad_hotkey_actions;  // GameInfo.pad_hotkey_actions
    uint32_t  hotkey_pad_mask;              // LngHotkey bits the host runs from a pad
    uint32_t  hotkey_pad[LNG_HK_COUNT];     // [PadMap] buttons, 0 = unbound
} LauncherModel;

// Build the model from the inbound C ABI structs. `initial_rom` may be NULL.
void launcher_model_init(LauncherModel* m,
                         const RecompLauncherCSettings* io,
                         const RecompLauncherCGameInfo* game,
                         const char* initial_rom);

// Free heap storage the model owns (content review buffers). Call once when
// the model is no longer used, and before launcher_model_init re-initialises a
// model that has run; init itself assumes fresh storage and does not free.
// Safe on a zeroed model and safe to call twice.
void launcher_model_release(LauncherModel* m);

// Copy settings back and remember a valid dashboard cartridge on every exit,
// including QUIT. Setup/disc hosts retain their explicit confirmation flow.
void launcher_model_commit(const LauncherModel* m, RecompLauncherCSettings* io);

// Adopt a newly-picked ROM path (from the native file dialog): updates the
// displayed file name / verification state.
void launcher_model_set_rom(LauncherModel* m, const char* path);
int launcher_model_rom_source_count(const LauncherModel* m);
bool launcher_model_rom_source_get(const LauncherModel* m, int index, RecompLauncherCRomSource* out);
bool launcher_model_rom_sources_ready(const LauncherModel* m);
void launcher_model_set_rom_source(LauncherModel* m, int index, const char* path);
bool launcher_model_save_import_get(const LauncherModel* m, int source, RecompLauncherCSaveImportPreview* out);
void launcher_model_save_import_preview(LauncherModel* m, int source, const char* path);
bool launcher_model_save_import_select_file(LauncherModel* m, int source, int file);
bool launcher_model_save_import_request_confirm(LauncherModel* m, int source);
bool launcher_model_save_import_confirm(LauncherModel* m, int source);
void launcher_model_save_import_finished(LauncherModel* m, int source, bool success);
void launcher_model_save_import_cancel(LauncherModel* m);
// Optional pack import. Uses the host callback; never changes ROM/disc state.
// Cancellation (NULL/empty path) is inert; a failed import keeps the last pack.
void launcher_model_import_dlc(LauncherModel* m, const char* path);
void launcher_model_import_dlcs(LauncherModel* m,const char* const* paths,size_t count);
bool launcher_model_set_system_media_key_path(LauncherModel* m,const char* path);

/* Online play needs an account, but a player already in a room is never moved
 * out of it to sign in. */
bool launcher_model_netplay_needs_signin(const LauncherModel* m);

// ---- multi-image disc roster (GameInfo.discs) ----------------------------
// Number of discs this build was made from. 0 or 1 => single-image title:
// the Disc Selection dropdown does not compose and the browse button carries
// no disc number.
int  launcher_model_disc_count(const LauncherModel* m);
// 0-based index of the selected roster slot, or -1 when there is no roster.
int  launcher_model_disc_selected(const LauncherModel* m);
// Disc number as printed on the media for slot `idx` (1-based). 0 when idx is
// out of range.
int  launcher_model_disc_number(const LauncherModel* m, int idx);
// Dropdown row text for slot `idx` — the host's label when it gave one, else
// "Disc <number>". Never NULL; "" when idx is out of range.
/* User-facing text for a lobby/launch error that concerns the host relay, or
 * NULL when `err` is not one. `ice_mode` selects ICE wording (no port forward
 * advice) over the legacy-port wording; relay_unavailable from a legacy server
 * keeps the legacy text. Pure; the returned string is static. */
const char* launcher_model_relay_error_text(const char* err, bool ice_mode);

const char* launcher_model_disc_label(const LauncherModel* m, int idx);
// Effective image path for slot `idx`: this run's browse-in when the player
// made one, otherwise the path the build was made against. "" out of range.
const char* launcher_model_disc_path(const LauncherModel* m, int idx);
// Select a disc: rebinds the ROM path (re-running verification against the
// new image) and records the choice in settings so it persists. Out-of-range
// indices are ignored; re-selecting the current disc is a no-op.
void launcher_model_select_disc(LauncherModel* m, int idx);

// ---- per-slot disc paths (setup wizard) ---------------------------------
// Bind one slot's image without changing which disc is selected. This is what
// the wizard's per-disc rows call: a player locating disc 3 is telling us
// where disc 3 lives, not asking to boot it. Binding the SELECTED slot also
// rebinds the ROM (and so re-runs verification), because for that slot the two
// are the same fact. An empty/NULL path clears the slot.
void launcher_model_set_disc_path(LauncherModel* m, int idx, const char* path);
// File NAME (no directory) the project was BUILT from for this slot, or "" when
// the host published no path. The developer's absolute path is meaningless on a
// player's machine, but the file name is exactly what they are looking for, so
// the wizard shows it as the hint for an unlocated disc.
const char* launcher_model_disc_suggested_name(const LauncherModel* m, int idx);
// True when slot idx has a path that exists on disk.
bool launcher_model_disc_ready(const LauncherModel* m, int idx);
// How many slots are ready — the "N of M selected" counter.
int  launcher_model_discs_ready_count(const LauncherModel* m);
// Fill unset slots by pattern-matching siblings of an already-located disc
// (".../Foo (Disc 1).cue" -> ".../Foo (Disc 2).cue", including the parent
// directory when the set is stored one folder per disc). Only writes slots
// that are currently empty, and only when the candidate exists. Returns how
// many slots were newly filled.
int  launcher_model_autofill_sibling_discs(LauncherModel* m);

// Full path of the currently selected ROM ("" when none).
const char* launcher_model_rom_path(const LauncherModel* m);

// Effective path returned to the host after a patch was prepared; otherwise
// the selected stock-ROM path.
const char* launcher_model_effective_rom_path(const LauncherModel* m);

// Patch selection and launch preparation. Selecting a patch enables it;
// clearing disables it. Preparation verifies the stock image, applies the
// patch into the host-provided cache, and records the effective SHA-1.
void launcher_model_set_rom_patch(LauncherModel* m, const char* path);
void launcher_model_clear_rom_patch(LauncherModel* m);
void launcher_model_toggle_rom_patch(LauncherModel* m);
bool launcher_model_prepare_rom_patch(LauncherModel* m);

// True iff a ROM is loaded and either every legacy fingerprint the game
// provides (CRC, SHA-256, SHA-1) matches or it is a supported rom_revisions
// entry. If the game provides no fingerprint at all, returns false (we can't
// vouch for an unknown ROM).
bool launcher_model_rom_verified(const LauncherModel* m);
int launcher_model_system_file_count(const LauncherModel* m);
bool launcher_model_system_file_get(const LauncherModel* m, int index,
                                   RecompLauncherCSystemFile* out);
bool launcher_model_set_system_file(LauncherModel* m, const char* id,
                                   const char* original_path);
bool launcher_model_system_files_ready(const LauncherModel* m);
// Why the provider's list cannot be used (a broken callback table or count, an
// unreadable row, two rows with one id), or NULL. Such a list is never ready.
const char* launcher_model_system_files_error(const LauncherModel* m);
// Files cannot be picked now (a game is running, or a launch or a setup job is
// under way): the pickers are greyed and a pick is refused.
bool launcher_model_system_files_locked(const LauncherModel* m);

// ---- the files a game needs, as every screen shows them ----
// Home, the System card and the script's report draw one of these; the words
// and the state are decided here, never by a screen.
typedef enum {
    LNG_FILE_MISSING = 0,   // nothing selected
    LNG_FILE_REFUSED,       // selected, not accepted
    LNG_FILE_READY,         // selected and verified
} LngFileState;
typedef struct LngFileRow {
    char id[64];            // the host's id; "rom" for the ROM row of Home
    char label[128];
    char path[1024];
    char name[256];         // file name, "(none)" without one
    char status[1024];      // the verdict: the host's words, or Ready/Required/Optional
    // The row the way Home draws the ROM: one marked line, then the reason. A
    // verdict that names the file already ("Some patch verified.") is the
    // headline itself; else the label is, over the verdict. On Home a verified
    // file says only that ("Patch verified."), its name being in the row.
    char headline[1024];
    char detail[1024];      // "" when the headline says it all
    char noun[32];          // what the Browse button calls it: "Browse For Patch"
    char patterns[256];     // comma-separated picker globs
    LngFileState state;
    bool required;
} LngFileRow;
bool launcher_model_system_file_row(const LauncherModel* m, int index, LngFileRow* out);
// Home's files in order: row 0 is the ROM, then every required system file when
// the console opts in (SystemProfile.home_system_files). Always at least 1.
int launcher_model_home_file_count(const LauncherModel* m);
bool launcher_model_home_file_get(const LauncherModel* m, int index, LngFileRow* out);
// Home has rows for this game's system files (the console opts in and the game
// declares a list).
bool launcher_model_home_offers_files(const LauncherModel* m);
// What a Browse button of Home does with its pick. False: no such row, or refused.
bool launcher_model_pick_home_file(LauncherModel* m, const char* id, const char* path);
// Which of Home's files keep Play off, with the reason of every refused one on
// its own line. False with "" when none does, or when Home only has the ROM
// (the ROM's own wording then stands).
bool launcher_model_home_files_blocker(const LauncherModel* m, char* out, size_t cap);
// The selected ROM or disc may be launched.
bool launcher_model_rom_ready(const LauncherModel* m);
// True when the game gives any fingerprint, i.e. an unverified ROM is refused.
bool launcher_model_rom_has_fingerprint(const LauncherModel* m);
// Short headline for m->rom_verdict ("ROM verified", "Wrong ROM", ...), using
// the game's rom_noun.
void launcher_model_rom_headline(const LauncherModel* m, char* out, size_t cap);
/* No file is picked, and this console's card says so neutrally
 * (SystemProfile.neutral_empty_card). */
bool launcher_model_empty_card(const LauncherModel* m);
/* The Region row of the Game card: a dash on an empty card, "" = no row. */
const char* launcher_model_region_label(const LauncherModel* m);
/* What the Save row of the Game card says below itself; "" = nothing. */
const char* launcher_model_save_status(const LauncherModel* m);
// Plain-text support report for the picked ROM: file, digests, verdict and
// what the build needs. Returns the length written (snprintf semantics).
int launcher_model_rom_report(const LauncherModel* m, char* out, size_t cap);

// ---- navigation ----
void launcher_model_set_view(LauncherModel* m, LngView v);
/* Cached host queries only. Imports are queued by the host, never executed
 * by the view-model or render backend. A BUSY job prevents launch. */
bool launcher_model_custom_content_available(const LauncherModel* m);
bool launcher_model_custom_content_busy(const LauncherModel* m);
bool launcher_model_custom_content_review_available(const LauncherModel* m);
bool launcher_model_custom_content_review_submit(LauncherModel* m);
bool launcher_model_custom_content_review_cancel(LauncherModel* m);
void launcher_model_custom_content_poll(LauncherModel* m);
bool launcher_model_custom_content_import(LauncherModel* m, const char* type_id,
                                         const char* source_path,
                                         const char* display_name);
bool launcher_model_custom_content_open_folder(LauncherModel* m,
                                              const char* entry_id);
/* Host rows are read only through these: each zeroes `out`, calls the host
 * callback when present and forces a terminator into every text field, so a
 * host that fills a fixed array completely cannot cause an over-read. */
bool launcher_model_custom_content_type_get(const LauncherModel* m, int index,
                                           RecompLauncherCCustomContentType* out);
bool launcher_model_custom_content_entry_get(const LauncherModel* m, int index,
                                            RecompLauncherCCustomContentEntry* out);
bool launcher_model_custom_content_option_get(const LauncherModel* m,
                                             const char* field_id, int index,
                                             RecompLauncherCCustomContentOption* out);
bool launcher_model_music_choice_get(const LauncherModel* m, int index,
                                     RecompLauncherCMusicChoice* out);
void launcher_model_open_config(LauncherModel* m, int player);  // -> Controller view
void launcher_model_begin_camera_capture(LauncherModel* m, int action);
void launcher_model_cancel_camera_capture(LauncherModel* m);

// ---- restore host-provided settings defaults ----
bool launcher_model_can_restore_defaults(const LauncherModel* m);
void launcher_model_request_restore_defaults(LauncherModel* m);
void launcher_model_restore_defaults(LauncherModel* m);
void launcher_model_cancel_restore_defaults(LauncherModel* m);

// ---- display settings ----
// Window scale, in whole native-size steps. LNG_WINDOW_SCALE_MAX bounds both
// the cycle's wrap and the dropdown's list, so the two can never offer
// different sets.
#define LNG_WINDOW_SCALE_MAX 6
void launcher_model_cycle_scale(LauncherModel* m);   // 1..LNG_WINDOW_SCALE_MAX wrap
void launcher_model_set_scale(LauncherModel* m, int scale);  // clamped
void launcher_model_toggle_filter(LauncherModel* m);
void launcher_model_cycle_scaling_filter(LauncherModel* m);
const char* launcher_model_scaling_filter_label(const LauncherModel* m);
void launcher_model_toggle_affine_filter(LauncherModel* m);
void launcher_model_toggle_frame_blend(LauncherModel* m);  // gated has_frame_blend
// Run-ahead depth, 0 (Off) .. RECOMP_LAUNCHER_RUN_AHEAD_MAX. Off by default:
// each frame of depth is a whole extra emulated frame plus a snapshot/restore,
// so it is opt-in rather than a cost every host pays. Set, not cycled -- the
// UI draws it as a dropdown, and the labels for each depth live with that
// control alongside every other choice list.
void launcher_model_set_run_ahead(LauncherModel* m, int frames);  // clamped, gated has_run_ahead
// ---- "Start from": what the next PLAY starts with ---------------------------
// Power on (the default), one of the title's save states or one of its
// replays. A per-launch choice: it is no setting and is not kept. The entries
// come from outside the model (the console's lister), newest first.
//
// 1 when the console's profile has the block (SystemProfile.start_from).
int  launcher_model_start_from_available(const LauncherModel* m);
// Replaces the list (at most LNG_START_MAX entries are kept) and goes back to
// Power on. notes may be NULL.
void launcher_model_set_start_entries(LauncherModel* m, const LauncherStartEntry* entries,
                                      int count, const LauncherStartNotes* notes);
int  launcher_model_start_count(const LauncherModel* m);
// NULL when idx is out of range.
const LauncherStartEntry* launcher_model_start_entry(const LauncherModel* m, int idx);
// The chosen entry, or -1 for Power on.
int  launcher_model_start_selected(const LauncherModel* m);
// Chooses entry idx; anything out of range is Power on. A save state made on
// another disc of the set also selects that disc, because the host loads the
// slot of the disc it boots. With "Record replay" (RECOMP_LAUNCHER_HAS_RECORD_REPLAY)
// choosing a save state or a replay unticks it: a recording starts at power-on.
void launcher_model_select_start(LauncherModel* m, int idx);
// With "Record replay" ticked, goes back to Power on; without that field, does
// nothing. Called before the list is drawn and before the hand-over, so a tick
// made after a choice wins.
void launcher_model_start_sync(LauncherModel* m);
// What PLAY hands to the host: LNG_START_POWER_ON, LNG_START_STATE with
// *slot (0-based), or LNG_START_REPLAY with *path (the replay file). slot and
// path may be NULL.
int  launcher_model_start_handover(const LauncherModel* m, int* slot, const char** path);
// "Record replay" for the next session (Settings.record_replay). Gated on
// has_record_replay; a host that does not offer it always gets 0 back, and
// Restore Defaults leaves the tick alone because it is not a preference.
void launcher_model_toggle_record_replay(LauncherModel* m);
// The checkbox is only meaningful before a session starts: while resuming an
// in-progress session (in_session / RESUME) the host cannot start recording,
// so it is hidden and the toggle is inert.
bool launcher_model_record_replay_available(const LauncherModel* m);
// Host-supplied tooltip, or NULL when the host left it empty (the UI then
// shows LAUNCHER_RECORD_REPLAY_TOOLTIP_DEFAULT through ui_text).
const char* launcher_model_record_replay_tooltip(const LauncherModel* m);
#define LAUNCHER_RECORD_REPLAY_TOOLTIP_DEFAULT \
    "Record this session's inputs to a replay file."
// The title's own writable folder, ending in its separator: where the launcher
// saves a fetched cover and a made icon. It is the folder of the host's
// settings file; a bare file name resolves to the current folder as it was when
// the model was built, as an absolute path. "" when there is no settings file
// or its folder cannot be resolved: the cover and icon buttons are then off.
const char* launcher_model_user_dir(const LauncherModel* m);
void launcher_model_toggle_widescreen(LauncherModel* m);  // gated
void launcher_model_toggle_adaptive_view(LauncherModel* m);  // gated; fixed aspect is retained
/* Unified Native / fixed widescreen / Adaptive control. Compatibility fields
 * (`widescreen`, `aspect_index`, `adaptive_view`) remain the host ABI, but UI
 * presents them as one mode instead of unrelated toggles. */
void launcher_model_cycle_view_mode(LauncherModel* m);
const char* launcher_model_view_mode_label(const LauncherModel* m);
void launcher_model_set_display_layout(LauncherModel* m, int index);
/* The name of the controller that the layout is about, while no visible player
 * has one (RecompLauncherCControllerType.second_screen); NULL: the row counts. */
const char* launcher_model_display_layout_waits_for(const LauncherModel* m);
/* True when the layout row leaves the Display card in the band that it shares
 * with Audio: it stands where the legacy filter row would. */
bool launcher_model_display_layout_in_band(const LauncherModel* m);
const char* launcher_model_display_layout_label(const LauncherModel* m);

// ---- widescreen extra cells (SystemProfile.video.widescreen_cells consoles,
// e.g. Genesis: N extra 8-px background cells rendered per side while
// widescreen is on). Clamped 1..16; no-op when the profile doesn't opt in. ----
void launcher_model_ws_cells_delta(LauncherModel* m, int delta);
const char* launcher_model_ws_cells_label(const LauncherModel* m);   // "8 cells"

// ---- active rebind vocabulary size for one player -------------------------
// The number of leading ControllerSpec.buttons[] entries the rebind page
// shows for `player` right now: on a profile with a custom pad-mode list
// (ControllerSpec.modes, e.g. Genesis 3-Button/6-Button) this follows the
// player's CURRENT mode's button_count; otherwise it is the profile's full
// button_count. Plus the host's virtual_button_count (mode-less profiles
// only). Always <= LNG_MAX_BUTTONS.
int launcher_model_active_button_count(const LauncherModel* m, int player);
// Label of rebind row `button`: the profile's button name, then the host's
// virtual button labels; "?" for anything out of range or unnamed.
const char* launcher_model_button_label(const LauncherModel* m, int button);

// ---- aspect ratio (PSX-style; only meaningful when aspect_mask != 0) ----
// Cycle through the OFFERED aspects only (4:3 always offered; 16:9/21:9 per
// aspect_mask). No-op when aspect_mask == 0 (legacy widescreen bool games).
void launcher_model_cycle_aspect(LauncherModel* m);
const char* launcher_model_aspect_label(const LauncherModel* m);  // "4:3 (Native)" etc.
bool launcher_model_aspect_offered(const LauncherModel* m, int index);  // 0=4:3,1=16:9,2=21:9

// ---- audio settings ----
void launcher_model_cycle_freq(LauncherModel* m);    // 32000/44100/48000
void launcher_model_volume_delta(LauncherModel* m, int delta);  // clamp to host maximum

// ---- deeper PSX-style settings (capability-gated; no-op / harmless when the
// corresponding has_* flag is false — callers should still gate the UI on the
// flag so the control isn't shown at all, per the legacy PSX launcher parity). ----
void launcher_model_cycle_window_size(LauncherModel* m);       // {960,1280,1600,1920} wrap
const char* launcher_model_window_size_label(const LauncherModel* m);  // "1280 x 960" (H follows aspect)
void launcher_model_toggle_renderer(LauncherModel* m);         // Software/OpenGL
const char* launcher_model_renderer_label(const LauncherModel* m);
/* List form of the same vocabulary, for hosts that draw a dropdown instead of
 * a cycle button. count/label_at follow the same precedence as the label
 * getter above; set_renderer clamps. */
int         launcher_model_renderer_count(const LauncherModel* m);
const char* launcher_model_renderer_label_at(const LauncherModel* m, int i);
void        launcher_model_set_renderer(LauncherModel* m, int index);
/* Whether the renderer row composes AT ALL. A host that declares renderer IDs
 * owns the count outright, so zero renderers hides the row instead of drawing
 * an empty dropdown; every host that declares no IDs is unaffected. Panels
 * gate on THIS, not on has_renderer alone. */
bool        launcher_model_renderer_offered(const LauncherModel* m);
/* The committed renderer's host-supplied ID ("software", "opengl", ...), i.e.
 * what the host's engine understands. "" when the host supplied no IDs.
 * set_renderer/toggle_renderer keep Settings.renderer_id in step with the
 * index, so a host reads back either one. set_renderer_id is the inverse: it
 * selects by name and is a no-op on a name the host never declared. */
const char* launcher_model_renderer_id(const LauncherModel* m);
void        launcher_model_set_renderer_id(LauncherModel* m, const char* id);
/* The host's one-line note for under the dropdown, or NULL. */
const char* launcher_model_renderer_note(const LauncherModel* m);
/* Normalize incoming renderer settings against the declared vocabulary.
 * launcher_model_init calls it; exposed so the settings-file cases (a file
 * predating renderer_id, an ID the host has since reordered, an empty
 * vocabulary) are testable without a full init. */
void launcher_model_apply_renderer_settings(LauncherModel* m);
void launcher_model_cycle_supersampling(LauncherModel* m);     // 1x..4x wrap
void launcher_model_toggle_automatic_quality(LauncherModel* m);
const char* launcher_model_supersampling_label(const LauncherModel* m);
/* Every label a cycle-button row can show: `label` of the current value, then
 * of each value `cycle` steps to, until a label repeats (at most
 * LNG_CYCLE_LABELS_MAX). Run on a scratch copy of the model -- the cycle and
 * label functions only touch m->s -- so the model is never changed. `visit`
 * gets each distinct label once. The settings page sizes a button to the
 * widest of them (docs/SETTINGS_STANDARD.md: controls sized to their labels).
 * Returns the number of labels visited. */
#define LNG_CYCLE_LABELS_MAX 64
int launcher_model_each_cycle_label(const LauncherModel* m,
                                    void (*cycle)(LauncherModel*),
                                    const char* (*label)(const LauncherModel*),
                                    void (*visit)(const char* label, void* ctx),
                                    void* ctx);
/* Internal resolution as a host-supplied LIST (Native / 720p / ... / Match
 * display). offered: has_supersampling and a non-empty vocabulary. The index
 * getters speak the vocabulary; set stores the entry's value, and a value
 * outside the vocabulary never becomes the selection. */
bool        launcher_model_internal_resolution_offered(const LauncherModel* m);
/* Rendering pipeline rows (Render thread / Present thread / Frame
 * generation): offered when the host sets has_render_pipeline and the
 * renderer is OpenGL (index 1). The two child rows are editable only while
 * Render thread is on. */
bool        launcher_model_render_pipeline_offered(const LauncherModel* m);
bool        launcher_model_render_pipeline_children_enabled(const LauncherModel* m);
int         launcher_model_internal_resolution_count(const LauncherModel* m);
const char* launcher_model_internal_resolution_label_at(const LauncherModel* m, int i);
int         launcher_model_internal_resolution_index(const LauncherModel* m);
const char* launcher_model_internal_resolution_label(const LauncherModel* m);
void        launcher_model_set_internal_resolution(LauncherModel* m, int i);
const char* launcher_model_internal_resolution_note(const LauncherModel* m);
/* Seed/validate Settings.internal_resolution against the vocabulary: a value
 * the host does not list (including unset) selects the first entry.
 * launcher_model_init calls it; exposed for tests. */
void        launcher_model_apply_internal_resolution_settings(LauncherModel* m);
void launcher_model_cycle_aa(LauncherModel* m);            // Off/2x/4x/8x (MSAA sample count)
const char* launcher_model_aa_label(const LauncherModel* m);
void launcher_model_toggle_texture_filter(LauncherModel* m);   // next value (host catalog, else Nearest/Bilinear)
/* A Settings.texture_filter value the row can show: kept when the host's
 * catalog offers it, else the catalog's first value (legacy hosts: 0/1). */
int  launcher_model_normalize_texture_filter(const LauncherModel* m, int value);
const char* launcher_model_texture_filter_label(const LauncherModel* m);
// FMV reconstruction: Nearest/Bilinear/Sharp/Bicubic (wraps).
void launcher_model_cycle_fmv_filter(LauncherModel* m);
const char* launcher_model_fmv_filter_label(const LauncherModel* m);
void launcher_model_set_shader_path(LauncherModel* m, const char* path);
void launcher_model_clear_shader_path(LauncherModel* m);
void launcher_model_cycle_screen_kind(LauncherModel* m);       // Raw/CRT/Composite/Trinitron
int launcher_model_screen_kind_count(const LauncherModel* m);
const char* launcher_model_screen_kind_name(const LauncherModel* m,int index);
void launcher_model_set_screen_kind(LauncherModel* m,int index);
const char* launcher_model_screen_kind_label(const LauncherModel* m);
void launcher_model_toggle_scanlines(LauncherModel* m);
void launcher_model_set_scanline_strength_pct(LauncherModel* m, int pct); // clamps 1..100
int  launcher_model_scanline_strength_pct(const LauncherModel* m);        // effective (seeds 50)
void launcher_model_toggle_frame_interp(LauncherModel* m);
void launcher_model_cycle_interp_fps(LauncherModel* m);        // {0,90,120,144,165,240} wrap
const char* launcher_model_interp_fps_label(const LauncherModel* m);  // "Display refresh"/"90 fps"
void launcher_model_toggle_spu_hq(LauncherModel* m);
// Local rewind on/off. Off by default: the ring holds whole-machine snapshots
// on a frame cadence, so it is opt-in rather than a cost every host pays.
void launcher_model_toggle_rewind_enabled(LauncherModel* m);
void launcher_model_cycle_rewind_depth(LauncherModel* m);
const char* launcher_model_rewind_depth_label(const LauncherModel* m);
void launcher_model_cycle_rewind_interval(LauncherModel* m);
const char* launcher_model_rewind_interval_label(const LauncherModel* m);
// Driver vsync at present time (gated on has_vsync): On -> Off -> Adaptive,
// wraps. Stored in Settings.vsync as RECOMP_LAUNCHER_VSYNC_*.
void launcher_model_cycle_vsync(LauncherModel* m);
// Binary On/Off flip for the legacy-surface checkbox (Adaptive counts as On).
void launcher_model_toggle_vsync(LauncherModel* m);
const char* launcher_model_vsync_label(const LauncherModel* m);
/* Set the exact state rather than cycling to it. Takes a
 * RECOMP_LAUNCHER_VSYNC_* value, not an index. */
void launcher_model_set_vsync(LauncherModel* m, int value);
/* The name of an enabled mod feature that presents with driver vsync off
 * (RecompLauncherCModFeature.forces_vsync_off), or NULL. While one is on,
 * the VSync row cannot apply, so it is drawn disabled with this as the
 * reason. The returned text stays valid until the next call. */
const char* launcher_model_vsync_forced_off_by(const LauncherModel* m);  // "On"/"Off"/"Adaptive"
void launcher_model_toggle_skip_fmv(LauncherModel* m);
void launcher_model_toggle_turbo_loads(LauncherModel* m);
void launcher_model_cycle_fullscreen(LauncherModel* m);        // Off -> Borderless -> Exclusive, wraps
const char* launcher_model_fullscreen_label(const LauncherModel* m);  // "Off"/"Borderless"/"Exclusive"
void launcher_model_set_fullscreen(LauncherModel* m, int mode);  // 0/1/2, clamped
void launcher_model_toggle_fullscreen(LauncherModel* m);       // binary on/off; kept for bool-style hosts
void launcher_model_cycle_language(LauncherModel* m);          // wraps over num_languages
const char* launcher_model_language_label(const LauncherModel* m);
void launcher_model_cycle_deadzone_pct(LauncherModel* m);      // 0..50 step 5, wraps; mirrors both players
const char* launcher_model_deadzone_pct_label(const LauncherModel* m);  // "37%"
void launcher_model_set_bios_path(LauncherModel* m, const char* path);
/* Request a BIOS change.
 * - OpenBIOS (empty path): always applies immediately when allowed — never
 *   requires Generate & rebuild.
 * - Retail already linked in this binary: hot-swap immediately.
 * - Retail valid but not linked yet: confirm Generate & rebuild. */
void launcher_model_request_bios_path(LauncherModel* m, const char* path);
/* Confirm accept: save pending BIOS and kick Generate & rebuild (no wizard). */
void launcher_model_bios_confirm_accept(LauncherModel* m);
void launcher_model_bios_confirm_cancel(LauncherModel* m);
/* Play clicked while setup_bios_needs_regen (or !ok with a saved path). */
void launcher_model_bios_play_prompt(LauncherModel* m);
void launcher_model_bios_play_use_openbios(LauncherModel* m);
void launcher_model_bios_play_generate(LauncherModel* m);
void launcher_model_bios_play_cancel(LauncherModel* m);
/* True when ROM/disc looks ready but BIOS needs Generate & rebuild. */
bool launcher_model_bios_blocks_play(const LauncherModel* m);
/* True when the host resolves a needs_regen BIOS itself (bios_prepare job):
 * the UI says "Prepare BIOS" and needs no disc / toolchain / rebuild. */
bool launcher_model_bios_prepare_available(const LauncherModel* m);
/* Copy for the BIOS prepare UI, with defaults when the host set none. */
const char* launcher_model_bios_prepare_title(const LauncherModel* m);
const char* launcher_model_bios_prepare_note(const LauncherModel* m);
const char* launcher_model_bios_prepare_button(const LauncherModel* m);

// ---- SRAM save management (Import/Clear; both back up to "<sram>.bak" first) ----
const char* launcher_model_native_save_path(const LauncherModel* m);
// The console keeps a save as a folder of files (SAVE_FOLDER): the host owns the saves behind the row.
bool launcher_model_save_is_folder(const LauncherModel* m);
// Inspect an already resolved UTF-8 path without querying/invalidation again.
long launcher_native_save_size(const char* path);
void launcher_model_import_sram(LauncherModel* m, const char* src);
void launcher_model_clear_sram(LauncherModel* m);
// The prompt for the file a picked image needs: its row (false = nothing is asked), and Cancel.
bool launcher_model_companion_row(const LauncherModel* m, LngFileRow* out);
void launcher_model_companion_cancel(LauncherModel* m);

// ---- PSX memory-card slots (SAVE_MEMCARD only; no-op guarded by slot range) ----
void launcher_model_set_memcard_path(LauncherModel* m, int slot, const char* path);
/* Host-managed path slots, distinct from PS1 inspection/formatting. A rejected
 * edit leaves Settings unchanged and supplies card_path_error[slot]. */
int launcher_model_host_card_slot_count(const LauncherModel* m);
int launcher_model_select_card_path(LauncherModel* m, int slot, const char* path,
                                    int create);
int launcher_model_import_card_path(LauncherModel* m,int slot,const char* source);
/* The optional members of RecompLauncherCCardPaths. Without enable_switch a
 * slot has no switch and counts as enabled (the path alone decides, as
 * before); with it, Settings.memcard_enabled[slot] decides, as on the
 * PlayStation card screen. Toggling is refused while in session. */
int launcher_model_host_card_has_switch(const LauncherModel* m);
int launcher_model_host_card_enabled(const LauncherModel* m, int slot);
void launcher_model_toggle_host_card(LauncherModel* m, int slot);
/* The first enabled host-card slot with a path whose card the host's
 * inspector reported invalid (it blocks PLAY), or -1. A disabled or empty
 * slot, or a host without an inspector, never blocks. */
int launcher_model_host_card_blocking_slot(const LauncherModel* m);
/* Re-inspect every host-card slot (before a launch: the file may have changed
 * since it was picked). No-op without an inspector or while in session. */
void launcher_model_refresh_host_cards(LauncherModel* m);
// Block bitmask (bit i = block i occupied) the Save panel paints for one slot:
// real inspect result, else blank for a freshly formatted card or for any slot
// on a host that inspects real cards, else the SaveProbeFn / placeholder path.
uint16_t launcher_model_memcard_blocks_used(const LauncherModel* m, int slot);
// Enable/disable one card slot (mirrors the legacy launcher's per-card switch;
// a disabled slot's SIO port reports no card present to the host once wired).
void launcher_model_toggle_memcard(LauncherModel* m, int slot);
// Slots the Save panel shows: the game's count, capped by the profile's.
int launcher_model_memcard_slot_count(const LauncherModel* m, int profile_slots);
// "New" action: format a real, mountable blank 128KB PS1 memory-card image at
// `path` (recompui_memcard_format_file(), memcard_format.h — no dependency on
// any host project's runtime headers), then adopt it as the slot's path. A
// no-op (path left untouched) if the format write fails.
void launcher_model_new_memcard(LauncherModel* m, int slot, const char* path);

// ---- PSX multitap (3+ player seats on the controller dashboard) ---------
// Available when the active profile is PSX and player_count >= 3. When off,
// visible_player_count clamps to 2 (native dual ports); netplay still uses
// full player_count / slot_count.
int  launcher_model_multitap_available(const LauncherModel* m);
int  launcher_model_multitap_enabled(const LauncherModel* m);
void launcher_model_toggle_multitap(LauncherModel* m);
int  launcher_model_visible_player_count(const LauncherModel* m);
unsigned launcher_model_connected_ports(const LauncherModel* m);
int  launcher_model_missing_controller(const LauncherModel* m);
/* Dashboard player tabs. How many tabs stand over the controller card: one
 * per visible player when the title shows two or more cards, on every
 * console. 0 means no strip and one card: a one-player title, or cards
 * hidden by lock_device. */
int  launcher_model_player_tabs(const LauncherModel* m);
/* Physical port for a dashboard tab, or -1 for an out-of-range tab. */
int  launcher_model_controller_port(const LauncherModel* m, int tab);
const RecompLauncherCFixedController* launcher_model_fixed_controller(
    const LauncherModel* m, int port);
/* The open tab, 0-based and always inside the strip: when Multitap is turned
 * off while a later player's tab is open, it reads as the last tab left. */
int  launcher_model_player_tab(const LauncherModel* m);
void launcher_model_set_player_tab(LauncherModel* m, int player);
/* 1 when the console's profile asks for the tabbed dashboard
 * (ControllerSpec.player_tabs): the controller card and the memory-card block
 * are one width, the card carries its pad type and device as two lists, and
 * the memory cards are tabs. It holds for a one-player title too, which has
 * no player strip (launcher_model_player_tabs is 0) and one card. */
int  launcher_model_dashboard_tabbed(const LauncherModel* m);
/* Whether the seat names a controller that is not there now. Only a console
 * with a Type list or with an Input list of physical devices can tell. */
int  launcher_model_device_missing(const LauncherModel* m, int player);
int  launcher_model_dashboard_deadzone(const LauncherModel* m, int player);
/* Memory-card tabs of the tabbed dashboard: one per card slot of the
 * console's profile (SaveSpec.slots), 0 when the cards are not tabs. */
int  launcher_model_card_tabs(const LauncherModel* m);
/* The open card tab, 0-based and always inside the strip. */
int  launcher_model_card_tab(const LauncherModel* m);
void launcher_model_set_card_tab(LauncherModel* m, int slot);
/* Player-seat ceiling for a netplay room this title hosts, 2..
 * RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS. lan_only != 0 asks for a LAN / Direct
 * IP room. The backend's create_max_slots answers when it has one (>= 2);
 * otherwise it is player_count (min 2) -- the older rule, unchanged. It is a
 * NETPLAY ceiling only: it never adds controller cards (player_count / the
 * visible count above stay the local-pad numbers). */
int  launcher_model_netplay_room_max_players(const LauncherModel* m, int lan_only);
/* DualShock-on-tap hack UI (PSX, player_count >= 3). */
int  launcher_model_multitap_analog_available(const LauncherModel* m);
int  launcher_model_multitap_analog_enabled(const LauncherModel* m);
void launcher_model_toggle_multitap_analog(LauncherModel* m);
int  launcher_model_virtual_stylus_available(const LauncherModel* m);
int  launcher_model_virtual_stylus_enabled(const LauncherModel* m);
void launcher_model_toggle_virtual_stylus(LauncherModel* m);

// ---- Controller accessory (pak) ports --------------------------------------
// How many controller ports offer a pak slot: the number of controllers the
// launcher draws, gated by whether this console's pads have an accessory slot
// at all (ControllerSpec.has_pak — N64) or only by what the host declared
// (GameInfo.tpak_slots — every other console, which declares none). 0 means
// no port takes a pak, and every setter below is a no-op. This is the ONE
// range those setters accept; panels ask it rather than recomputing it.
int  launcher_model_pak_ports(const LauncherModel* m);

// ---- N64 Transfer Pak slots (pak ports only; no-op guarded by slot range) ----
// Adopt a GB cartridge ROM for one port's Transfer Pak. Re-runs the host's
// tpak_inspect_cb (when set) to refresh the card's label/trainer/tint facts,
// and enables the slot (inserting a cart = wanting it on, the SS Anne rule).
void launcher_model_set_tpak_rom(LauncherModel* m, int slot, const char* path);
// Eject the cartridge (clears rom+save paths and the inspect facts).
void launcher_model_clear_tpak(LauncherModel* m, int slot);
// Point the slot at a different battery-save file; re-inspects.
void launcher_model_set_tpak_save(LauncherModel* m, int slot, const char* path);
// Enable/disable the pak on that port (a disabled pak reports absent).
void launcher_model_toggle_tpak(LauncherModel* m, int slot);
// True when the slot is enabled (resolves the tri-state tpak_enabled field:
// >0 on, <0 off, 0 unset => on iff a cartridge is inserted).
bool launcher_model_tpak_enabled(const LauncherModel* m, int slot);
unsigned launcher_model_n64_pak_options(void);
int launcher_model_n64_pak_kind(const LauncherModel* m, int port);
void launcher_model_set_n64_pak_kind(LauncherModel* m, int port, int kind);

// ---- audio output device (num_audio_devices only) ----
// Adopt a device by its host-enumerated display name; NULL/"" => system
// default. The label helper renders the current pick for the dropdown.
void launcher_model_set_audio_device(LauncherModel* m, const char* name);
const char* launcher_model_audio_device_label(const LauncherModel* m);

// ---- Optional host-defined presets ----
int launcher_model_preset_count(const LauncherModel* m);
/* Terminated copy of preset `index` (see the custom-content row getters). */
bool launcher_model_preset_get(const LauncherModel* m, int index,
                               RecompLauncherCModPreset* out);
int launcher_model_apply_preset(LauncherModel* m, const char* id);
/* After a successful install_archive: the Mods page says the provider's
 * install_notice (what was left out), else `installed`. */
void launcher_model_note_mod_installed(LauncherModel* m, const char* installed);
int launcher_model_store_preset(LauncherModel* m, const char* id,
                               const char* name, int capture_current);
int launcher_model_delete_preset(LauncherModel* m, const char* id);
// ---- MSU-1 (only when msu1_supported) ----
int launcher_model_set_msu1_pack(LauncherModel* m, const char* id);
void launcher_model_toggle_msu1(LauncherModel* m);
void launcher_model_set_msu1_dir(LauncherModel* m, const char* dir);

// ---- NES-style settings (capability-gated like the PSX deep set) ----
void launcher_model_toggle_integer_scale(LauncherModel* m);   // gated has_integer_scale

// ---- cartridge light sensor (all gated on has_solar_sensor) ----------------
// The postal code is stored verbatim apart from trimming: validating which
// codes exist is the host's job (it owns the geocoder), and rejecting them here
// would just mean two places disagreeing about what is valid.
void launcher_model_set_solar_zip(LauncherModel* m, const char* zip);
void launcher_model_set_solar_country(LauncherModel* m, const char* country);
void launcher_model_set_solar_source(LauncherModel* m, int source);     // 0 live, 1 manual
void launcher_model_set_solar_manual_step(LauncherModel* m, int step);  // clamped 0..8
void launcher_model_set_solar_full_sun(LauncherModel* m, int wm2);      // clamped 300..1200
void launcher_model_toggle_hdpack(LauncherModel* m);          // gated hdpack_supported
void launcher_model_set_hdpack_dir(LauncherModel* m, const char* dir);
// Password/mantra save: reload m->password_text from password_save_path, and
// commit new text back to it (single line; file created if absent).
void launcher_model_password_reload(LauncherModel* m);
void launcher_model_password_commit(LauncherModel* m, const char* text);
// Zapper switches (gated m->zapper). Persist immediately through
// launcher_binds' [zapper] section writer, mirroring how rebinds persist.
void launcher_model_toggle_zapper_mouse(LauncherModel* m);
void launcher_model_toggle_zapper_crosshair(LauncherModel* m);

// ---- MSU-1 IPS auto-patching (dashboard GAME-panel "Patch ROM"/"Skip") ----
// Apply msu1_patch_path onto the currently loaded (vanilla) ROM, writing
// "<stem>.msu1.<ext>" beside it, then adopt the patched file as the current
// ROM (re-verifies CRC/SHA, same as launcher_model_set_rom). No-op unless
// msu1_patch_available is true.
void launcher_model_apply_msu1_patch(LauncherModel* m);
// Hide the "MSU-1 patch available" prompt for the rest of this run (does not
// persist to disk — the prompt returns next launch unless the patch is
// actually applied). No-op if the prompt wasn't showing.
void launcher_model_skip_msu1_patch(LauncherModel* m);

// ---- controllers ----
// PSX-style pad mode: 1=Analog, 2=D-Pad, 3=neGcon (PSX only). Gated: no-op
// when !pad_mode_selectable (mode is locked). Mode 0 (Hybrid) is NOT
// selectable — it is a mod-only mode requested at runtime by a trusted game
// plugin — so a stale persisted 0 snaps to Analog. A keyboard seat may pick
// D-Pad or neGcon, not Analog. A neGcon seat keeps its pad type when its input
// source changes.
void launcher_model_set_pad_mode(LauncherModel* m, int player, int mode);
void launcher_model_cycle_player_src(LauncherModel* m, int player); // Input: None/Kbd/Pad, or None/Mouse for a pointer Type
// 1 when this profile offers the mouse source (player_src 3,
// RECOMP_LAUNCHER_SRC_MOUSE): only PSX, for the PS1 Mouse port device.
// Elsewhere set_source maps 3 to None and the label reads "None".
int launcher_model_mouse_source_available(const LauncherModel* m);
int launcher_model_mouse_pair_available(const LauncherModel* m);
int launcher_model_mouse_pair_port(const LauncherModel* m);
int launcher_model_mouse_pair_pad_seat(const LauncherModel* m);
void launcher_model_set_mouse_pair_port(LauncherModel* m, int port);
void launcher_model_set_primary_source(LauncherModel* m, int kind,
                                       uint32_t id, const char* name, const char* guid);
// 1 when this profile offers the light-gun source (player_src 4,
// RECOMP_LAUNCHER_SRC_GUNCON): only PSX, for the Namco GunCon aimed by the
// host pointer. Elsewhere set_source maps 4 to None and the label reads "None".
int launcher_model_guncon_source_available(const LauncherModel* m);
// 1 for the sources that take the host pointer (PS1 Mouse, GunCon). Only one
// seat at a time may hold one: they would share the same pointer.
int launcher_model_source_is_pointer(int kind);
// 1 when this profile offers the neGcon pad type (pad_mode 3,
// RECOMP_LAUNCHER_PAD_MODE_NEGCON): only PSX. Elsewhere a 3 reads as Analog.
int launcher_model_negcon_mode_available(const LauncherModel* m);
// 1 when this profile offers the held-analog DualShock (pad_mode 4,
// RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD): only PSX, and only when the host
// implements it. Elsewhere a 4 reads as the first pad type.
int launcher_model_analog_hold_mode_available(const LauncherModel* m);

// ---- Type (emulated device) and Input (physical device) --------------------
// A seat's TYPE is the device the console sees in its port: a pad type
// (ControllerSpec.modes, else the legacy Analog/D-Pad set; plus the neGcon on
// PSX) or a port device the host mouse drives (PSX: PS1 Mouse, GunCon). Its
// INPUT is the physical host device: None, Keyboard, a gamepad, or -- only
// for a pointer type -- the Mouse. Storage is unchanged: a pad type is
// pad_mode[], a pointer type is player_src 3/4, so settings written when
// the pointer devices sat in the Input list load into the same choice.
// A console without pad types and pointer devices has an empty Type list.
typedef struct LauncherPortType {
    int         pad_mode;  // pad_mode a pad type stores; -1 for a pointer type
    int         pointer;   // RECOMP_LAUNCHER_SRC_MOUSE/_GUNCON; 0 for a pad type
    const char* label;
    const char* help;      // tooltip; NULL when none
} LauncherPortType;
#define LNG_PORT_TYPE_MAX 12
// Fill `out` (may be NULL) with up to `max` entries; returns the full count.
// A title-locked pad type is ONE entry naming the locked device.
int launcher_model_port_types(const LauncherModel* m, LauncherPortType* out, int max);
int launcher_model_player_port_types(const LauncherModel* m, int player, LauncherPortType* out, int max);
// Index of the seat's Type in that list; -1 when the stored value is not one.
int launcher_model_port_type_index(const LauncherModel* m, int player);
// The Type list's closed-box text for the seat ("—" when none matches).
const char* launcher_model_port_type_label(const LauncherModel* m, int player);
// NULL when entry `index` may be chosen for the seat; otherwise why not.
const char* launcher_model_port_type_unavailable(const LauncherModel* m, int player, int index);
// Choose entry `index`. A pointer type makes the Mouse the seat's Input; a
// pad type chosen while the seat holds the Mouse makes the Keyboard its
// Input. Refused (no change) when port_type_unavailable says why.
void launcher_model_set_port_type(LauncherModel* m, int player, int index);
// RECOMP_LAUNCHER_SRC_MOUSE/_GUNCON while the seat's Type is a pointer
// device (Input Mouse or None); 0 for a pad type.
int launcher_model_port_type_pointer(const LauncherModel* m, int player);
// 1 when `option` is a controller-device option (device_option) for the
// seat's current Type; 0 for an ordinary option or another Type's.
int launcher_model_device_option_shown(const LauncherModel* m, int player,
                                       const RecompLauncherCModOption* option);
// 1 when the Input "Mouse" may be chosen for the seat; 0 while another
// visible seat's pointer device already holds the host mouse.
int launcher_model_pointer_free_for(const LauncherModel* m, int player);
// The Input pick of the device lists: seat 0 of a one-card PSX title goes
// through launcher_model_set_primary_source (PS1 Mouse + pad), every other
// seat through launcher_model_set_source.
void launcher_model_choose_source(LauncherModel* m, int player, int kind,
                                  uint32_t pad_id, const char* pad_name,
                                  const char* pad_guid);

void launcher_model_deadzone_delta(LauncherModel* m, int player, int delta);
/* Absolute set, for a drag slider rather than a +/- stepper. Clamped 0..100,
 * and to whole percent: the value the runner consumes is a raw stick radius
 * derived from it, so a fractional percent would not survive the round trip. */
void launcher_model_set_deadzone(LauncherModel* m, int player, int pct);
// Set the input source explicitly (used by the device dropdown). kind: 0 None,
// 1 Keyboard, 2 Gamepad, 3/4 the host Mouse driving a PS1 Mouse/GunCon Type
// (PSX only; None elsewhere). For gamepad, pass the SDL id + display name + GUID
// (GUID may be NULL/empty; then player_gamepad_guid[player] is cleared).
void launcher_model_set_source(LauncherModel* m, int player, int kind,
                               uint32_t pad_id, const char* pad_name,
                               const char* pad_guid);
struct LauncherPad;
void launcher_model_set_physical_source(LauncherModel*,int,const struct LauncherPad*);
void launcher_model_sync_physical_sources(LauncherModel*,const struct LauncherPad*,int);

// ---- mouse controls (has_mouse_controls games only; no-op otherwise) --------
// Select the player-0 keyboard source with mouse-aim on (enabled != 0) or off
// (enabled == 0). Sets player_src[0] = Keyboard via launcher_model_set_source
// and records mouse_enabled. No-op unless has_mouse_controls.
void launcher_model_set_mouse_source(LauncherModel* m, int enabled);
// Set the mouse aim sensitivity; clamped to [0.01, 0.50].
void launcher_model_set_mouse_sensitivity(LauncherModel* m, float value);
void launcher_model_toggle_mouse_invert_x(LauncherModel* m);
void launcher_model_toggle_mouse_invert_y(LauncherModel* m);
// Bind mouse button `which` (0 Left, 1 Right, 2 Middle) to a button index into
// the active profile's ControllerSpec.buttons[] (0..button_count-1), or -1 for
// none. Out-of-range `which` is a no-op.
void launcher_model_set_mouse_bind(LauncherModel* m, int which, int button_index);

// ---- controller motion (has_gyro_controls games only) ---------------------
// Set the host-owned angular-rate multiplier; clamped to [0.25, 4.00].
void launcher_model_set_gyro_sensitivity(LauncherModel* m, float value);

// ---- first-run setup wizard ----
// True when the wizard should ask only for BIOS/disc confirmation: prepare
// callbacks exist (codegen host) but prepare_required_before_continue is 0
// because generated sources / a full build are already present. Cleared
// disc.cfg / BIOS paths reopen the wizard without the Generate & rebuild page.
bool launcher_model_setup_media_confirm_only(const LauncherModel* m);
// True when the BIOS the player picked inside the wizard is a valid retail dump
// with no backend linked in this binary — the wizard keeps its disc rows and
// swaps its primary button (Confirm / Continue) for Generate & rebuild.
bool launcher_model_setup_needs_bios_regen(const LauncherModel* m);
// Why that Generate & rebuild cannot run yet (tooltip text), or NULL when it
// can. NULL also when no BIOS regen is pending at all.
const char* launcher_model_setup_bios_regen_blocker(const LauncherModel* m);
bool launcher_model_can_start_bios_regen(const LauncherModel* m);
// Kick generate (+ chained rebuild) for the staged BIOS from inside the wizard.
// No-op unless launcher_model_can_start_bios_regen.
void launcher_model_setup_start_bios_regen(LauncherModel* m);
// True when required BIOS + ROM/disc paths are present (readable), and when
// prepare_required_before_continue is set, prepare (+ chained rebuild) has
// succeeded. Fingerprint mismatch is allowed here.
bool launcher_model_can_finish_setup(const LauncherModel* m);
// True when BIOS (if required) and ROM/disc are ready to launch (incl. fingerprint).
bool launcher_model_can_launch(const LauncherModel* m);
/* Zero-based first Transfer Pak blocking Play, or -1. */
int launcher_model_tpak_blocking_port(const LauncherModel* m);
void launcher_model_refresh_tpak_files(LauncherModel* m);
bool launcher_model_tpak_file_readable(const char* path);
// Dashboard Mods entry requires a fully verified disc and no regional handoff.
bool launcher_model_can_open_mods(const LauncherModel* m);
// A file that the host accepts (rom_identify gave a reason, disc_verify verdict 2) but checks in full only on Play.
bool launcher_model_disc_checked_on_play(const LauncherModel* m);

// The PLAY press, in three frames. The launch work blocks the frame it runs
// in: the window does not repaint until it returns. Run in the frame of the
// click, the player saw a PLAY button that did nothing for as long as the work
// took. So the click only asks, the next frame draws the button greyed with
// "Launching...", and the frame after that does the work while that picture
// is on screen.
typedef enum {
    LNG_LAUNCH_IDLE = 0,       // nothing asked
    LNG_LAUNCH_ANNOUNCE = 1,   // asked; the next button drawn is "Launching..."
    LNG_LAUNCH_RUN = 2,        // "Launching..." was drawn; the work runs next
    LNG_LAUNCH_WORKING = 3,    // the work was handed out, or it launched
} LngLaunchPending;
// The click. No effect while a launch is already pending.
void launcher_model_launch_request(LauncherModel* m);
// True from the click until launcher_model_launch_finish(): draw the button
// greyed, labelled "Launching...", and take no second click.
bool launcher_model_launch_announced(const LauncherModel* m);
// Call once per frame, before the button is drawn. Returns true exactly once
// per request: in the first frame after a frame that drew "Launching...".
// The caller then does the launch work and calls launcher_model_launch_finish.
bool launcher_model_launch_due(LauncherModel* m);
// The work is over. launched=false returns the button to PLAY (the work
// refused and has said why); launched=true keeps "Launching..." for the frames
// the window still lives.
void launcher_model_launch_finish(LauncherModel* m, bool launched);
// True when the mounted disc is OK for online (TOC/cue policy + content).
// Non-disc games (verify.mode!=1) always return true when netplay is supported.
bool launcher_model_netplay_disc_ok(const LauncherModel* m);
// The mark of the disc panel's Serial row: a tick only for a serial that was
// read from the disc and that the host did not call unlisted. A host that
// does not say whether the serial is listed keeps the old rule (any serial
// read is a tick).
bool launcher_model_disc_serial_ok(const LauncherModel* m);
// True when the disc is refused and its serial is the reason: the verdict is
// "bad" and the host called the serial unlisted. The Serial row's cross is
// then drawn in the headline's red; a cross on a row that is not the reason
// (the online-play Tracks row, a file that did not open) keeps the amber.
bool launcher_model_disc_serial_refused(const LauncherModel* m);
// The line under the disc panel's checklist, or "" when there is nothing to
// say. For a disc whose serial the build does not list it names the disc's
// serial and what the build needs, and *wrong_disc is set: that is why the
// disc is refused, so the host's online-play note (which is true of such a
// disc too, and is not the reason) is not shown. Otherwise it is that note,
// for a title with netplay whose disc is not valid for online play.
// `buf` holds the line; the return value points into it.
const char* launcher_model_disc_note(const LauncherModel* m, char* buf, size_t cap,
                                     bool* wrong_disc);
// The wrong-disc sentence is drawn under the disc card's checklist, and on a
// small window the card ends below the window's edge. True for
// LNG_DISC_NOTE_REVEAL_FRAMES calls after that sentence becomes a new one:
// the dashboard, which calls this once per frame it draws the card, then
// scrolls the sentence into view if it is not, and leaves the scroll to the
// player afterwards. Choosing a disc makes the next sentence a new one, also
// when its words are the same. False while there is no such sentence; the
// online-play note alone is not brought into view.
#define LNG_DISC_NOTE_REVEAL_FRAMES 2
bool launcher_model_disc_note_reveal(LauncherModel* m);
// How far a scrolling region has to move so that an item is in view with
// `margin` around it: 0 when it is in view already, positive to scroll down
// (the item is below the view), negative to scroll up. An item taller than
// the view is moved only as far as keeps its top in view. All four edges are
// in the same coordinates (the screen's).
float launcher_model_scroll_into_view(float item_top, float item_bottom,
                                      float view_top, float view_bottom, float margin);
// Refresh the empty-path offer, then re-run bios_verify_cb against m->s.bios_path.
// Draw-time queries use the cached offer and do not call the host verifier.
// Empty path means "bundled BIOS" — OK unless the host verifier refuses "".
void launcher_model_refresh_bios_status(LauncherModel* m);
// True when this build runs with no BIOS file chosen: it holds a BIOS of its
// own (OpenBIOS on the PlayStation). The host says so by accepting an empty
// BIOS path. A build that needs the player's own image refuses the empty path,
// and the launcher then offers no "Use OpenBIOS" and does not call the BIOS
// optional. With no host to ask, or one that does not answer, it is true: the
// words stay as they were.
bool launcher_model_bundled_bios_offered(const LauncherModel* m);
// True when the setup window's Generate must wait for a BIOS: the build holds
// none of its own and the player has not chosen one that is usable ("OK", or
// one that Generate will build in). Confirm waits for the same.
bool launcher_model_setup_bios_blocks_generate(const LauncherModel* m);
// The SYSTEM card / BIOS state applies to this image (has_bios and the host
// did not say the selected image needs none).
/* Settings > System is drawn: a host system-file provider (GameInfo.system_files,
 * e.g. a fixed-content executable's patch), required media keys, host system
 * controls, or a BIOS that applies. An ordinary game has none of them. */
bool launcher_model_system_page_offered(const LauncherModel* m, int host_control_fields);
bool launcher_model_bios_applies(const LauncherModel* m);
// A BIOS is required for the selected image and none usable is present:
// PLAY is disabled and the dashboard shows the "required" notice.
bool launcher_model_bios_missing(const LauncherModel* m);
// Kick a host prepare_disc job on a background thread. No-op if no callback
// or a job is already running. On success adopts the resulting disc path.
// When rebuild_after_prepare is set, automatically chains into rebuild.
void launcher_model_start_prepare_disc(LauncherModel* m, const char* source_path);
/* Start a staged original-media selection after the frame's provider reads.
 * The existing preparation lifecycle retains the model until completion. */
void launcher_model_start_pending_prepare(LauncherModel* m);
bool launcher_model_prepare_can_cancel(const LauncherModel* m);
bool launcher_model_prepare_cancel_requested(const LauncherModel* m);
void launcher_model_cancel_prepare(LauncherModel* m);
/* Validate/apply before changing a host-backed slot. Failure leaves its
 * previous configuration intact and stores the host's actionable error. */
bool launcher_model_set_peripheral(LauncherModel* m, int slot,
                                  const RecompLauncherCPeripheralConfig* config);
/* Run the host's bios_prepare_with_progress for the staged BIOS (progress
 * modal only; wizard resumes after). No-op without the callback. */
void launcher_model_begin_bios_prepare(LauncherModel* m);
void launcher_model_import_mod_resource(LauncherModel* m, const char* package_id,
                                       const char* feature_id, const char* resource_id,
                                       const char* source_path);
/* Start a queued resource import after the frame's provider reads finish.
 * The model/provider remain borrowed until poll_prepare_disc clears busy. */
void launcher_model_start_pending_mod_import(LauncherModel* m);
// Kick rebuild_with_progress alone (same busy UI as prepare).
void launcher_model_start_rebuild(LauncherModel* m);
// Confirm + kick pgo_optimize_with_progress (instrument → train → use rebuild).
void launcher_model_request_pgo_optimize(LauncherModel* m);
void launcher_model_pgo_confirm_accept(LauncherModel* m);
void launcher_model_pgo_confirm_cancel(LauncherModel* m);
void launcher_model_request_fmv_timing_optimize(LauncherModel* m);
void launcher_model_fmv_timing_confirm_accept(LauncherModel* m);
void launcher_model_fmv_timing_confirm_cancel(LauncherModel* m);
// Poll prepare/rebuild job; call once per frame while setup_preparing.
// When a prepare fails, the disc check runs again for the selected file: a
// setup host answers "bad" for a file its own check refused, so the disc
// panel does not say "Disc verified" above setup's refusal.
void launcher_model_poll_prepare_disc(LauncherModel* m);
// The wizard's error text is drawn under its last step, and the wizard can be
// taller than its window. True for LNG_SETUP_ERROR_REVEAL_FRAMES calls after
// the error text becomes a new one: the wizard, which calls this once per
// frame it draws, then scrolls its end into view. An error that was cleared
// and comes back counts as new. False while there is no error.
bool launcher_model_setup_error_reveal(LauncherModel* m);
// True while the disc panel's "bad" verdict for the selected file comes from
// setup's refusal of it (the failed prepare), and not from the game program's
// own check of the header and the serial. The panel's rows for the serial,
// the region and the header are then all true and none of them is the reason.
bool launcher_model_disc_refused_by_setup(const LauncherModel* m);
// Dismiss the wizard once can_finish_setup is true (keeps dashboard).
void launcher_model_finish_setup(LauncherModel* m);

// ---- skip-on-boot (footer switch + confirm modal) ----
void launcher_model_request_skip_toggle(LauncherModel* m); // opens modal when enabling
void launcher_model_skip_confirm(LauncherModel* m);
void launcher_model_skip_cancel(LauncherModel* m);

// ---- rebind capture (player buttons) ----
// `b` is a generic index into the active profile's ControllerSpec.buttons[]
// (0..button_count-1) — NOT necessarily an LngButton value once the active
// system isn't SNES-shaped (e.g. PSX has 16 buttons).
void launcher_model_begin_capture(LauncherModel* m, int b);
// Same, targeting an explicit alternate-bind slot (0/1). Plain
// launcher_model_begin_capture() is slot 0. Only consoles whose bind bridge
// stores two slots per input (N64) show slot-1 chips.
void launcher_model_begin_capture_slot(LauncherModel* m, int b, int slot);
// Write one bind slot (0 primary, 1 alternate) for stores that keep two.
void launcher_binds_set_button_slot(LauncherModel* m, int player, int b,
                                    int slot, int scancode);
// Begin capturing the GAMEPAD bind (button or axis) for button `b` instead of
// a keyboard scancode. Used by Genesis has_pad_binds and the PSX Gamepad
// Bindings panel. Esc cancels.
void launcher_model_begin_pad_capture(LauncherModel* m, int b);
// PSX: start Map All Bindings (walk kPsxGamepadBindOrder, one capture each).
void launcher_model_begin_map_all(LauncherModel* m);
// After a successful pad capture during Map All: advance or finish.
void launcher_model_map_all_advance(LauncherModel* m);
void launcher_model_begin_assist_capture(LauncherModel* m, int action,
                                         bool gamepad);
void launcher_model_set_captured_key(LauncherModel* m, int scancode);
void launcher_model_set_captured_pad(LauncherModel* m, int encoded_binding);
/* Encode a single captured assist button. One action may opt into a direct
 * single-button encoding; other actions retain their implicit Select chord. */
int launcher_model_assist_pad_button_capture_binding(
    const LauncherModel* m, int action, int button);
void launcher_model_reset_player_bindings(LauncherModel* m, int player);
void launcher_model_reset_assist_bindings(LauncherModel* m);
void launcher_model_cancel_capture(LauncherModel* m);
// ---- hotkey capture ----
void launcher_model_begin_hk_capture(LauncherModel* m, LngHotkey h);
// Controller shortcut capture. Buttons are added while the player presses them
// and the first release ends it: returns true with the finished combination.
// A lone game button gets Select added, so it cannot fire during play; Select
// alone is not a shortcut and keeps listening.
void launcher_model_begin_hk_pad_capture(LauncherModel* m, LngHotkey h);
bool launcher_model_hk_pad_button(LauncherModel* m, uint32_t which, uint32_t bit,
                                  bool down, uint32_t* finished);
void launcher_model_cancel_hk_capture(LauncherModel* m);

// ---- display-string helpers (single source of truth across backends) ----
const char* launcher_model_scale_label(const LauncherModel* m);        // "3x"
const char* launcher_model_freq_label(const LauncherModel* m);         // "44100 Hz"
const char* launcher_model_player_src_label(const LauncherModel* m, int player);
const char* launcher_button_name(LngButton b);
const char* launcher_hotkey_name(LngHotkey h);
const char* launcher_view_name(LngView v);

#ifdef __cplusplus
}
#endif

#endif // LAUNCHER_NG_MODEL_H
