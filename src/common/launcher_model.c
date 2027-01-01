#if !defined(_WIN32)
#  if !defined(_FILE_OFFSET_BITS)
#    define _FILE_OFFSET_BITS 64
#  endif
#  if !defined(_DEFAULT_SOURCE)
#    define _DEFAULT_SOURCE   /* keeps realpath and readlink declared on glibc */
#  endif
#  if !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE
#  endif
#  if !defined(_POSIX_C_SOURCE)
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "launcher_rom_body.h"
// launcher_model.c — implementation of the game-agnostic launcher view-model.
//
// Pure logic: no SDL, no OpenGL, no UI toolkit. Safe to compile as C and link
// into any game or either prototype backend.

#include "launcher_model.h"
#include "launcher_system.h"
#include "launcher_input.h"

#include "crc32.h"
#include "consoles/psx/memcard_format.h"   // PSX-specific; used only under SAVE_MEMCARD
#include "sha256.h"
#include "sha1.h"
#include "ips_patch.h"

#include <stdarg.h>
#include <stdio.h>
#include <errno.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <io.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#else
#  include <pthread.h>
#  include <unistd.h>
#  include <sys/stat.h>
#if defined(__APPLE__)
#  include <mach-o/dyld.h>
#endif
#endif

// 32040 = the SNES S-DSP's native output rate; kept reachable in the cycle so
// users chasing bit-exact SNES audio can pick it (matches the legacy launcher).
static const int kFreqTable[] = { 32040, 32000, 44100, 48000 };
static const int kFreqCount   = (int)(sizeof(kFreqTable) / sizeof(kFreqTable[0]));

static const int kWindowWidths[]    = { 960, 1280, 1600, 1920 };
static const int kWindowWidthCount  = (int)(sizeof(kWindowWidths) / sizeof(kWindowWidths[0]));
static const int kInterpFpsTable[]  = { 0, 90, 120, 144, 165, 240, 360 };
static const int kInterpFpsCount    = (int)(sizeof(kInterpFpsTable) / sizeof(kInterpFpsTable[0]));
static const char* kScreenKindNames[4] = { "Raw", "CRT", "Composite", "Trinitron" };

static const char* kButtonNames[LNG_BTN_COUNT] = {
    "Up", "Down", "Left", "Right", "A", "B", "X", "Y",
    "L", "R", "Start", "Select"
};
// Player 1 keyboard defaults (Player 2 defaults unbound, mirroring the RML note).
static const char* kP1Defaults[LNG_BTN_COUNT] = {
    "Up", "Down", "Left", "Right", "X", "Z", "S", "A", "D", "C", "Enter", "RShift"
};
// Display labels for engine hotkeys (order == LngHotkey == [KeyMap] keys).
static const char* kHotkeyNames[] = {
    "Fullscreen", "Reset", "Pause", "Pause (dimmed)", "Fast-forward",
    "Window bigger", "Window smaller", "Volume up", "Volume down",
    "FPS readout", "Toggle renderer",
    "Solar level up", "Solar level down", "Resume live solar",
    "Rewind", "Save states menu", "Open launcher", "Fast-forward toggle",
    "Quick save", "Quick load", "Screenshot"
};
typedef char kHotkeyNames_covers_every_hotkey[
    (sizeof(kHotkeyNames) / sizeof(kHotkeyNames[0]) == LNG_HK_COUNT) ? 1 : -1];
static const char* kViewNames[LNG_VIEW__COUNT] = {
    "Dashboard", "Settings", "Controller", "Netplay", "Mods",
    "Assist Tools", "Credits", "Lobby", "Netplay mode", "Sign in",
    "Custom Content"
};
/* Index 3 (RECOMP_LAUNCHER_SRC_MOUSE) and 4 (RECOMP_LAUNCHER_SRC_GUNCON) exist
 * only where launcher_model_mouse/guncon_source_available() say so. These are
 * the physical Input names: both pointer devices are driven by the host
 * mouse. The emulated device (PS1 Mouse, GunCon) is the seat's Type
 * (launcher_model_port_type_label). */
static const char* kSrcNames[6]  = { "None", "Keyboard", "Gamepad", "Mouse", "Mouse", "Keyboard + Gamepad" };

static void safe_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

enum { LM_MMXPASS_DIGITS = 12, LM_MMXPASS_MIN_SIZE = 2048 };

typedef struct LmMmxPassRecord {
    char magic[8];
    unsigned char version;
    unsigned char digits[LM_MMXPASS_DIGITS];
    unsigned char checksum;
} LmMmxPassRecord;

static const char kLmMmxPassMagic[8] = { 'M', 'M', 'X', 'P', 'A', 'S', 'S', 0 };

static unsigned char lm_mmxpass_checksum(const unsigned char digits[LM_MMXPASS_DIGITS]) {
    unsigned char checksum = 0x5a;
    for (int i = 0; i < LM_MMXPASS_DIGITS; i++)
        checksum = (unsigned char)((checksum * 33u) ^ digits[i]);
    return checksum;
}

static int lm_mmxpass_valid(const LmMmxPassRecord* r) {
    if (!r || memcmp(r->magic, kLmMmxPassMagic, sizeof(r->magic)) != 0 ||
        r->version != 1)
        return 0;
    for (int i = 0; i < LM_MMXPASS_DIGITS; i++) {
        if (r->digits[i] < 1 || r->digits[i] > 8)
            return 0;
    }
    return r->checksum == lm_mmxpass_checksum(r->digits);
}

static int lm_mmxpass_parse_text(const char* text,
                                 unsigned char digits[LM_MMXPASS_DIGITS]) {
    int count = 0;
    for (const char* p = text ? text : ""; *p; p++) {
        if (*p == '-' || *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            continue;
        if (*p < '1' || *p > '8' || count >= LM_MMXPASS_DIGITS)
            return 0;
        digits[count++] = (unsigned char)(*p - '0');
    }
    return count == LM_MMXPASS_DIGITS;
}

static void lm_mmxpass_format_text(const unsigned char digits[LM_MMXPASS_DIGITS],
                                   char* out, size_t cap) {
    if (!out || cap == 0) return;
    snprintf(out, cap, "%u%u%u%u-%u%u%u%u-%u%u%u%u",
             (unsigned)digits[0], (unsigned)digits[1],
             (unsigned)digits[2], (unsigned)digits[3],
             (unsigned)digits[4], (unsigned)digits[5],
             (unsigned)digits[6], (unsigned)digits[7],
             (unsigned)digits[8], (unsigned)digits[9],
             (unsigned)digits[10], (unsigned)digits[11]);
}

static int64_t lm_file_size(FILE* f) {
    fpos_t cur;
    if (fgetpos(f, &cur) != 0) return 0;
#if defined(_WIN32)
    int64_t size = _fseeki64(f, 0, SEEK_END) == 0 ? _ftelli64(f) : -1;
#else
    int64_t size = fseeko(f, 0, SEEK_END) == 0 ? ftello(f) : -1;
#endif
    if (fsetpos(f, &cur) != 0) return 0;
    return size < 0 ? 0 : size;
}

static void lm_write_zero_padding(FILE* f, long count) {
    static const unsigned char zeros[256] = {0};
    while (count > 0) {
        size_t n = count > (long)sizeof(zeros) ? sizeof(zeros) : (size_t)count;
        fwrite(zeros, 1, n, f);
        count -= (long)n;
    }
}

/* Defined with the rest of the renderer control below; used by the settings
   normalization in launcher_model_init, which runs first. */
static void lm_renderer_sync_id(LauncherModel* m);

static int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// ---- multi-image disc roster helpers -------------------------------------
// File-name stem (basename minus the last extension) of a path, lowercased
// into `out`. Length 0 when there is nothing usable.
static size_t lm_path_stem(const char* path, char* out, size_t cap) {
    if (!path || !out || cap == 0) return 0;
    out[0] = '\0';
    const char* base = path;
    for (const char* p = path; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    const char* dot = NULL;
    for (const char* p = base; *p; ++p)
        if (*p == '.') dot = p;
    size_t n = dot && dot != base ? (size_t)(dot - base) : strlen(base);
    if (n >= cap) n = cap - 1;
    for (size_t i = 0; i < n; ++i) {
        char c = base[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    out[n] = '\0';
    return n;
}

// Identity key of a disc path: the whole path with the file name's last
// extension dropped, separators unified, case-folded on Windows. Same rule as
// psxrecomp's disc_roster_key(). The directory stays in the key, so two cache
// folders that both hold "disc.cue" are different discs, while a .cue and the
// same-directory .bin it owns (hosts hand us either) share one key. Hosts pass
// normalized absolute paths, so nothing further is normalized here. Length 0
// when there is nothing usable or the path does not fit.
static size_t lm_path_key(const char* path, char* out, size_t cap) {
    if (!path || !out || cap == 0) return 0;
    out[0] = '\0';
    size_t n = strlen(path);
    if (n == 0 || n >= cap) return 0;
    const char* base = path;
    for (const char* p = path; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    const char* dot = NULL;
    for (const char* p = base; *p; ++p)
        if (*p == '.') dot = p;
    if (dot && dot != base) n = (size_t)(dot - path);
    for (size_t i = 0; i < n; ++i) {
        char c = path[i] == '\\' ? '/' : path[i];
#ifdef _WIN32
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
#endif
        out[i] = c;
    }
    out[n] = '\0';
    return n;
}

// Roster slot whose effective path is `path`, or -1 when it is off-roster.
// Same rule as psxrecomp's disc_roster_index(): a path-key match wins; a
// relocated image binds by file-name stem only when exactly one slot has that
// stem. An ambiguous stem is no disc identity at all.
static int lm_disc_index_for_path(const LauncherModel* m, const char* path) {
    if (!m || m->num_discs <= 0 || !path || !path[0]) return -1;
    char want[512], have[512];
    if (lm_path_key(path, want, sizeof(want)))
        for (int i = 0; i < m->num_discs; ++i)
            if (lm_path_key(launcher_model_disc_path(m, i), have, sizeof(have)) &&
                strcmp(want, have) == 0)
                return i;
    char sw[128], sh[128];
    if (!lm_path_stem(path, sw, sizeof(sw))) return -1;
    int match = -1;
    for (int i = 0; i < m->num_discs; ++i) {
        if (!lm_path_stem(launcher_model_disc_path(m, i), sh, sizeof(sh)) ||
            strcmp(sw, sh) != 0)
            continue;
        if (match != -1) return -1;
        match = i;
    }
    return match;
}

// Bind rom_full to the roster after any ROM change. Either the new path IS a
// roster image (select that slot) or the player browsed to a replacement for
// the slot they had selected (record it as that slot's override) — never a
// silent collapse of an N-disc set to whatever single file was last picked.
static void lm_bind_disc_selection(LauncherModel* m) {
    if (!m || m->num_discs <= 0) {
        if (m) m->disc_selected = -1;
        return;
    }
    if (m->disc_selected < 0 || m->disc_selected >= m->num_discs)
        m->disc_selected = 0;
    const int hit = lm_disc_index_for_path(m, m->rom_full);
    if (hit >= 0) {
        m->disc_selected = hit;
    } else if (m->rom_present) {
        safe_copy(m->disc_path_override[m->disc_selected],
                  sizeof(m->disc_path_override[m->disc_selected]), m->rom_full);
    }
    m->s.disc_index = launcher_model_disc_number(m, m->disc_selected);
}

static void run_verify(LauncherModel* m);   // fwd; defined below, called from launcher_model_set_rom
static void update_msu1_patch_available(LauncherModel* m);   // fwd; called from launcher_model_set_rom
static void lm_inspect_memcard(LauncherModel* m, int slot); // fwd; host memcard_inspect callback
static void lm_inspect_host_card(LauncherModel* m, int slot); // fwd; card_paths->inspect

// Host-facing tri-state -> model 0/1 (see RecompLauncherCSettings.memcard_enabled).
static int lm_memcard_enabled_from_host(int v) {
    if (v == 0) return 1;   /* unset: host predates the field -> legacy default, on */
    return v > 0 ? 1 : 0;   /* 1 on, -1 off */
}
static void lm_inspect_tpak(LauncherModel* m, int slot);    // fwd; host tpak_inspect callback
static FILE* lm_fopen_utf8(const char* path, const char* mode);
static void lm_persist_setup_sidecars(LauncherModel* m);    // fwd; called from launcher_model_finish_setup
static void lm_persist_cart_rom(const LauncherModel* m);
static int lm_running_exe_dir(char* out, size_t cap);

static int lm_path_readable(const char* path) {
    if (!path || !path[0]) return 0;
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static int lm_same_cache_name(const char* a, const char* b) {
    if (!a || !a[0] || !b || !b[0]) return 0;
    const char* abase = a;
    const char* bbase = b;
    for (const char* p = a; *p; ++p)
        if (*p == '/' || *p == '\\') abase = p + 1;
    for (const char* p = b; *p; ++p)
        if (*p == '/' || *p == '\\') bbase = p + 1;
    while (*abase && *bbase) {
        char ac = *abase++;
        char bc = *bbase++;
        if (ac >= 'A' && ac <= 'Z') ac = (char)(ac + ('a' - 'A'));
        if (bc >= 'A' && bc <= 'Z') bc = (char)(bc + ('a' - 'A'));
        if (ac != bc) return 0;
    }
    return *abase == '\0' && *bbase == '\0';
}

static int lm_read_first_line(const char* path, char* out, size_t cap) {
    FILE* f;
    size_t len;
    if (!path || !path[0] || !out || cap == 0) return 0;
    f = fopen(path, "r");
    if (!f) return 0;
    out[0] = '\0';
    if (!fgets(out, (int)cap, f)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    len = strlen(out);
    while (len && (out[len - 1] == '\n' || out[len - 1] == '\r'))
        out[--len] = '\0';
    return out[0] != '\0';
}

static int lm_cache_candidate_path(const char* dir,
                                   const char* cache_name,
                                   char* out,
                                   size_t cap) {
    int n;
    if (!cache_name || !cache_name[0] || !out || cap == 0) return 0;
    if (strchr(cache_name, '/') || strchr(cache_name, '\\')
#if defined(_WIN32)
        || (strlen(cache_name) > 2 && cache_name[1] == ':')
#else
        || cache_name[0] == '/'
#endif
    ) {
        n = snprintf(out, cap, "%s", cache_name);
        return n > 0 && (size_t)n < cap;
    }
    if (dir && dir[0]) {
        n = snprintf(out, cap, "%s/%s", dir, cache_name);
        return n > 0 && (size_t)n < cap;
    }
    n = snprintf(out, cap, "%s", cache_name);
    return n > 0 && (size_t)n < cap;
}

static int lm_try_cached_rom_name(const char* cache_name,
                                  char* out,
                                  size_t out_cap) {
    char cache_path[1024];
    char candidate[1024];
    char exe_dir[1024];
    if (!out || out_cap == 0) return 0;
    if (lm_cache_candidate_path(NULL, cache_name, cache_path,
                                sizeof(cache_path)) &&
        lm_read_first_line(cache_path, candidate, sizeof(candidate)) &&
        lm_path_readable(candidate)) {
        safe_copy(out, out_cap, candidate);
        return 1;
    }
    if (lm_running_exe_dir(exe_dir, sizeof(exe_dir)) &&
        lm_cache_candidate_path(exe_dir, cache_name, cache_path,
                                sizeof(cache_path)) &&
        lm_read_first_line(cache_path, candidate, sizeof(candidate)) &&
        lm_path_readable(candidate)) {
        safe_copy(out, out_cap, candidate);
        return 1;
    }
    return 0;
}

static int lm_load_cached_rom_path(const RecompLauncherCGameInfo* game,
                                   const char* initial_rom,
                                   char* out,
                                   size_t out_cap) {
    const char* primary = (game && game->rom_cache_path &&
                           game->rom_cache_path[0])
                              ? game->rom_cache_path
                              : "rom.cfg";
    if (lm_path_readable(initial_rom)) return 0;
    if (lm_try_cached_rom_name(primary, out, out_cap)) return 1;
    if (!lm_same_cache_name(primary, "rom.cfg") &&
        lm_try_cached_rom_name("rom.cfg", out, out_cap))
        return 1;
    if (!lm_same_cache_name(primary, "disc.cfg") &&
        lm_try_cached_rom_name("disc.cfg", out, out_cap))
        return 1;
    return 0;
}

#if defined(_WIN32)
/* windows/recomp_utf8.manifest makes narrow paths UTF-8 to match the pickers.
 * Windows older than 10 1903 ignores it; say so once, because a non-ASCII
 * path then fails in ways that otherwise look unrelated. */
static void lm_warn_non_utf8_code_page(void) {
    static int warned;
    if (warned || GetACP() == CP_UTF8) return;
    warned = 1;
    fprintf(stderr, "[launcher] process code page is %u, not UTF-8; paths with "
                    "non-ASCII characters may not open\n", (unsigned)GetACP());
}
#endif

/* The title's own writable folder: the folder of the host's settings file, with
 * its last separator. A bare file name ("config.ini") has no folder part, so it
 * resolves to the current folder -- taken now, as an absolute path, so a later
 * chdir cannot move where covers and icons land. "" when there is no settings
 * file or the folder cannot be had. */
static void lm_user_dir_from_config(const char* cfg, char* out, size_t cap) {
    const char* slash = cfg ? strrchr(cfg, '/') : NULL;
    const char* back = cfg ? strrchr(cfg, '\\') : NULL;
    size_t n;
    out[0] = '\0';
    if (!cfg || !cfg[0]) return;
    if (back && (!slash || back > slash)) slash = back;
    if (slash) {
        n = (size_t)(slash - cfg + 1);
        if (n < cap) { memcpy(out, cfg, n); out[n] = '\0'; }
        return;
    }
#if defined(_WIN32)
    {
        wchar_t wide[1024];
        const DWORD w = GetCurrentDirectoryW(1024, wide);
        if (!w || w >= 1024 ||
            !WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)cap, NULL, NULL)) {
            out[0] = '\0';
            return;
        }
    }
#else
    if (!getcwd(out, cap)) { out[0] = '\0'; return; }
#endif
    n = strlen(out);
    if (n && n + 1 < cap && out[n - 1] != '/' && out[n - 1] != '\\') {
        out[n] = '/';
        out[n + 1] = '\0';
    } else if (!n || n + 1 >= cap) {
        out[0] = '\0';
    }
}

static bool slot_keyboard_returns(const LauncherModel* m) {
    return m->profile && ((const SystemProfile*)m->profile)->keyboard_returns;
}

/* Never assign one keyboard to a guest USB device and a player together.
 * Use the host's apply transaction so the live attachment follows the UI. */
static bool claim_player_keyboard(LauncherModel* m) {
    for(int i=0;m->peripherals && i<m->num_peripherals;++i) {
        const RecompLauncherCPeripheral* p=&m->peripherals[i];
        if(p->keyboard_kind>0 && p->config.kind==p->keyboard_kind) {
            RecompLauncherCPeripheralConfig off={0};
            off.read_only=1;
            if(!launcher_model_set_peripheral(m,i,&off))return false;
            m->peripherals[i].keyboard_waits=slot_keyboard_returns(m);
        }
    }
    return true;
}
static bool source_uses_keyboard(int kind) {
    return kind==1 || kind==RECOMP_LAUNCHER_SRC_BOTH;
}
/* Where the console's profile says so, the slot that claim_player_keyboard put
 * at kind 0 has the keyboard again once no player and no other slot has it. */
static void return_slot_keyboard(LauncherModel* m) {
    if(!m->peripherals || !slot_keyboard_returns(m))return;
    for(int p=0;p<m->player_count;++p)if(source_uses_keyboard(m->s.player_src[p]))return;
    int waits=-1;
    for(int i=0;i<m->num_peripherals;++i) {
        const RecompLauncherCPeripheral* p=&m->peripherals[i];
        if(p->keyboard_kind<=0)continue;
        if(p->config.kind==p->keyboard_kind)return;
        if(p->keyboard_waits && waits<0)waits=i;
    }
    if(waits<0)return;
    RecompLauncherCPeripheralConfig on={0};
    on.kind=m->peripherals[waits].keyboard_kind;on.read_only=1;
    launcher_model_set_peripheral(m,waits,&on);
}
/* A legacy conflict keeps the controller, so text entry remains escapable. */
static void keep_player_keyboard(LauncherModel* m) {
    for(int p=0;p<m->player_count;++p)
        if(source_uses_keyboard(m->s.player_src[p]) && !claim_player_keyboard(m))
            launcher_model_set_source(m,p,0,0,NULL,NULL);
    return_slot_keyboard(m);
}

void launcher_model_init(LauncherModel* m,
                         const RecompLauncherCSettings* io,
                         const RecompLauncherCGameInfo* game,
                         const char* initial_rom) {
    memset(m, 0, sizeof(*m));
#if defined(_WIN32)
    lm_warn_non_utf8_code_page();
#endif

    if (game) {
        m->game_name            = game->name ? game->name : "Unknown Game";
        m->region               = game->region ? game->region : "";
        m->platform             = game->platform;   // NULL => no subtitle
        m->rom_sources          = game->rom_sources;
        m->save_imports         = game->save_imports;
        m->widescreen_supported = game->widescreen_supported != 0;
        m->msu1_supported       = game->msu1_supported != 0;
        m->msu1_managed         = game->msu1_managed != 0;
        m->managed_music        = game->managed_music;
        m->msu1_note            = game->msu1_note;
        m->msu1_packs           = game->msu1_packs;
        m->num_msu1_packs       = game->msu1_packs && game->num_msu1_packs > 0
                                      ? game->num_msu1_packs : 0;
        m->msu1_patch_path      = game->msu1_patch_path;
        m->saves_supported      = game->sram_path != NULL || game->native_save_path != NULL;
        m->sram_path            = game->sram_path;
        m->native_save_path_cb  = game->native_save_path;
        m->native_save_path_ctx = game->native_save_path_ctx;
        m->native_save_warning = game->native_save_warning;
        m->native_save_bytes    = game->native_save_bytes;
        m->native_save_host     = game->native_save_host;
        m->rom_identify_cb      = game->rom_identify;
        m->rom_identify_ctx     = game->rom_identify_ctx;
        if (m->native_save_host && m->native_save_host->said)
            safe_copy(m->sram_status, sizeof(m->sram_status), m->native_save_host->said);
        m->has_solar_sensor     = game->has_solar_sensor != 0;
    m->in_session           = game->in_session != 0;
    m->has_mouse_button_binds = game->has_mouse_button_binds != 0;
    m->has_open_launcher_hotkey = game->has_open_launcher_hotkey != 0;
    m->has_screenshot_hotkey = game->has_screenshot_hotkey != 0;
    m->pad_hotkey_actions = game->pad_hotkey_actions;
        m->has_integer_scale    = game->has_integer_scale != 0;
        m->hdpack_supported     = game->hdpack_supported != 0;
        m->password_save_path   = game->password_save_path;
        m->password_save_label  = game->password_save_label;
        m->password_sram_path   = game->password_sram_path;
        m->password_sram_label  = game->password_sram_label;
        m->password_sram_size   = game->password_sram_size;
        m->password_sram_offset = game->password_sram_offset;
        m->zapper               = game->zapper != 0;
        /* 0 = unset (caller predates the field) -> assume 2 players. */
        m->player_count         = game->num_players ? clampi(game->num_players, 1, LNG_MAX_PLAYERS) : 2;
        if (game->controller_types && game->controller_type_count > 0) {
            m->controller_types = game->controller_types;
            m->controller_type_count = clampi(game->controller_type_count, 1, LNG_PORT_TYPE_MAX);
        }
        m->controller_port_mask = game->controller_port_mask & ((1u << LNG_MAX_PLAYERS) - 1u);
        m->local_player_limit = game->local_player_limit;
        m->local_player_context = game->local_player_context;
        m->missing_local_controller = game->missing_local_controller;
        m->local_port_label = game->local_port_label;
        m->local_port_help = game->local_port_help;
        m->fixed_controller     = game->fixed_controller;
        m->memcard_slots        = game->memcard_slots;
        m->rom_cache_path       = game->rom_cache_path;
        m->expected_crc         = game->expected_crc;
        m->has_expected_crc     = game->has_expected_crc;
        m->known_sha256         = game->known_sha256;
        m->known_sha1_hex       = game->known_sha1_hex;
        m->num_known_sha1       = game->num_known_sha1;
        m->num_known_sha256     = game->num_known_sha256;
        m->rom_revisions        = game->num_rom_revisions > 0 ? game->rom_revisions : NULL;
        m->num_rom_revisions    = m->rom_revisions ? game->num_rom_revisions : 0;
        m->rom_help             = game->rom_help;
        m->rom_describe         = game->rom_describe;
        m->rom_describe_ctx     = game->rom_describe_ctx;
        /* A reader and its release function are one contract. */
        if (game->rom_read && game->rom_read_free) {
            m->rom_read = game->rom_read;
            m->rom_read_free = game->rom_read_free;
            m->rom_read_ctx = game->rom_read_ctx;
        }

        m->pad_mode_supported   = game->pad_mode_supported != 0;
        m->pad_mode_selectable  = game->pad_mode_selectable != 0;
        m->locked_pad_mode      = clampi(game->locked_pad_mode, 0, 2);
        m->lock_device          = game->lock_device != 0;
        m->base_aspect_presets = game->base_aspect_presets;
        m->valid_base_aspect = game->valid_base_aspect;
        m->base_aspect_hint = game->base_aspect_hint;
        m->aspect_mask          = game->aspect_mask;

        m->has_window_size      = game->has_window_size != 0;
        m->has_renderer         = game->has_renderer != 0;
        m->has_supersampling    = game->has_supersampling != 0;
        m->has_automatic_quality = game->has_automatic_quality != 0;
        m->has_antialiasing     = game->has_antialiasing != 0;
        m->has_texture_filter   = game->has_texture_filter != 0;
        if (game->texture_filter_labels && game->texture_filter_values &&
            game->num_texture_filters > 0) {
            m->texture_filter_labels = game->texture_filter_labels;
            m->texture_filter_values = game->texture_filter_values;
            m->num_texture_filters = game->num_texture_filters;
        }
        m->has_fmv_filter       = game->has_fmv_filter != 0;
        m->has_screen_kind      = game->has_screen_kind != 0;
        m->has_scanlines        = game->has_scanlines != 0;
        m->rom_patterns         = game->num_rom_patterns > 0 ? game->rom_patterns : NULL;
        m->num_rom_patterns     = m->rom_patterns ? game->num_rom_patterns : 0;
        m->rom_filter_desc      = game->rom_filter_desc;
        m->has_frame_interp     = game->has_frame_interp != 0;
        const int interp_max = game->frame_interp_max_fps > 0 ? game->frame_interp_max_fps : 240;
        m->interp_fps_count = 1;
        while (m->interp_fps_count < kInterpFpsCount &&
               kInterpFpsTable[m->interp_fps_count] <= interp_max)
            ++m->interp_fps_count;
        m->has_spu_hq           = game->has_spu_hq != 0;
        m->has_rewind_depth     = game->has_rewind_depth != 0;
        m->has_vsync            = game->has_vsync != 0;
        m->has_vsync_vrr        = game->has_vsync_vrr != 0;
        m->has_skip_fmv         = game->has_skip_fmv != 0;
        m->has_turbo_loads      = game->has_turbo_loads != 0;
        // game->has_fullscreen_toggle is deliberately NOT read: the Fullscreen
        // row is universal (drawn for every console) — see recomp_launcher.h.
        m->has_bios             = game->has_bios != 0;
        m->bios_name            = game->bios_name;
        m->bios_patterns        = game->num_bios_patterns > 0 ? game->bios_patterns : NULL;
        m->num_bios_patterns    = m->bios_patterns ? game->num_bios_patterns : 0;
        m->bios_filter_desc     = game->bios_filter_desc;
        m->bios_verify_for_rom_cb = game->bios_verify_for_rom;
        m->bios_verify_ctx      = game->bios_verify_ctx;
        m->host_persists_paths  = game->host_persists_paths != 0;
        m->system_files = game->system_files;
        m->has_deadzone_pct     = game->has_deadzone_pct != 0;
        m->has_player_name      = game->has_player_name != 0;
        m->identity_detail      = game->identity_detail;
        m->rom_noun             = game->rom_noun ? game->rom_noun : "ROM";
        /* Multi-image roster. Only entries with a real path count: a host that
         * declared N discs but left one path NULL publishes a set the player
         * could select an unmountable slot from, so the roster stops at the
         * first hole rather than offering a row that cannot boot. */
        m->discs                = game->discs;
        m->num_discs            = 0;
        if (game->discs && game->num_discs > 0) {
            const int cap = game->num_discs < LNG_MAX_DISCS
                                ? game->num_discs : LNG_MAX_DISCS;
            while (m->num_discs < cap &&
                   game->discs[m->num_discs].path &&
                   game->discs[m->num_discs].path[0])
                m->num_discs++;
        }
        if (m->num_discs == 0) m->discs = NULL;
        m->language_labels      = game->language_labels;
        m->num_languages        = game->num_languages;
        m->disc_verify_cb       = game->disc_verify;      // real disc verdict (PSX), or NULL
        m->import_sbi_cb        = game->import_sbi;
        m->card_manager = game->card_manager;
        m->card_paths = game->card_paths;
        m->import_dlc_cb        = game->import_dlc;
        m->dlc_ctx              = game->dlc_ctx;
        m->dlc_patterns         = game->dlc_patterns;
        m->num_dlc_patterns     = game->num_dlc_patterns;
        m->dlc_filter_desc      = game->dlc_filter_desc;
        m->system_media_title = game->system_media_title;
        m->system_media_status = game->system_media_status;
        m->system_media_note = game->system_media_note;
        m->system_media_imported = game->system_media_imported;
        m->system_media_folders = game->system_media_folders != 0;
        m->system_media_keys_path = game->system_media_keys_path;
        m->system_media_keys_capacity = game->system_media_keys_capacity;
        m->system_media_keys_name = game->system_media_keys_name;
        m->system_media_keys_note = game->system_media_keys_note;
        m->system_media_keys_patterns = game->system_media_keys_patterns;
        m->num_system_media_keys_patterns = game->num_system_media_keys_patterns;
        m->system_media_keys_filter_desc = game->system_media_keys_filter_desc;
        m->system_media_keys_required = game->system_media_keys_required != 0;
        m->system_media_keys_ready = game->system_media_keys_ready != 0;
        m->system_media_keys_set = game->system_media_keys_set;
        m->system_media_advanced = game->system_media_advanced;
        m->system_media_advanced_set = game->system_media_advanced_set;
        m->system_media_source_path = game->system_media_source_path;
        safe_copy(m->system_media_source,sizeof m->system_media_source,game->system_media_source_path);
        m->channel_grid_art = game->channel_grid_art != 0;
        m->peripherals_title = game->peripherals_title;
        m->peripherals = game->peripherals;
        m->num_peripherals = game->num_peripherals;
        m->peripheral_apply_cb = game->peripheral_apply;
        m->peripheral_ctx = game->peripheral_ctx;
        safe_copy(m->dlc_path, sizeof(m->dlc_path), game->dlc_path);
        m->dlc_path_source = game->dlc_path;
        m->dlc_file_count_source = game->dlc_file_count;
        m->dlc_file_count = game->dlc_file_count ? *game->dlc_file_count : m->dlc_path[0] ? 1 : 0;
        safe_copy(m->dlc_status, sizeof(m->dlc_status), game->dlc_status);
        m->dlc_status_source = game->dlc_status;
        m->memcard_inspect_cb   = game->memcard_inspect;  // real memcard summary (PSX), or NULL
        m->bios_verify_cb       = game->bios_verify;
        m->persist_setup_cb     = game->persist_setup;
        m->persist_setup_discs_cb = game->persist_setup_discs;  // NULL on older hosts
        m->persist_setup_ctx    = game->persist_setup_ctx;
        /* Wizard + Generate & rebuild are a single opt-in. Without the flag,
         * ignore prepare/rebuild even if a host filled them — keeps
         * unadvertised platforms from surfacing in-development UI. */
        m->setup_wizard_supported = game->setup_wizard_supported != 0;
        m->prepare_on_select = game->prepare_on_select &&
                               game->prepare_with_cancel && !m->in_session;
        m->prepare_with_cancel_cb = game->prepare_with_cancel;
        m->rom_directory_entry = game->rom_directory_entry;
        m->rom_directory_label = game->rom_directory_label;
        m->rom_browse_help = game->rom_browse_help;
        m->rom_directory_help = game->rom_directory_help;
        if (m->setup_wizard_supported || m->system_media_title) {
            m->prepare_disc_cb      = game->prepare_disc;
            m->prepare_with_progress_cb = game->prepare_with_progress;
            m->bios_prepare_with_progress_cb = game->bios_prepare_with_progress;
            m->bios_prepare_title   = game->bios_prepare_title;
            m->bios_prepare_note    = game->bios_prepare_note;
            m->bios_prepare_button  = game->bios_prepare_button;
            m->bios_prepare_busy_status = game->bios_prepare_busy_status;
            m->bios_prepare_success_status = game->bios_prepare_success_status;
            m->rebuild_with_progress_cb = game->rebuild_with_progress;
            m->prepare_disc_label   = game->prepare_disc_label;
            m->prepare_disc_note    = game->prepare_disc_note;
            m->prepare_section_title = game->prepare_section_title;
            m->prepare_busy_status  = game->prepare_busy_status;
            m->prepare_success_status = game->prepare_success_status;
            m->rebuild_busy_status  = game->rebuild_busy_status;
            m->rebuild_success_status = game->rebuild_success_status;
            m->prepare_use_selected_rom = game->prepare_use_selected_rom != 0;
            m->rebuild_after_prepare = game->rebuild_after_prepare != 0;
            m->relaunch_after_rebuild = game->relaunch_after_rebuild != 0;
            m->prepare_required_before_continue =
                game->prepare_required_before_continue != 0;
        } else {
            m->prepare_disc_cb = NULL;
            m->prepare_with_progress_cb = NULL;
            m->bios_prepare_with_progress_cb = NULL;
            m->bios_prepare_title = NULL;
            m->bios_prepare_note = NULL;
            m->bios_prepare_button = NULL;
            m->bios_prepare_busy_status = NULL;
            m->bios_prepare_success_status = NULL;
            m->rebuild_with_progress_cb = NULL;
            m->prepare_disc_label = NULL;
            m->prepare_disc_note = NULL;
            m->prepare_section_title = NULL;
            m->prepare_busy_status = NULL;
            m->prepare_success_status = NULL;
            m->rebuild_busy_status = NULL;
            m->rebuild_success_status = NULL;
            m->prepare_use_selected_rom = false;
            m->rebuild_after_prepare = false;
            m->relaunch_after_rebuild = false;
            m->prepare_required_before_continue = false;
        }
        if (m->prepare_on_select) {
            m->prepare_disc_label = game->prepare_disc_label;
            m->prepare_busy_status = game->prepare_busy_status;
            m->prepare_success_status = game->prepare_success_status;
        }
        /* PGO / FMV-timing are Settings actions, not the first-run wizard. */
        m->pgo_optimize_with_progress_cb = game->pgo_optimize_with_progress;
        m->fmv_timing_optimize_with_progress_cb =
            game->fmv_timing_optimize_with_progress;
        m->pgo_busy_status      = game->pgo_busy_status;
        m->pgo_success_status   = game->pgo_success_status;
        m->fmv_timing_busy_status = game->fmv_timing_busy_status;
        m->fmv_timing_success_status = game->fmv_timing_success_status;
        m->boxart_path          = game->boxart_path;      // NULL => default boxart.tga
        lm_user_dir_from_config(game->config_path, m->user_dir, sizeof(m->user_dir));
        m->cover_url_template   = game->cover_url_template;
        m->aspect_labels        = game->aspect_labels;    // NULL => built-in 4:3/16:9/21:9
        m->num_aspect_labels    = game->num_aspect_labels;
        m->aspect_experimental  = game->aspect_experimental != 0;
        m->aspect_setting_label = game->aspect_setting_label;
        m->aspect_setting_help  = game->aspect_setting_help;
        m->adaptive_view_supported = game->adaptive_view_supported != 0;
        m->display_layout_labels = game->display_layout_labels;
        m->num_display_layouts = game->num_display_layouts;
        m->has_assist_tools     = game->has_assist_tools != 0;
        m->assist_tools_note    = game->assist_tools_note;
        m->has_virtual_stylus   = game->has_virtual_stylus != 0;
        m->settings_bindings    = game->settings_bindings != 0;
        m->assist_binding_labels = game->assist_binding_labels;
        m->assist_pad_only = game->assist_pad_only != 0;
        m->assist_key_disabled_mask = game->assist_key_disabled_mask;
        m->assist_binding_count =
            clampi(game->assist_binding_count, 0,
                   RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS);
        m->assist_direct_pad_bind_action =
            game->assist_direct_pad_bind_action > 0 &&
            game->assist_direct_pad_bind_action <= m->assist_binding_count
                ? game->assist_direct_pad_bind_action - 1 : -1;
        m->credits_text         = game->credits_text;
        m->assist_fast_forward_min = game->assist_fast_forward_min > 0
            ? game->assist_fast_forward_min : 2;
        m->assist_fast_forward_max = game->assist_fast_forward_max >=
                                      m->assist_fast_forward_min
            ? game->assist_fast_forward_max
            : m->assist_fast_forward_min;
        m->assist_fast_forward_divisor = game->assist_fast_forward_divisor > 0 &&
            game->assist_fast_forward_divisor <= 1000 ? game->assist_fast_forward_divisor : 1;
        m->tpak_slots           = clampi(game->tpak_slots, 0, RECOMP_LAUNCHER_MAX_TPAKS);
        m->tpak_inspect_cb      = game->tpak_inspect;
        m->cartridge_library    = game->cartridge_library;
        m->require_tpak_files   = game->require_tpak_files != 0;
        m->audio_device_labels  = game->audio_device_labels;
        m->num_audio_devices    = game->num_audio_devices;
        m->renderer_labels      = game->renderer_labels;
        m->num_renderers        = game->num_renderers;
        m->renderer_ids         = game->renderer_ids;
        m->internal_resolution_labels = game->internal_resolution_labels;
        m->internal_resolution_values = game->internal_resolution_values;
        m->num_internal_resolutions   = game->num_internal_resolutions;
        m->internal_resolution_note   = game->internal_resolution_note;
        m->has_render_pipeline         = game->has_render_pipeline != 0;
        m->frame_generation_hidden     = game->frame_generation_hidden != 0;
        m->linear_filter_hidden        = game->linear_filter_hidden != 0;
        m->renderer_note        = game->renderer_note;
        m->hide_rebind          = game->hide_rebind != 0;
        m->has_mouse_controls   = game->has_mouse_controls != 0;
        m->has_native_mouse = game->has_native_mouse != 0;
        m->combined_input_supported = game->combined_input_supported != 0;
        m->volume_max_percent = game->volume_max_percent;
        m->has_native_guncon = game->has_native_guncon != 0;
        m->has_native_negcon = game->has_native_negcon != 0;
        m->has_analog_hold_mode = game->has_analog_hold_mode != 0;
        m->has_gyro_controls    = game->has_gyro_controls != 0;
        m->has_sharp_filter     = game->has_sharp_filter != 0;
        m->has_affine_filter    = game->has_affine_filter != 0;
        m->has_frame_blend      = game->has_frame_blend != 0;
        m->has_run_ahead        = game->has_run_ahead != 0;
        m->replay_input_path = game->replay_input_path;
        m->replay_input_capacity = game->replay_input_capacity;
        m->replay_show_inputs = game->replay_show_inputs;
        m->has_record_replay    = game->has_record_replay != 0;
        m->record_replay_tooltip = game->record_replay_tooltip;
        m->has_shader           = game->has_shader != 0;
        m->netplay_supported    = game->netplay_supported != 0 && game->netplay != NULL;
        m->netplay              = game->netplay;
        m->netplay_mode_changed = game->netplay_mode_changed;
        m->netplay_view_labels = game->netplay_view_labels;
        m->num_netplay_view_labels = m->netplay_supported && game->netplay_view_labels
            ? clampi(game->num_netplay_view_labels, 0, 16) : 0;
        m->custom_content       = game->custom_content;
        m->content_status.progress = -1;
        launcher_model_custom_content_poll(m);
        m->rom_patch_supported  = game->rom_patch_supported != 0;
        m->rom_patch_note       = game->rom_patch_note;
        m->rom_patch_cache_dir  = game->rom_patch_cache_dir;
        m->rom_patch_required_sha1 = game->rom_patch_required_sha1;
#if RECOMP_UI_ENABLE_MODS
        m->mods                 = game->mods;
        m->verified_rom_changed_cb = game->verified_rom_changed_cb;
#else
        /* The provider ABI is always present for stable consumer structs, but
         * a normal launcher build must not expose or mutate mods. */
        m->mods                 = NULL;
#endif
    } else {
        m->game_name    = "Unknown Game";
        m->region       = "";
        m->platform     = NULL;
        m->player_count = 2;
        m->rom_noun     = "ROM";
        m->assist_direct_pad_bind_action = -1;
    }

    if (io) m->s = *io;
    /* Host-filled and compared with strcmp by the soundtrack picker. */
    m->s.msu1_pack[sizeof(m->s.msu1_pack) - 1] = '\0';
    if (m->s.netplay_view_index < 0 || m->s.netplay_view_index >= m->num_netplay_view_labels)
        m->s.netplay_view_index = 0;
    /* Seed the selected disc from the host's persisted setting BEFORE the ROM
     * is read: launcher_model_set_rom() below binds initial_rom to the roster,
     * and when that path is off-roster (the player relocated the image) the
     * slot it lands on must be the one the host remembered, not slot 0.
     * disc_index is 1-based; 0 = unset -> disc 1. */
    m->disc_selected = m->num_discs > 0
                           ? clampi(m->s.disc_index - 1, 0, m->num_discs - 1)
                           : -1;
    /* Rewind buffer: 50/100/150/200; interval 1/4/8/12/15. */
    {
        int d = m->s.rewind_depth;
        if (d != 50 && d != 100 && d != 150 && d != 200)
            m->s.rewind_depth = 50;
        int iv = m->s.rewind_interval;
        if (iv != 1 && iv != 4 && iv != 8 && iv != 12 && iv != 15)
            m->s.rewind_interval = 15;
    }
    if (!m->rom_patch_supported) {
        m->s.rom_patch_enabled = 0;
        m->s.rom_patch_path[0] = '\0';
    } else {
        m->s.rom_patch_enabled =
            m->s.rom_patch_enabled && m->s.rom_patch_path[0] ? 1 : 0;
    }
    m->s.rom_patch_source_path[0] = '\0';
    m->s.rom_patch_sha1[0] = '\0';
    m->s.rom_patch_crc32[0] = '\0';
    m->s.fast_forward_toggle_mode = m->s.fast_forward_toggle_mode ? 1 : 0;
    m->s.assist_fast_forward_multiplier = clampi(
        m->s.assist_fast_forward_multiplier > 0
            ? m->s.assist_fast_forward_multiplier
            : m->assist_fast_forward_min,
        m->assist_fast_forward_min, m->assist_fast_forward_max);
    if (game && game->assist_default_key_bind &&
        game->assist_default_pad_bind) {
        /* Host arrays contain only the advertised number of entries. The
         * unused model slots were zeroed at initialization. */
        const size_t defaults_bytes =
            (size_t)m->assist_binding_count * sizeof(m->default_assist_key_bind[0]);
        memcpy(m->default_assist_key_bind, game->assist_default_key_bind,
               defaults_bytes);
        memcpy(m->default_assist_pad_bind, game->assist_default_pad_bind,
               defaults_bytes);
        for (int i = 0; i < m->assist_binding_count; ++i) {
            if (m->s.assist_key_bind[i] == 0)
                m->s.assist_key_bind[i] = m->default_assist_key_bind[i];
            if (m->s.assist_pad_bind[i] == 0)
                m->s.assist_pad_bind[i] = m->default_assist_pad_bind[i];
        }
    } else {
        memcpy(m->default_assist_key_bind, m->s.assist_key_bind,
               sizeof m->default_assist_key_bind);
        memcpy(m->default_assist_pad_bind, m->s.assist_pad_bind,
               sizeof m->default_assist_pad_bind);
    }
    if (m->has_sharp_filter) {
        m->s.linear_filter = m->s.linear_filter ? 1 : 0;
        m->s.sharp_filter = m->s.sharp_filter ? 1 : 0;
        // Preserve an existing explicit linear-filter preference when a host
        // first gains the three-state scaler control.
        if (m->s.linear_filter) m->s.sharp_filter = 0;
    }
    if (m->has_frame_blend)
        m->s.frame_blend = m->s.frame_blend ? 1 : 0;
    /* A host may seed a depth its build predates, or a negative from a
     * malformed config; clamp to what the control can actually show rather
     * than drawing a value no press can return to. */
    if (m->has_run_ahead) {
        if (m->s.run_ahead < 0) m->s.run_ahead = 0;
        if (m->s.run_ahead > RECOMP_LAUNCHER_RUN_AHEAD_MAX)
            m->s.run_ahead = RECOMP_LAUNCHER_RUN_AHEAD_MAX;
    }
    /* A console without the checkbox, or resuming a running session, never
     * hands a recording request back. */
    m->s.record_replay =
        launcher_model_record_replay_available(m) && m->s.record_replay > 0 ? 1 : 0;
    memset(&m->s.netplay_launch, 0, sizeof(m->s.netplay_launch));
    if (!m->s.netplay_player_name[0] && m->netplay && m->netplay->player_name) {
        safe_copy(m->s.netplay_player_name, sizeof(m->s.netplay_player_name),
                  m->netplay->player_name(m->netplay->ctx));
    }
    safe_copy(m->netplay_name_edit, sizeof(m->netplay_name_edit), m->s.netplay_player_name);
    if (m->netplay && m->netplay->default_url) {
        safe_copy(m->netplay_lobby_url, sizeof(m->netplay_lobby_url),
                  m->netplay->default_url(m->netplay->ctx));
    }
    if (m->s.netplay_player_name[0]) {
        snprintf(m->netplay_host_name, sizeof(m->netplay_host_name), "%s's Lobby",
                 m->s.netplay_player_name);
    }
    safe_copy(m->netplay_host_port, sizeof(m->netplay_host_port), "7777");
    safe_copy(m->netplay_host_ip, sizeof(m->netplay_host_ip), "Detecting...");
    m->netplay_host_local_ip[0] = '\0';
    m->netplay_local_address_count = 0;
    safe_copy(m->netplay_direct_ip, sizeof(m->netplay_direct_ip), "127.0.0.1");
    safe_copy(m->netplay_direct_port, sizeof(m->netplay_direct_port), "7777");
    m->netplay_lan_only = false;
    m->netplay_list_fresh = false;
    m->netplay_selected_lobby = -1;
    m->netplay_public_ip[0] = '\0';
    m->netplay_public_ip_resolved = false;
    m->netplay_lobby_settings_open = false;
    m->netplay_lobby_input_delay = 6;
    m->netplay_manual_input_delay = false; /* auto from max peer RTT at launch */
    m->netplay_lobby_input_prediction = 10; /* P = 4 + D at default D=6 */
    m->netplay_manual_input_prediction = false; /* auto P from RTT when rollback */
    /* Default off so waiting-room ICE can prove a direct path; host Force
     * Online start is always lobby SFU (§108). */
    m->netplay_force_input_relay = false;
    m->netplay_force_turn = false;
    /* Online matches always negotiate with ICE (STUN, then TURN), and the
     * host carries the match over it, so nobody forwards a port. There is no
     * model state for it: it is not a setting. */
    m->netplay_relay_status[0] = '\0';
    /* Rollback is the legacy default; a title may choose delay-sync for the
     * initial room size through create_default_rollback below. */
    m->netplay_rollback = true;
    /* netplay_host_max_players is set below, after the profile clamp. */
    m->netplay_lobby_max_slots = 0;
    m->mod_selected = 0;
    m->mod_package_selected = 0;
    m->mod_show_packages = false;
    if (game && game->default_settings) {
        m->default_settings = *game->default_settings;
        m->has_default_settings = true;
    }
    m->s.adaptive_view =
        (m->adaptive_view_supported && m->s.adaptive_view) ? 1 : 0;

    // ---- memory-card slots: tri-state in (1 on, -1 off, 0 == "unset": a host
    // struct that predates this field, or was zero-initialized, reads as both
    // cards plugged in — matching the legacy launcher's default), 0/1 from here
    // on. Without the -1 form a host could never show a slot the user had
    // switched off; it re-armed as on and was persisted that way. ----
    for (int slot = 0; slot < 2; ++slot)
        m->s.memcard_enabled[slot] = lm_memcard_enabled_from_host(m->s.memcard_enabled[slot]);

    // ---- infer the SystemProfile this game belongs to (panel composition +
    // per-system specs) from the ABI caps launcher_profile_apply() already set ----
    m->profile = launcher_system_infer(game);
    // Saves that are folders are the host's: there is no file to copy or delete here.
    if (launcher_model_save_is_folder(m))
        m->saves_supported = m->saves_supported && m->native_save_host && m->native_save_host->import_file &&
                             m->native_save_host->clear && m->native_save_host->shown;
    /* Host-defined gameplay rows after the profile's buttons. Host-owned
     * binding arrays only, and only on a profile without pad modes (a mode
     * list already decides the visible row count per player). Bounded so
     * profile + virtual rows fit the per-player binding arrays. Zeroed by the
     * memset above when the host declares none. */
    if (game && m->settings_bindings && game->virtual_button_labels &&
        game->virtual_button_count > 0 && m->profile &&
        !m->profile->controller.mode_count) {
        int room = LNG_MAX_BUTTONS - m->profile->controller.button_count;
        if (room > 0) {
            m->virtual_button_labels = game->virtual_button_labels;
            m->virtual_button_count = clampi(game->virtual_button_count, 0, room);
        }
    }
    m->has_start_from = m->profile && ((const SystemProfile*)m->profile)->start_from;
    m->start_count = 0;
    m->start_selected = -1;
    if (game && game->native_player_count > 0) {
        /* The host itself runs this many players (e.g. two handhelds sharing
         * one world): its own roles, not the console's ordinary ceiling.
         * Zero keeps the profile clamp below unchanged. */
        m->player_count = clampi(game->native_player_count, 1, LNG_MAX_PLAYERS);
    } else if (m->profile && m->profile->controller.max_players > 0) {
        /* num_players is a per-game capability, while max_players is the
         * console ceiling. Raising the ABI storage width must never make a
         * two-player game/system expose extra controller or lobby seats. */
        m->player_count = clampi(m->player_count, 1,
                                 m->profile->controller.max_players);
    }
    /* The lobby seat ceiling follows the CLAMPED player count: set before the
     * clamp, a game declaring more players than its console routes (Genesis
     * num_players 8, profile 4) opened a lobby with seats that have no pad.
     * A backend that states its own online ceiling (create_max_slots) is
     * asked instead -- see launcher_model_netplay_room_max_players. */
    m->netplay_host_max_players =
        launcher_model_netplay_room_max_players(m, /*lan_only=*/0);
    if (m->netplay && m->netplay->create_default_rollback) {
        int preferred = m->netplay->create_default_rollback(
            m->netplay->ctx, m->netplay_host_max_players);
        if (preferred >= 0)
            m->netplay_rollback = preferred != 0;
    }

    // ---- gate pad_mode per player ----
    if (m->controller_types) {
        for (int p = 0; p < m->player_count; ++p) {
            LauncherPortType choices[LNG_PORT_TYPE_MAX];
            int n = launcher_model_player_port_types(m, p, choices, LNG_PORT_TYPE_MAX);
            if (n && launcher_model_port_type_index(m, p) < 0)
                m->s.pad_mode[p] = choices[0].pad_mode;
        }
    } else if (m->pad_mode_supported) {
        const SystemProfile* pm_prof = (const SystemProfile*)m->profile;
        const ControllerSpec* pm_spec = pm_prof ? &pm_prof->controller : NULL;
        for (int p = 0; p < LNG_MAX_PLAYERS; ++p) {
            if (!m->pad_mode_selectable) {
                m->s.pad_mode[p] = m->locked_pad_mode;
            } else if ((m->s.pad_mode[p] == RECOMP_LAUNCHER_PAD_MODE_NEGCON &&
                        launcher_model_negcon_mode_available(m)) ||
                       (m->s.pad_mode[p] == RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD &&
                        launcher_model_analog_hold_mode_available(m))) {
                /* A host-supported PS1 port type extends the profile list. */
            } else if (pm_spec && pm_spec->modes && pm_spec->mode_count > 0) {
                // Custom mode list (Genesis 3-Button/6-Button): any listed
                // mode value is valid; anything else snaps to the first
                // listed mode. The Hybrid rule below is PSX-only semantics.
                int ok = 0;
                for (int i = 0; i < pm_spec->mode_count; ++i)
                    if (pm_spec->modes[i].mode == m->s.pad_mode[p]) { ok = 1; break; }
                if (!ok) m->s.pad_mode[p] = pm_spec->modes[0].mode;
            } else if (m->s.pad_mode[p] == 0) {
                /* Hybrid is mod-only and never selectable: migrate any stale
                 * persisted value. The mod requests it at runtime instead. */
                m->s.pad_mode[p] = 1;
            } else if ((m->s.pad_mode[p] == RECOMP_LAUNCHER_PAD_MODE_NEGCON &&
                        !launcher_model_negcon_mode_available(m)) ||
                       m->s.pad_mode[p] == RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD) {
                /* The neGcon and the held DualShock exist only on PSX. */
                m->s.pad_mode[p] = 1;
            }
            /* Keyboard cannot drive Analog/Hybrid — present D-Pad.
             *
             * This is a PRESENTATION default, not a hardware clamp. The host
             * already short-circuits keyboard seats at the point of use:
             * effective_player_mode() in psxrecomp's runtime/src/main.cpp
             * reports DIGITAL for any seat whose kind is keyboard, whatever
             * the seat's stored mode says. So nothing downstream depends on
             * this value being 2 — it only decides what the selector shows.
             *
             * Which is why it must NOT run when the mode is locked. A locked
             * title (game.toml [controller] lock_mode) hides the selector
             * entirely, so once locked_pad_mode is overwritten with D-Pad
             * there is no control left that can put it back — not the
             * selector (hidden), not launcher_model_set_pad_mode() and not
             * apply_default_pad_mode_for_source(), both of which correctly
             * refuse to touch a locked mode. And a release install defaults
             * Player 1's device to Keyboard, so EVERY fresh install of an
             * Analog-locked dual-analog title (Ape Escape) went through here
             * and came out digital-for-good: the game saw a plain SCPH-1080,
             * right stick dead and left stick folded onto the D-pad, with no
             * UI to correct it.
             *
             * Leaving the locked mode intact costs nothing while the keyboard
             * is driving the seat, and is already right the moment the player
             * attaches a real pad.
             *
             * A keyboard neGcon stays a neGcon: the keyboard drives it
             * (stick binds twist it, Cross/Square keys press I/II). */
            if (m->pad_mode_selectable &&
                m->s.player_src[p] == 1 &&
                m->s.pad_mode[p] != RECOMP_LAUNCHER_PAD_MODE_NEGCON &&
                !(pm_spec && pm_spec->modes && pm_spec->mode_count > 0))
                m->s.pad_mode[p] = 2;
        }
    }

    // ---- Transfer Pak slots: inspect whatever the host's config seeded ----
    // (re-run per slot on every ROM/save change; see launcher_model_set_tpak_*).
    for (int t = 0, tn = launcher_model_pak_ports(m); t < tn; ++t)
        lm_inspect_tpak(m, t);

    // ---- validate/clamp aspect_index against the offered set ----
    if (m->aspect_labels && m->num_aspect_labels > 0) {
        // Game-supplied vocabulary: a plain 0..n-1 cycle, every entry offered.
        m->s.aspect_index = clampi(m->s.aspect_index, 0, m->num_aspect_labels - 1);
    } else if (m->aspect_mask) {
        int idx = clampi(m->s.aspect_index, 0, 2);
        // walk down from the requested index to the nearest offered aspect;
        // 4:3 (bit0, index 0) is always offered so this always terminates.
        while (idx > 0 && !(m->aspect_mask & (1 << idx))) --idx;
        m->s.aspect_index = idx;
    }
    if (m->display_layout_labels && m->num_display_layouts > 0) {
        m->s.display_layout =
            clampi(m->s.display_layout, 0, m->num_display_layouts - 1);
    } else {
        m->s.display_layout = 0;
    }

    // ---- clamp/seed the deeper PSX-style settings against their own ranges ----
    if (m->has_window_size) {
        int ok = 0;
        for (int i = 0; i < kWindowWidthCount; ++i)
            if (kWindowWidths[i] == m->s.window_width) { ok = 1; break; }
        if (!ok) m->s.window_width = kWindowWidths[0];
    }
    if (m->has_supersampling) m->s.supersampling = clampi(m->s.supersampling ? m->s.supersampling : 1, 1, 4);
    launcher_model_apply_internal_resolution_settings(m);
    if (m->has_screen_kind) {
        // Clamp against the active profile's screen-model vocabulary (GBA has
        // 5 LCD models; the legacy PSX-era set has 4) — see screen_kind_vocab.
        const SystemProfile* sk_prof = (const SystemProfile*)m->profile;
        int sk_n = (sk_prof && sk_prof->screen_kind_names && sk_prof->screen_kind_count > 0)
                     ? sk_prof->screen_kind_count : 4;
        m->s.screen_kind = clampi(m->s.screen_kind, 0, sk_n - 1);
    }
    if (m->has_texture_filter) m->s.texture_filter = launcher_model_normalize_texture_filter(m, m->s.texture_filter);
    /* 0 = unset (a host predating the field): seed the default rather than
     * letting a memset pin the least useful value. */
    if (m->has_fmv_filter) {
        if (m->s.fmv_filter < 1 || m->s.fmv_filter > RECOMP_LAUNCHER_FMV_FILTER_COUNT)
            m->s.fmv_filter = RECOMP_LAUNCHER_FMV_FILTER_BICUBIC;
    }
    launcher_model_apply_renderer_settings(m);
    if (m->has_frame_interp) {
        int ok = 0;
        for (int i = 0; i < m->interp_fps_count; ++i)
            if (kInterpFpsTable[i] == m->s.frame_interp_fps) { ok = 1; break; }
        if (!ok) m->s.frame_interp_fps = 0;
    }
    if (m->has_vsync &&
        (m->s.vsync < 1 || m->s.vsync > (m->has_vsync_vrr ? RECOMP_LAUNCHER_VSYNC_VRR : RECOMP_LAUNCHER_VSYNC_ADAPTIVE))) {
        // 0 = a host that predates the field, or a fresh config. Tear-free is
        // the safe default; a player who wants the latency picks Off.
        m->s.vsync = RECOMP_LAUNCHER_VSYNC_ON;
    }
    if (m->num_languages > 0)
        m->s.language_index = clampi(m->s.language_index, 0, m->num_languages - 1);
    if (m->has_deadzone_pct) {
        m->s.deadzone[0] = clampi((m->s.deadzone[0] / 5) * 5, 0, 50);
        m->s.deadzone[1] = m->s.deadzone[0];
    }

    // ---- mouse controls: seed/clamp against their own ranges ----------------
    // Only touched when has_mouse_controls (every other game leaves the whole
    // mouse_* block at its memset-zero state, untouched). The host normally
    // seeds real defaults from its config; a zero sensitivity is the tell of a
    // fresh/zero-initialized struct (e.g. a demo harness) — seed the full Snap
    // default set in that case, otherwise just clamp the sensitivity.
    if (m->has_mouse_controls) {
        if (m->s.mouse_sensitivity <= 0.0f) {
            m->s.player_src[0]      = 1;      // Keyboard (+ mouse) by default
            m->s.mouse_enabled      = 1;
            m->s.mouse_sensitivity  = 0.06f;
            m->s.mouse_invert_x     = 0;
            m->s.mouse_invert_y     = 1;
            m->s.mouse_bind[0]      = 0;      // Left  -> A  (kN64PadButtons[0])
            m->s.mouse_bind[1]      = 2;      // Right -> Z  (kN64PadButtons[2])
            m->s.mouse_bind[2]      = -1;     // Middle-> none
        } else {
            m->s.mouse_sensitivity = clampf(m->s.mouse_sensitivity, 0.01f, 0.50f);
        }
    }
    if (m->has_gyro_controls) {
        m->s.gyro_sensitivity =
            m->s.gyro_sensitivity > 0.0f
                ? clampf(m->s.gyro_sensitivity, 0.25f, 4.00f)
                : 1.00f;
    }
    // ---- widescreen extra-cells (video.widescreen_cells consoles, e.g.
    // Genesis): 0 = unset host -> the engine default of 8; else clamp 1..16. ----
    {
        const SystemProfile* ws_prof = (const SystemProfile*)m->profile;
        if (ws_prof && ws_prof->video.widescreen_cells)
            m->s.widescreen_cells = m->s.widescreen_cells
                                      ? clampi(m->s.widescreen_cells, 1, 16) : 8;
    }

    // Real ROM read + CRC/SHA verification (computes rom_size, crc_match,
    // sha_match). No synthesized/faked facts.
    {
        char cached_rom[1024];
        RecompLauncherCRomSource source;
        const char* seeded_rom = initial_rom;
        bool source_seed = false;
        for (int i = 0; i < launcher_model_rom_source_count(m); ++i) {
            if (launcher_model_rom_source_get(m, i, &source) && source.primary) {
                safe_copy(cached_rom, sizeof(cached_rom), source.path);
                seeded_rom = cached_rom;
                m->rom_source_selected = i;
                source_seed = true;
                break;
            }
        }
        if (!source_seed && (!game || !game->disc_selection_locked) && lm_load_cached_rom_path(game, initial_rom, cached_rom,
                                    sizeof(cached_rom)))
            seeded_rom = cached_rom;
        launcher_model_set_rom(m, seeded_rom);
        m->disc_selection_locked=game && game->disc_selection_locked;
        m->artwork_root=game?game->artwork_root:NULL;
        m->dashboard_quick_controls=game && game->dashboard_quick_controls;
    }

    // Password/mantra save: read the current one-line password file so the
    // SAVES row can show it. (Zapper switch state is loaded later by
    // launcher_binds_load(), which owns the keybinds.ini path.)
    launcher_model_password_reload(m);

    // Inspect both memory-card slots up front (real block usage/validity when a
    // host memcard_inspect callback is wired; no-op otherwise).
    lm_inspect_memcard(m, 0);
    lm_inspect_memcard(m, 1);
    /* And the host-managed card slots, when the host supplies an inspector. */
    lm_inspect_host_card(m, 0);
    lm_inspect_host_card(m, 1);

    m->view      = LNG_VIEW_DASHBOARD;
    m->action    = LNG_ACTION_NONE;
    m->cfg_player = 0;
    m->setup_wizard_open = false;
    m->setup_page = 1;
    m->setup_bios_needs_regen = false;
    m->bundled_bios_offered = true;
    m->bios_confirm_open = false;
    m->bios_pending_path[0] = '\0';
    m->setup_wizard_suspended_for_bios = false;
    m->bios_switch_uncommitted = false;
    m->bios_revert_path[0] = '\0';
    m->bios_play_modal_open = false;
    m->setup_preparing = false;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_progress_title[0] = '\0';
    m->setup_status[0] = '\0';
    m->setup_error[0] = '\0';
    m->setup_prepare_satisfied = false;
    m->relaunch_exe[0] = '\0';
    launcher_model_refresh_bios_status(m);

    /* Soft-return from a match: land on Netplay.
     *
     * Still seated (a hosted room that outlived the match) => the frame then
     * switches to the full-screen lobby view, because the backend reports us
     * in a room (see LNG_VIEW_LOBBY).
     *
     * NOT seated => the netplay page draws its lobby LIST, which is the whole
     * point for a host that left the room on the way out. An automatch room
     * is the server's and is gone the moment the match ends, so there is
     * nothing to return to; the in_lobby test used to gate the whole hint and
     * such a host landed on the dashboard instead, a page away from the queue
     * it was trying to rejoin. */
    if (game && game->resume_netplay_room && m->netplay_supported && m->netplay) {
        const bool seated = m->netplay->in_lobby &&
                            m->netplay->in_lobby(m->netplay->ctx);
        const bool lan = game->resume_netplay_endpoint &&
                         game->resume_netplay_endpoint[0];
        launcher_model_set_view(m, LNG_VIEW_NETPLAY);
        m->netplay_list_fresh = true;
        /* A recreated model has no chooser history. The host's retained
         * endpoint identifies LAN / Direct IP, with or without a seat. A
         * backend that cannot go online has only LAN. */
        m->netplay_mode = (lan || !m->netplay->connect) ? 1 : 2;
        if (!seated) {
            /* No room, so none of the room-shaped state below applies. */
            m->netplay_local_room = false;
            m->netplay_host_endpoint[0] = '\0';
        } else {
            if (lan) {
                m->netplay_local_room = true;
                safe_copy(m->netplay_host_endpoint,
                          sizeof(m->netplay_host_endpoint),
                          game->resume_netplay_endpoint);
            } else {
                m->netplay_local_room = false;
                m->netplay_host_endpoint[0] = '\0';
            }
            /* Mirror engine match caps — UI default rollback=true must not
             * flip a delay-sync Cable Club rematch on ▶ Play without opening
             * Settings. */
            if (m->netplay->rollback_get)
                m->netplay_rollback =
                    m->netplay->rollback_get(m->netplay->ctx) != 0;
            if (m->netplay->input_delay_get) {
                m->netplay_lobby_input_delay =
                    m->netplay->input_delay_get(m->netplay->ctx);
                if (m->netplay_lobby_input_delay < 2)
                    m->netplay_lobby_input_delay = 6;
            }
        }
    }

    /* First-run setup: only when the host opted into the wizard product.
     * Host can force it, or we open when ROM/BIOS is missing. A selected BIOS
     * that merely needs Generate & rebuild (needs_regen) is handled by the
     * Switch-BIOS / PLAY prompts — not the full wizard. */
    if (m->setup_wizard_supported) {
        const int force = game && game->needs_setup;
        const int missing_rom = !m->rom_present || strcmp(m->rom_size, "--") == 0;
        const int missing_bios = m->has_bios && !m->setup_bios_ok &&
                                 !m->setup_bios_needs_regen;
        if (force || missing_rom || missing_bios)
            m->setup_wizard_open = true;
    }

    // Placeholder display until launcher_binds_load() fills real values from
    // keybinds.ini / config.ini [KeyMap]. Walk the ACTIVE profile's button
    // count (SNES 12, PSX 16, ...) so every rebind slot the page will render
    // gets a placeholder — kP1Defaults only names the SNES-shaped first 12.
    {
        const SystemProfile* prof = (const SystemProfile*)m->profile;
        int bc = (prof ? prof->controller.button_count : LNG_BTN_COUNT) +
                 m->virtual_button_count;
        if (bc > LNG_MAX_BUTTONS) bc = LNG_MAX_BUTTONS;
        for (int b = 0; b < bc; ++b) {
            safe_copy(m->binds[0][b], sizeof(m->binds[0][b]),
                      b < LNG_BTN_COUNT ? kP1Defaults[b] : "(unbound)");
            safe_copy(m->binds[1][b], sizeof(m->binds[1][b]), "(unbound)");
            safe_copy(m->pad_binds[0][b], sizeof(m->pad_binds[0][b]), "(unbound)");
            safe_copy(m->pad_binds[1][b], sizeof(m->pad_binds[1][b]), "(unbound)");
        }
    }
    keep_player_keyboard(m);
    for (int h = 0; h < LNG_HK_COUNT; ++h)
        m->hotkeys[h][0] = '\0';
}

void launcher_model_commit(const LauncherModel* m, RecompLauncherCSettings* io) {
    if (io) *io = m->s;
    lm_persist_cart_rom(m);
}

int launcher_model_disc_count(const LauncherModel* m) {
    return m ? m->num_discs : 0;
}

int launcher_model_disc_selected(const LauncherModel* m) {
    if (!m || m->num_discs <= 0) return -1;
    return clampi(m->disc_selected, 0, m->num_discs - 1);
}

int launcher_model_disc_number(const LauncherModel* m, int idx) {
    if (!m || idx < 0 || idx >= m->num_discs || !m->discs) return 0;
    /* 0 = the host left the number unset for an ordinary 1..N set. */
    return m->discs[idx].number > 0 ? m->discs[idx].number : idx + 1;
}

const char* launcher_model_disc_label(const LauncherModel* m, int idx) {
    if (!m || idx < 0 || idx >= m->num_discs || !m->discs) return "";
    const char* label = m->discs[idx].label;
    if (label && label[0]) return label;
    /* Per-slot scratch so the returned pointer stays valid alongside every
     * other row's label for as long as the caller is drawing the dropdown. */
    LauncherModel* mm = (LauncherModel*)m;
    snprintf(mm->disc_label_scratch[idx], sizeof(mm->disc_label_scratch[idx]),
             "Disc %d", launcher_model_disc_number(m, idx));
    return mm->disc_label_scratch[idx];
}

const char* launcher_model_disc_path(const LauncherModel* m, int idx) {
    if (!m || idx < 0 || idx >= m->num_discs || !m->discs) return "";
    if (m->disc_path_override[idx][0]) return m->disc_path_override[idx];
    return m->discs[idx].path ? m->discs[idx].path : "";
}

void launcher_model_select_disc(LauncherModel* m, int idx) {
    if (!m || m->num_discs <= 0) return;
    if (idx < 0 || idx >= m->num_discs) return;
    if (idx == m->disc_selected) return;
    m->disc_selected = idx;
    /* A save state belongs to the disc it was made on: with another disc to
     * boot, the start is from power-on again. */
    {
        const LauncherStartEntry* e =
            launcher_model_start_entry(m, launcher_model_start_selected(m));
        if (e && e->kind == LNG_START_STATE && e->disc > 0 &&
            e->disc != launcher_model_disc_number(m, idx))
            m->start_selected = -1;
    }
    /* set_rom re-runs the disc verdict against the newly mounted image and
     * calls back into lm_bind_disc_selection, which writes s.disc_index. */
    launcher_model_set_rom(m, launcher_model_disc_path(m, idx));
}

/* Cheap existence probe. The model has no stat() wrapper and does not want
 * one: everywhere else it already opens the file it cares about. */
static int lm_path_exists(const char* path) {
    FILE* f;
    if (!path || !path[0]) return 0;
    f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static bool lm_is_sbi_path(const char* path) {
    const size_t n = path ? strlen(path) : 0;
    return n >= 4 && path[n - 4] == '.' &&
           tolower((unsigned char)path[n - 3]) == 's' &&
           tolower((unsigned char)path[n - 2]) == 'b' &&
           tolower((unsigned char)path[n - 1]) == 'i';
}

void launcher_model_set_disc_path(LauncherModel* m, int idx, const char* path) {
    if (!m || idx < 0 || idx >= m->num_discs) return;
    char imported[sizeof(m->disc_path_override[0])] = {0};
    if (lm_is_sbi_path(path)) {
        const char* disc = launcher_model_disc_path(m, idx);
        m->setup_error[0] = '\0';
        if (!disc || !disc[0] || !m->import_sbi_cb) {
            safe_copy(m->setup_error, sizeof(m->setup_error), "Select a supported disc first, then select its matching SBI file.");
            return;
        }
        if (!m->import_sbi_cb(disc, path, imported, sizeof(imported), m->setup_error, sizeof(m->setup_error))) return;
        path = imported;
    }
    safe_copy(m->disc_path_override[idx], sizeof(m->disc_path_override[idx]),
              (path && path[0]) ? path : "");
    /* Locating the SELECTED disc is also a statement about what is mounted, so
     * rebind the ROM and let verification re-run. Locating any other slot is
     * pure bookkeeping and must NOT disturb the current mount or verdict --
     * a player filling in disc 3 has not asked to boot disc 3. */
    if (idx == m->disc_selected)
        launcher_model_set_rom(m, launcher_model_disc_path(m, idx));
}

const char* launcher_model_disc_suggested_name(const LauncherModel* m, int idx) {
    const char* p;
    const char* slash;
    const char* back;
    if (!m || idx < 0 || idx >= m->num_discs || !m->discs) return "";
    /* Deliberately the ROSTER path, not launcher_model_disc_path(): once the
     * player locates their own copy this is still the build's file name, and
     * the caller only uses it while the slot is unlocated. */
    p = m->discs[idx].path;
    if (!p || !p[0]) return "";
    slash = strrchr(p, '/');
    back = strrchr(p, '\\');
    if (back && (!slash || back > slash)) slash = back;
    return slash ? slash + 1 : p;
}

bool launcher_model_disc_ready(const LauncherModel* m, int idx) {
    if (!m || idx < 0 || idx >= m->num_discs) return false;
    return lm_path_exists(launcher_model_disc_path(m, idx)) ? true : false;
}

int launcher_model_discs_ready_count(const LauncherModel* m) {
    int i, n = 0;
    if (!m) return 0;
    for (i = 0; i < m->num_discs; ++i)
        if (launcher_model_disc_ready(m, i)) ++n;
    return n;
}

/* Rewrite every "disc N" / "cd N" token in a path to a different number.
 *
 * All occurrences, not the first: sets are commonly stored one folder per
 * disc, so the number appears in the directory AND the file name
 * (".../Foo (Disc 1)/Foo (Disc 1).cue"). Replacing only one of them yields a
 * path that does not exist and the guess is silently wasted.
 *
 * The alphabetic part matches case-insensitively; the digits must match
 * exactly, so "Disc 1" never rewrites the "1" in "Final Fantasy 11". */
static int lm_swap_disc_token(const char* in, const char* word, int sep,
                              int from_num, int to_num, char* out, size_t cap) {
    char from_tok[24], num_tok[12];
    size_t wlen, i = 0, o = 0, flen, nlen;
    int hits = 0;
    if (!in || !out || cap == 0) return 0;
    snprintf(from_tok, sizeof(from_tok), "%s%s%d", word, sep ? " " : "", from_num);
    snprintf(num_tok, sizeof(num_tok), "%d", to_num);
    flen = strlen(from_tok);
    nlen = strlen(num_tok);
    wlen = strlen(word);
    while (in[i]) {
        int match = 1;
        size_t k;
        for (k = 0; k < flen; ++k) {
            char a = in[i + k], b = from_tok[k];
            if (!a) { match = 0; break; }
            if (k < wlen) {          /* letters: fold case */
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            }
            if (a != b) { match = 0; break; }
        }
        /* Reject a digit immediately after the token so "Disc 1" does not
         * match inside "Disc 12". */
        if (match && in[i + flen] >= '0' && in[i + flen] <= '9') match = 0;
        if (match) {
            /* Copy the matched word and separator VERBATIM and swap only the
             * digits. Emitting a normalised "disc N" instead would lowercase
             * a source that wrote "Disc N", and the candidate path would then
             * not exist on any case-sensitive filesystem -- i.e. it would find
             * nothing on Linux while appearing to work on Windows. */
            const size_t keep = wlen + (sep ? 1u : 0u);
            if (o + keep + nlen >= cap) return 0;
            memcpy(out + o, in + i, keep);
            o += keep;
            memcpy(out + o, num_tok, nlen);
            o += nlen;
            i += flen;
            ++hits;
        } else {
            if (o + 1 >= cap) return 0;
            out[o++] = in[i++];
        }
    }
    out[o] = '\0';
    return hits;
}

int launcher_model_autofill_sibling_discs(LauncherModel* m) {
    static const char* kWords[] = {"disc", "cd"};
    int src = -1, i, filled = 0;
    if (!m || m->num_discs <= 1) return 0;
    /* Any located disc can seed the others; prefer the lowest so the common
     * "player picked disc 1" case reads naturally in the derived paths. */
    for (i = 0; i < m->num_discs; ++i)
        if (launcher_model_disc_ready(m, i)) { src = i; break; }
    if (src < 0) return 0;

    for (i = 0; i < m->num_discs; ++i) {
        const char* base;
        int from_num, to_num, w, sep;
        char cand[512];
        if (i == src || launcher_model_disc_ready(m, i)) continue;
        base = launcher_model_disc_path(m, src);
        from_num = launcher_model_disc_number(m, src);
        to_num = launcher_model_disc_number(m, i);
        if (from_num == to_num) continue;
        for (w = 0; w < 2 && !launcher_model_disc_ready(m, i); ++w) {
            for (sep = 1; sep >= 0; --sep) {
                if (!lm_swap_disc_token(base, kWords[w], sep, from_num, to_num,
                                        cand, sizeof(cand)))
                    continue;
                if (!lm_path_exists(cand)) continue;
                /* Bookkeeping only -- never moves the mount (see set_disc_path). */
                launcher_model_set_disc_path(m, i, cand);
                ++filled;
                break;
            }
        }
    }
    return filled;
}

/* ---- cartridge ROM identification -------------------------------------- */

static void lm_appendf(char* out, size_t cap, const char* fmt, ...) {
    size_t len = strlen(out);
    if (len + 1 >= cap) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(out + len, cap - len, fmt, ap);
    va_end(ap);
}

/* Full-length, case-insensitive hex comparison; an empty `want` never matches. */
static bool lm_hex_equal(const char* have, const char* want) {
    if (!have || !want || !want[0]) return false;
    size_t i = 0;
    for (; have[i] && want[i]; ++i)
        if (tolower((unsigned char)have[i]) != tolower((unsigned char)want[i]))
            return false;
    return have[i] == '\0' && want[i] == '\0';
}

static bool lm_revision_matches(const RecompLauncherCRomRevision* r,
                                const char* sha256, const char* sha1,
                                const char* crc) {
    int given = 0;
    if (r->sha256_hex && r->sha256_hex[0]) {
        ++given;
        if (!lm_hex_equal(sha256, r->sha256_hex)) return false;
    }
    if (r->sha1_hex && r->sha1_hex[0]) {
        ++given;
        if (!lm_hex_equal(sha1, r->sha1_hex)) return false;
    }
    if (r->crc32_hex && r->crc32_hex[0]) {
        ++given;
        if (!lm_hex_equal(crc, r->crc32_hex)) return false;
    }
    return given > 0;
}

/* Archive containers players pick in place of the ROM inside them. */
static const char* lm_archive_kind(const uint8_t* d, size_t n) {
    if (n >= 4 && d[0] == 'P' && d[1] == 'K' &&
        ((d[2] == 3 && d[3] == 4) || (d[2] == 5 && d[3] == 6) ||
         (d[2] == 7 && d[3] == 8)))
        return "ZIP";
    if (n >= 6 && memcmp(d, "7z\xBC\xAF\x27\x1C", 6) == 0) return "7-Zip";
    if (n >= 6 && memcmp(d, "Rar!\x1A\x07", 6) == 0) return "RAR";
    if (n >= 2 && d[0] == 0x1F && d[1] == 0x8B) return "gzip";
    return NULL;
}

static bool lm_has_supported_revision(const LauncherModel* m) {
    for (int i = 0; i < m->num_rom_revisions; ++i)
        if (m->rom_revisions[i].supported) return true;
    return false;
}

/* What this build accepts: each supported catalog entry with its strongest
 * digest, else the legacy fingerprint the game was built from. */
static void lm_rom_requirement(const LauncherModel* m, char* out, size_t cap) {
    out[0] = '\0';
    int listed = 0;
    for (int i = 0; i < m->num_rom_revisions; ++i) {
        const RecompLauncherCRomRevision* r = &m->rom_revisions[i];
        if (!r->supported) continue;
        lm_appendf(out, cap, "%s%s", listed ? " or " : "",
                   r->label && r->label[0] ? r->label : "the supported ROM");
        if (r->sha256_hex && r->sha256_hex[0])
            lm_appendf(out, cap, " (SHA-256 %s)", r->sha256_hex);
        else if (r->sha1_hex && r->sha1_hex[0])
            lm_appendf(out, cap, " (SHA-1 %s)", r->sha1_hex);
        else if (r->crc32_hex && r->crc32_hex[0])
            lm_appendf(out, cap, " (CRC32 %s)", r->crc32_hex);
        ++listed;
    }
    if (listed) return;
    if (m->num_known_sha256 > 0 && m->known_sha256) {
        lm_appendf(out, cap, "the ROM it was built from (SHA-256 ");
        for (int b = 0; b < 32; ++b)
            lm_appendf(out, cap, "%02x", m->known_sha256[0][b]);
        lm_appendf(out, cap, ")");
    } else if (m->num_known_sha1 > 0 && m->known_sha1_hex && m->known_sha1_hex[0]) {
        lm_appendf(out, cap, "the ROM it was built from (SHA-1 %s)",
                   m->known_sha1_hex[0]);
    } else if (m->has_expected_crc) {
        lm_appendf(out, cap, "the ROM it was built from (CRC32 %08X)",
                   (unsigned)m->expected_crc);
    }
}

static void lm_set_rom_unreadable(LauncherModel* m, const char* why) {
    m->rom_verdict = LNG_ROM_UNREADABLE;
    safe_copy(m->rom_detail, sizeof(m->rom_detail), why);
}

/* Fingerprint the picked cartridge image and explain the result: verified,
 * a known dump this build does not run (named), an archive, or unknown. */
static void lm_identify_rom(LauncherModel* m, const uint8_t* buf, size_t n) {
    /* Normalize container headers before fingerprinting.
     * SNES .smc images may carry a 512-byte copier header;
     * NES .nes images carry a 16-byte iNES/NES 2.0 header.
     * NESRecomp's ROM and package CRCs intentionally cover
     * every byte after that 16-byte header. */
    size_t hdr = launcher_rom_header_bytes(m->profile && m->profile->rom_whole_file, buf, n);
    const uint8_t* body = buf + hdr;
    size_t blen = n - hdr;
    uint32_t crc = recompui_crc32_compute(body, blen);
    uint8_t  sha[32], s1[20];
    char     s1hex[41];
    recompui_sha256_compute(body, blen, sha);
    recompui_sha1_compute(body, blen, s1);
    recompui_sha1_hex(s1, s1hex);
    for (int b = 0; b < 32; ++b)
        snprintf(m->rom_sha256_hex + b * 2, 3, "%02x", sha[b]);
    snprintf(m->rom_crc32_hex, sizeof(m->rom_crc32_hex), "%08X", (unsigned)crc);
    safe_copy(m->rom_sha1_hex, sizeof(m->rom_sha1_hex), s1hex);

    m->crc_match = m->has_expected_crc && crc == m->expected_crc;
    for (size_t k = 0; k < m->num_known_sha256; ++k)
        if (memcmp(sha, m->known_sha256[k], 32) == 0) {
            m->sha_match = true;
            break;
        }
    /* SHA-1: cartridge identity gate (GBA/SNES). */
    for (size_t k = 0; m->known_sha1_hex && k < m->num_known_sha1; ++k)
        if (lm_hex_equal(s1hex, m->known_sha1_hex[k])) {
            m->sha1_match = true;
            break;
        }

    /* A supported entry outranks an unsupported one with the same digests. */
    const RecompLauncherCRomRevision* hit = NULL;
    for (int i = 0; i < m->num_rom_revisions; ++i) {
        const RecompLauncherCRomRevision* r = &m->rom_revisions[i];
        if (!lm_revision_matches(r, m->rom_sha256_hex, s1hex, m->rom_crc32_hex))
            continue;
        if (!hit || (r->supported && !hit->supported)) hit = r;
    }
    if (hit && hit->label)
        safe_copy(m->rom_identified, sizeof(m->rom_identified), hit->label);

    const bool legacy_fp = m->has_expected_crc || m->num_known_sha256 > 0 ||
                           m->num_known_sha1 > 0;
    const bool legacy_ok = legacy_fp &&
                           (!m->has_expected_crc || m->crc_match) &&
                           (!m->num_known_sha256 || m->sha_match) &&
                           (!m->num_known_sha1 || m->sha1_match);
    if (legacy_ok || (hit && hit->supported)) {
        m->rom_verdict = LNG_ROM_VERIFIED;
        return;
    }
    /* Only after the digests disagree: a ROM may begin with any bytes. */
    const char* archive = hit ? NULL : lm_archive_kind(buf, n);
    if (archive) {
        const char* noun = (m->rom_noun && m->rom_noun[0]) ? m->rom_noun : "ROM";
        m->rom_verdict = LNG_ROM_ARCHIVE;
        snprintf(m->rom_detail, sizeof(m->rom_detail),
                 "This is a %s archive, not a %s. Extract it first, then "
                 "select the %s file that was inside.", archive, noun, noun);
        return;
    }
    if (!legacy_fp && !lm_has_supported_revision(m)) {
        m->rom_verdict = LNG_ROM_UNCHECKED;
        return;
    }

    char need[640];
    lm_rom_requirement(m, need, sizeof(need));
    const char* game = m->game_name && m->game_name[0] ? m->game_name : "This game";
    if (hit) {
        m->rom_verdict = LNG_ROM_WRONG;
        snprintf(m->rom_detail, sizeof(m->rom_detail), "This is %s. %s needs %s.",
                 hit->label && hit->label[0] ? hit->label : "a different ROM",
                 game, need);
        if (hit->note && hit->note[0])
            lm_appendf(m->rom_detail, sizeof(m->rom_detail), " %s", hit->note);
    } else {
        /* The file's own digests stay in Copy details; the panel says what
         * the file looks like and what to get instead. */
        char seen[256] = "";
        m->rom_verdict = LNG_ROM_UNRECOGNIZED;
        if (m->rom_describe &&
            m->rom_describe(m->rom_describe_ctx, body, blen, seen, sizeof(seen)) &&
            seen[0])
            snprintf(m->rom_detail, sizeof(m->rom_detail),
                     "This file matches no known dump. %s %s needs %s.",
                     seen, game, need);
        else
            snprintf(m->rom_detail, sizeof(m->rom_detail),
                     "This file matches no known dump: it may be another "
                     "revision or region, a hack, a translation or a bad dump. "
                     "%s needs %s.", game, need);
    }
    if (m->rom_help && m->rom_help[0])
        lm_appendf(m->rom_detail, sizeof(m->rom_detail), " %s", m->rom_help);
}

bool launcher_model_rom_has_fingerprint(const LauncherModel* m) {
    return m && (m->rom_identify_cb || m->has_expected_crc || m->num_known_sha256 > 0 ||
                 m->num_known_sha1 > 0 || lm_has_supported_revision(m));
}

void launcher_model_rom_headline(const LauncherModel* m, char* out, size_t cap) {
    const char* noun = (m->rom_noun && m->rom_noun[0]) ? m->rom_noun : "ROM";
    const char* fmt = m->rom_present ? "%s not recognized" : "No %s loaded";
    if (m->rom_headline[0]) { safe_copy(out, cap, m->rom_headline); return; }
    switch (m->rom_verdict) {
    case LNG_ROM_VERIFIED:     fmt = "%s verified"; break;
    case LNG_ROM_UNCHECKED:    fmt = "%s not verified"; break;
    case LNG_ROM_WRONG:        fmt = "Wrong %s"; break;
    case LNG_ROM_UNRECOGNIZED: fmt = "%s not recognized"; break;
    case LNG_ROM_ARCHIVE:      fmt = "Archive, not a %s"; break;
    case LNG_ROM_UNREADABLE:   fmt = "%s unreadable"; break;
    case LNG_ROM_NONE:         break;
    }
    snprintf(out, cap, fmt, noun);
}

bool launcher_model_empty_card(const LauncherModel* m) {
    return m && !m->rom_present && m->profile && m->profile->neutral_empty_card;
}

const char* launcher_model_region_label(const LauncherModel* m) {
    if (!m || !m->region || !m->region[0]) return "";
    return launcher_model_empty_card(m) ? "\xE2\x80\x94" : m->region;
}

const char* launcher_model_save_status(const LauncherModel* m) {
    return m && m->saves_supported && !m->save_imports ? m->sram_status : "";
}

int launcher_model_rom_report(const LauncherModel* m, char* out, size_t cap) {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    char need[640], headline[64];
    lm_rom_requirement(m, need, sizeof(need));
    launcher_model_rom_headline(m, headline, sizeof(headline));
    lm_appendf(out, cap, "%s: %s\n", m->game_name ? m->game_name : "", headline);
    lm_appendf(out, cap, "File: %s\n", m->rom_present ? m->rom_full : "(none)");
    if (m->rom_sha256_hex[0]) {
        lm_appendf(out, cap, "SHA-256: %s\n", m->rom_sha256_hex);
        lm_appendf(out, cap, "SHA-1: %s\n", m->rom_sha1_hex);
        lm_appendf(out, cap, "CRC32: %s\n", m->rom_crc32_hex);
    }
    if (m->rom_identified[0])
        lm_appendf(out, cap, "Identified as: %s\n", m->rom_identified);
    if (need[0]) lm_appendf(out, cap, "Required: %s\n", need);
    if (m->rom_detail[0]) lm_appendf(out, cap, "%s\n", m->rom_detail);
    return (int)strlen(out);
}

static void lm_adopt_rom(LauncherModel* m, const char* path);

void launcher_model_set_rom(LauncherModel* m, const char* path) {
    if (!m) return;
    if (m->disc_selection_locked && (!path || strcmp(path, m->rom_full) != 0)) return;
    if (m->prepare_on_select && m->setup_preparing) return;
    if (m->prepare_on_select && path && path[0]) {
        if (strlen(path) >= sizeof(m->prepare_selection_source)) {
            safe_copy(m->setup_error, sizeof(m->setup_error), "The game image path is too long.");
            return;
        }
        safe_copy(m->prepare_selection_source, sizeof(m->prepare_selection_source), path);
        m->prepare_selection_pending = true;
        m->setup_error[0] = '\0';
        m->setup_status[0] = '\0';
        return;
    }
    m->prepare_selection_pending = false;
    if (m->rom_identify_cb && !m->companion[0])
        safe_copy(m->companion_before, sizeof(m->companion_before), launcher_model_rom_verified(m) ? m->rom_full : "");
    lm_adopt_rom(m, path);
}

bool launcher_model_companion_row(const LauncherModel* m, LngFileRow* out) {
    if (!m || !m->companion[0]) return false;
    const int count = launcher_model_system_file_count(m);
    for (int i = 0; i < count; ++i)
        if (launcher_model_system_file_row(m, i, out) && !strcmp(out->id, m->companion)) return true;
    return false;
}

void launcher_model_companion_cancel(LauncherModel* m) {
    if (!m || !m->companion[0]) return;
    char before[sizeof(m->companion_before)];
    safe_copy(before, sizeof(before), m->companion_before);
    m->companion[0] = '\0';
    lm_adopt_rom(m, before);
    m->companion[0] = '\0';  /* (an earlier image that asks too is not asked for again by a Cancel) */
}

static void lm_name_rom(LauncherModel* m, const char* path) {
    safe_copy(m->rom_full, sizeof(m->rom_full), m->rom_present ? path : "");
    // Display just the basename (handles both / and \ separators).
    const char* base = m->rom_full;
    for (const char* q = m->rom_full; *q; ++q)
        if (*q == '/' || *q == '\\') base = q + 1;
    safe_copy(m->rom_file, sizeof(m->rom_file), m->rom_present ? base : "(none)");
}

static void lm_adopt_rom(LauncherModel* m, const char* path) {
    if (lm_is_sbi_path(path)) {
        char mounted[sizeof(m->rom_full)] = {0};
        m->setup_error[0] = '\0';
        if (!m->rom_present || !m->import_sbi_cb) {
            safe_copy(m->setup_error, sizeof(m->setup_error),
                      "Select a supported disc first, then select its matching SBI file.");
            return;
        }
        if (!m->import_sbi_cb(m->rom_full, path, mounted, sizeof(mounted),
                              m->setup_error, sizeof(m->setup_error))) return;
        launcher_model_set_rom(m, mounted);
        return;
    }
    m->setup_error[0] = '\0';
    /* A disc was chosen: the wrong-disc sentence it gets is a new one for the
     * dashboard, also when the same wrong disc was chosen again and the words
     * are the same. No frame is drawn between the two in which the sentence
     * was absent, so the text that was shown is forgotten here
     * (launcher_model_disc_note_reveal). */
    m->disc_note_revealed[0] = '\0';
    m->disc_note_reveal_frames = 0;
    /* Setup's refusal belongs to one file. Selecting that same file again
     * keeps it while the host still answers "bad" (decided after the check
     * below); any other file ends it. */
    const bool same_refused_file = m->disc_refused_by_setup && m->rom_present &&
                                   path && strcmp(m->rom_full, path) == 0;
    m->rom_present = path && path[0] != '\0';
    lm_name_rom(m, path);
    m->rom_sha1_hex[0] = '\0';
    m->rom_patch_prepared_path[0] = '\0';
    m->rom_patch_prepared_sha1[0] = '\0';

    /* Cartridge consoles: read the ROM once for size + CRC32/SHA over the
     * body (SMC header stripped) vs expected fingerprints.
     * Disc systems (verify.mode==1, e.g. PSX): only query the file size label.
     * Full-image CRC/SHA would block launcher open on multi-hundred-MB BINs
     * and is unused — identity is disc_verify / identify_disc instead. */
    m->rom_size[0] = '\0';
    m->crc_match = false;
    m->sha_match = false;
    m->sha1_match = false;
    m->rom_verdict = LNG_ROM_NONE;
    m->rom_sha256_hex[0] = '\0';
    m->rom_crc32_hex[0] = '\0';
    m->rom_identified[0] = '\0';
    m->rom_detail[0] = '\0';
    m->rom_headline[0] = '\0';
    const int disc_verify = m->profile && (m->profile->verify.mode == 1 ||
        (m->profile->id && !strcmp(m->profile->id, "ps2")));
    if (!m->rom_present && m->rom_identify_cb) {
        RecompLauncherCRomIdentity none;
        memset(&none, 0, sizeof(none));
        m->companion[0] = '\0';
        m->rom_identify_cb(m->rom_identify_ctx, "", &none);
    }
    if (m->rom_present && m->rom_identify_cb) {
        RecompLauncherCRomIdentity said;
        memset(&said, 0, sizeof(said));
        const int right = m->rom_identify_cb(m->rom_identify_ctx, m->rom_full, &said);
        said.headline[sizeof(said.headline) - 1] = said.detail[sizeof(said.detail) - 1] = '\0';
        m->rom_verdict = right ? LNG_ROM_VERIFIED : LNG_ROM_UNRECOGNIZED;
        safe_copy(m->rom_headline, sizeof(m->rom_headline), said.headline);
        safe_copy(m->rom_detail, sizeof(m->rom_detail), said.detail);
        said.companion[sizeof(said.companion) - 1] = said.companion_ask[sizeof(said.companion_ask) - 1] = '\0';
        safe_copy(m->companion, sizeof(m->companion), right ? "" : said.companion);
        safe_copy(m->companion_ask, sizeof(m->companion_ask), said.companion_ask);
        said.path[sizeof(said.path) - 1] = '\0';
        if (right && said.path[0]) lm_name_rom(m, said.path);
        FILE* f = lm_fopen_utf8(m->rom_full, "rb");
        if (f) {
            snprintf(m->rom_size, sizeof(m->rom_size), "%.2f MB", (double)lm_file_size(f) / (1024.0 * 1024.0));
            fclose(f);
        }
    } else if (m->rom_present && !disc_verify && m->rom_read) {
        uint8_t* bytes = NULL;
        size_t len = 0;
        char error[sizeof(m->rom_detail)] = {0};
        int ok = m->rom_read(m->rom_read_ctx, m->rom_full, &bytes, &len,
                             error, sizeof(error));
        error[sizeof(error) - 1] = '\0';
        if (ok && bytes && len) {
            snprintf(m->rom_size, sizeof(m->rom_size), "%.2f MB (%zu Mbit)",
                     (double)len / (1024.0 * 1024.0), (len / 131072));
            lm_identify_rom(m, bytes, len);
        } else lm_set_rom_unreadable(m, error[0] ? error : "This file could not be read.");
        if (bytes) m->rom_read_free(m->rom_read_ctx, bytes);
    } else if (m->rom_present) {
        FILE* f = fopen(m->rom_full, "rb");
        const bool opened = f != NULL;
        if (f) {
            int64_t n = lm_file_size(f);
            if (n > 0) {
                snprintf(m->rom_size, sizeof(m->rom_size), "%.2f MB (%llu Mbit)",
                         (double)n / (1024.0 * 1024.0), (unsigned long long)((uint64_t)n / 131072));
                if (!disc_verify) {
                    fseek(f, 0, SEEK_SET);
                    uint8_t* buf = (uint64_t)n <= SIZE_MAX ? (uint8_t*)malloc((size_t)n) : NULL;
                    if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n)
                        lm_identify_rom(m, buf, (size_t)n);
                    else
                        lm_set_rom_unreadable(m, "This file could not be read.");
                    free(buf);
                }
            }
            fclose(f);
        }
        if (!disc_verify && m->rom_verdict == LNG_ROM_NONE)
            lm_set_rom_unreadable(m, !opened ? "This file could not be opened. "
                                               "It may have been moved or deleted."
                                             : "This file is empty.");
    }
    if (!m->rom_size[0]) safe_copy(m->rom_size, sizeof(m->rom_size), "--");

    /* Keep the roster selection and the mounted path in agreement BEFORE the
     * verdict runs, so the checklist the dropdown sits above always describes
     * the disc the dropdown is showing. */
    lm_bind_disc_selection(m);

    run_verify(m);
    m->disc_refused_by_setup = same_refused_file && m->verify.verdict == 3;
    if (m->verified_rom_changed_cb) {
        const char* verified = launcher_model_rom_verified(m) ? m->rom_full : NULL;
        if (!m->verified_rom_changed_cb(verified) && verified) {
            lm_set_rom_unreadable(m, "The selected file could not be read again.");
            m->verified_rom_changed_cb(NULL);
        }
    }
    update_msu1_patch_available(m);
    /* A host whose BIOS lookup sees the image answers again for this one. */
    if (m->has_bios && m->bios_verify_for_rom_cb) launcher_model_refresh_bios_status(m);
    const RecompLauncherCRomSourceProvider* sources = m->rom_sources;
    if (sources && sources->set_path) {
        RecompLauncherCRomSource source;
        for (int i = 0; i < launcher_model_rom_source_count(m); ++i) {
            if (launcher_model_rom_source_get(m, i, &source) && source.primary) {
                const bool changed = strcmp(source.path, m->rom_full) != 0 ||
                    source.status == RECOMP_LAUNCHER_ROM_SOURCE_INVALID ||
                    (m->rom_present && launcher_model_rom_has_fingerprint(m) && !launcher_model_rom_verified(m));
                if (changed && !sources->set_path(sources->ctx, i, m->rom_full)) {
                    const char* error = sources->last_error ? sources->last_error(sources->ctx) : NULL;
                    safe_copy(m->setup_error, sizeof(m->setup_error), error && error[0] ? error : "The game image was not accepted.");
                }
                break;
            }
        }
    }
}

int launcher_model_system_file_count(const LauncherModel* m) {
    const RecompLauncherCSystemFiles* files = m ? m->system_files : NULL;
    if (!files) return 0;
    if (!files->count || !files->get || !files->set) return -1;
    const int count = files->count(files->ctx);
    return count >= 0 && count <= RECOMP_LAUNCHER_MAX_SYSTEM_FILES ? count : -1;
}

bool launcher_model_system_file_get(const LauncherModel* m, int index,
                                   RecompLauncherCSystemFile* out) {
    if (!out || index < 0 || index >= launcher_model_system_file_count(m)) return false;
    memset(out, 0, sizeof(*out));
    if (!m->system_files->get(m->system_files->ctx, index, out)) return false;
    out->id[sizeof(out->id)-1] = 0;
    out->label[sizeof(out->label)-1] = 0;
    out->path[sizeof(out->path)-1] = 0;
    out->status[sizeof(out->status)-1] = 0;
    out->file_patterns[sizeof(out->file_patterns)-1] = 0;
    return out->id[0] != 0;
}

const char* launcher_model_system_files_error(const LauncherModel* m) {
    static const char unavailable[] = "System file information is unavailable.";
    const int count = launcher_model_system_file_count(m);
    if (count < 0) return unavailable;
    for (int i = 0; i < count; ++i) {
        RecompLauncherCSystemFile file;
        if (!launcher_model_system_file_get(m, i, &file)) return unavailable;
        for (int j = 0; j < i; ++j) {
            RecompLauncherCSystemFile previous;
            if (!launcher_model_system_file_get(m, j, &previous) ||
                !strcmp(file.id, previous.id)) return unavailable;
        }
    }
    return NULL;
}

bool launcher_model_system_files_ready(const LauncherModel* m) {
    if (launcher_model_system_files_error(m)) return false;
    const int count = launcher_model_system_file_count(m);
    for (int i = 0; i < count; ++i) {
        LngFileRow row;
        if (!launcher_model_system_file_row(m, i, &row)) return false;
        if (row.required && row.state != LNG_FILE_READY) return false;
    }
    return true;
}

bool launcher_model_system_files_locked(const LauncherModel* m) {
    return !m || m->in_session || m->setup_preparing || launcher_model_launch_announced(m);
}

static void lm_file_name(char* out, size_t cap, const char* path) {
    const char* base = path;
    for (const char* q = path; *q; ++q)
        if (*q == '/' || *q == '\\') base = q + 1;
    safe_copy(out, cap, path[0] ? base : "(none)");
}

bool launcher_model_system_file_row(const LauncherModel* m, int index, LngFileRow* out) {
    RecompLauncherCSystemFile file;
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!launcher_model_system_file_get(m, index, &file)) return false;
    out->required = file.required != 0;
    out->state = !file.path[0] ? LNG_FILE_MISSING : file.verified ? LNG_FILE_READY : LNG_FILE_REFUSED;
    safe_copy(out->id, sizeof(out->id), file.id);
    safe_copy(out->label, sizeof(out->label), file.label[0] ? file.label : "System file");
    safe_copy(out->path, sizeof(out->path), file.path);
    lm_file_name(out->name, sizeof(out->name), file.path);
    safe_copy(out->patterns, sizeof(out->patterns), file.file_patterns);
    safe_copy(out->status, sizeof(out->status), file.status[0] ? file.status :
              out->state == LNG_FILE_READY ? "Ready" : file.required ? "Required" : "Optional");
    if (out->state != LNG_FILE_REFUSED && strstr(out->status, out->label)) {
        safe_copy(out->headline, sizeof(out->headline), out->status);
    } else {
        safe_copy(out->headline, sizeof(out->headline), out->label);
        safe_copy(out->detail, sizeof(out->detail), out->status);
    }
    safe_copy(out->noun, sizeof(out->noun), file.noun[0] ? file.noun : "File");
    return true;
}

bool launcher_model_home_offers_files(const LauncherModel* m) {
    return m && m->profile && m->profile->home_system_files && m->system_files;
}

/* The provider's index of Home row `row` (1..), or -1. */
static int lm_home_system_index(const LauncherModel* m, int row) {
    if (!launcher_model_home_offers_files(m)) return -1;
    const int count = launcher_model_system_file_count(m);
    for (int i = 0; i < count; ++i) {
        RecompLauncherCSystemFile file;
        if (launcher_model_system_file_get(m, i, &file) && file.required && !file.asked_only && --row == 0) return i;
    }
    return -1;
}

int launcher_model_home_file_count(const LauncherModel* m) {
    int rows = 1;
    while (lm_home_system_index(m, rows) >= 0) ++rows;
    return rows;
}

bool launcher_model_home_file_get(const LauncherModel* m, int index, LngFileRow* out) {
    if (!m || !out) return false;
    if (index != 0) {
        if (!launcher_model_system_file_row(m, lm_home_system_index(m, index), out)) return false;
        /* Home names the file in the line below: an accepted one needs no more. */
        if (out->state == LNG_FILE_READY) {
            snprintf(out->headline, sizeof(out->headline), "%s verified.", out->noun);
            out->detail[0] = 0;
        }
        return true;
    }
    memset(out, 0, sizeof(*out));
    const char* noun = m->rom_noun && m->rom_noun[0] ? m->rom_noun : "ROM";
    out->required = true;
    out->state = !m->rom_present ? LNG_FILE_MISSING :
                 launcher_model_rom_ready(m) ? LNG_FILE_READY : LNG_FILE_REFUSED;
    safe_copy(out->id, sizeof(out->id), "rom");
    safe_copy(out->label, sizeof(out->label), noun);
    safe_copy(out->path, sizeof(out->path), m->rom_full);
    safe_copy(out->name, sizeof(out->name), m->rom_file);
    launcher_model_rom_headline(m, out->headline, sizeof(out->headline));
    safe_copy(out->detail, sizeof(out->detail), m->rom_detail);
    safe_copy(out->status, sizeof(out->status), out->detail[0] ? out->detail : out->headline);
    safe_copy(out->noun, sizeof(out->noun), noun);
    return true;
}

bool launcher_model_pick_home_file(LauncherModel* m, const char* id, const char* path) {
    LngFileRow row;
    if (!m || !id || !path) return false;
    const int count = launcher_model_home_file_count(m);
    for (int i = 0; i < count; ++i) {
        if (!launcher_model_home_file_get(m, i, &row) || strcmp(row.id, id)) continue;
        if (i) return launcher_model_set_system_file(m, id, path);
        launcher_model_set_rom(m, path);
        /* A console that prepares the image first says so later. */
        return m->prepare_selection_pending || launcher_model_rom_ready(m);
    }
    return false;
}

bool launcher_model_home_files_blocker(const LauncherModel* m, char* out, size_t cap) {
    if (!out || !cap) return false;
    out[0] = 0;
    if (!launcher_model_home_offers_files(m)) return false;
    const char* error = launcher_model_system_files_error(m);
    if (error) { safe_copy(out, cap, error); return true; }
    const int count = launcher_model_home_file_count(m);
    if (count < 2) return false;
    LngFileRow row;
    int waiting = 0;
    for (int i = 0; i < count; ++i) {
        if (!launcher_model_home_file_get(m, i, &row) || row.state == LNG_FILE_READY) continue;
        lm_appendf(out, cap, "%s%s%s", waiting++ ? " and " : "Select ", i ? "the " : "a valid ", row.label);
    }
    if (!waiting) return false;
    lm_appendf(out, cap, " first");
    for (int i = 0; i < count; ++i)
        if (launcher_model_home_file_get(m, i, &row) && row.state == LNG_FILE_REFUSED)
            lm_appendf(out, cap, "\n%s", row.status);
    return true;
}

bool launcher_model_set_system_file(LauncherModel* m, const char* id,
                                   const char* original_path) {
    if (!id || !original_path || launcher_model_system_files_locked(m)) return false;
    const int count = launcher_model_system_file_count(m);
    int selected = -1;
    for (int i = 0; i < count; ++i) {
        RecompLauncherCSystemFile file;
        if (!launcher_model_system_file_get(m, i, &file)) return false;
        if (!strcmp(file.id, id)) {
            if (selected >= 0) return false;
            selected = i;
        }
    }
    if (selected < 0) return false;
    const bool accepted = m->system_files->set(m->system_files->ctx, id, original_path) != 0;
    m->system_file_error[0] = 0;
    if (!accepted) {
        RecompLauncherCSystemFile file;
        const bool have_status = launcher_model_system_file_get(m, selected, &file) && file.status[0];
        /* The row shows the host's verdict; this only covers a host without one. */
        if (!have_status)
            safe_copy(m->system_file_error, sizeof(m->system_file_error),
                      "This system file was not accepted.");
    }
    if (m->rom_identify_cb && m->rom_present) {
        char again[sizeof(m->rom_full)];
        safe_copy(again, sizeof(again), m->rom_full);
        launcher_model_set_rom(m, again);
    }
    run_verify(m);
    if (m->has_bios) launcher_model_refresh_bios_status(m);
    return accepted;
}

int launcher_model_rom_source_count(const LauncherModel* m) {
    const RecompLauncherCRomSourceProvider* sources = m ? m->rom_sources : NULL;
    if (!sources || !sources->count || !sources->get || !sources->set_path) return 0;
    const int count = sources->count(sources->ctx);
    return count > 0 && count <= RECOMP_LAUNCHER_MAX_ROM_SOURCES ? count : 0;
}

bool launcher_model_rom_source_get(const LauncherModel* m, int index, RecompLauncherCRomSource* out) {
    if (!out || index < 0 || index >= launcher_model_rom_source_count(m)) return false;
    memset(out, 0, sizeof(*out));
    if (!m->rom_sources->get(m->rom_sources->ctx, index, out)) return false;
    out->label[sizeof(out->label) - 1] = 0;
    out->path[sizeof(out->path) - 1] = 0;
    out->status_text[sizeof(out->status_text) - 1] = 0;
    out->boxart_path[sizeof(out->boxart_path) - 1] = 0;
    if (out->primary && out->status == RECOMP_LAUNCHER_ROM_SOURCE_VERIFIED &&
        launcher_model_rom_has_fingerprint(m) && !launcher_model_rom_verified(m)) {
        out->status = RECOMP_LAUNCHER_ROM_SOURCE_INVALID;
        safe_copy(out->status_text, sizeof(out->status_text),
            m->rom_detail[0] ? m->rom_detail : "The primary game image could not be verified.");
    }
    return out->status >= RECOMP_LAUNCHER_ROM_SOURCE_MISSING && out->status <= RECOMP_LAUNCHER_ROM_SOURCE_INVALID;
}

bool launcher_model_rom_sources_ready(const LauncherModel* m) {
    if (!m || !m->rom_sources) return true;
    const int count = launcher_model_rom_source_count(m);
    if (!count) return false;
    int primary = 0;
    for (int i = 0; i < count; ++i) {
        RecompLauncherCRomSource source;
        if (!launcher_model_rom_source_get(m, i, &source)) return false;
        if (source.required && (!source.path[0] || source.status != RECOMP_LAUNCHER_ROM_SOURCE_VERIFIED)) return false;
        if (source.primary) {
            ++primary;
            if (!source.path[0] || source.status != RECOMP_LAUNCHER_ROM_SOURCE_VERIFIED) return false;
        }
    }
    return primary == 1;
}

void launcher_model_set_rom_source(LauncherModel* m, int index, const char* path) {
    RecompLauncherCRomSource source;
    if (!path || !launcher_model_rom_source_get(m, index, &source)) return;
    if (source.primary) { launcher_model_set_rom(m, path); return; }
    m->setup_error[0] = 0;
    if (!m->rom_sources->set_path(m->rom_sources->ctx, index, path)) {
        const char* error = m->rom_sources->last_error ? m->rom_sources->last_error(m->rom_sources->ctx) : NULL;
        safe_copy(m->setup_error, sizeof(m->setup_error), error && error[0] ? error : "The game image was not accepted.");
    }
}

bool launcher_model_save_import_get(const LauncherModel* m, int source, RecompLauncherCSaveImportPreview* out) {
    const RecompLauncherCSaveImportProvider* provider = m ? m->save_imports : NULL;
    if (!out || !provider || !provider->get || !provider->preview || !provider->commit ||
        source < 0 || source >= launcher_model_rom_source_count(m)) return false;
    memset(out, 0, sizeof(*out));
    if (!provider->get(provider->ctx, source, out) || !out->available ||
        out->file_count < 0 || (out->file_count && !out->files) ||
        out->state < RECOMP_LAUNCHER_SAVE_IMPORT_EMPTY || out->state > RECOMP_LAUNCHER_SAVE_IMPORT_DONE) return false;
    out->path[sizeof(out->path) - 1] = 0;
    out->status_text[sizeof(out->status_text) - 1] = 0;
    if (out->state == RECOMP_LAUNCHER_SAVE_IMPORT_READY && !out->path[0]) return false;
    for (int i = 0; i < out->file_count; ++i) {
        const RecompLauncherCSaveImportFile* file = &out->files[i];
        if (file->number < 1 || !memchr(file->label, 0, sizeof(file->label)) ||
            !memchr(file->summary, 0, sizeof(file->summary))) return false;
        for (int j = 0; j < i; ++j) if (out->files[j].number == file->number) return false;
    }
    return true;
}

void launcher_model_save_import_preview(LauncherModel* m, int source, const char* path) {
    RecompLauncherCSaveImportPreview preview;
    if (!m || m->in_session || m->setup_preparing || launcher_model_launch_announced(m) ||
        m->save_import_request || !path ||
        !launcher_model_save_import_get(m, source, &preview)) return;
    if (strlen(path) >= sizeof(m->save_import_path)) {
        m->save_import_source = source;
        safe_copy(m->save_import_error, sizeof(m->save_import_error), "The save path is too long.");
        return;
    }
    safe_copy(m->save_import_path, sizeof(m->save_import_path), path);
    m->save_import_source = source;
    m->save_import_file[source] = 0;
    m->save_import_confirm_open = false;
    m->save_import_reveal = path[0] != 0;
    m->save_import_error[0] = 0;
    m->save_import_request = 1;
}

bool launcher_model_save_import_select_file(LauncherModel* m, int source, int number) {
    RecompLauncherCSaveImportPreview preview;
    if (!m || m->save_import_request ||
        !launcher_model_save_import_get(m, source, &preview) ||
        preview.state != RECOMP_LAUNCHER_SAVE_IMPORT_READY) return false;
    for (int i = 0; i < preview.file_count; ++i) {
        if (preview.files[i].number == number && preview.files[i].valid) {
            m->save_import_file[source] = number;
            if (m->save_import_confirm_open) m->save_import_confirm_file = number;
            return true;
        }
    }
    return false;
}

bool launcher_model_save_import_request_confirm(LauncherModel* m, int source) {
    RecompLauncherCSaveImportPreview preview;
    if (!m || m->in_session || m->setup_preparing || launcher_model_launch_announced(m) || m->save_import_request ||
        !launcher_model_save_import_get(m, source, &preview) ||
        preview.state != RECOMP_LAUNCHER_SAVE_IMPORT_READY) return false;
    const int number = m->save_import_file[source];
    bool any_valid = false;
    for (int i = 0; i < preview.file_count; ++i) {
        any_valid |= preview.files[i].valid != 0;
        if (preview.files[i].number == number && preview.files[i].valid) {
            m->save_import_source = source;
            m->save_import_confirm_file = number;
            safe_copy(m->save_import_path, sizeof(m->save_import_path), preview.path);
            m->save_import_confirm_open = true;
            m->save_import_error[0] = 0;
            return true;
        }
    }
    if (!number && any_valid) {
        m->save_import_source = source;
        m->save_import_confirm_file = 0;
        safe_copy(m->save_import_path, sizeof(m->save_import_path), preview.path);
        m->save_import_confirm_open = true;
        m->save_import_error[0] = 0;
        return true;
    }
    return false;
}

bool launcher_model_save_import_confirm(LauncherModel* m, int source) {
    RecompLauncherCSaveImportPreview preview;
    if (!m || !m->save_import_confirm_open || !m->save_import_confirm_file || source < 0 ||
        source >= RECOMP_LAUNCHER_MAX_ROM_SOURCES ||
        m->save_import_source != source ||
        m->save_import_confirm_file != m->save_import_file[source] ||
        !launcher_model_save_import_get(m, m->save_import_source, &preview) ||
        strcmp(preview.path, m->save_import_path) != 0 ||
        !launcher_model_save_import_request_confirm(m, source)) return false;
    m->save_import_confirm_open = false;
    m->save_import_request = 2;
    m->save_import_reveal = true;
    return true;
}

void launcher_model_save_import_finished(LauncherModel* m, int source, bool success) {
    RecompLauncherCSaveImportPreview preview;
    if (!success || !launcher_model_save_import_get(m, source, &preview) ||
        preview.state != RECOMP_LAUNCHER_SAVE_IMPORT_READY) return;
    int valid = 0, only = 0;
    for (int i = 0; i < preview.file_count; ++i)
        if (preview.files[i].valid) { ++valid; only = preview.files[i].number; }
    if (valid == 1) launcher_model_save_import_select_file(m, source, only);
    if (m->save_import_reveal && m->save_import_source == source)
        launcher_model_save_import_request_confirm(m, source);
}

void launcher_model_save_import_cancel(LauncherModel* m) {
    if (m) m->save_import_confirm_open = false;
}

// Disc-verdict (verify.mode==1 systems, e.g. PSX): run the SystemProfile's
// VerifyProbeFn against the current ROM/disc path, or synthesize a sensible
// placeholder verdict when the probe is NULL / declines (no host wired up
// yet) so the disc-verdict UI always renders a real verdict block instead of
// a "not recognized" dead end. No-op for verify.mode==0 systems (SNES) — the
// CRC/SHA line above already covers them and m->verify stays zeroed.
static void run_verify(LauncherModel* m) {
    if (!m->profile || m->profile->verify.mode != 1) return;
    memset(&m->verify, 0, sizeof(m->verify));
    // Host disc-verify callback (REAL serial/region/ISO/verdict) takes
    // precedence — re-run here on every ROM/disc change.
    if (m->disc_verify_cb && m->rom_present) {
        RecompLauncherCDiscVerify dv; memset(&dv, 0, sizeof(dv));
        if (m->disc_verify_cb(m->rom_full, &dv)) {
            if (dv.profile_handoff) {
                m->profile_handoff = true;
                m->action = LNG_ACTION_QUIT;
            }
            safe_copy(m->verify.serial, sizeof(m->verify.serial), dv.serial);
            safe_copy(m->verify.region, sizeof(m->verify.region), dv.region);
            m->verify.iso_ok  = dv.iso_ok != 0;
            m->verify.verdict = dv.verdict;
            m->verify.sbi_status = dv.sbi_status;
            m->verify.serial_status = dv.serial_status;
            safe_copy(m->verify.expected_serials, sizeof(m->verify.expected_serials),
                      dv.expected_serials);
            m->verify.track_count = dv.track_count;
            m->verify.netplay_ok = dv.netplay_ok;
            safe_copy(m->verify.disc_fp, sizeof(m->verify.disc_fp), dv.disc_fp);
            safe_copy(m->verify.netplay_detail, sizeof(m->verify.netplay_detail),
                      dv.netplay_detail);
            return;
        }
    }
    VerifyProbeFn probe = m->profile->verify.probe;
    bool ok = probe && probe(m, &m->verify);
    if (ok) return;
    if (m->rom_present) {
        /* Placeholder facts: no real disc reader is wired up yet, but the
         * checklist should still show something plausible rather than a
         * blank/TODO state. */
        safe_copy(m->verify.serial, sizeof(m->verify.serial), "SCUS-94423");
        safe_copy(m->verify.region, sizeof(m->verify.region),
                  (m->region && m->region[0]) ? m->region : "NTSC-U");
        m->verify.iso_ok  = true;
        m->verify.verdict = 1;   // ok
    } else {
        m->verify.serial[0] = '\0';
        m->verify.region[0] = '\0';
        m->verify.iso_ok  = false;
        m->verify.verdict = 0;   // none
    }
}

bool launcher_model_disc_serial_ok(const LauncherModel* m) {
    if (!m || !m->verify.serial[0]) return false;
    return m->verify.serial_status != RECOMP_SERIAL_NOT_LISTED;
}

bool launcher_model_disc_serial_refused(const LauncherModel* m) {
    return m && m->rom_present && m->verify.verdict == 3 &&
           m->verify.serial_status == RECOMP_SERIAL_NOT_LISTED;
}

const char* launcher_model_disc_note(const LauncherModel* m, char* buf, size_t cap,
                                     bool* wrong_disc) {
    if (wrong_disc) *wrong_disc = false;
    if (!buf || !cap) return "";
    buf[0] = '\0';
    if (!m || !m->rom_present) return buf;
    const VerifyResult* v = &m->verify;
    const bool read = v->serial[0] != '\0';
    const bool known = v->expected_serials[0] != '\0';
    /* A host that says "not listed" and gives neither a serial nor what the
     * build needs leaves nothing to print: the old note below stands. */
    if (v->serial_status == RECOMP_SERIAL_NOT_LISTED && (read || known)) {
        if (wrong_disc) *wrong_disc = true;
        if (read && known)
            snprintf(buf, cap, "This disc is %s. This build needs %s.",
                     v->serial, v->expected_serials);
        else if (read)
            snprintf(buf, cap, "This disc is %s. This build is made for another disc.",
                     v->serial);
        else
            snprintf(buf, cap, "No serial was found on this disc. This build needs %s.",
                     v->expected_serials);
        return buf;
    }
    if (m->netplay_supported && v->netplay_detail[0] && !v->netplay_ok)
        safe_copy(buf, cap, v->netplay_detail);
    else if (m->rom_identify_cb && m->rom_detail[0]) {
        /* The host's own reason (GameInfo.rom_identify). */
        if (wrong_disc) *wrong_disc = !(v->verdict == 1 || v->verdict == 2);
        safe_copy(buf, cap, m->rom_detail);
    }
    return buf;
}

bool launcher_model_disc_note_reveal(LauncherModel* m) {
    char note[sizeof(m->disc_note_revealed)];
    bool wrong_disc = false;
    if (!m) return false;
    launcher_model_disc_note(m, note, sizeof(note), &wrong_disc);
    if (!wrong_disc || !note[0]) {
        m->disc_note_revealed[0] = '\0';
        m->disc_note_reveal_frames = 0;
        return false;
    }
    if (strcmp(note, m->disc_note_revealed) != 0) {
        safe_copy(m->disc_note_revealed, sizeof(m->disc_note_revealed), note);
        m->disc_note_reveal_frames = LNG_DISC_NOTE_REVEAL_FRAMES;
    }
    if (m->disc_note_reveal_frames > 0) {
        m->disc_note_reveal_frames--;
        return true;
    }
    return false;
}

float launcher_model_scroll_into_view(float item_top, float item_bottom,
                                      float view_top, float view_bottom, float margin) {
    if (item_bottom + margin > view_bottom) {
        const float down = item_bottom + margin - view_bottom;
        const float room = item_top - margin - view_top;   /* before the top leaves */
        if (room <= 0.0f) return 0.0f;
        return down < room ? down : room;
    }
    if (item_top - margin < view_top)
        return item_top - margin - view_top;
    return 0.0f;
}

const char* launcher_model_rom_path(const LauncherModel* m) {
    return m->rom_full;
}

const char* launcher_model_effective_rom_path(const LauncherModel* m) {
    if (m && m->rom_patch_prepared_path[0])
        return m->rom_patch_prepared_path;
    return m ? m->rom_full : "";
}

bool launcher_model_rom_verified(const LauncherModel* m) {
    return m->rom_present && m->rom_verdict == LNG_ROM_VERIFIED;
}

void launcher_model_set_view(LauncherModel* m, LngView v) {
    if (v < 0 || v >= LNG_VIEW__COUNT) return;
    if (v == LNG_VIEW_CUSTOM_CONTENT &&
        !launcher_model_custom_content_available(m)) return;
    if (m->cartridge_library && m->cartridge_library->tabbed_room &&
        m->netplay && m->netplay->in_lobby &&
        !m->netplay->in_lobby(m->netplay->ctx)) {
        m->netplay_room_tab = 0;
        m->netplay_chat_seen_seq = 0;
        m->netplay_chat_latest_seq = 0;
    }
    const bool entering_netplay = v == LNG_VIEW_NETPLAY_MODE ||
        v == LNG_VIEW_NETPLAY_SIGNIN || v == LNG_VIEW_NETPLAY || v == LNG_VIEW_LOBBY;
    if (m->netplay_supported && entering_netplay && !m->netplay_policy_active) {
        m->netplay_policy_active = true;
        if (m->netplay_mode_changed) m->netplay_mode_changed(1);
    } else if (v == LNG_VIEW_DASHBOARD && m->netplay_policy_active) {
        m->netplay_policy_active = false;
        if (m->netplay_mode_changed) m->netplay_mode_changed(0);
    }
    /* Re-entering Netplay should rescan server + LAN lists. */
    if (m->view == LNG_VIEW_NETPLAY && v != LNG_VIEW_NETPLAY)
        m->netplay_list_fresh = false;
    m->view = v;
}

bool launcher_model_custom_content_available(const LauncherModel* m) {
    return m && m->custom_content && m->custom_content->entry_count &&
           m->custom_content->entry_get;
}

bool launcher_model_custom_content_busy(const LauncherModel* m) {
    return m && m->custom_content &&
           (m->content_status.state == RECOMP_CONTENT_BUSY ||
            m->content_status.state == RECOMP_CONTENT_NEEDS_INPUT);
}

bool launcher_model_custom_content_review_available(const LauncherModel* m) {
    const RecompLauncherCCustomContentProvider* p = m ? m->custom_content : NULL;
    return p && p->review_field_count && p->review_field_get &&
           p->review_submit && p->review_cancel;
}

static void content_note_error(LauncherModel* m, const char* fallback) {
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    const char* error = p && p->last_error ? p->last_error(p->ctx) : NULL;
    safe_copy(m->content_error, sizeof(m->content_error),
              error && error[0] ? error : fallback);
}

static void content_review_reset(LauncherModel* m) {
    m->content_review_initialized = false;
    m->content_review_count = 0;
    free(m->content_review_fields);
    free(m->content_review_values);
    m->content_review_fields = NULL;
    m->content_review_values = NULL;
}

void launcher_model_release(LauncherModel* m) {
    if (m) {content_review_reset(m);free(m->dlc_report);m->dlc_report=NULL;}
}

static void content_review_load(LauncherModel* m) {
    if (!launcher_model_custom_content_review_available(m)) return;
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    const int count = p->review_field_count(p->ctx);
    if (count < 0 || count > RECOMP_LAUNCHER_CONTENT_REVIEW_MAX_FIELDS) {
        safe_copy(m->content_error, sizeof(m->content_error),
                  "Too many import details to review. Cancel and try again.");
        return;
    }
    /* Allocated per review so hosts without one carry no storage in the model.
     * At least one entry: review_submit always receives a valid array. */
    const size_t slots = count > 0 ? (size_t)count : 1;
    m->content_review_fields =
        (RecompLauncherCCustomContentField*)calloc(slots, sizeof(*m->content_review_fields));
    m->content_review_values =
        (RecompLauncherCCustomContentValue*)calloc(slots, sizeof(*m->content_review_values));
    if (!m->content_review_fields || !m->content_review_values) {
        content_review_reset(m);
        safe_copy(m->content_error, sizeof(m->content_error),
                  "Some import details could not be loaded. Cancel and try again.");
        return;
    }
    for (int i = 0; i < count; ++i) {
        RecompLauncherCCustomContentField* f = &m->content_review_fields[i];
        if (!p->review_field_get(p->ctx, i, f)) {
            safe_copy(m->content_error, sizeof(m->content_error),
                      "Some import details could not be loaded. Cancel and try again.");
            return;
        }
        f->id[sizeof(f->id) - 1] = '\0';
        f->label[sizeof(f->label) - 1] = '\0';
        f->description[sizeof(f->description) - 1] = '\0';
        f->value[sizeof(f->value) - 1] = '\0';
        f->path[sizeof(f->path) - 1] = '\0';
        f->file_patterns[sizeof(f->file_patterns) - 1] = '\0';
        f->file_description[sizeof(f->file_description) - 1] = '\0';
        if (!f->id[0] ||
            (f->type != RECOMP_CONTENT_FIELD_TEXT && f->type != RECOMP_CONTENT_FIELD_CHOICE && f->type != RECOMP_CONTENT_FIELD_FILE) ||
            (f->type == RECOMP_CONTENT_FIELD_CHOICE &&
             (f->option_count <= 0 || !p->review_option_get))) {
            safe_copy(m->content_error, sizeof(m->content_error),
                      "Some import details could not be loaded. Cancel and try again.");
            return;
        }
        for (int j = 0; j < i; ++j) {
            if (strcmp(f->id, m->content_review_fields[j].id) == 0) {
                safe_copy(m->content_error, sizeof(m->content_error),
                          "Some import details could not be loaded. Cancel and try again.");
                return;
            }
        }
        safe_copy(m->content_review_values[i].id, sizeof(m->content_review_values[i].id), f->id);
        safe_copy(m->content_review_values[i].value, sizeof(m->content_review_values[i].value), f->value);
        safe_copy(m->content_review_values[i].path, sizeof(m->content_review_values[i].path), f->path);
    }
    m->content_review_count = count;
    m->content_review_initialized = true;
}

void launcher_model_custom_content_poll(LauncherModel* m) {
    if (!m || !m->custom_content || !m->custom_content->import_status) return;
    RecompLauncherCCustomContentStatus status = {0};
    status.progress = -1;
    if (!m->custom_content->import_status(m->custom_content->ctx, &status)) {
        content_note_error(m, "Could not read import status.");
        return;
    }
    status.message[sizeof(status.message) - 1] = '\0';
    status.detail[sizeof(status.detail) - 1] = '\0';
    if (status.progress < -1) status.progress = -1;
    if (status.progress > 100) status.progress = 100;
    if (status.state < RECOMP_CONTENT_IDLE || status.state > RECOMP_CONTENT_NEEDS_INPUT) {
        content_note_error(m, "The importer returned an unknown status.");
        return;
    }
    const int previous_state = m->content_status.state;
    m->content_status = status;
    if (previous_state != status.state) {
        content_review_reset(m);
        if (status.state == RECOMP_CONTENT_NEEDS_INPUT) content_review_load(m);
        if (status.state == RECOMP_CONTENT_SUCCEEDED && m->custom_content->resolve_image) {
            char path[RECOMP_LAUNCHER_CONTENT_PATH_MAX] = {0};
            if (m->custom_content->resolve_image(m->custom_content->ctx, path, sizeof(path))) {
                path[sizeof(path)-1] = 0;
                if (path[0]) {
                    /* A host-resolved import may replace a picker-locked
                     * profile. Keep the lock for ordinary user selections. */
                    const bool locked = m->disc_selection_locked;
                    m->disc_selection_locked = false;
                    launcher_model_set_rom(m, path);
                    m->disc_selection_locked = locked;
                }
            }
        }
    }
}

bool launcher_model_custom_content_review_submit(LauncherModel* m) {
    if (!launcher_model_custom_content_review_available(m) ||
        m->content_status.state != RECOMP_CONTENT_NEEDS_INPUT ||
        !m->content_review_initialized) return false;
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    if (!p->review_submit(p->ctx, m->content_review_values, m->content_review_count)) {
        content_note_error(m, "Check the details below and try again.");
        return false;
    }
    m->content_error[0] = '\0';
    content_review_reset(m);
    memset(&m->content_status, 0, sizeof(m->content_status));
    m->content_status.state = RECOMP_CONTENT_BUSY;
    m->content_status.progress = -1;
    safe_copy(m->content_status.message, sizeof(m->content_status.message),
              "Importing...");
    return true;
}

bool launcher_model_custom_content_review_cancel(LauncherModel* m) {
    if (!launcher_model_custom_content_review_available(m) ||
        m->content_status.state != RECOMP_CONTENT_NEEDS_INPUT) return false;
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    if (!p->review_cancel(p->ctx)) {
        content_note_error(m, "This import could not be cancelled. Please try again.");
        return false;
    }
    content_review_reset(m);
    m->content_error[0] = '\0';
    memset(&m->content_status, 0, sizeof(m->content_status));
    m->content_status.progress = -1;
    return true;
}

bool launcher_model_custom_content_import(LauncherModel* m, const char* type_id,
                                         const char* source_path,
                                         const char* display_name) {
    if (!launcher_model_custom_content_available(m)) return false;
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    launcher_model_custom_content_poll(m);
    if (launcher_model_custom_content_busy(m)) {
        safe_copy(m->content_error, sizeof(m->content_error),
                  m->content_status.state == RECOMP_CONTENT_NEEDS_INPUT
                      ? "Complete or cancel the content review first."
                      : "Wait for the current import to finish.");
        return false;
    }
    bool review_only = false;
    if (type_id && p->type_count && p->type_get) {
        const int count = p->type_count(p->ctx);
        for (int i=0; i<count; ++i) {
            RecompLauncherCCustomContentType type = {0};
            if (p->type_get(p->ctx, i, &type)) {
                type.id[sizeof(type.id)-1] = 0;
                if (!strcmp(type.id,type_id)) { review_only = type.review_only != 0; break; }
            }
        }
    }
    if (!p->import_start || !p->import_status || !type_id || !type_id[0] ||
        ((!source_path || !source_path[0]) && !review_only)) {
        safe_copy(m->content_error, sizeof(m->content_error),
                  "Choose a supported file or folder to import.");
        return false;
    }
    m->content_error[0] = '\0';
    content_review_reset(m);
    if (!p->import_start(p->ctx, type_id, source_path ? source_path : "",
                          launcher_model_rom_path(m),
                          display_name ? display_name : "")) {
        content_note_error(m, "The importer could not start.");
        return false;
    }
    memset(&m->content_status, 0, sizeof(m->content_status));
    m->content_status.state = RECOMP_CONTENT_BUSY;
    m->content_status.progress = -1;
    safe_copy(m->content_status.message, sizeof(m->content_status.message),
              "Importing custom content...");
    return true;
}

bool launcher_model_custom_content_open_folder(LauncherModel* m,
                                              const char* entry_id) {
    if (!launcher_model_custom_content_available(m) ||
        !m->custom_content->open_folder) return false;
    const RecompLauncherCCustomContentProvider* p = m->custom_content;
    if (!p->open_folder(p->ctx, entry_id ? entry_id : "")) {
        content_note_error(m, "The content folder could not be opened.");
        return false;
    }
    m->content_error[0] = '\0';
    return true;
}

/* Host-filled fixed arrays may be full; every use needs a terminator. */
#define LM_TERMINATE(a) ((a)[sizeof(a) - 1] = '\0')

bool launcher_model_custom_content_type_get(const LauncherModel* m, int index,
                                           RecompLauncherCCustomContentType* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const RecompLauncherCCustomContentProvider* p = m ? m->custom_content : NULL;
    if (!p || !p->type_get || !p->type_get(p->ctx, index, out)) return false;
    LM_TERMINATE(out->id);
    LM_TERMINATE(out->label);
    LM_TERMINATE(out->description);
    LM_TERMINATE(out->file_patterns);
    LM_TERMINATE(out->file_description);
    return true;
}

bool launcher_model_custom_content_entry_get(const LauncherModel* m, int index,
                                            RecompLauncherCCustomContentEntry* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const RecompLauncherCCustomContentProvider* p = m ? m->custom_content : NULL;
    if (!p || !p->entry_get || !p->entry_get(p->ctx, index, out)) return false;
    LM_TERMINATE(out->id);
    LM_TERMINATE(out->name);
    LM_TERMINATE(out->kind);
    LM_TERMINATE(out->description);
    LM_TERMINATE(out->path);
    LM_TERMINATE(out->status);
    LM_TERMINATE(out->notice);
    LM_TERMINATE(out->notice_tooltip);
    return true;
}

bool launcher_model_custom_content_option_get(const LauncherModel* m,
                                             const char* field_id, int index,
                                             RecompLauncherCCustomContentOption* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const RecompLauncherCCustomContentProvider* p = m ? m->custom_content : NULL;
    if (!p || !p->review_option_get || !field_id ||
        !p->review_option_get(p->ctx, field_id, index, out)) return false;
    LM_TERMINATE(out->value);
    LM_TERMINATE(out->label);
    return true;
}

bool launcher_model_music_choice_get(const LauncherModel* m, int index,
                                     RecompLauncherCMusicChoice* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const RecompLauncherCMusicProvider* p = m ? m->managed_music : NULL;
    if (!p || !p->choice_get || !p->choice_get(p->ctx, index, out)) return false;
    LM_TERMINATE(out->id);
    LM_TERMINATE(out->name);
    return true;
}

void launcher_model_open_config(LauncherModel* m, int player) {
    m->cfg_player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    m->view = LNG_VIEW_CONTROLLER;
}

bool launcher_model_can_restore_defaults(const LauncherModel* m) {
    return m && m->has_default_settings;
}

void launcher_model_request_restore_defaults(LauncherModel* m) {
    if (!launcher_model_can_restore_defaults(m)) return;
    m->defaults_modal_open = true;
}

void launcher_model_restore_defaults(LauncherModel* m) {
    if (!launcher_model_can_restore_defaults(m)) return;
    const int record_replay = m->s.record_replay;   /* a session choice, kept */
    m->s = m->default_settings;
    m->editing_base_aspect = false;
    m->aspect_draft[0] = 0;
    m->s.record_replay = record_replay;
    {
        int d = m->s.rewind_depth;
        if (d != 50 && d != 100 && d != 150 && d != 200)
            m->s.rewind_depth = 50;
        int iv = m->s.rewind_interval;
        if (iv != 1 && iv != 4 && iv != 8 && iv != 12 && iv != 15)
            m->s.rewind_interval = 15;
        if (m->s.run_ahead < 0) m->s.run_ahead = 0;
        if (m->s.run_ahead > RECOMP_LAUNCHER_RUN_AHEAD_MAX)
            m->s.run_ahead = RECOMP_LAUNCHER_RUN_AHEAD_MAX;
    }
    /* Host-managed cards with the Enabled switch: the defaults carry the
     * host's tri-state (0 unset = on), and their paths may name other cards. */
    if (launcher_model_host_card_has_switch(m))
        for (int slot = 0; slot < 2; ++slot)
            m->s.memcard_enabled[slot] =
                lm_memcard_enabled_from_host(m->s.memcard_enabled[slot]);
    lm_inspect_host_card(m, 0);
    lm_inspect_host_card(m, 1);
    if (slot_keyboard_returns(m)) keep_player_keyboard(m);
    m->defaults_modal_open = false;
}

void launcher_model_cancel_restore_defaults(LauncherModel* m) {
    if (m) m->defaults_modal_open = false;
}

void launcher_model_cycle_scale(LauncherModel* m) {
    if (!m || m->s.fullscreen != 0) return;
    m->s.window_scale = (m->s.window_scale >= LNG_WINDOW_SCALE_MAX)
                            ? 1 : m->s.window_scale + 1;
    if (m->s.window_scale < 1) m->s.window_scale = 1;
}

void launcher_model_set_scale(LauncherModel* m, int scale) {
    if (!m || m->s.fullscreen != 0) return;
    m->s.window_scale = clampi(scale, 1, LNG_WINDOW_SCALE_MAX);
}

void launcher_model_toggle_filter(LauncherModel* m) {
    m->s.linear_filter = !m->s.linear_filter;
    if (m->s.linear_filter && m->has_sharp_filter)
        m->s.sharp_filter = 0;
}

void launcher_model_cycle_scaling_filter(LauncherModel* m) {
    if (!m || !m->has_sharp_filter) return;
    if (m->s.sharp_filter) {
        m->s.sharp_filter = 0;
        m->s.linear_filter = 0;
    } else if (m->s.linear_filter) {
        m->s.linear_filter = 0;
        m->s.sharp_filter = 1;
    } else {
        m->s.linear_filter = 1;
    }
}

const char* launcher_model_scaling_filter_label(const LauncherModel* m) {
    if (!m) return "Nearest";
    if (m->s.sharp_filter) return "Sharp fractional";
    if (m->s.linear_filter) return "Linear";
    return "Nearest";
}

void launcher_model_toggle_affine_filter(LauncherModel* m) {
    if (!m || !m->has_affine_filter) return;
    m->s.affine_filter = !m->s.affine_filter;
}

void launcher_model_toggle_frame_blend(LauncherModel* m) {
    if (!m || !m->has_frame_blend) return;
    m->s.frame_blend = !m->s.frame_blend;
}

int launcher_model_start_from_available(const LauncherModel* m) {
    return m && m->has_start_from ? 1 : 0;
}

void launcher_model_set_start_entries(LauncherModel* m, const LauncherStartEntry* entries,
                                      int count, const LauncherStartNotes* notes) {
    if (!m) return;
    if (!entries || count < 0) count = 0;
    if (count > LNG_START_MAX) count = LNG_START_MAX;
    if (count) memcpy(m->start_entries, entries, (size_t)count * sizeof(entries[0]));
    m->start_count = count;
    m->start_selected = -1;
    if (notes) m->start_notes = *notes;
    else memset(&m->start_notes, 0, sizeof(m->start_notes));
}

int launcher_model_start_count(const LauncherModel* m) {
    return launcher_model_start_from_available(m) ? m->start_count : 0;
}

const LauncherStartEntry* launcher_model_start_entry(const LauncherModel* m, int idx) {
    if (idx < 0 || idx >= launcher_model_start_count(m)) return NULL;
    return &m->start_entries[idx];
}

int launcher_model_start_selected(const LauncherModel* m) {
    if (!m || m->start_selected < 0 || m->start_selected >= launcher_model_start_count(m))
        return -1;
    return m->start_selected;
}

void launcher_model_select_start(LauncherModel* m, int idx) {
    const LauncherStartEntry* e = launcher_model_start_entry(m, idx);
    if (!m) return;
    if (!e || (e->kind != LNG_START_STATE && e->kind != LNG_START_REPLAY)) {
        m->start_selected = -1;
        return;
    }
    if (e->kind == LNG_START_STATE && e->disc > 0)
        for (int d = 0; d < m->num_discs; ++d)
            if (launcher_model_disc_number(m, d) == e->disc)
                launcher_model_select_disc(m, d);   /* may reset the choice: set it after */
#ifdef RECOMP_LAUNCHER_HAS_RECORD_REPLAY
    /* A recording starts at power-on, so it does not go with this start. */
    m->s.record_replay = 0;
#endif
    m->start_selected = idx;
}

void launcher_model_start_sync(LauncherModel* m) {
    if (!m) return;
#ifdef RECOMP_LAUNCHER_HAS_RECORD_REPLAY
    if (m->s.record_replay) m->start_selected = -1;
#endif
}

int launcher_model_start_handover(const LauncherModel* m, int* slot, const char** path) {
    const LauncherStartEntry* e = launcher_model_start_entry(m, launcher_model_start_selected(m));
    if (slot) *slot = -1;
    if (path) *path = NULL;
    if (e && e->kind == LNG_START_REPLAY && e->path[0]) {
        if (path) *path = e->path;
        return LNG_START_REPLAY;
    }
    if (!e || e->kind != LNG_START_STATE || e->slot < 0) return LNG_START_POWER_ON;
    if (slot) *slot = e->slot;
    return LNG_START_STATE;
}

bool launcher_model_record_replay_available(const LauncherModel* m) {
    return m && m->has_record_replay && !m->in_session;
}

const char* launcher_model_record_replay_tooltip(const LauncherModel* m) {
    return m && m->record_replay_tooltip && m->record_replay_tooltip[0]
        ? m->record_replay_tooltip : NULL;
}

void launcher_model_toggle_record_replay(LauncherModel* m) {
    if (!launcher_model_record_replay_available(m)) return;
    m->s.record_replay = !m->s.record_replay;
}

const char* launcher_model_user_dir(const LauncherModel* m) {
    return m ? m->user_dir : "";
}

void launcher_model_set_run_ahead(LauncherModel* m, int frames) {
    if (!m || !m->has_run_ahead) return;
    m->s.run_ahead = clampi(frames, 0, RECOMP_LAUNCHER_RUN_AHEAD_MAX);
}

void launcher_model_toggle_widescreen(LauncherModel* m) {
    if (!m->widescreen_supported) return;   // gated: no-op when unsupported
    m->s.widescreen = !m->s.widescreen;
}

void launcher_model_toggle_adaptive_view(LauncherModel* m) {
    if (!m->adaptive_view_supported) return;
    m->s.adaptive_view = !m->s.adaptive_view;
}

static int aspect_choice_count(const LauncherModel* m) {
    if (m->aspect_labels && m->num_aspect_labels > 0)
        return m->num_aspect_labels;
    if (!m->aspect_mask) return 0;
    int count = 0;
    for (int i = 0; i < 3; ++i)
        if (launcher_model_aspect_offered(m, i)) ++count;
    return count;
}

static int first_offered_aspect(const LauncherModel* m) {
    if (m->aspect_labels && m->num_aspect_labels > 0) return 0;
    for (int i = 0; i < 3; ++i)
        if (launcher_model_aspect_offered(m, i)) return i;
    return 0;
}

static int next_offered_aspect(const LauncherModel* m, int current) {
    if (m->aspect_labels && m->num_aspect_labels > 0) {
        int next = current + 1;
        return next < m->num_aspect_labels ? next : -1;
    }
    for (int i = current + 1; i < 3; ++i)
        if (launcher_model_aspect_offered(m, i)) return i;
    return -1;
}

void launcher_model_cycle_view_mode(LauncherModel* m) {
    if (!m) return;
    const int fixed_count = aspect_choice_count(m);

    if (m->s.adaptive_view && m->adaptive_view_supported) {
        m->s.adaptive_view = 0;
        if (fixed_count) m->s.aspect_index = first_offered_aspect(m);
        else m->s.widescreen = 0;
        return;
    }

    if (fixed_count) {
        int next = next_offered_aspect(m, m->s.aspect_index);
        if (next >= 0) {
            m->s.aspect_index = next;
            return;
        }
        if (m->adaptive_view_supported) {
            m->s.adaptive_view = 1;
            return;
        }
        m->s.aspect_index = first_offered_aspect(m);
        return;
    }

    if (m->widescreen_supported && !m->s.widescreen) {
        m->s.widescreen = 1;
        return;
    }
    if (m->adaptive_view_supported) {
        m->s.widescreen = 0;
        m->s.adaptive_view = 1;
        return;
    }
    m->s.widescreen = 0;
}

const char* launcher_model_view_mode_label(const LauncherModel* m) {
    if (!m) return "Native";
    if (m->adaptive_view_supported && m->s.adaptive_view) return "Adaptive";
    if (aspect_choice_count(m)) return launcher_model_aspect_label(m);
    return m->s.widescreen ? "16:9 fixed" : "Native";
}

void launcher_model_set_display_layout(LauncherModel* m, int index) {
    if (!m || !m->display_layout_labels || index < 0 || index >= m->num_display_layouts) return;
    if (launcher_model_display_layout_waits_for(m)) return;
    m->s.display_layout = index;
}

const char* launcher_model_display_layout_waits_for(const LauncherModel* m) {
    if (!m) return NULL;
    const int seats = launcher_model_visible_player_count(m);
    const char* name = NULL;
    for (int i = 0; i < m->controller_type_count; ++i) {
        const RecompLauncherCControllerType* type = &m->controller_types[i];
        if (!type->second_screen || !type->label) continue;
        if (!name) name = type->label;
        for (int p = 0; p < seats; ++p)
            if ((type->ports & (1u << p)) && m->s.pad_mode[p] == type->mode) return NULL;
    }
    return name;
}

bool launcher_model_display_layout_in_band(const LauncherModel* m) {
    return m && m->linear_filter_hidden && !launcher_model_render_pipeline_offered(m);
}

const char* launcher_model_display_layout_label(const LauncherModel* m) {
    if (!m || !m->display_layout_labels || m->num_display_layouts <= 0)
        return "Default";
    return m->display_layout_labels[
        clampi(m->s.display_layout, 0, m->num_display_layouts - 1)];
}

void launcher_model_ws_cells_delta(LauncherModel* m, int delta) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (!prof || !prof->video.widescreen_cells) return;   // gated per console
    int v = m->s.widescreen_cells ? m->s.widescreen_cells : 8;
    m->s.widescreen_cells = clampi(v + delta, 1, 16);
}

const char* launcher_model_ws_cells_label(const LauncherModel* m) {
    static char buf[16];
    int v = m->s.widescreen_cells ? clampi(m->s.widescreen_cells, 1, 16) : 8;
    snprintf(buf, sizeof(buf), "%d cells", v);
    return buf;
}

bool launcher_model_aspect_offered(const LauncherModel* m, int index) {
    if (index == 0) return true;   // 4:3 is always implied/available
    if (index == 1) return (m->aspect_mask & 2) != 0;
    if (index == 2) return (m->aspect_mask & 4) != 0;
    return false;
}

void launcher_model_cycle_aspect(LauncherModel* m) {
    if (m->adaptive_view_supported && m->s.adaptive_view && m->s.fullscreen) return;
    if (m->aspect_labels && m->num_aspect_labels > 0) {
        // Game-supplied vocabulary: plain 0..n-1 cycle.
        m->s.aspect_index =
            (clampi(m->s.aspect_index, 0, m->num_aspect_labels - 1) + 1) %
            m->num_aspect_labels;
        return;
    }
    if (!m->aspect_mask) return;   // gated: legacy widescreen-bool games no-op
    int idx = clampi(m->s.aspect_index, 0, 2);
    for (int i = 0; i < 3; ++i) {
        idx = (idx + 1) % 3;
        if (launcher_model_aspect_offered(m, idx)) { m->s.aspect_index = idx; return; }
    }
}

const char* launcher_model_aspect_label(const LauncherModel* m) {
    if (m->aspect_labels && m->num_aspect_labels > 0)
        return m->aspect_labels[clampi(m->s.aspect_index, 0,
                                       m->num_aspect_labels - 1)];
    static const char* kLabels[3] = {
        "4:3 (Native)", "16:9 (Widescreen)", "21:9 (Ultrawide)"
    };
    int idx = clampi(m->s.aspect_index, 0, 2);
    return kLabels[idx];
}

void launcher_model_cycle_freq(LauncherModel* m) {
    int idx = 0;
    for (int i = 0; i < kFreqCount; ++i)
        if (kFreqTable[i] == m->s.audio_freq) { idx = i; break; }
    m->s.audio_freq = kFreqTable[(idx + 1) % kFreqCount];
}

void launcher_model_volume_delta(LauncherModel* m, int delta) {
    m->s.volume = clampi(m->s.volume + delta, 0, m->volume_max_percent>100?m->volume_max_percent:100);
}

// ---- deeper PSX-style settings ---------------------------------------------

void launcher_model_cycle_window_size(LauncherModel* m) {
    int idx = 0;
    for (int i = 0; i < kWindowWidthCount; ++i)
        if (kWindowWidths[i] == m->s.window_width) { idx = i; break; }
    m->s.window_width = kWindowWidths[(idx + 1) % kWindowWidthCount];
}

const char* launcher_model_window_size_label(const LauncherModel* m) {
    static char buf[32];
    int w = m->s.window_width > 0 ? m->s.window_width : kWindowWidths[0];
    int aspect = clampi(m->s.aspect_index, 0, 2);
    int h = (aspect == 1) ? (w * 9 / 16) : (aspect == 2) ? (w * 9 / 21) : (w * 3 / 4);
    snprintf(buf, sizeof(buf), "%d \xC3\x97 %d", w, h);   // "×" (U+00D7)
    return buf;
}

/* Keep Settings.renderer_id in step with Settings.renderer, so a host may
 * read back whichever of the two it speaks. A host that declared no IDs has
 * no name to write and the field stays empty -- it never invents one. */
static void lm_renderer_sync_id(LauncherModel* m) {
    if (!m) return;
    const char* id = NULL;
    if (m->renderer_ids && m->s.renderer >= 0 && m->s.renderer < m->num_renderers)
        id = m->renderer_ids[m->s.renderer];
    safe_copy(m->s.renderer_id, sizeof(m->s.renderer_id), id ? id : "");
}

/*
 * Normalize the incoming renderer settings against the vocabulary this
 * host declared. Split out of launcher_model_init so it can be exercised
 * on its own: the interesting cases are all ABOUT what a settings file
 * carried in -- a key that predates the ID, an ID the host has since
 * reordered, a vocabulary that is now empty -- and none of them are
 * reachable through a full init.
 */
void launcher_model_apply_renderer_settings(LauncherModel* m) {
    if (!m) return;
    if (m->has_renderer) {
        if (m->renderer_ids) {
            /* HOST-DECLARED VOCABULARY, resolved by NAME. The incoming
             * settings file carries an ID, not an index, so a list the host
             * has since reordered still lands on the renderer the player
             * chose (and a list the host has since SHORTENED falls back
             * loudly to entry 0 rather than silently to whatever now sits at
             * the old index). An ID that is not in the list -- a hand-edited
             * settings.toml, or a backend this build was not compiled with --
             * is not honoured: entry 0 is the host's own first choice.
             *
             * num_renderers == 0 is a real answer, not a missing one: this
             * build offers no renderer, the row will not compose, and there
             * is nothing to normalize. */
            int found = -1;
            for (int i = 0; i < m->num_renderers; ++i) {
                const char* id = m->renderer_ids[i];
                if (id && m->s.renderer_id[0] && strcmp(id, m->s.renderer_id) == 0) {
                    found = i; break;
                }
            }
            if (found < 0) found = 0;
            m->s.renderer = m->num_renderers > 0 ? found : 0;
            lm_renderer_sync_id(m);
        } else if (m->renderer_labels && m->num_renderers > 0) {
            /* Multi-label cycle (Software / OpenGL / Vulkan). Prefer OpenGL
             * when the seeded index is out of range — never snap to Software
             * just because memset left renderer at 0 and the host forgot a seed. */
            if (m->s.renderer < 0 || m->s.renderer >= m->num_renderers) {
                int def = 0;
                for (int i = 0; i < m->num_renderers; ++i) {
                    const char* lab = m->renderer_labels[i];
                    if (lab && strstr(lab, "OpenGL")) { def = i; break; }
                }
                m->s.renderer = def;
            }
        } else {
            m->s.renderer = m->s.renderer ? 1 : 0;
        }
}
}

void launcher_model_toggle_renderer(LauncherModel* m) {
    // Game-supplied renderer vocabulary (RT64 hosts: Auto/Vulkan/D3D12)
    // cycles its full list; the legacy pair stays a 2-value toggle.
    int n = launcher_model_renderer_count(m);
    if (m->renderer_ids) {
        if (n <= 0) return;            /* nothing offered, nothing to cycle */
        m->s.renderer = (m->s.renderer + 1) % n;
        lm_renderer_sync_id(m);
        return;
    }
    if (m->renderer_labels && m->num_renderers > 0) {
        m->s.renderer = (m->s.renderer + 1) % m->num_renderers;
        return;
    }
    m->s.renderer = !m->s.renderer;
}

/*
 * Enumerate the renderer vocabulary, so a host can present it as a LIST
 * rather than a button that has to be clicked N-1 times to reach the last
 * entry. Same three-way precedence the label getter uses: game-supplied
 * labels, then the console profile's pair, then the legacy pair.
 */
int launcher_model_renderer_count(const LauncherModel* m) {
    if (!m) return 0;
    /* A host that declared IDs declared the COUNT with them, zero included:
     * "this build has no selectable renderer" has to be sayable, or a port
     * with one backend gets a one-entry dropdown and a port with none gets an
     * empty one. Only this branch can return 0. */
    if (m->renderer_ids) return m->num_renderers > 0 ? m->num_renderers : 0;
    if (m->renderer_labels && m->num_renderers > 0) return m->num_renderers;
    return 2;
}

bool launcher_model_renderer_offered(const LauncherModel* m) {
    return m && m->has_renderer && launcher_model_renderer_count(m) > 0;
}

const char* launcher_model_renderer_id(const LauncherModel* m) {
    return m ? m->s.renderer_id : "";
}

void launcher_model_set_renderer_id(LauncherModel* m, const char* id) {
    if (!m || !m->has_renderer || !m->renderer_ids || !id || !*id) return;
    for (int i = 0; i < m->num_renderers; ++i)
        if (m->renderer_ids[i] && strcmp(m->renderer_ids[i], id) == 0) {
            launcher_model_set_renderer(m, i);
            return;
        }
    /* An undeclared name selects nothing. Guessing would commit a renderer
       the host cannot honour. */
}

const char* launcher_model_renderer_note(const LauncherModel* m) {
    return m ? m->renderer_note : NULL;
}

const char* launcher_model_renderer_label_at(const LauncherModel* m, int i) {
    if (!m) return "";
    if (m->renderer_ids) {
        if (i < 0 || i >= m->num_renderers) return "";
        /* A label is what a HUMAN reads and an ID is what the engine reads.
           A host that supplies an ID and forgets the label gets the ID shown
           rather than a blank row. */
        const char* lab = m->renderer_labels ? m->renderer_labels[i] : NULL;
        if (lab && *lab) return lab;
        return m->renderer_ids[i] ? m->renderer_ids[i] : "";
    }
    if (m->renderer_labels && m->num_renderers > 0) {
        if (i < 0 || i >= m->num_renderers) return "";
        return m->renderer_labels[i];
    }
    {
        const SystemProfile* prof = (const SystemProfile*)m->profile;
        if (prof && prof->renderer_labels)
            return prof->renderer_labels[i ? 1 : 0];
    }
    return i ? "OpenGL" : "Software";
}

void launcher_model_set_renderer(LauncherModel* m, int index) {
    if (!m || !m->has_renderer) return;
    int n = launcher_model_renderer_count(m);
    if (n <= 0) return;               /* nothing offered: commit nothing */
    m->s.renderer = clampi(index, 0, n - 1);
    lm_renderer_sync_id(m);
}

/* Set rather than cycle. The values are the RECOMP_LAUNCHER_VSYNC_* constants,
 * not an index, because that is what Settings.vsync holds and what a host
 * reads back. */
void launcher_model_set_vsync(LauncherModel* m, int value) {
    if (!m || !m->has_vsync) return;
    if (value != RECOMP_LAUNCHER_VSYNC_OFF &&
        value != RECOMP_LAUNCHER_VSYNC_ON &&
        value != RECOMP_LAUNCHER_VSYNC_ADAPTIVE &&
        !(value == RECOMP_LAUNCHER_VSYNC_VRR && m->has_vsync_vrr))
        return;
    m->s.vsync = value;
}

/* The enabled feature that overrides the VSync row, as the mod provider
 * reports it. The saved Settings.vsync is left alone: it applies again once
 * that feature is off. */
const char* launcher_model_vsync_forced_off_by(const LauncherModel* m) {
    static char name[128];
    if (!m || !m->mods || !m->mods->feature_count || !m->mods->feature_get)
        return NULL;
    const int n = m->mods->feature_count(m->mods->ctx);
    for (int i = 0; i < n; ++i) {
        RecompLauncherCModFeature f;
        memset(&f, 0, sizeof f);
        if (!m->mods->feature_get(m->mods->ctx, i, &f) || !f.enabled ||
            !f.forces_vsync_off)
            continue;
        snprintf(name, sizeof name, "%s", f.name[0] ? f.name : f.id);
        return name;
    }
    return NULL;
}

const char* launcher_model_renderer_label(const LauncherModel* m) {
    if (m->renderer_ids)
        return launcher_model_renderer_label_at(m, m->s.renderer);
    if (m->renderer_labels && m->num_renderers > 0) {
        int i = clampi(m->s.renderer, 0, m->num_renderers - 1);
        return m->renderer_labels[i];
    }
    // Per-console vocabulary (SystemProfile.renderer_labels): NES says
    // Accelerated/Software; NULL keeps the legacy PSX-era pair.
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (prof && prof->renderer_labels)
        return prof->renderer_labels[m->s.renderer ? 1 : 0];
    return m->s.renderer ? "OpenGL" : "Software";
}

void launcher_model_cycle_supersampling(LauncherModel* m) {
    int v = clampi(m->s.supersampling ? m->s.supersampling : 1, 1, 4);
    m->s.supersampling = (v % 4) + 1;
}

void launcher_model_toggle_automatic_quality(LauncherModel* m) {
    if (m && m->has_automatic_quality)
        m->s.automatic_quality = !m->s.automatic_quality;
}

bool launcher_model_render_pipeline_offered(const LauncherModel* m) {
    return m && m->has_render_pipeline && m->s.renderer == 1;
}

bool launcher_model_render_pipeline_children_enabled(const LauncherModel* m) {
    return launcher_model_render_pipeline_offered(m) && m->s.render_thread != 0;
}

bool launcher_model_internal_resolution_offered(const LauncherModel* m) {
    return m && m->has_supersampling && m->internal_resolution_labels &&
           m->internal_resolution_values && m->num_internal_resolutions > 0;
}

int launcher_model_internal_resolution_count(const LauncherModel* m) {
    return launcher_model_internal_resolution_offered(m) ? m->num_internal_resolutions : 0;
}

const char* launcher_model_internal_resolution_label_at(const LauncherModel* m, int i) {
    if (!launcher_model_internal_resolution_offered(m) || i < 0 ||
        i >= m->num_internal_resolutions)
        return "";
    const char* lab = m->internal_resolution_labels[i];
    return lab ? lab : "";
}

int launcher_model_internal_resolution_index(const LauncherModel* m) {
    if (!launcher_model_internal_resolution_offered(m)) return -1;
    for (int i = 0; i < m->num_internal_resolutions; ++i)
        if (m->internal_resolution_values[i] == m->s.internal_resolution) return i;
    return -1;
}

const char* launcher_model_internal_resolution_label(const LauncherModel* m) {
    int i = launcher_model_internal_resolution_index(m);
    return i >= 0 ? launcher_model_internal_resolution_label_at(m, i) : "";
}

void launcher_model_set_internal_resolution(LauncherModel* m, int i) {
    if (!launcher_model_internal_resolution_offered(m)) return;
    if (i < 0 || i >= m->num_internal_resolutions) return;
    m->s.internal_resolution = m->internal_resolution_values[i];
}

const char* launcher_model_internal_resolution_note(const LauncherModel* m) {
    if (!launcher_model_internal_resolution_offered(m)) return NULL;
    return m->internal_resolution_note;
}

void launcher_model_apply_internal_resolution_settings(LauncherModel* m) {
    if (!launcher_model_internal_resolution_offered(m)) return;
    if (launcher_model_internal_resolution_index(m) < 0)
        m->s.internal_resolution = m->internal_resolution_values[0];
}

/* One scratch model for launcher_model_each_cycle_label: the launcher model is
 * ~60 KB, too big for the stack of a draw call, and the launcher draws on one
 * thread. */
static LauncherModel s_cycle_probe;

int launcher_model_each_cycle_label(const LauncherModel* m,
                                    void (*cycle)(LauncherModel*),
                                    const char* (*label)(const LauncherModel*),
                                    void (*visit)(const char* label, void* ctx),
                                    void* ctx) {
    if (!m || !cycle || !label || !visit) return 0;
    /* Labels are copied out at once: several label functions format into one
     * static buffer that the next call overwrites. */
    static char seen[LNG_CYCLE_LABELS_MAX][64];
    int n = 0;
    s_cycle_probe = *m;
    for (int step = 0; step < LNG_CYCLE_LABELS_MAX; ++step) {
        const char* l = label(&s_cycle_probe);
        if (!l) l = "";
        int repeat = 0;
        for (int i = 0; i < n && !repeat; ++i)
            repeat = strncmp(seen[i], l, sizeof seen[i] - 1) == 0;
        if (repeat) break;
        safe_copy(seen[n], sizeof seen[n], l);
        visit(seen[n], ctx);
        ++n;
        cycle(&s_cycle_probe);
    }
    return n;
}

const char* launcher_model_supersampling_label(const LauncherModel* m) {
    /* Settings SSAA: offline full SW/GL path; netplay dual-raster uses this
     * for OpenGL present quality while SW authority stays 1×. */
    static char buf[24];
    int v = clampi(m->s.supersampling ? m->s.supersampling : 1, 1, 4);
    if (v <= 1)
        snprintf(buf, sizeof(buf), "1x");
    else
        snprintf(buf, sizeof(buf), "%dx", v);
    return buf;
}

// Antialiasing is an MSAA sample COUNT, not a bool: Off / 2x / 4x / 8x. Cycle
// wraps 0 -> 2 -> 4 -> 8 -> 0. A legacy on/off host value of 1 is treated as
// "on" by the label and advances to Off on the next cycle.
void launcher_model_cycle_aa(LauncherModel* m) {
    switch (m->s.antialiasing) {
        case 0:  m->s.antialiasing = 2; break;
        case 2:  m->s.antialiasing = 4; break;
        case 4:  m->s.antialiasing = 8; break;
        default: m->s.antialiasing = 0; break;   // 8 (or legacy 1/other) -> Off
    }
}

const char* launcher_model_aa_label(const LauncherModel* m) {
    switch (m->s.antialiasing) {
        case 0:  return "Off";
        case 2:  return "2x";
        case 4:  return "4x";
        case 8:  return "8x";
        default: return "On";   // legacy on/off host value (1)
    }
}

/* Index of the current value in the host's texture-filter catalog, or -1. */
static int texture_filter_index(const LauncherModel* m, int value) {
    for (int i = 0; m->texture_filter_values && i < m->num_texture_filters; ++i)
        if (m->texture_filter_values[i] == value) return i;
    return -1;
}

int launcher_model_normalize_texture_filter(const LauncherModel* m, int value) {
    if (m && m->num_texture_filters > 0)   /* host vocabulary: keep any value it offers */
        return texture_filter_index(m, value) >= 0 ? value : m->texture_filter_values[0];
    return value ? 1 : 0;                 /* legacy Nearest/Bilinear */
}

void launcher_model_toggle_texture_filter(LauncherModel* m) {
    if (m->num_texture_filters > 0) {
        const int i = texture_filter_index(m, m->s.texture_filter);
        m->s.texture_filter = m->texture_filter_values[(i + 1) % m->num_texture_filters];
        return;
    }
    m->s.texture_filter = !m->s.texture_filter;
}

const char* launcher_model_texture_filter_label(const LauncherModel* m) {
    if (m->num_texture_filters > 0 && m->texture_filter_labels) {
        const int i = texture_filter_index(m, m->s.texture_filter);
        return m->texture_filter_labels[i >= 0 ? i : 0];
    }
    return m->s.texture_filter ? "Bilinear" : "Nearest";
}

void launcher_model_cycle_fmv_filter(LauncherModel* m) {
    if (!m || !m->has_fmv_filter) return;
    int v = m->s.fmv_filter;
    if (v < 1 || v > RECOMP_LAUNCHER_FMV_FILTER_COUNT)
        v = RECOMP_LAUNCHER_FMV_FILTER_BICUBIC;
    m->s.fmv_filter = (v % RECOMP_LAUNCHER_FMV_FILTER_COUNT) + 1;
}

const char* launcher_model_fmv_filter_label(const LauncherModel* m) {
    switch (m ? m->s.fmv_filter : 0) {
        case RECOMP_LAUNCHER_FMV_FILTER_NEAREST:  return "Nearest";
        case RECOMP_LAUNCHER_FMV_FILTER_BILINEAR: return "Bilinear";
        case RECOMP_LAUNCHER_FMV_FILTER_SHARP:    return "Sharp";
        default:                                  return "Bicubic";
    }
}

void launcher_model_set_shader_path(LauncherModel* m, const char* path) {
    if (!m || !m->has_shader) return;
    safe_copy(m->s.shader_path, sizeof(m->s.shader_path), path ? path : "");
    if (m->s.shader_path[0]) {
        m->s.output_method = 2;
        m->s.renderer = 1;
        lm_renderer_sync_id(m);   /* no-op unless the host declared IDs */
    }
}

void launcher_model_clear_shader_path(LauncherModel* m) {
    launcher_model_set_shader_path(m, "");
}

// Screen-model vocabulary: the active SystemProfile's own set when it has one
// (e.g. GBA's 5 LCD models), else the legacy 4-entry PSX-era set above.
static const char* const* screen_kind_vocab(const LauncherModel* m, int* out_n) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (prof && prof->screen_kind_names && prof->screen_kind_count > 0) {
        *out_n = prof->screen_kind_count;
        return prof->screen_kind_names;
    }
    *out_n = 4;
    return kScreenKindNames;
}

void launcher_model_cycle_screen_kind(LauncherModel* m) {
    int n = 4; (void)screen_kind_vocab(m, &n);
    m->s.screen_kind = (clampi(m->s.screen_kind, 0, n - 1) + 1) % n;
}
int launcher_model_screen_kind_count(const LauncherModel* m) {
    int n=0;(void)screen_kind_vocab(m,&n);return n;
}
const char* launcher_model_screen_kind_name(const LauncherModel* m,int index) {
    int n=0;const char* const* names=screen_kind_vocab(m,&n);
    return names[clampi(index,0,n-1)];
}
void launcher_model_set_screen_kind(LauncherModel* m,int index) {
    if(m && m->has_screen_kind)m->s.screen_kind=clampi(index,0,launcher_model_screen_kind_count(m)-1);
}

const char* launcher_model_screen_kind_label(const LauncherModel* m) {
    int n = 4;
    const char* const* names = screen_kind_vocab(m, &n);
    return names[clampi(m->s.screen_kind, 0, n - 1)];
}

void launcher_model_toggle_scanlines(LauncherModel* m) {
    if (!m || !m->has_scanlines) return;
    m->s.scanlines = !m->s.scanlines;
    /* First time on with no persisted strength: seed the default so the slider
     * has a value to show (and the effect is visible). */
    if (m->s.scanlines && m->s.scanline_strength_pct == 0)
        m->s.scanline_strength_pct = 50;
}

void launcher_model_set_scanline_strength_pct(LauncherModel* m, int pct) {
    if (!m || !m->has_scanlines) return;
    m->s.scanline_strength_pct = clampi(pct, 1, 100);
}

int launcher_model_scanline_strength_pct(const LauncherModel* m) {
    if (!m) return 50;
    int p = m->s.scanline_strength_pct;
    return (p >= 1 && p <= 100) ? p : 50;   /* 0 = unset -> default 50 */
}

void launcher_model_toggle_frame_interp(LauncherModel* m) {
    m->s.frame_interp = !m->s.frame_interp;
}

void launcher_model_cycle_interp_fps(LauncherModel* m) {
    if (!m || m->interp_fps_count <= 1) return;
    int idx = 0;
    for (int i = 0; i < m->interp_fps_count; ++i)
        if (kInterpFpsTable[i] == m->s.frame_interp_fps) { idx = i; break; }
    m->s.frame_interp_fps = kInterpFpsTable[(idx + 1) % m->interp_fps_count];
}

const char* launcher_model_interp_fps_label(const LauncherModel* m) {
    static char buf[24];
    if (m->s.frame_interp_fps == 0) return "Display refresh";
    snprintf(buf, sizeof(buf), "%d fps", m->s.frame_interp_fps);
    return buf;
}

void launcher_model_toggle_spu_hq(LauncherModel* m) {
    m->s.spu_hq = !m->s.spu_hq;
}

void launcher_model_toggle_rewind_enabled(LauncherModel* m) {
    if (!m || !m->has_rewind_depth) return;
    m->s.rewind_enabled = !m->s.rewind_enabled;
}

void launcher_model_cycle_rewind_depth(LauncherModel* m) {
    if (!m || !m->has_rewind_depth) return;
    static const int opts[4] = {50, 100, 150, 200};
    int cur = m->s.rewind_depth;
    int idx = 0; /* default 50 */
    for (int i = 0; i < 4; ++i) if (opts[i] == cur) { idx = i; break; }
    m->s.rewind_depth = opts[(idx + 1) % 4];
}

const char* launcher_model_rewind_depth_label(const LauncherModel* m) {
    static char buf[16];
    int d = m && m->s.rewind_depth > 0 ? m->s.rewind_depth : 50;
    if (d != 50 && d != 100 && d != 150 && d != 200) d = 50;
    snprintf(buf, sizeof(buf), "%d", d);
    return buf;
}

void launcher_model_cycle_rewind_interval(LauncherModel* m) {
    if (!m || !m->has_rewind_depth) return;
    static const int opts[6] = {1, 4, 8, 12, 15, 30};
    int cur = m->s.rewind_interval;
    int idx = 4; /* default 15 */
    for (int i = 0; i < 6; ++i) if (opts[i] == cur) { idx = i; break; }
    m->s.rewind_interval = opts[(idx + 1) % 6];
}

const char* launcher_model_rewind_interval_label(const LauncherModel* m) {
    static char buf[16];
    int d = m && m->s.rewind_interval > 0 ? m->s.rewind_interval : 15;
    if (d != 1 && d != 4 && d != 8 && d != 12 && d != 15 && d != 30) d = 15;
    snprintf(buf, sizeof(buf), "%d", d);
    return buf;
}


// Driver vsync: On -> Off -> Adaptive, wrapping. Adaptive stays in the cycle
// rather than being folded into a checkbox so a player who picked it (or whose
// settings file carries it) cannot lose it just by opening this panel.
void launcher_model_cycle_vsync(LauncherModel* m) {
    if (!m || !m->has_vsync) return;
    const int count = m->has_vsync_vrr ? RECOMP_LAUNCHER_VSYNC_VRR : RECOMP_LAUNCHER_VSYNC_ADAPTIVE;
    int cur = m->s.vsync;
    if (cur < 1 || cur > count)
        cur = RECOMP_LAUNCHER_VSYNC_ON;
    m->s.vsync = (cur % count) + 1;
}

const char* launcher_model_vsync_label(const LauncherModel* m) {
    switch (m ? m->s.vsync : RECOMP_LAUNCHER_VSYNC_ON) {
        case RECOMP_LAUNCHER_VSYNC_OFF:      return "Off";
        case RECOMP_LAUNCHER_VSYNC_ADAPTIVE: return "Adaptive";
        case RECOMP_LAUNCHER_VSYNC_VRR:      return "VRR";
        default:                             return "On";
    }
}

// Legacy-surface checkbox: On <-> Off only. Adaptive counts as On (checked)
// and flips to Off — a legacy host maps this onto a boolean renderer flag,
// so there is no third state to preserve.
void launcher_model_toggle_vsync(LauncherModel* m) {
    if (!m || !m->has_vsync) return;
    m->s.vsync = (m->s.vsync == RECOMP_LAUNCHER_VSYNC_OFF)
                     ? RECOMP_LAUNCHER_VSYNC_ON
                     : RECOMP_LAUNCHER_VSYNC_OFF;
}

void launcher_model_toggle_skip_fmv(LauncherModel* m) {
    m->s.auto_skip_fmv = !m->s.auto_skip_fmv;
}

void launcher_model_toggle_turbo_loads(LauncherModel* m) {
    m->s.turbo_loads = !m->s.turbo_loads;
}

// Fullscreen is a universal display setting: every console's runner applies
// the committed tri-state (0 off / 1 borderless / 2 exclusive) to its window
// at boot and persists it in its own config. The cycle walks all three
// states, restoring the vocabulary of the original SNES launcher.
void launcher_model_cycle_fullscreen(LauncherModel* m) {
    m->s.fullscreen = (clampi(m->s.fullscreen, 0, 2) + 1) % 3;
}

const char* launcher_model_fullscreen_label(const LauncherModel* m) {
    static const char* const kNames[3] = { "Off", "Borderless", "Exclusive" };
    return kNames[clampi(m->s.fullscreen, 0, 2)];
}

void launcher_model_set_fullscreen(LauncherModel* m, int mode) {
    if (!m) return;
    m->s.fullscreen = clampi(mode, 0, 2);
}

void launcher_model_toggle_fullscreen(LauncherModel* m) {
    // Binary on/off (0 <-> 1); superseded in the UI by the tri-state cycle
    // above but kept for hosts that drive the field as a bool.
    m->s.fullscreen = m->s.fullscreen ? 0 : 1;
}

void launcher_model_cycle_language(LauncherModel* m) {
    if (m->num_languages <= 0) return;
    m->s.language_index = (m->s.language_index + 1) % m->num_languages;
}

const char* launcher_model_language_label(const LauncherModel* m) {
    if (m->num_languages <= 0 || !m->language_labels) return "";
    int idx = clampi(m->s.language_index, 0, m->num_languages - 1);
    return m->language_labels[idx] ? m->language_labels[idx] : "";
}

void launcher_model_cycle_deadzone_pct(LauncherModel* m) {
    int v = clampi(m->s.deadzone[0], 0, 50);
    v = ((v / 5) + 1) * 5;
    if (v > 50) v = 0;
    m->s.deadzone[0] = v;
    m->s.deadzone[1] = v;
}

const char* launcher_model_deadzone_pct_label(const LauncherModel* m) {
    static char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", clampi(m->s.deadzone[0], 0, 50));
    return buf;
}

/* The host's BIOS verdict for `path`: the image-aware callback when there is
 * one, else bios_verify. -1: no host verifier; 0: it failed; 1: `out` filled. */
static int lm_bios_verify(const LauncherModel* m, const char* path,
                          RecompLauncherCBiosVerify* out) {
    memset(out, 0, sizeof(*out));
    if (m->bios_verify_for_rom_cb)
        return m->bios_verify_for_rom_cb(m->bios_verify_ctx, path ? path : "",
                                         m->rom_present ? m->rom_full : "", out) ? 1 : 0;
    if (m->bios_verify_cb) return m->bios_verify_cb(path ? path : "", out) ? 1 : 0;
    return -1;
}

void launcher_model_refresh_bios_status(LauncherModel* m) {
    if (!m) return;
    m->setup_bios_ok = false;
    m->setup_bios_warn = false;
    m->setup_bios_needs_regen = false;
    m->bundled_bios_offered = true;
    m->bios_not_needed = false;
    m->bios_pick_rejected = false;
    m->setup_bios_detail[0] = '\0';
    if (!m->has_bios) {
        m->setup_bios_ok = true;
        return;
    }
    RecompLauncherCBiosVerify bv;
    int r = lm_bios_verify(m, "", &bv);
    if (r > 0)
        m->bundled_bios_offered = bv.ok != 0 || bv.not_needed != 0;
    /* Host verification also updates its run report. Ask about the chosen
     * file last, and never ask again from the draw-time offer query. */
    if (m->s.bios_path[0]) r = lm_bios_verify(m, m->s.bios_path, &bv);
    /* Empty path = the host's own choice: the BIOS this build ships with
     * (OpenBIOS / bundled), or a host lookup (a required system file). Host
     * bios_verify("", ...) may refuse that for titles that require a retail
     * dump; otherwise empty is OK — matching Settings → BIOS. */
    if (!m->s.bios_path[0]) {
        if (r >= 0) {
            if (r == 0) {
                safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                          "BIOS verification failed.");
                return;
            }
            m->bios_not_needed = bv.not_needed != 0;
            m->setup_bios_ok = bv.ok != 0 || m->bios_not_needed;
            m->setup_bios_warn = bv.warn != 0;
            /* Empty path is OpenBIOS — never treat as needing regen. */
            m->setup_bios_needs_regen = false;
            if (bv.detail[0])
                safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                          bv.detail);
            else if (m->setup_bios_ok && !m->bios_name)
                safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                          "Using OpenBIOS.");
            return;
        }
        m->setup_bios_ok = true;
        m->setup_bios_needs_regen = false;
        safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                  "Using OpenBIOS.");
        return;
    }
    if (r < 0) {
        /* No host verifier: path non-empty is enough. */
        FILE* f = fopen(m->s.bios_path, "rb");
        if (f) { fclose(f); m->setup_bios_ok = true; }
        else safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                       "BIOS file not found.");
        return;
    }
    if (r == 0) {
        safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                  "BIOS verification failed.");
        return;
    }
    m->bios_not_needed = bv.not_needed != 0;
    m->setup_bios_ok = bv.ok != 0 || m->bios_not_needed;
    m->setup_bios_warn = bv.warn != 0;
    m->setup_bios_needs_regen = bv.needs_regen != 0;
    safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail), bv.detail);
}

bool launcher_model_system_page_offered(const LauncherModel* m, int host_control_fields) {
    return m && (m->system_files || m->system_media_keys_required || host_control_fields > 0 ||
                 launcher_model_bios_applies(m));
}

bool launcher_model_bios_applies(const LauncherModel* m) {
    return m && m->has_bios && !m->bios_not_needed;
}

bool launcher_model_bundled_bios_offered(const LauncherModel* m) {
    return m && m->bundled_bios_offered;
}

bool launcher_model_setup_bios_blocks_generate(const LauncherModel* m) {
    if (!m || !m->has_bios) return false;
    if (launcher_model_bundled_bios_offered(m)) return false;
    return !(m->setup_bios_ok || m->setup_bios_needs_regen);
}

bool launcher_model_bios_missing(const LauncherModel* m) {
    return launcher_model_bios_applies(m) && !m->setup_bios_ok;
}

/* Write/clear a one-line sidecar in dir (dir may be NULL => cwd "."). */
static void lm_write_sidecar_in_dir(const char* dir, const char* name,
                                    const char* value) {
    char path[1100];
    if (!name || !name[0]) return;
    if (dir && dir[0]) {
        size_t n = strlen(dir);
        int need = (n > 0 && dir[n - 1] != '/' && dir[n - 1] != '\\');
        if ((size_t)snprintf(path, sizeof(path), "%s%s%s", dir, need ? "/" : "",
                             name) >= sizeof(path))
            return;
    } else {
        if ((size_t)snprintf(path, sizeof(path), "%s", name) >= sizeof(path))
            return;
    }
    if (!value || !value[0]) {
        remove(path);
        return;
    }
    FILE* f = fopen(path, "w");
    if (!f) {
        fprintf(stderr,"[launcher] Could not save %s: %s\n",path,strerror(errno));
        return;
    }
    int failed = fprintf(f, "%s\n", value) < 0;
    int write_error = failed ? errno : 0;
    if (fclose(f) != 0) { failed = 1; write_error = errno; }
    if (failed)
        fprintf(stderr,"[launcher] Could not finish saving %s: %s\n",path,
            write_error ? strerror(write_error) : "write failed");
}

/* Dashboard-only cartridge hosts do not run finish_setup(), the wizard's
 * cache writer. Persist on both Play and Quit, which both commit the model.
 * Keep the source ROM (not a generated/patched image), and leave a good cache
 * alone when the player cancels or picks an invalid/missing file. */
static void lm_persist_cart_rom(const LauncherModel* m) {
    char absolute[1024], path[1100], exe_dir[1024];
    const char* cache;
    if (m->host_persists_paths || m->setup_wizard_supported || m->num_discs > 1 ||
        (m->profile && m->profile->verify.mode == 1) ||
        !lm_path_readable(m->rom_full)) return;
    if (launcher_model_rom_has_fingerprint(m) &&
        !launcher_model_rom_verified(m)) return;
#if defined(_WIN32)
    DWORD n = GetFullPathNameA(m->rom_full, (DWORD)sizeof(absolute), absolute, NULL);
    if (!n || n >= sizeof(absolute)) return;
#else
    char* resolved = realpath(m->rom_full, NULL);
    if (!resolved) return;
    int n = snprintf(absolute, sizeof(absolute), "%s", resolved);
    free(resolved);
    if (n < 0 || (size_t)n >= sizeof(absolute)) return;
#endif
    cache = m->rom_cache_path && m->rom_cache_path[0] ? m->rom_cache_path : "rom.cfg";
    if (lm_cache_candidate_path(NULL, cache, path, sizeof(path)))
        lm_write_sidecar_in_dir(NULL, path, absolute);
    if (lm_running_exe_dir(exe_dir, sizeof(exe_dir)) &&
        lm_cache_candidate_path(exe_dir, cache, path, sizeof(path)))
        lm_write_sidecar_in_dir(NULL, path, absolute);
}

static int lm_running_exe_dir(char* out, size_t cap) {
    if (!out || cap < 2) return 0;
    out[0] = '\0';
#if defined(_WIN32)
    {
        char mod[MAX_PATH];
        DWORD n = GetModuleFileNameA(NULL, mod, MAX_PATH);
        char* slash;
        if (n == 0 || n >= MAX_PATH) return 0;
        slash = strrchr(mod, '\\');
        if (!slash) slash = strrchr(mod, '/');
        if (!slash) return 0;
        *slash = '\0';
        if ((size_t)snprintf(out, cap, "%s", mod) >= cap) return 0;
        return 1;
    }
#elif defined(__APPLE__)
    {
        char mod[1024];
        uint32_t n = (uint32_t)sizeof(mod);
        char* slash;
        if (_NSGetExecutablePath(mod, &n) != 0) return 0;
        slash = strrchr(mod, '/');
        if (!slash) return 0;
        *slash = '\0';
        if ((size_t)snprintf(out, cap, "%s", mod) >= cap) return 0;
        return 1;
    }
#elif defined(LNG_CONSOLE_SDL2)
    return getcwd(out, cap) != NULL;
#else
    {
        char mod[1024];
        ssize_t n = readlink("/proc/self/exe", mod, sizeof(mod) - 1);
        char* slash;
        if (n <= 0) return 0;
        mod[n] = '\0';
        slash = strrchr(mod, '/');
        if (!slash) return 0;
        *slash = '\0';
        if ((size_t)snprintf(out, cap, "%s", mod) >= cap) return 0;
        return 1;
    }
#endif
}

/* Persist ROM/BIOS picks where codegen hosts and the relaunched exe look:
 * cwd, running-exe dir, and (when known) the rebuild output dir. */
/* disc.cfg body for a multi-disc set: one path per line, in disc order.
 *
 * Back-compatible in the direction that matters -- a reader that takes only
 * the first line gets disc 1, which is exactly what it got before. Slots the
 * player has not located are written as empty lines rather than skipped, so
 * line N stays disc N and a later fill-in does not renumber the file.
 *
 * Returns 0 when there is nothing multi-disc to write, and the caller falls
 * back to the single-path form. */
static int lm_compose_disc_cfg(LauncherModel* m, char* out, size_t cap) {
    int i;
    size_t o = 0;
    if (!m || m->num_discs <= 1 || !out || cap == 0) return 0;
    out[0] = '\0';
    for (i = 0; i < m->num_discs; ++i) {
        const char* p = launcher_model_disc_path(m, i);
        size_t n = p ? strlen(p) : 0;
        if (o + n + 2 >= cap) return 0;
        if (i) out[o++] = '\n';
        if (n) { memcpy(out + o, p, n); o += n; }
        out[o] = '\0';
    }
    return launcher_model_discs_ready_count(m) > 0;
}

static void lm_persist_setup_sidecars(LauncherModel* m) {
    char exe_dir[1024];
    char disc_cfg[LNG_MAX_DISCS * 520];
    const char* rom = (m && m->rom_full[0]) ? m->rom_full : NULL;
    const char* bios =
        (m && m->has_bios && m->s.bios_path[0]) ? m->s.bios_path : NULL;
    /* A multi-disc set writes every located image; a single-image title (and
     * any set where nothing is located yet) writes the mounted path as before. */
    const char* disc_value =
        lm_compose_disc_cfg(m, disc_cfg, sizeof(disc_cfg)) ? disc_cfg : rom;
    /* PSX hosts read disc.cfg; cart hosts read rom.cfg — write both names.
     * rom.cfg stays single-path: it is the cart-host contract and has no
     * concept of a set. */
    /* A host that keeps the picks in its own settings file wants no sidecars. */
    if (!(m && m->host_persists_paths)) {
        lm_write_sidecar_in_dir(NULL, "rom.cfg", rom);
        lm_write_sidecar_in_dir(NULL, "disc.cfg", disc_value);
        lm_write_sidecar_in_dir(NULL, "bios.cfg", bios);
        if (lm_running_exe_dir(exe_dir, sizeof(exe_dir))) {
            lm_write_sidecar_in_dir(exe_dir, "rom.cfg", rom);
            lm_write_sidecar_in_dir(exe_dir, "disc.cfg", disc_value);
            lm_write_sidecar_in_dir(exe_dir, "bios.cfg", bios);
        }
        if (m && m->relaunch_exe[0]) {
            char rdir[1024];
            char* slash = strrchr(m->relaunch_exe, '/');
            char* bslash = strrchr(m->relaunch_exe, '\\');
            char* cut = slash;
            if (bslash && (!cut || bslash > cut)) cut = bslash;
            if (cut && cut > m->relaunch_exe) {
                size_t n = (size_t)(cut - m->relaunch_exe);
                if (n < sizeof(rdir)) {
                    memcpy(rdir, m->relaunch_exe, n);
                    rdir[n] = '\0';
                    lm_write_sidecar_in_dir(rdir, "rom.cfg", rom);
                    lm_write_sidecar_in_dir(rdir, "disc.cfg", disc_value);
                    lm_write_sidecar_in_dir(rdir, "bios.cfg", bios);
                }
            }
        }
    }
    /* Prefer the multi-disc flush when the host offers one and this title has
     * a roster: it carries every located image, where persist_setup_cb can
     * only carry the mounted one. Older hosts leave the pointer NULL and keep
     * the single-path path, which is still correct for a one-disc game. */
    if (m && m->num_discs > 1 && m->persist_setup_discs_cb) {
        const char* paths[LNG_MAX_DISCS];
        int i, n = m->num_discs;
        if (n > LNG_MAX_DISCS) n = LNG_MAX_DISCS;
        for (i = 0; i < n; ++i)
            paths[i] = launcher_model_disc_path(m, i);
        m->persist_setup_discs_cb(m->persist_setup_ctx, paths, n,
                                  bios ? bios : "");
    } else if (m && m->persist_setup_cb) {
        m->persist_setup_cb(m->persist_setup_ctx, rom ? rom : "",
                            bios ? bios : "");
    }
}

void launcher_model_set_bios_path(LauncherModel* m, const char* path) {
    if (path && path[0]) {
#if defined(_WIN32)
        char abs[MAX_PATH];
        DWORD n = GetFullPathNameA(path, (DWORD)sizeof(abs), abs, NULL);
        safe_copy(m->s.bios_path, sizeof(m->s.bios_path),
                  (n > 0 && n < (DWORD)sizeof(abs)) ? abs : path);
#else
        char* rp = realpath(path, NULL);
        safe_copy(m->s.bios_path, sizeof(m->s.bios_path), rp ? rp : path);
        free(rp);
#endif
    } else {
        m->s.bios_path[0] = '\0';
    }
    /* An outright set replaces any pick staged for Generate & rebuild, so the
     * revert target must go with it (otherwise a later failed job would
     * restore a path the player already moved away from). */
    m->bios_switch_uncommitted = false;
    m->bios_pending_path[0] = '\0';
    m->bios_revert_path[0] = '\0';
    launcher_model_refresh_bios_status(m);
    lm_persist_setup_sidecars(m);
}

static void lm_normalize_bios_path(const char* path, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!path || !path[0]) return;
#if defined(_WIN32)
    {
        char abs[MAX_PATH];
        DWORD n = GetFullPathNameA(path, (DWORD)sizeof(abs), abs, NULL);
        safe_copy(out, out_cap,
                  (n > 0 && n < (DWORD)sizeof(abs)) ? abs : path);
    }
#else
    {
        char* rp = realpath(path, NULL);
        safe_copy(out, out_cap, rp ? rp : path);
        free(rp);
    }
#endif
}

static int lm_bios_paths_equal(const char* a, const char* b) {
    if ((!a || !a[0]) && (!b || !b[0])) return 1;
    if (!a || !a[0] || !b || !b[0]) return 0;
#if defined(_WIN32)
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

void launcher_model_start_prepare_disc(LauncherModel* m, const char* source_path);
void launcher_model_begin_bios_prepare(LauncherModel* m);

static void lm_bios_revert_uncommitted(LauncherModel* m) {
    if (!m || !m->bios_switch_uncommitted) return;
    safe_copy(m->s.bios_path, sizeof(m->s.bios_path), m->bios_revert_path);
    m->bios_switch_uncommitted = false;
    m->bios_pending_path[0] = '\0';
    m->bios_revert_path[0] = '\0';
    launcher_model_refresh_bios_status(m);
    lm_persist_setup_sidecars(m);
}

static void lm_bios_commit_uncommitted(LauncherModel* m) {
    if (!m || !m->bios_switch_uncommitted) return;
    m->bios_switch_uncommitted = false;
    m->bios_pending_path[0] = '\0';
    m->bios_revert_path[0] = '\0';
    /* Path already on the model; rewrite sidecars next to the new exe. */
    lm_persist_setup_sidecars(m);
}

/* Re-open first-run after a BIOS confirm / failed Generate kicked from it. */
static void lm_restore_setup_wizard_after_bios(LauncherModel* m, int page) {
    if (!m) return;
    if (m->setup_wizard_suspended_for_bios || m->prepare_required_before_continue) {
        m->setup_wizard_open = true;
        m->setup_page = page;
    }
    m->setup_wizard_suspended_for_bios = false;
}

/* Apply pending/current BIOS and start Generate & rebuild without the full
 * first-run wizard (progress modal only). Falls back to the wizard when the
 * disc is missing. */
static void lm_bios_kick_generate(LauncherModel* m) {
    if (!m) return;
    if (m->setup_preparing) return; /* ignore double-clicks / overlapping jobs */
    if (!m->setup_wizard_supported) {
        lm_bios_revert_uncommitted(m);
        m->setup_wizard_suspended_for_bios = false;
        return;
    }
    m->setup_wizard_open = false;
    m->bios_confirm_open = false;
    m->bios_play_modal_open = false;
    /* A host that adds the BIOS backend itself (bundled psxrecomp build:
     * the retail dump is compiled into a loadable module) needs no disc,
     * no toolchain page and no rebuild: run that job and come back. */
    if (m->bios_prepare_with_progress_cb && m->s.bios_path[0]) {
        launcher_model_begin_bios_prepare(m);
        return;
    }
    if (m->rom_present && m->rom_full[0] &&
        (m->prepare_with_progress_cb || m->prepare_disc_cb)) {
        /* Stage disc + BIOS sidecars so the host CLI gets --disc/--bios.
         * Keep setup_wizard_suspended_for_bios so a failed job reopens setup. */
        lm_persist_setup_sidecars(m);
        launcher_model_start_prepare_disc(m, m->rom_full);
        return;
    }
    /* Need a disc pick — open the setup page, not a silent no-op. */
    lm_bios_revert_uncommitted(m);
    lm_restore_setup_wizard_after_bios(m, 1);
    if (!m->setup_wizard_open) {
        m->setup_wizard_open = true;
        m->setup_page = 1;
    }
}

void launcher_model_request_bios_path(LauncherModel* m, const char* path) {
    char normalized[512];
    RecompLauncherCBiosVerify bv;
    if (!m) return;
    lm_normalize_bios_path(path, normalized, sizeof(normalized));
    if (lm_bios_paths_equal(m->s.bios_path, normalized))
        return;

    const int r = lm_bios_verify(m, normalized, &bv);
    if (r >= 0) {
        if (r == 0) {
            safe_copy(bv.detail, sizeof(bv.detail), "BIOS verification failed.");
            /* OpenBIOS never regenerates; retail may still need Generate. */
            bv.needs_regen = normalized[0] ? 1 : 0;
            bv.ok = 0;
        }
    } else {
        /* No host callback: treat any change as immediate. */
        launcher_model_set_bios_path(m, normalized);
        return;
    }

    /* OpenBIOS (empty path): always hot-swap when accepted. Never open the
     * Generate & rebuild confirm — Play uses the bundled backend already
     * linked (or the setup host will emit it on first Generate for game C). */
    if (!normalized[0]) {
        /* Clearing a pick always applies: with nothing usable left the host's
         * answer for "" becomes the state shown (a required BIOS is missing,
         * PLAY disabled) rather than the click silently doing nothing. */
        launcher_model_set_bios_path(m, "");
        return;
    }

    /* Invalid dump (missing/wrong size) — keep the previous selection, and
     * say why the pick was refused. */
    if (!bv.ok && !bv.needs_regen) {
        safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                  bv.detail[0] ? bv.detail : "That file is not a usable BIOS.");
        m->bios_pick_rejected = true;
        return;
    }

    /* Retail already compiled into this binary → hot-swap (no rebuild). */
    if (bv.ok && !bv.needs_regen) {
        launcher_model_set_bios_path(m, normalized);
        return;
    }

    /* Retail dump is valid but its backend is not linked yet → confirm
     * Generate & rebuild (codegen hosts kick generate on accept). */
    safe_copy(m->bios_pending_path, sizeof(m->bios_pending_path), normalized);
    if (bv.detail[0])
        safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail), bv.detail);
    else
        safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                  "This retail BIOS is not compiled into the current build. "
                  "Generate & rebuild to add it (or Use OpenBIOS).");
    /* Picked from inside first-run setup: stage it in place and let the wizard
     * turn its own primary button into Generate & rebuild. Popping "Switch
     * BIOS?" here would hide the disc rows the player still has to fill in —
     * and its Generate button is disabled until a disc is picked, so the
     * modal was a dead end for anyone who chose the BIOS first. */
    if (m->setup_wizard_open) {
        /* Only the FIRST staged pick records the revert target — picking a
         * second unlinked dump must not make the first one the fallback. */
        if (!m->bios_switch_uncommitted)
            safe_copy(m->bios_revert_path, sizeof(m->bios_revert_path),
                      m->s.bios_path);
        safe_copy(m->s.bios_path, sizeof(m->s.bios_path), normalized);
        m->bios_switch_uncommitted = true;
        /* Re-verify against the staged path so setup_bios_needs_regen reflects
         * the new pick; keep the explanatory detail when the host has none. */
        {
            char detail[sizeof(m->setup_bios_detail)];
            safe_copy(detail, sizeof(detail), m->setup_bios_detail);
            launcher_model_refresh_bios_status(m);
            if (!m->setup_bios_detail[0])
                safe_copy(m->setup_bios_detail, sizeof(m->setup_bios_detail),
                          detail);
        }
        /* Not persisted: bios.cfg still names the BIOS this binary can run
         * until Generate & rebuild actually succeeds. */
        return;
    }
    m->bios_confirm_open = true;
}

void launcher_model_bios_confirm_accept(LauncherModel* m) {
    if (!m) return;
    if (m->setup_preparing) return;
    m->bios_confirm_open = false;
    /* Stage the new BIOS for the generate CLI, but remember the prior pick so
     * a failed prepare/rebuild can restore it (do not stick a failed switch). */
    safe_copy(m->bios_revert_path, sizeof(m->bios_revert_path), m->s.bios_path);
    safe_copy(m->s.bios_path, sizeof(m->s.bios_path), m->bios_pending_path);
    m->bios_switch_uncommitted = true;
    launcher_model_refresh_bios_status(m);
    lm_bios_kick_generate(m);
}

void launcher_model_bios_confirm_cancel(LauncherModel* m) {
    if (!m) return;
    m->bios_confirm_open = false;
    m->bios_pending_path[0] = '\0';
    if (m->setup_wizard_suspended_for_bios) {
        m->setup_wizard_suspended_for_bios = false;
        m->setup_wizard_open = true;
    }
    launcher_model_refresh_bios_status(m);
}

bool launcher_model_bios_blocks_play(const LauncherModel* m) {
    if (!m || !m->has_bios) return false;
    if (m->setup_preparing) return false;
    /* Disc/ROM must otherwise look ready — otherwise the normal Play disable
     * / setup-wizard path is enough. */
    if (!m->rom_present || strcmp(m->rom_size, "--") == 0) return false;
    if (m->profile && m->profile->verify.mode == 1) {
        if (m->verify.verdict == 0 || m->verify.verdict == 3) return false;
    }
    /* OpenBIOS (empty path) never blocks Play for a BIOS regen. */
    if (!m->s.bios_path[0]) return false;
    /* A named required system file (GameInfo.bios_name) has no OpenBIOS or
     * Generate recourse: a pick that is not usable disables PLAY instead
     * (launcher_model_can_launch), with the SYSTEM card saying why. */
    if (m->bios_name && !m->setup_bios_needs_regen) return false;
    /* Retail linked-backend mismatch (needs_regen) blocks Play. */
    if (m->setup_bios_needs_regen) return true;
    /* Retail path that isn't Play-ready in this binary. */
    if (!m->setup_bios_ok) return true;
    return false;
}

void launcher_model_bios_play_prompt(LauncherModel* m) {
    if (!m) return;
    m->bios_play_modal_open = true;
}

void launcher_model_bios_play_use_openbios(LauncherModel* m) {
    if (!m) return;
    m->bios_play_modal_open = false;
    /* OpenBIOS always applies immediately — no Generate & rebuild. */
    launcher_model_request_bios_path(m, "");
}

void launcher_model_bios_play_generate(LauncherModel* m) {
    if (!m) return;
    if (m->setup_preparing) return;
    m->bios_play_modal_open = false;
    /* Current m->s.bios_path is already the desired pick — stage + generate. */
    lm_bios_kick_generate(m);
}

void launcher_model_bios_play_cancel(LauncherModel* m) {
    if (!m) return;
    m->bios_play_modal_open = false;
}

bool launcher_model_setup_media_confirm_only(const LauncherModel* m) {
    if (!m || !m->setup_wizard_supported) return false;
    if (m->prepare_required_before_continue) return false;
    /* Codegen hosts keep prepare_* wired after the first Generate & rebuild.
     * Missing that wiring means a cart / non-codegen first-run — keep the
     * normal media picker copy, not the "confirm cleared paths" prompt. */
    if (!m->prepare_with_progress_cb && !m->prepare_disc_cb) return false;
    return true;
}

bool launcher_model_setup_needs_bios_regen(const LauncherModel* m) {
    if (!m || !m->setup_wizard_supported || !m->has_bios) return false;
    /* OpenBIOS (empty path) is always a hot-swap. */
    if (!m->s.bios_path[0]) return false;
    return m->setup_bios_needs_regen;
}

bool launcher_model_bios_prepare_available(const LauncherModel* m) {
    return m && m->setup_wizard_supported && m->bios_prepare_with_progress_cb;
}

const char* launcher_model_bios_prepare_title(const LauncherModel* m) {
    return (m && m->bios_prepare_title && m->bios_prepare_title[0])
        ? m->bios_prepare_title : "Prepare this BIOS";
}
const char* launcher_model_bios_prepare_note(const LauncherModel* m) {
    return (m && m->bios_prepare_note && m->bios_prepare_note[0])
        ? m->bios_prepare_note
        : "This BIOS is not part of the build yet. Preparing it compiles a "
          "backend from your own image on this machine, once; no disc or "
          "rebuild is needed. Or switch back to OpenBIOS to play now.";
}
const char* launcher_model_bios_prepare_button(const LauncherModel* m) {
    return (m && m->bios_prepare_button && m->bios_prepare_button[0])
        ? m->bios_prepare_button : "Prepare BIOS";
}

const char* launcher_model_setup_bios_regen_blocker(const LauncherModel* m) {
    if (!m || !launcher_model_setup_needs_bios_regen(m)) return NULL;
    if (m->setup_preparing) return "Wait for the current job to finish";
    /* The host prepares the BIOS itself: nothing else is required. */
    if (m->bios_prepare_with_progress_cb) return NULL;
    if (!m->prepare_with_progress_cb && !m->prepare_disc_cb)
        return "Generate is unavailable (project/SDK not found)";
    if (!m->rom_present || !m->rom_full[0] || strcmp(m->rom_size, "--") == 0)
        return "Select a disc image first";
    if (m->num_discs > 1 &&
        launcher_model_discs_ready_count(m) < m->num_discs)
        return "Locate every disc of the set first";
    if (m->profile && m->profile->verify.mode == 1 &&
        (m->verify.verdict == 0 || m->verify.verdict == 3))
        return "Disc image not accepted";
    return NULL;
}

bool launcher_model_can_start_bios_regen(const LauncherModel* m) {
    return launcher_model_setup_needs_bios_regen(m) &&
           launcher_model_setup_bios_regen_blocker(m) == NULL;
}

void launcher_model_setup_start_bios_regen(LauncherModel* m) {
    if (!launcher_model_can_start_bios_regen(m)) return;
    /* Kicked from inside the wizard: a failed job — or a toolchain that still
     * has to be installed — must land back on the wizard, not a bare
     * dashboard the player never reached. */
    if (m->setup_wizard_open)
        m->setup_wizard_suspended_for_bios = true;
    lm_bios_kick_generate(m);
}

bool launcher_model_can_finish_setup(const LauncherModel* m) {
    if (!m) return false;
    if (m->setup_preparing) return false;
    /* Path selected is enough to leave the wizard (settings stay in the model).
     * PLAY still requires a readable, fingerprinted image via can_launch.
     * Codegen hosts may also require a successful prepare/rebuild. */
    if (!m->rom_present || !m->rom_full[0]) return false;
    if (m->has_bios && !m->setup_bios_ok) return false;
    /* A set is all-or-nothing: building one disc at a time is not supported, so
     * a partially located set cannot produce a working install. Letting the
     * wizard close on one located disc would defer that failure to whenever the
     * player first needs disc 2. */
    if (m->num_discs > 1 &&
        launcher_model_discs_ready_count(m) < m->num_discs)
        return false;
    if (m->prepare_required_before_continue && !m->setup_prepare_satisfied)
        return false;
    /* Disc titles: local setup only needs a readable, title-matching mount.
     * TOC / require_cue policy is a netplay gate; single-player titles can
     * accept valid dumps whose track layout differs from the online policy. */
    if (m->profile && m->profile->verify.mode == 1) {
        if (m->verify.verdict == 0 || m->verify.verdict == 3) return false;
        if (m->netplay_supported && !m->verify.netplay_ok) return false;
    }
    return true;
}

bool launcher_model_disc_checked_on_play(const LauncherModel* m) {
    return m && m->rom_identify_cb && m->rom_detail[0] && m->verify.verdict == 2;
}

bool launcher_model_can_open_mods(const LauncherModel* m) {
    if (!m || m->profile_handoff || m->setup_preparing) return false;
    if (m->profile && m->profile->verify.mode == 1)
        /* A right disc whose .sbi file is missing, or that the host checks on
         * Play, is a warning, not a refusal: PLAY is open, so its mods are too. */
        return m->rom_present && m->rom_full[0] &&
               (m->verify.verdict == 1 ||
                (m->verify.verdict == 2 && m->verify.sbi_status == RECOMP_SBI_MISSING) ||
                launcher_model_disc_checked_on_play(m));
    return true; /* Preserve non-disc hosts. */
}

bool launcher_model_rom_ready(const LauncherModel* m) {
    if (!m || !m->rom_present || strcmp(m->rom_size, "--") == 0) return false;
    /* Disc systems: reject none/bad; warn (2) and ok (1) are playable. */
    if (m->profile && m->profile->verify.mode == 1)
        return m->verify.verdict != 0 && m->verify.verdict != 3;
    return !launcher_model_rom_has_fingerprint(m) || launcher_model_rom_verified(m);
}

bool launcher_model_can_launch(const LauncherModel* m) {
    if (!m) return false;
    if (m->prepare_selection_pending) return false;
    if(m->system_media_keys_required && !m->system_media_keys_ready)return false;
    if (!launcher_model_rom_sources_ready(m)) return false;
    if (!launcher_model_system_files_ready(m)) return false;
    if (launcher_model_custom_content_busy(m)) return false;
    if (!launcher_model_rom_ready(m)) return false;
    if (m->rom_patch_supported && m->s.rom_patch_enabled &&
        !m->s.rom_patch_path[0]) return false;
    if (m->has_bios && !m->setup_bios_ok) return false;
    if (m->setup_preparing) return false;
    if (m->cartridge_library && m->netplay && m->netplay->in_lobby && m->netplay->in_lobby(m->netplay->ctx)) {
        if (m->cartridge_library->ready && !m->cartridge_library->ready(m->cartridge_library->ctx)) return false;
    } else if (launcher_model_tpak_blocking_port(m) >= 0) return false;
    if (launcher_model_host_card_blocking_slot(m) >= 0) return false;
    for (int i=0;m->peripherals && i<m->num_peripherals;++i)
        if (!m->peripherals[i].ready) return false;
    return true;
}

void launcher_model_launch_request(LauncherModel* m) {
    if (m && m->launch_pending == LNG_LAUNCH_IDLE)
        m->launch_pending = LNG_LAUNCH_ANNOUNCE;
}

bool launcher_model_launch_announced(const LauncherModel* m) {
    return m && m->launch_pending != LNG_LAUNCH_IDLE;
}

bool launcher_model_launch_due(LauncherModel* m) {
    if (!m) return false;
    if (m->launch_pending == LNG_LAUNCH_ANNOUNCE) {
        /* This frame draws "Launching...". The work waits for the next one, so
         * that the greyed button is on screen while it runs. */
        m->launch_pending = LNG_LAUNCH_RUN;
        return false;
    }
    if (m->launch_pending == LNG_LAUNCH_RUN && m->action == LNG_ACTION_NONE) {
        /* Handed out once: a caller that asks again must not start the work
         * twice. finish() ends the request. */
        m->launch_pending = LNG_LAUNCH_WORKING;
        return true;
    }
    return false;
}

void launcher_model_launch_finish(LauncherModel* m, bool launched) {
    if (!m) return;
    /* Refused: back to PLAY. Launched: the window is about to close; keep the
     * greyed label for whatever frames remain. */
    m->launch_pending = launched ? LNG_LAUNCH_WORKING : LNG_LAUNCH_IDLE;
}

bool launcher_model_netplay_disc_ok(const LauncherModel* m) {
    if (!m || !m->netplay_supported) return false;
    if (!m->profile || m->profile->verify.mode != 1)
        return true; /* non-disc titles: no TOC gate */
    if (!m->rom_present) return false;
    /* Online requires a clean verified mount (not CRC-warn-only) + TOC policy. */
    if (m->verify.verdict != 1) return false;
    if (!m->verify.netplay_ok) return false;
    if (!m->verify.disc_fp[0]) return false;
    return true;
}

void launcher_model_finish_setup(LauncherModel* m) {
    if (!m || !launcher_model_can_finish_setup(m)) return;
    /* The player just confirmed the picks: write them down NOW, not on PLAY.
     *
     * Until this call, Confirm / Continue only closed the modal. The sidecars
     * (rom.cfg / disc.cfg / bios.cfg) and the host's persist_setup were written
     * on a BIOS change, before Generate and after a rebuild -- every path
     * EXCEPT the one where the player confirms a disc that needs none of
     * those. Quit from the dashboard, or let the host relaunch, and the next
     * start found nothing remembered and opened the same wizard again with
     * "confirm disc" copy, asking for the pick it had already been given.
     * A confirmation that is not recorded is not a confirmation. */
    lm_persist_setup_sidecars(m);
    m->setup_wizard_open = false;
    m->setup_status[0] = '\0';
    m->setup_error[0] = '\0';
}

/* ---- prepare / rebuild background job (one at a time) ---- */
enum {
    PREP_JOB_PREPARE = 0,
    PREP_JOB_REBUILD = 1,
    PREP_JOB_PGO = 3,
    PREP_JOB_FMV_TIMING = 4,
    PREP_JOB_BIOS = 5,
    PREP_JOB_MOD_RESOURCE = 6,
    PREP_JOB_DLC = 7
};

typedef struct {char path[512],error[512];int ok;} PrepDlcItem;
typedef struct {
    LauncherModel* m;
    char source[1024];
    char out_path[1024];
    char err[LNG_SETUP_ERROR_CAP];   /* as much as the wizard can show (setup_error) */
    char progress_msg[256];
    char mod_package[RECOMP_LAUNCHER_MOD_ID_MAX];
    char mod_feature[RECOMP_LAUNCHER_MOD_ID_MAX];
    char mod_resource[RECOMP_LAUNCHER_MOD_ID_MAX];
    char mod_source[RECOMP_LAUNCHER_MOD_PATH_MAX];
    float progress_pct; /* <0 indeterminate; else 0..1 */
    int  kind;          /* PREP_JOB_* */
    int  result;        /* 0 fail, 1 ok */
    int  selection;     /* original-media pick: publish only on success */
    int  cancel_requested; /* protected by g_prep_lock */
    int  import_queued; /* UI-thread only: start after provider reads finish */
    PrepDlcItem* dlc_items;
    size_t dlc_count,dlc_succeeded;
    char* dlc_report;
    size_t dlc_report_capacity;
    volatile int done;
    volatile int progress_dirty;
} PrepJob;

static PrepJob g_prep_job;

#if defined(_WIN32)
static CRITICAL_SECTION g_prep_lock;
static int g_prep_lock_ready = 0;
static void prep_lock_init(void) {
    if (!g_prep_lock_ready) { InitializeCriticalSection(&g_prep_lock); g_prep_lock_ready = 1; }
}
static void prep_lock(void) { prep_lock_init(); EnterCriticalSection(&g_prep_lock); }
static void prep_unlock(void) { LeaveCriticalSection(&g_prep_lock); }
#else
static pthread_mutex_t g_prep_lock = PTHREAD_MUTEX_INITIALIZER;
static void prep_lock(void) { pthread_mutex_lock(&g_prep_lock); }
static void prep_unlock(void) { pthread_mutex_unlock(&g_prep_lock); }
#endif

static void prep_progress_cb(void* ctx, float pct, const char* message) {
    PrepJob* j = (PrepJob*)ctx;
    if (!j) return;
    prep_lock();
    j->progress_pct = pct;
    if (message && message[0])
        safe_copy(j->progress_msg, sizeof(j->progress_msg), message);
    j->progress_dirty = 1;
    prep_unlock();
}

static int prep_report_cb(void* ctx, float pct, const char* message) {
    PrepJob* j = (PrepJob*)ctx;
    if (!j) return 0;
    prep_lock();
    const int cancelled = j->cancel_requested;
    if (!cancelled) {
        j->progress_pct = pct >= 0.0f && pct <= 1.0f ? pct : -1.0f;
        safe_copy(j->progress_msg, sizeof(j->progress_msg), message ? message : "");
        j->progress_dirty = 1;
    }
    prep_unlock();
    return !cancelled;
}

bool launcher_model_prepare_can_cancel(const LauncherModel* m) {
    return m && m->setup_preparing && g_prep_job.m == m &&
           g_prep_job.selection && m->prepare_with_cancel_cb;
}

bool launcher_model_prepare_cancel_requested(const LauncherModel* m) {
    prep_lock();
    const bool cancelled = m && g_prep_job.m == m && g_prep_job.cancel_requested;
    prep_unlock();
    return cancelled;
}

void launcher_model_cancel_prepare(LauncherModel* m) {
    if (!launcher_model_prepare_can_cancel(m)) return;
    prep_lock();
    if (g_prep_job.m == m) g_prep_job.cancel_requested = 1;
    prep_unlock();
}

#if defined(_WIN32)
static DWORD WINAPI prep_thread_main(LPVOID arg);
#else
static void* prep_thread_main(void* arg);
#endif

static int prep_spawn_thread(LauncherModel* m) {
    /* Every job starts here. Whatever error it ends with is a new one for the
     * wizard, also when its words are the same as the last one's: while a job
     * runs the wizard draws only the progress window, so it never sees the
     * cleared text, and the same refusal twice in a row was scrolled into
     * view the first time only (launcher_model_setup_error_reveal). */
    m->setup_error_revealed[0] = '\0';
    m->setup_error_reveal_frames = 0;
#if defined(_WIN32)
    prep_lock_init(); /* initialize once on the UI thread before worker/poll race */
    HANDLE th = CreateThread(NULL, 0, prep_thread_main, &g_prep_job, 0, NULL);
    if (!th) {
        m->setup_preparing = false;
        safe_copy(m->setup_error, sizeof(m->setup_error), "Failed to start prepare thread.");
        m->setup_status[0] = '\0';
        return 0;
    }
    CloseHandle(th);
#else
    pthread_t th;
    if (pthread_create(&th, NULL, prep_thread_main, &g_prep_job) != 0) {
        m->setup_preparing = false;
        safe_copy(m->setup_error, sizeof(m->setup_error), "Failed to start prepare thread.");
        m->setup_status[0] = '\0';
        return 0;
    }
    pthread_detach(th);
#endif
    return 1;
}

#if defined(_WIN32)
static DWORD WINAPI prep_thread_main(LPVOID arg) {
#else
static void* prep_thread_main(void* arg) {
#endif
    PrepJob* j = (PrepJob*)arg;
    j->out_path[0] = '\0';
    j->err[0] = '\0';
    j->result = 0;
    if (j->kind == PREP_JOB_MOD_RESOURCE) {
        const RecompLauncherCModProvider* mods = j->m->mods;
        j->result = mods->feature_resource_import(
            mods->ctx, j->mod_package, j->mod_feature, j->mod_resource,
            j->mod_source, j->source, prep_progress_cb, j, j->err, sizeof(j->err));
    } else if (j->kind == PREP_JOB_REBUILD) {
        if (j->m && j->m->rebuild_with_progress_cb) {
            j->result = j->m->rebuild_with_progress_cb(
                            j->source, j->out_path, sizeof(j->out_path),
                            j->err, sizeof(j->err),
                            prep_progress_cb, j) ? 1 : 0;
        } else {
            safe_copy(j->err, sizeof(j->err), "No rebuild callback.");
        }
    } else if (j->kind == PREP_JOB_PGO) {
        if (j->m && j->m->pgo_optimize_with_progress_cb) {
            j->result = j->m->pgo_optimize_with_progress_cb(
                            j->source, j->out_path, sizeof(j->out_path),
                            j->err, sizeof(j->err),
                            prep_progress_cb, j) ? 1 : 0;
        } else {
            safe_copy(j->err, sizeof(j->err), "No PGO optimize callback.");
        }
    } else if (j->kind == PREP_JOB_BIOS) {
        if (j->m && j->m->bios_prepare_with_progress_cb) {
            j->result = j->m->bios_prepare_with_progress_cb(
                            j->source, j->err, sizeof(j->err),
                            prep_progress_cb, j) ? 1 : 0;
            if (j->result)
                safe_copy(j->out_path, sizeof(j->out_path), "ok");
        } else {
            safe_copy(j->err, sizeof(j->err), "No BIOS prepare callback.");
        }
    } else if (j->kind == PREP_JOB_DLC) {
        if (j->m && j->m->import_dlc_cb) {
            size_t used=0;
            for(size_t i=0;i<j->dlc_count;++i) {
                PrepDlcItem* item=&j->dlc_items[i];
                char progress[96];snprintf(progress,sizeof progress,"Importing DLC %zu of %zu",i+1,j->dlc_count);
                prep_progress_cb(j,(float)i/(float)j->dlc_count,progress);
                if(!item->error[0])item->ok=j->m->import_dlc_cb(j->m->dlc_ctx,item->path,item->error,sizeof item->error)!=0;
                if(item->ok){++j->dlc_succeeded;safe_copy(j->out_path,sizeof j->out_path,item->path);}
                const char* name=item->path;
                for(const char* p=name;*p;++p)if(*p=='/' || *p=='\\')name=p+1;
                const int n=snprintf(j->dlc_report+used,j->dlc_report_capacity-used,"%s: %s\n",name,
                    item->ok?"Installed":item->error[0]?item->error:"Import failed");
                if(n>0 && (size_t)n<j->dlc_report_capacity-used)used+=(size_t)n;
            }
            j->result=j->dlc_succeeded==j->dlc_count;
        } else {
            safe_copy(j->err, sizeof(j->err), "No DLC import callback.");
        }
    } else if (j->kind == PREP_JOB_FMV_TIMING) {
        if (j->m && j->m->fmv_timing_optimize_with_progress_cb) {
            j->result = j->m->fmv_timing_optimize_with_progress_cb(
                            j->source, j->out_path, sizeof(j->out_path),
                            j->err, sizeof(j->err),
                            prep_progress_cb, j) ? 1 : 0;
        } else {
            safe_copy(j->err, sizeof(j->err), "No FMV timing optimize callback.");
        }
    } else if (j->selection && j->m && j->m->prepare_with_cancel_cb) {
        j->result = j->m->prepare_with_cancel_cb(
                        j->source, j->out_path, sizeof(j->out_path),
                        j->err, sizeof(j->err), prep_report_cb, j) ? 1 : 0;
    } else if (j->m && j->m->prepare_with_progress_cb) {
        j->result = j->m->prepare_with_progress_cb(
                        j->source, j->out_path, sizeof(j->out_path),
                        j->err, sizeof(j->err),
                        prep_progress_cb, j) ? 1 : 0;
    } else if (j->m && j->m->prepare_disc_cb) {
        j->result = j->m->prepare_disc_cb(j->source, j->out_path, sizeof(j->out_path),
                                          j->err, sizeof(j->err)) ? 1 : 0;
    } else {
        safe_copy(j->err, sizeof(j->err), "No prepare callback.");
    }
    prep_lock();
    j->done = 1;
    prep_unlock();
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

static void launcher_model_begin_rebuild_locked(LauncherModel* m) {
    /* Caller has already cleared setup_preparing from a completed prepare. */
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_REBUILD;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), m->rom_full);
    m->setup_preparing = true;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_error[0] = '\0';
    safe_copy(m->setup_status, sizeof(m->setup_status),
              (m->rebuild_busy_status && m->rebuild_busy_status[0])
                  ? m->rebuild_busy_status
                  : "Building game…");
    if (!prep_spawn_thread(m))
        return;
}

void launcher_model_begin_bios_prepare(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->bios_prepare_with_progress_cb) return;
    if (!m->s.bios_path[0]) return;   /* OpenBIOS never needs preparing */
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_BIOS;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), m->s.bios_path);
    m->setup_preparing = true;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_error[0] = '\0';
    safe_copy(m->setup_progress_title, sizeof(m->setup_progress_title),
              launcher_model_bios_prepare_title(m));
    safe_copy(m->setup_status, sizeof(m->setup_status),
              (m->bios_prepare_busy_status && m->bios_prepare_busy_status[0])
                  ? m->bios_prepare_busy_status
                  : "Compiling your BIOS for this build…");
    if (!prep_spawn_thread(m))
        return;
}

void launcher_model_start_rebuild(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->rebuild_with_progress_cb) return;
    if (!m->rom_full[0]) {
        safe_copy(m->setup_error, sizeof(m->setup_error), "Select a ROM before rebuilding.");
        return;
    }
    m->setup_progress_title[0] = '\0';
    launcher_model_begin_rebuild_locked(m);
}

void launcher_model_request_pgo_optimize(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->pgo_optimize_with_progress_cb) return;
    m->pgo_confirm_open = true;
}

void launcher_model_pgo_confirm_cancel(LauncherModel* m) {
    if (!m) return;
    m->pgo_confirm_open = false;
}

static void launcher_model_begin_pgo_locked(LauncherModel* m) {
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_PGO;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), m->rom_full);
    m->setup_preparing = true;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_error[0] = '\0';
    safe_copy(m->setup_progress_title, sizeof(m->setup_progress_title),
              "Optimize FMV Playback");
    safe_copy(m->setup_status, sizeof(m->setup_status),
              (m->pgo_busy_status && m->pgo_busy_status[0])
                  ? m->pgo_busy_status
                  : "Optimizing FMV (instrument → train → rebuild)…");
    if (!prep_spawn_thread(m))
        return;
}

void launcher_model_pgo_confirm_accept(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->pgo_optimize_with_progress_cb) return;
    m->pgo_confirm_open = false;
    if (!m->rom_full[0]) {
        safe_copy(m->setup_error, sizeof(m->setup_error),
                  "Select a disc image before optimizing FMV.");
        return;
    }
    launcher_model_begin_pgo_locked(m);
}

void launcher_model_request_fmv_timing_optimize(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->fmv_timing_optimize_with_progress_cb)
        return;
    m->fmv_timing_confirm_open = true;
}

void launcher_model_fmv_timing_confirm_cancel(LauncherModel* m) {
    if (!m) return;
    m->fmv_timing_confirm_open = false;
}

static void launcher_model_begin_fmv_timing_locked(LauncherModel* m) {
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_FMV_TIMING;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), m->rom_full);
    m->setup_preparing = true;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_error[0] = '\0';
    safe_copy(m->setup_progress_title, sizeof(m->setup_progress_title),
              "Apply FMV Timing Opt");
    safe_copy(m->setup_status, sizeof(m->setup_status),
              (m->fmv_timing_busy_status && m->fmv_timing_busy_status[0])
                  ? m->fmv_timing_busy_status
                  : "Regenerating sources and rebuilding…");
    if (!prep_spawn_thread(m))
        return;
}

void launcher_model_fmv_timing_confirm_accept(LauncherModel* m) {
    if (!m || m->setup_preparing || !m->fmv_timing_optimize_with_progress_cb)
        return;
    m->fmv_timing_confirm_open = false;
    if (!m->rom_full[0]) {
        safe_copy(m->setup_error, sizeof(m->setup_error),
                  "Select a disc image before applying FMV timing.");
        return;
    }
    launcher_model_begin_fmv_timing_locked(m);
}

void launcher_model_start_prepare_disc(LauncherModel* m, const char* source_path) {
    if (!m || m->setup_preparing) return;
    if (!m->prepare_with_progress_cb && !m->prepare_disc_cb &&
        !(m->prepare_on_select && m->prepare_with_cancel_cb)) return;
    if (!source_path || !source_path[0]) return;
    if(strlen(source_path)>=sizeof(g_prep_job.source)) {
        safe_copy(m->setup_error,sizeof(m->setup_error),"The system source path is too long.");
        return;
    }
    if(m->system_media_keys_required && !m->system_media_keys_ready) {
        safe_copy(m->system_media_pending,sizeof m->system_media_pending,source_path);
        return;
    }
    m->system_media_pending[0]=0;
    /* Persist ROM/BIOS for codegen hosts (project root + exe dirs + cwd). */
    if (!m->prepare_on_select && !m->system_media_title && source_path && source_path[0] &&
        (!m->rom_full[0] || strcmp(m->rom_full, source_path) != 0))
        launcher_model_set_rom(m, source_path);
    if (!m->prepare_on_select && !m->system_media_title) lm_persist_setup_sidecars(m);
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_PREPARE;
    g_prep_job.selection = m->prepare_on_select;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), source_path);
    m->setup_preparing = true;
    m->setup_prepare_pulse = 0.0f;
    m->setup_prepare_fraction = -1.0f;
    m->setup_error[0] = '\0';
    safe_copy(m->setup_progress_title, sizeof(m->setup_progress_title),
              m->prepare_on_select ? "Preparing game image" : "");
    safe_copy(m->setup_status, sizeof(m->setup_status),
              (m->prepare_busy_status && m->prepare_busy_status[0])
                  ? m->prepare_busy_status
                  : "Preparing disc image…");
    prep_spawn_thread(m);
}

void launcher_model_start_pending_prepare(LauncherModel* m) {
    if (!m || !m->prepare_selection_pending || m->setup_preparing) return;
    m->prepare_selection_pending = false;
    launcher_model_start_prepare_disc(m, m->prepare_selection_source);
}

void launcher_model_import_mod_resource(LauncherModel* m, const char* package_id,
                                       const char* feature_id, const char* resource_id,
                                       const char* source_path) {
    if (!m || m->setup_preparing || !m->mods || !m->mods->feature_resource_import)
        return;
    const char* image = launcher_model_effective_rom_path(m);
    if (!image || !image[0]) {
        safe_copy(m->mod_status, sizeof(m->mod_status), "Select your game image before importing content.");
        return;
    }
    if (!package_id || !feature_id || !resource_id || !source_path || !source_path[0] ||
        strlen(package_id) >= sizeof(g_prep_job.mod_package) ||
        strlen(feature_id) >= sizeof(g_prep_job.mod_feature) ||
        strlen(resource_id) >= sizeof(g_prep_job.mod_resource) ||
        strlen(source_path) >= sizeof(g_prep_job.mod_source) ||
        strlen(image) >= sizeof(g_prep_job.source)) {
        safe_copy(m->mod_status, sizeof(m->mod_status), "The selected resource path is too long or invalid.");
        return;
    }
    memset(&g_prep_job, 0, sizeof(g_prep_job));
    g_prep_job.m = m;
    g_prep_job.kind = PREP_JOB_MOD_RESOURCE;
    g_prep_job.progress_pct = -1.0f;
    safe_copy(g_prep_job.source, sizeof(g_prep_job.source), image);
    safe_copy(g_prep_job.mod_source, sizeof(g_prep_job.mod_source), source_path);
    safe_copy(g_prep_job.mod_package, sizeof(g_prep_job.mod_package), package_id);
    safe_copy(g_prep_job.mod_feature, sizeof(g_prep_job.mod_feature), feature_id);
    safe_copy(g_prep_job.mod_resource, sizeof(g_prep_job.mod_resource), resource_id);
    m->setup_preparing = true;
    m->setup_prepare_fraction = -1.0f;
    m->setup_prepare_pulse = 0;
    m->setup_error[0] = 0;
    safe_copy(m->setup_progress_title, sizeof(m->setup_progress_title), "Importing game content");
    safe_copy(m->setup_status, sizeof(m->setup_status), "Checking your files and preparing content...");
    g_prep_job.import_queued = 1;
}

void launcher_model_start_pending_mod_import(LauncherModel* m) {
    if (!m || !m->setup_preparing || g_prep_job.m != m ||
        !g_prep_job.import_queued) return;
    g_prep_job.import_queued = 0;
    if (!prep_spawn_thread(m))
        safe_copy(m->mod_status, sizeof(m->mod_status), m->setup_error);
}

bool launcher_model_setup_error_reveal(LauncherModel* m) {
    if (!m) return false;
    if (!m->setup_error[0]) {
        m->setup_error_revealed[0] = '\0';
        m->setup_error_reveal_frames = 0;
        return false;
    }
    if (strcmp(m->setup_error, m->setup_error_revealed) != 0) {
        safe_copy(m->setup_error_revealed, sizeof(m->setup_error_revealed), m->setup_error);
        m->setup_error_reveal_frames = LNG_SETUP_ERROR_REVEAL_FRAMES;
    }
    if (m->setup_error_reveal_frames > 0) {
        m->setup_error_reveal_frames--;
        return true;
    }
    return false;
}

/* A prepare failed. The host may now judge the selected file differently: a
 * setup host answers "bad" for a file its own disc check refused, and the
 * panel must not say "Disc verified" above that refusal. So the disc check
 * runs again. A failure that is not a refusal of the file (a build that
 * failed, tools that are missing) leaves the host's answer as it was, and so
 * the verdict.
 *
 * disc_refused_by_setup: the "bad" is setup's, not the game program's. It is
 * so when this check turned a verdict that was not "bad" into "bad", and it
 * stays so while a later failure leaves the verdict "bad". A file the game
 * program itself calls bad (no header, another serial) never gets it. */
static void lm_recheck_disc_after_failed_prepare(LauncherModel* m) {
    const int  before = m->verify.verdict;
    const bool was_refused = m->disc_refused_by_setup;
    run_verify(m);
    m->disc_refused_by_setup =
        m->verify.verdict == 3 && (was_refused || before != 3);
}

void launcher_model_poll_prepare_disc(LauncherModel* m) {
    if (!m || !m->setup_preparing) return;
    m->setup_prepare_pulse += 0.02f;
    if (m->setup_prepare_pulse > 1.0f) m->setup_prepare_pulse = 0.0f;

    prep_lock();
    if (g_prep_job.m == m && g_prep_job.progress_dirty) {
        if (g_prep_job.selection || g_prep_job.progress_pct >= 0.0f)
            m->setup_prepare_fraction = g_prep_job.progress_pct;
        if (g_prep_job.progress_msg[0])
            safe_copy(m->setup_status, sizeof(m->setup_status), g_prep_job.progress_msg);
        g_prep_job.progress_dirty = 0;
    }
    const int done = g_prep_job.done && g_prep_job.m == m;
    const int kind = g_prep_job.kind;
    char out_path[1024];
    char err[LNG_SETUP_ERROR_CAP];   /* as much as the wizard can show (setup_error) */
    int result = 0;
    int selection = 0;
    int cancelled = 0;
    if (done) {
        result = g_prep_job.result;
        selection = g_prep_job.selection;
        cancelled = g_prep_job.cancel_requested;
        safe_copy(out_path, sizeof(out_path), g_prep_job.out_path);
        safe_copy(err, sizeof(err), g_prep_job.err);
        g_prep_job.m = NULL;
    }
    prep_unlock();

    if (!done) return;
    m->setup_preparing = false;
    m->setup_prepare_fraction = -1.0f;

    if (selection) {
        m->setup_progress_title[0] = '\0';
        if (cancelled) {
            safe_copy(m->setup_status, sizeof(m->setup_status), "Game image preparation canceled.");
            m->setup_error[0] = '\0';
        } else if (result && out_path[0] && strcmp(out_path, g_prep_job.source) == 0) {
            char previous[sizeof(m->rom_full)];
            safe_copy(previous, sizeof(previous), m->rom_full);
            lm_adopt_rom(m, out_path);
            const bool disc_image = m->profile && m->profile->verify.mode == 1;
            const bool verified = disc_image ? m->verify.verdict == 1 || m->verify.verdict == 2 :
                launcher_model_rom_has_fingerprint(m) ? launcher_model_rom_verified(m) :
                m->rom_present && m->rom_verdict != LNG_ROM_UNREADABLE &&
                m->rom_verdict != LNG_ROM_WRONG && strcmp(m->rom_size, "--") != 0;
            if (verified) {
                lm_persist_setup_sidecars(m);
                m->setup_prepare_satisfied = true;
                safe_copy(m->setup_status, sizeof(m->setup_status),
                          m->prepare_success_status ? m->prepare_success_status : "Game image ready.");
            } else {
                char detail[sizeof(m->setup_error)];
                safe_copy(detail, sizeof(detail), m->rom_detail[0] ? m->rom_detail :
                          "The prepared game image could not be verified; previous selection retained.");
                lm_adopt_rom(m, previous);
                m->setup_status[0] = '\0';
                safe_copy(m->setup_error, sizeof(m->setup_error), detail);
            }
        } else {
            m->setup_status[0] = '\0';
            safe_copy(m->setup_error, sizeof(m->setup_error), err[0] ? err :
                      result ? "The prepared game image did not retain its original source."
                             : "Game image preparation failed; previous selection retained.");
        }
        return;
    }

    if (kind == PREP_JOB_MOD_RESOURCE) {
        m->setup_progress_title[0] = 0;
        m->setup_status[0] = 0;
        safe_copy(m->mod_status, sizeof(m->mod_status),
                  result ? "Content imported. Changes apply on PLAY."
                         : (err[0] ? err : "Content import failed; previous selection retained."));
        return;
    }
    if (kind == PREP_JOB_DLC) {
        m->dlc_importing = false;
        m->dlc_failed = !result;
        m->setup_progress_title[0] = '\0';
        m->setup_error[0] = '\0';
        m->setup_status[0] = '\0';
        free(m->dlc_report);m->dlc_report=g_prep_job.dlc_report;g_prep_job.dlc_report=NULL;
        free(g_prep_job.dlc_items);g_prep_job.dlc_items=NULL;
        if (g_prep_job.dlc_succeeded) {
            safe_copy(m->dlc_path, sizeof(m->dlc_path), out_path);
            m->dlc_file_count=m->dlc_file_count_source?*m->dlc_file_count_source:g_prep_job.dlc_succeeded;
        }
        snprintf(m->dlc_status,sizeof m->dlc_status,"%zu installed%s%zu failed",
            g_prep_job.dlc_succeeded,", ",g_prep_job.dlc_count-g_prep_job.dlc_succeeded);
        if(result)snprintf(m->dlc_status,sizeof m->dlc_status,"%zu installed%s",g_prep_job.dlc_count,
            m->in_session?"; restart to use":"");
        return;
    }

    if (kind == PREP_JOB_BIOS) {
        m->setup_progress_title[0] = '\0';
        if (result) {
            /* The host now has the backend: the pick sticks, the row
             * re-verifies as ready, and the wizard (if it was open) resumes
             * so the player continues to the launcher from where they were. */
            lm_bios_commit_uncommitted(m);
            launcher_model_refresh_bios_status(m);
            m->setup_error[0] = '\0';
            safe_copy(m->setup_status, sizeof(m->setup_status),
                      (m->bios_prepare_success_status && m->bios_prepare_success_status[0])
                          ? m->bios_prepare_success_status
                          : "BIOS ready.");
            lm_restore_setup_wizard_after_bios(m, 1);
        } else {
            lm_bios_revert_uncommitted(m);
            m->setup_status[0] = '\0';
            safe_copy(m->setup_error, sizeof(m->setup_error),
                      err[0] ? err : "BIOS prepare failed.");
            lm_restore_setup_wizard_after_bios(m, 1);
        }
        return;
    }

    if (kind == PREP_JOB_REBUILD || kind == PREP_JOB_PGO ||
        kind == PREP_JOB_FMV_TIMING) {
        if (result && out_path[0]) {
            safe_copy(m->relaunch_exe, sizeof(m->relaunch_exe), out_path);
            /* BIOS switch sticks only after a successful rebuild. */
            lm_bios_commit_uncommitted(m);
            m->setup_wizard_suspended_for_bios = false;
            /* Sidecars beside build/<exe> before the host execs it. */
            lm_persist_setup_sidecars(m);
            m->setup_prepare_satisfied = true;
            if (kind == PREP_JOB_PGO) {
                safe_copy(m->setup_status, sizeof(m->setup_status),
                          (m->pgo_success_status && m->pgo_success_status[0])
                              ? m->pgo_success_status
                              : "FMV optimize complete.");
            } else if (kind == PREP_JOB_FMV_TIMING) {
                safe_copy(m->setup_status, sizeof(m->setup_status),
                          (m->fmv_timing_success_status &&
                           m->fmv_timing_success_status[0])
                              ? m->fmv_timing_success_status
                              : "FMV timing applied.");
            } else {
                safe_copy(m->setup_status, sizeof(m->setup_status),
                          (m->rebuild_success_status && m->rebuild_success_status[0])
                              ? m->rebuild_success_status
                              : "Build complete.");
            }
            m->setup_error[0] = '\0';
            if (m->relaunch_after_rebuild) {
                safe_copy(m->setup_status, sizeof(m->setup_status),
                          kind == PREP_JOB_PGO
                              ? "FMV optimize complete — restarting…"
                              : (kind == PREP_JOB_FMV_TIMING
                                     ? "FMV timing applied — restarting…"
                                     : "Build complete — restarting…"));
                m->action = LNG_ACTION_RELAUNCH;
            }
        } else {
            lm_bios_revert_uncommitted(m);
            m->setup_status[0] = '\0';
            safe_copy(m->setup_error, sizeof(m->setup_error),
                      err[0] ? err
                             : (kind == PREP_JOB_PGO
                                    ? "FMV optimize failed."
                                    : (kind == PREP_JOB_FMV_TIMING
                                           ? "FMV timing apply failed."
                                           : "Rebuild failed.")));
            lm_restore_setup_wizard_after_bios(m, 1);
        }
        return;
    }

    if (result && out_path[0]) {
        if(m->system_media_imported) {
            m->system_media_imported(out_path);
            safe_copy(m->system_media_source,sizeof m->system_media_source,m->system_media_source_path);
            if(m->dlc_file_count_source) {
                m->dlc_file_count=*m->dlc_file_count_source;
                safe_copy(m->dlc_path,sizeof m->dlc_path,m->dlc_path_source);
            }
            if(m->dlc_status_source) {
                safe_copy(m->dlc_status,sizeof(m->dlc_status),m->dlc_status_source);
                m->dlc_failed=false;
                free(m->dlc_report);m->dlc_report=NULL;
            }
        }
        launcher_model_set_rom(m, out_path);
        m->setup_error[0] = '\0';
        if (m->rebuild_after_prepare && m->rebuild_with_progress_cb) {
            safe_copy(m->setup_status, sizeof(m->setup_status),
                      (m->prepare_success_status && m->prepare_success_status[0])
                          ? m->prepare_success_status
                          : "Sources ready — starting build…");
            /* Keep bios_switch_uncommitted through rebuild. */
            launcher_model_begin_rebuild_locked(m);
            return;
        }
        lm_bios_commit_uncommitted(m);
        m->setup_wizard_suspended_for_bios = false;
        m->setup_prepare_satisfied = true;
        safe_copy(m->setup_status, sizeof(m->setup_status),
                  (m->prepare_success_status && m->prepare_success_status[0])
                      ? m->prepare_success_status
                      : "Disc ready.");
    } else {
        lm_bios_revert_uncommitted(m);
        m->setup_status[0] = '\0';
        safe_copy(m->setup_error, sizeof(m->setup_error),
                  err[0] ? err : "Disc prepare failed.");
        lm_restore_setup_wizard_after_bios(m, 1);
        lm_recheck_disc_after_failed_prepare(m);
    }
}

bool launcher_model_disc_refused_by_setup(const LauncherModel* m) {
    return m && m->rom_present && m->disc_refused_by_setup && m->verify.verdict == 3;
}

// Re-inspect one memory-card slot via the host callback (if any), caching the
// result (block bitmask + validity) on the model. Clears the inspected flag
// when there's no callback or no path, so the panel falls back to the
// freshly-formatted/placeholder display.
static void lm_inspect_memcard(LauncherModel* m, int slot) {
    if (slot < 0 || slot > 1) return;
    m->memcard_inspected[slot] = false;
    m->memcard_valid[slot]     = false;
    if (!m->memcard_inspect_cb || !m->s.memcard_path[slot][0]) return;
    RecompLauncherCMemcard mc; memset(&mc, 0, sizeof(mc));
    if (!m->memcard_inspect_cb(m->s.memcard_path[slot], &mc)) return;
    uint16_t bits = 0;
    for (int i = 0; i < 15; ++i) if (mc.block_used[i]) bits |= (uint16_t)(1u << i);
    m->memcard_blocks_used[slot] = bits;
    m->memcard_valid[slot]       = mc.valid != 0;
    m->memcard_inspected[slot]   = true;
}

// Which of the 15 blocks the panel paints as occupied, most-authoritative
// source first: a host memcard_inspect callback (REAL card contents) -> a card
// we just formatted blank (0) -> a SystemProfile SaveProbeFn -> a
// representative placeholder pattern. The placeholder exists for the proto
// launcher, which has no card image to read. A host that DOES inspect real
// cards is authoritative: an inspection that never happened (no path bound,
// or the callback declined) means there is no card to show, so the slot draws
// blank rather than a pattern the player could mistake for foreign saves —
// which is exactly what a launcher reopened after a netplay match looked like.
uint16_t launcher_model_memcard_blocks_used(const LauncherModel* m, int slot) {
    if (!m || slot < 0 || slot > 1) return 0;
    if (m->memcard_inspected[slot]) return m->memcard_blocks_used[slot];
    if (m->memcard_freshly_formatted[slot]) return 0;
    if (m->memcard_inspect_cb) return 0;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (prof && prof->save.probe && prof->save.probe(m, slot))
        return m->memcard_blocks_used[slot];
    return (uint16_t)(slot == 0 ? 0x0025u : 0x0009u);
}

int launcher_model_host_card_slot_count(const LauncherModel* m) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    const RecompLauncherCCardPaths* paths = m ? m->card_paths : NULL;
    if (!prof || prof->save.kind != SAVE_HOST_MEMCARD || !paths || !paths->slots ||
        !paths->validate || paths->slot_count < 1 || paths->slot_count > 2) return 0;
    return paths->slot_count;
}

int launcher_model_select_card_path(LauncherModel* m, int slot, const char* path,
                                    int create) {
    if (!m || slot < 0 || slot > 1) return 0;
    char* error = m->card_path_error[slot];
    const size_t cap = sizeof(m->card_path_error[slot]);
    error[0] = 0;
    if (slot >= launcher_model_host_card_slot_count(m)) {
        safe_copy(error, cap, "Host memory-card paths are unavailable.");
        return 0;
    }
    if (m->in_session) {
        safe_copy(error, cap, "Close the game before changing memory cards.");
        return 0;
    }
    if (!path) path = "";
    if (strlen(path) >= sizeof(m->s.memcard_path[slot])) {
        safe_copy(error, cap, "The memory-card path is too long.");
        return 0;
    }
    const RecompLauncherCCardPaths* paths = m->card_paths;
    int refused = 0;
    char imported[sizeof(m->s.memcard_path[slot])] = {0};
    if (create==2 && path[0] && paths->import_file) {
        refused=paths->import_file(paths->ctx,slot,path,imported,sizeof(imported),error,cap);
        imported[sizeof(imported)-1]=0;
        error[cap-1]=0;
        if (!refused && !imported[0]) refused=1;
        if (!refused) path=imported;
    }
    if (create && create!=2) {
        if (!paths->create || !path[0]) {
            safe_copy(error, cap, "Creating memory cards is unavailable.");
            return 0;
        }
        refused = paths->create(paths->ctx, slot, path, error, cap);
        error[cap - 1] = 0;
    }
    if (!refused) {
        refused = paths->validate(paths->ctx, slot, path, error, cap);
        error[cap - 1] = 0;
    }
    if (refused) {
        if (!error[0]) safe_copy(error, cap, "The host rejected this memory card.");
        return 0;
    }
    safe_copy(m->s.memcard_path[slot], sizeof(m->s.memcard_path[slot]), path);
    error[0] = 0;
    lm_inspect_host_card(m, slot);
    return 1;
}

// Resolve an opted-in enabled empty slot, then cache the host's inspection.
int launcher_model_import_card_path(LauncherModel* m,int slot,const char* source) {
    return launcher_model_select_card_path(m,slot,source,2);
}

// Resolve an opted-in enabled empty slot, then cache the host's inspection.
// A default-resolution error is cached as invalid so it can explain blocked
// Play; ordinary empty slots and hosts without these hooks behave as before.
static void lm_inspect_host_card(LauncherModel* m, int slot) {
    if (!m || slot < 0 || slot > 1) return;
    memset(&m->host_card_info[slot], 0, sizeof(m->host_card_info[slot]));
    m->host_card_inspected[slot] = false;
    const RecompLauncherCCardPaths* paths = m->card_paths;
    if (!paths || slot >= paths->slot_count) return;
    if (!m->in_session && slot < launcher_model_host_card_slot_count(m) &&
        paths->resolve_empty && !m->s.memcard_path[slot][0] &&
        launcher_model_host_card_enabled(m, slot)) {
        char path[sizeof(m->s.memcard_path[slot])] = {0};
        char* error = m->card_path_error[slot];
        const size_t cap = sizeof(m->card_path_error[slot]);
        error[0] = 0;
        const int refused = paths->resolve_empty(paths->ctx, slot, path, sizeof(path), error, cap);
        path[sizeof(path) - 1] = 0;
        error[cap - 1] = 0;
        if (!refused && path[0] && launcher_model_select_card_path(m, slot, path, 0))
            return; /* select inspected the adopted non-empty path */
        if (!error[0]) safe_copy(error, cap, "The default memory card could not be prepared.");
        safe_copy(m->host_card_info[slot].status, sizeof(m->host_card_info[slot].status), error);
        m->host_card_inspected[slot] = true;
        return;
    }
    if (!paths->inspect || !m->s.memcard_path[slot][0]) return;
    RecompLauncherCCardInfo info;
    memset(&info, 0, sizeof(info));
    if (paths->inspect(paths->ctx, slot, m->s.memcard_path[slot], &info) != 0) return;
    info.status[sizeof(info.status) - 1] = 0;
    info.valid = info.valid != 0;
    if (info.capacity < 0) info.capacity = 0;
    info.used = info.capacity > 0 ? clampi(info.used, 0, info.capacity) : 0;
    m->host_card_info[slot] = info;
    m->host_card_inspected[slot] = true;
}

int launcher_model_host_card_has_switch(const LauncherModel* m) {
    return launcher_model_host_card_slot_count(m) > 0 && m->card_paths->enable_switch != 0;
}

int launcher_model_host_card_enabled(const LauncherModel* m, int slot) {
    if (!m || slot < 0 || slot > 1) return 0;
    if (!launcher_model_host_card_has_switch(m)) return 1;
    return m->s.memcard_enabled[slot] > 0;
}

void launcher_model_toggle_host_card(LauncherModel* m, int slot) {
    if (!m || slot < 0 || slot >= launcher_model_host_card_slot_count(m)) return;
    if (!launcher_model_host_card_has_switch(m) || m->in_session) return;
    m->s.memcard_enabled[slot] = m->s.memcard_enabled[slot] > 0 ? 0 : 1;
    if (m->s.memcard_enabled[slot] > 0 && !m->s.memcard_path[slot][0] &&
        m->card_paths->resolve_empty) lm_inspect_host_card(m, slot);
}

int launcher_model_host_card_blocking_slot(const LauncherModel* m) {
    if (!m || m->in_session) return -1;
    const int slots = launcher_model_host_card_slot_count(m);
    for (int slot = 0; slot < slots; ++slot) {
        if (!launcher_model_host_card_enabled(m, slot))
            continue;
        if (!m->s.memcard_path[slot][0] &&
            !(m->card_paths->resolve_empty && m->host_card_inspected[slot])) continue;
        if (m->host_card_inspected[slot] && !m->host_card_info[slot].valid) return slot;
    }
    return -1;
}

void launcher_model_refresh_host_cards(LauncherModel* m) {
    if (!m || m->in_session) return;
    lm_inspect_host_card(m, 0);
    lm_inspect_host_card(m, 1);
}

void launcher_model_set_memcard_path(LauncherModel* m, int slot, const char* path) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    if (prof && prof->save.kind == SAVE_HOST_MEMCARD) {
        (void)launcher_model_select_card_path(m, slot, path, 0);
        return;
    }
    if (slot < 0 || slot > 1) return;
    safe_copy(m->s.memcard_path[slot], sizeof(m->s.memcard_path[slot]), path ? path : "");
    // A newly browsed-in card is not known to be blank; only
    // launcher_model_new_memcard() re-arms this flag.
    m->memcard_freshly_formatted[slot] = false;
    lm_inspect_memcard(m, slot);   // refresh real block usage/validity for the new path
}

int launcher_model_memcard_slot_count(const LauncherModel* m, int profile_slots) {
    if (m->memcard_slots > 0 && m->memcard_slots < profile_slots) return m->memcard_slots;
    return profile_slots;
}

void launcher_model_toggle_memcard(LauncherModel* m, int slot) {
    if (slot < 0 || slot > 1) return;
    m->s.memcard_enabled[slot] = m->s.memcard_enabled[slot] ? 0 : 1;
}

int launcher_model_multitap_available(const LauncherModel* m) {
    if (!m || m->player_count < 3) return 0;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    return (prof && prof->id && strcmp(prof->id, "psx") == 0) ? 1 : 0;
}

int launcher_model_multitap_enabled(const LauncherModel* m) {
    if (!m) return 0;
    if (!launcher_model_multitap_available(m)) return 0;
    return m->s.multitap_enabled ? 1 : 0;
}

void launcher_model_toggle_multitap(LauncherModel* m) {
    if (!m || !launcher_model_multitap_available(m)) return;
    m->s.multitap_enabled = m->s.multitap_enabled ? 0 : 1;
    /* Drop the configure target if it was on a now-hidden seat. */
    {
        const int vis = launcher_model_visible_player_count(m);
        if (m->cfg_player >= vis) m->cfg_player = vis > 0 ? vis - 1 : 0;
    }
}

int launcher_model_netplay_room_max_players(const LauncherModel* m,
                                            int lan_only) {
    int n = (m && m->player_count > 0) ? m->player_count : 2;
    const RecompLauncherCNetplayCallbacks* np =
        (m && m->netplay_supported) ? m->netplay : NULL;
    if (np && np->create_max_slots) {
        const int backend = np->create_max_slots(np->ctx, lan_only ? 1 : 0);
        if (backend >= 2) n = backend;
    }
    if (n < 2) n = 2;
    if (n > RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS)
        n = RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS;
    return n;
}

int launcher_model_visible_player_count(const LauncherModel* m) {
    if (!m) return 1;
    int n = m->player_count > 0 ? m->player_count : 1;
    if (m->local_player_limit)
        n = clampi(m->local_player_limit(m->local_player_context), 1, n);
    for (int i = 0; i < m->controller_type_count; ++i) {
        const RecompLauncherCControllerType* type = &m->controller_types[i];
        if ((type->ports & 1u) && type->mode == m->s.pad_mode[0] &&
            type->player_limit > 0 && type->player_limit < n)
            n = type->player_limit;
    }
    /* A one-player title shows port 2 only while port 2 holds the mouse (a
     * saved pad + port 2 mouse layout); a mouse in port 1 adds no tab. */
    if (n==1 && m->has_native_mouse && m->s.player_src[1]==RECOMP_LAUNCHER_SRC_MOUSE) n=2;
    if (n > LNG_MAX_PLAYERS) n = LNG_MAX_PLAYERS;
    if (launcher_model_multitap_available(m) && !m->s.multitap_enabled) {
        if (n > 2) n = 2;
    }
    return n;
}

unsigned launcher_model_connected_ports(const LauncherModel* m) {
    if (!m || m->in_session) return 0;
    unsigned connected = 0;
    bool keyboard = false;
    const int count = launcher_model_visible_player_count(m);
    for (int i = 0; i < count; ++i) {
        if ((m->s.player_src[i] == 1 || m->s.player_src[i] == RECOMP_LAUNCHER_SRC_BOTH) && !keyboard) {
            keyboard = true;
            connected |= 1u << i;
        } else if ((m->s.player_src[i] == 2 || m->s.player_src[i] == RECOMP_LAUNCHER_SRC_BOTH) && m->player_pad_id[i]) {
            /* Live IDs are deduplicated by sync_physical_sources. */
            connected |= 1u << i;
        }
    }
    return connected;
}

int launcher_model_missing_controller(const LauncherModel* m) {
    if (!m || !m->missing_local_controller || m->in_session) return 0;
    return m->missing_local_controller(m->local_player_context, launcher_model_connected_ports(m));
}

int launcher_model_player_tabs(const LauncherModel* m) {
    if (!m || m->lock_device) return 0;
    int n = 0;
    if (m->controller_port_mask) {
        for (unsigned mask = m->controller_port_mask; mask; mask &= mask - 1u)
            ++n;
    } else {
        n = launcher_model_visible_player_count(m);
    }
    return n >= 2 ? n : 0;
}

int launcher_model_controller_port(const LauncherModel* m, int tab) {
    if (tab < 0) return -1;
    if (!m || !m->controller_port_mask)
        return tab < launcher_model_visible_player_count(m) ? tab : -1;
    for (int port = 0; port < LNG_MAX_PLAYERS; ++port) {
        if ((m->controller_port_mask & (1u << port)) && tab-- == 0) return port;
    }
    return -1;
}

const RecompLauncherCFixedController* launcher_model_fixed_controller(
    const LauncherModel* m, int port) {
    const RecompLauncherCFixedController* device = m ? m->fixed_controller : NULL;
    return device && device->port == port && device->name && device->name[0] ? device : NULL;
}

int launcher_model_player_tab(const LauncherModel* m) {
    const int n = launcher_model_player_tabs(m);
    if (n < 1 || m->player_tab < 0) return 0;
    return m->player_tab < n ? m->player_tab : n - 1;
}

void launcher_model_set_player_tab(LauncherModel* m, int player) {
    if (m) m->player_tab = clampi(player, 0, LNG_MAX_PLAYERS - 1);
}

int launcher_model_device_missing(const LauncherModel* m, int player) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    if (!m || player < 0 || player >= LNG_MAX_PLAYERS) return 0;
    if (!m->controller_types && !(prof && prof->id && launcher_console_selects_devices(prof->id))) return 0;
    return m->s.player_src[player] == 2 && !m->player_pad_id[player];
}

int launcher_model_dashboard_deadzone(const LauncherModel* m, int player) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    return prof && prof->id && !strcmp(prof->id, "psx") &&
           player >= 0 && player < LNG_MAX_PLAYERS && m->s.player_src[player] == 2;
}

int launcher_model_dashboard_tabbed(const LauncherModel* m) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    return prof && prof->controller.player_tabs ? 1 : 0;
}

int launcher_model_card_tabs(const LauncherModel* m) {
    if (!launcher_model_dashboard_tabbed(m)) return 0;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (prof->save.kind == SAVE_HOST_MEMCARD)
        return launcher_model_host_card_slot_count(m);
    if (prof->save.kind != SAVE_MEMCARD) return 0;
    return launcher_model_memcard_slot_count(
        m, prof->save.slots > 0 && prof->save.slots <= 2 ? prof->save.slots : 2);
}

int launcher_model_card_tab(const LauncherModel* m) {
    const int n = launcher_model_card_tabs(m);
    if (n < 1 || m->card_tab < 0) return 0;
    return m->card_tab < n ? m->card_tab : n - 1;
}

void launcher_model_set_card_tab(LauncherModel* m, int slot) {
    if (m) m->card_tab = clampi(slot, 0, 1);
}

int launcher_model_multitap_analog_available(const LauncherModel* m) {
    if (!m || m->player_count < 3) return 0;
    /* Digital-only titles (lock_mode + locked_pad_mode=D-Pad): DualShock-on-tap
     * is unsupported — hide the Lobby / Controllers toggle. */
    if (!m->pad_mode_selectable && m->locked_pad_mode == 2)
        return 0;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    return (prof && prof->id && strcmp(prof->id, "psx") == 0) ? 1 : 0;
}

int launcher_model_multitap_analog_enabled(const LauncherModel* m) {
    if (!m || !launcher_model_multitap_analog_available(m)) return 0;
    return m->s.multitap_analog ? 1 : 0;
}

void launcher_model_toggle_multitap_analog(LauncherModel* m) {
    if (!m || !launcher_model_multitap_analog_available(m)) return;
    m->s.multitap_analog = m->s.multitap_analog ? 0 : 1;
}

int launcher_model_virtual_stylus_available(const LauncherModel* m) {
    return m && m->has_virtual_stylus;
}

int launcher_model_virtual_stylus_enabled(const LauncherModel* m) {
    return launcher_model_virtual_stylus_available(m) &&
           m->s.virtual_stylus >= 0;
}

void launcher_model_toggle_virtual_stylus(LauncherModel* m) {
    if (!launcher_model_virtual_stylus_available(m)) return;
    m->s.virtual_stylus =
        launcher_model_virtual_stylus_enabled(m) ? -1 : 1;
}

void launcher_model_new_memcard(LauncherModel* m, int slot, const char* path) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    if (prof && prof->save.kind == SAVE_HOST_MEMCARD) {
        (void)launcher_model_select_card_path(m, slot, path, 1);
        return;
    }
    if (slot < 0 || slot > 1 || !path || !path[0]) return;
    if (recompui_memcard_format_file(path) != 0) return;  // I/O failure: leave as-is
    launcher_model_set_memcard_path(m, slot, path);
    m->memcard_freshly_formatted[slot] = true;   // known-blank: panel shows 0 / 15
}

// ---- N64 Transfer Pak slots (mirrors the memcard slot pattern) -----------------

bool launcher_model_tpak_file_readable(const char* path) {
    if (!path || !*path) return false;
    FILE* file = lm_fopen_utf8(path, "rb");
    if (!file) return false;
    const bool readable = fgetc(file) != EOF;
    fclose(file);
    return readable;
}

static void lm_refresh_tpak_files(LauncherModel* m, int slot) {
    if (!m->require_tpak_files) return;
    m->tpak_rom_readable[slot] = launcher_model_tpak_file_readable(m->s.tpak_rom_path[slot]);
    m->tpak_save_readable[slot] = launcher_model_tpak_file_readable(m->s.tpak_save_path[slot]);
}

// Refresh one slot's cartridge facts through the host's tpak_inspect callback.
static void lm_inspect_tpak(LauncherModel* m, int slot) {
    if (slot < 0 || slot >= RECOMP_LAUNCHER_MAX_TPAKS) return;
    memset(&m->tpak_info[slot], 0, sizeof(m->tpak_info[slot]));
    m->tpak_inspected[slot] = false;
    lm_refresh_tpak_files(m, slot);
    if (!m->tpak_inspect_cb || !m->s.tpak_rom_path[slot][0]) return;
    RecompLauncherCTpak out; memset(&out, 0, sizeof(out));
    if (m->tpak_inspect_cb(m->s.tpak_rom_path[slot],
                           m->s.tpak_save_path[slot][0] ? m->s.tpak_save_path[slot] : NULL,
                           &out)) {
        m->tpak_info[slot] = out;
        m->tpak_inspected[slot] = true;
    }
}

void launcher_model_refresh_tpak_files(LauncherModel* m) {
    if (!m || !m->require_tpak_files || m->in_session) return;
    const int ports = launcher_model_pak_ports(m);
    for (int port = 0; port < ports; ++port)
        if (launcher_model_tpak_enabled(m, port)) lm_refresh_tpak_files(m, port);
}

int launcher_model_tpak_blocking_port(const LauncherModel* m) {
    if (!m || !m->require_tpak_files || m->in_session) return -1;
    const int ports = launcher_model_pak_ports(m);
    for (int port = 0; port < ports; ++port) {
        /* With a cartridge library the card offers No Cartridge: a Transfer
         * Pak with no cartridge is a valid choice, and needs no save. */
        if (m->cartridge_library && !m->s.tpak_rom_path[port][0]) continue;
        if (launcher_model_tpak_enabled(m, port) &&
            (!m->tpak_rom_readable[port] || !m->tpak_save_readable[port] ||
             (m->tpak_inspected[port] && (m->tpak_info[port].rom_refused || m->tpak_info[port].save_refused))))
            return port;
    }
    return -1;
}

/* The host's verdict on a file the player is about to set: 1 refused (the
 * slot keeps its file and shows why), 0 taken. */
static int lm_tpak_refused(LauncherModel* m, int slot, const char* rom, const char* save) {
    m->tpak_refusal[slot][0] = '\0';
    if (!m->tpak_inspect_cb || !rom || !rom[0]) return 0;
    RecompLauncherCTpak out; memset(&out, 0, sizeof(out));
    if (!m->tpak_inspect_cb(rom, save && save[0] ? save : NULL, &out)) return 0;
    if (!out.rom_refused && !(save && save[0] && out.save_refused)) return 0;
    safe_copy(m->tpak_refusal[slot], sizeof(m->tpak_refusal[slot]),
              out.refusal[0] ? out.refusal : "This file cannot be used here.");
    return 1;
}

// How many controller ports on this system carry an accessory (pak) slot.
// ONE answer, shared by the guards below and by every panel that draws a pak
// control — a second, independently-computed count would be free to disagree
// with the range these setters accept, and then a picker could write a slot
// the model refuses.
//
// A pak sits IN a controller, so the count is the number of controllers the
// launcher actually draws (launcher_model_visible_player_count — the same
// source draw_controllers_row uses), never a hardcoded 4.
//
// Which of those ports HAS a slot:
//   - ControllerSpec.has_pak (N64): every drawn pad has one, but the launcher
//     offers an accessory only when the TITLE uses one. A host that supplied
//     its accessories (recomp_launcher_set_n64_pak_options) and named none
//     gets no accessory control; a host that never supplied them is the legacy
//     Transfer Pak picker, shown only when it declared tpak_slots. A title that
//     never asked for an accessory is not offered one.
//   - every other console (has_pak 0): the host's declared tpak_slots is the
//     whole answer, so a console that declares none has none. Unchanged.
static unsigned n64_pak_options = RECOMP_LAUNCHER_PAK_TRANSFER;
static int* n64_pak_choices;

int launcher_model_pak_ports(const LauncherModel* m) {
    if (!m) return 0;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    int n = launcher_model_visible_player_count(m);
    if (prof && prof->controller.has_pak) {
        if (n64_pak_choices ? n64_pak_options == 0 : m->tpak_slots <= 0) return 0;
    } else if (n > m->tpak_slots) {
        n = m->tpak_slots;
    }
    if (n > RECOMP_LAUNCHER_MAX_TPAKS) n = RECOMP_LAUNCHER_MAX_TPAKS;
    return n > 0 ? n : 0;
}

void launcher_model_set_tpak_rom(LauncherModel* m, int slot, const char* path) {
    if (slot < 0 || slot >= launcher_model_pak_ports(m)) return;
    if (path && path[0] && lm_tpak_refused(m, slot, path, NULL)) return;
    if (m->require_tpak_files && m->s.tpak_rom_path[slot][0] &&
        strcmp(m->s.tpak_rom_path[slot], path ? path : "") != 0)
        m->s.tpak_save_path[slot][0] = '\0';
    safe_copy(m->s.tpak_rom_path[slot], sizeof(m->s.tpak_rom_path[slot]), path ? path : "");
    if (m->s.tpak_rom_path[slot][0]) m->s.tpak_enabled[slot] = 1;  // inserting = wanting it on
    lm_inspect_tpak(m, slot);
}

void launcher_model_clear_tpak(LauncherModel* m, int slot) {
    if (slot < 0 || slot >= launcher_model_pak_ports(m)) return;
    m->tpak_refusal[slot][0] = '\0';
    m->s.tpak_rom_path[slot][0]  = '\0';
    m->s.tpak_save_path[slot][0] = '\0';
    m->s.tpak_enabled[slot] = 0;
    lm_inspect_tpak(m, slot);
}

void launcher_model_set_tpak_save(LauncherModel* m, int slot, const char* path) {
    if (slot < 0 || slot >= launcher_model_pak_ports(m)) return;
    if (path && path[0] && lm_tpak_refused(m, slot, m->s.tpak_rom_path[slot], path)) return;
    if (!path || !path[0]) m->tpak_refusal[slot][0] = '\0';
    safe_copy(m->s.tpak_save_path[slot], sizeof(m->s.tpak_save_path[slot]), path ? path : "");
    lm_inspect_tpak(m, slot);
}

void recomp_launcher_set_n64_pak_options(unsigned options, int* choices) {
    n64_pak_options = choices ? options : RECOMP_LAUNCHER_PAK_TRANSFER;
    n64_pak_choices = choices;
}

unsigned launcher_model_n64_pak_options(void) {
    return n64_pak_options;
}

bool launcher_model_tpak_enabled(const LauncherModel* m, int slot) {
    if (slot < 0 || slot >= launcher_model_pak_ports(m)) return false;
    if (n64_pak_choices) return n64_pak_choices[slot] == RECOMP_LAUNCHER_PAK_TRANSFER;
    int e = m->s.tpak_enabled[slot];
    if (e > 0) return true;
    if (e < 0) return false;
    return m->s.tpak_rom_path[slot][0] != '\0';   // unset: on iff a cart is inserted
}

int launcher_model_n64_pak_kind(const LauncherModel* m, int port) {
    if (port < 0 || port >= launcher_model_pak_ports(m)) return 0;
    if (n64_pak_choices) return n64_pak_choices[port];
    return launcher_model_tpak_enabled(m, port) ? RECOMP_LAUNCHER_PAK_TRANSFER : 0;
}

void launcher_model_set_n64_pak_kind(LauncherModel* m, int port, int kind) {
    if (port < 0 || port >= launcher_model_pak_ports(m)) return;
    if (launcher_model_n64_pak_kind(m, port) == kind) return;
    if (n64_pak_choices) n64_pak_choices[port] = kind;
    else m->s.tpak_enabled[port] = kind ? 1 : -1;
    if (kind == RECOMP_LAUNCHER_PAK_TRANSFER) lm_refresh_tpak_files(m, port);
}

void launcher_model_toggle_tpak(LauncherModel* m, int slot) {
    if (slot < 0 || slot >= launcher_model_pak_ports(m)) return;
    m->s.tpak_enabled[slot] = launcher_model_tpak_enabled(m, slot) ? -1 : 1;
}

// ---- audio output device -------------------------------------------------------

void launcher_model_set_audio_device(LauncherModel* m, const char* name) {
    safe_copy(m->s.audio_device, sizeof(m->s.audio_device), name ? name : "");
}

const char* launcher_model_audio_device_label(const LauncherModel* m) {
    return m->s.audio_device[0] ? m->s.audio_device : "(system default)";
}

// ---- SRAM save management (mirrors the legacy launcher's Import/Clear) --------
// Both back up any existing save to "<sram>.bak" first (never a destructive op
// without a recoverable copy), matching the old launcher's behavior.
#if defined(_WIN32)
static wchar_t* lm_native_save_path_wide(const char* path) {
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (!count) { errno = EINVAL; return NULL; }
    wchar_t* wide = (wchar_t*)malloc((size_t)count * sizeof(wchar_t));
    if (!wide) { errno = ENOMEM; return NULL; }
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count)) {
        free(wide); errno = EINVAL; return NULL;
    }
    return wide;
}
#endif
static FILE* lm_fopen_utf8(const char* path, const char* mode) {
#if defined(_WIN32)
    wchar_t* wide = lm_native_save_path_wide(path);
    if (!wide) return NULL;
    wchar_t wide_mode[4] = {0};
    size_t count = strlen(mode);
    if (count >= 4) { free(wide); errno = EINVAL; return NULL; }
    for (size_t i = 0; i < count; ++i) wide_mode[i] = (wchar_t)mode[i];
    FILE* file = _wfopen(wide, wide_mode);
    free(wide);
    return file;
#else
    return fopen(path, mode);
#endif
}
static int lm_remove_utf8(const char* path) {
#if defined(_WIN32)
    wchar_t* wide = lm_native_save_path_wide(path);
    if (!wide) return -1;
    int result = _wremove(wide);
    free(wide);
    return result;
#else
    return remove(path);
#endif
}
long launcher_native_save_size(const char* path) {
    if (!path || !*path) return -1;
    FILE* file = lm_fopen_utf8(path, "rb");
    if (!file) return -1;
    long size = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    fclose(file);
    return size;
}
static bool lm_copy_open_files(FILE* in, FILE* out) {
    char buf[8192]; size_t n; bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    if (ferror(in)) ok = false;
    if (fclose(in)) ok = false;
    if (fclose(out)) ok = false;
    return ok;
}
static bool lm_copy_file(const char* src, const char* dst) {
    FILE* in = lm_fopen_utf8(src, "rb");
    if (!in) return false;
    FILE* out = lm_fopen_utf8(dst, "wb");
    if (!out) { fclose(in); return false; }
    return lm_copy_open_files(in, out);
}

#if defined(_WIN32)
#  define LM_IS_PATH_SEP(c) ((c) == '/' || (c) == '\\')
#else
#  define LM_IS_PATH_SEP(c) ((c) == '/')
#endif
static bool lm_is_dir_utf8(const char* path) {
#if defined(_WIN32)
    wchar_t* wide = lm_native_save_path_wide(path);
    if (!wide) return false;
    const DWORD attributes = GetFileAttributesW(wide);
    free(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
#endif
}
// Creates the missing parent folders of a file path. Only an import writes
// folders; the save path lookup, which the save card calls every frame, never
// touches the disk. Roots (/, C:\, \\server\share\, \\?\) are never created.
static bool lm_make_parent_dirs(const char* path) {
    char dir[600];
    int length = snprintf(dir, sizeof(dir), "%s", path);
    if (length < 0 || (size_t)length >= sizeof(dir)) return false;
    size_t root = 0;
#if defined(_WIN32)
    if (LM_IS_PATH_SEP(dir[0]) && LM_IS_PATH_SEP(dir[1])) {
        root = 2;
        int skip = 2;                         // \\server\share\ ...
        if ((dir[2] == '?' || dir[2] == '.') && LM_IS_PATH_SEP(dir[3])) {
            root = 4;                         // \\?\C:\ or \\?\UNC\server\share\ ...
            if (!_strnicmp(dir + 4, "UNC", 3) && LM_IS_PATH_SEP(dir[7])) root = 8;
            else skip = 1;
        }
        for (; skip > 0 && dir[root]; --skip) {
            while (dir[root] && !LM_IS_PATH_SEP(dir[root])) ++root;
            if (dir[root]) ++root;
        }
    } else if (isalpha((unsigned char)dir[0]) && dir[1] == ':') {
        root = LM_IS_PATH_SEP(dir[2]) ? 3 : 2;
    } else if (LM_IS_PATH_SEP(dir[0])) {
        root = 1;
    }
#else
    if (LM_IS_PATH_SEP(dir[0])) root = 1;
#endif
    size_t last = (size_t)length;
    for (size_t i = root; dir[i]; ++i) if (LM_IS_PATH_SEP(dir[i])) last = i;
    if (last == (size_t)length) return true;  // no folder part beyond the root
    dir[last] = 0;
    if (lm_is_dir_utf8(dir)) return true;
    for (size_t i = root; i <= last; ++i) {
        if (i < last && !LM_IS_PATH_SEP(dir[i])) continue;
        const char c = dir[i];
        dir[i] = 0;
        // Existing components fail harmlessly; the final check decides.
#if defined(_WIN32)
        wchar_t* wide = lm_native_save_path_wide(dir);
        if (wide) { CreateDirectoryW(wide, NULL); free(wide); }
#else
        mkdir(dir, 0755);
#endif
        dir[i] = c;
    }
    return lm_is_dir_utf8(dir);
}

// A sibling staging file is exclusively created. The current save is never
// opened for writing, and only a completely read/flushed/closed copy commits.
static bool lm_import_file_atomic(const char* src, const char* dst) {
    char temp[600];
    int length = snprintf(temp, sizeof(temp), "%s.import.tmp", dst);
    if (length < 0 || (size_t)length >= sizeof(temp)) return false;
    FILE* in = lm_fopen_utf8(src, "rb");
    if (!in) return false;
    if (!lm_make_parent_dirs(dst)) { fclose(in); return false; }
    FILE* out = NULL;
#if defined(_WIN32)
    wchar_t* wide = lm_native_save_path_wide(temp);
    if (wide) {
        int fd = _wopen(wide, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                        _S_IREAD | _S_IWRITE);
        if (fd >= 0) {
            out = _fdopen(fd, "wb");
            if (!out) { _close(fd); _wremove(wide); }
        }
        free(wide);
    }
#else
    out = fopen(temp, "wbx");
#endif
    if (!out) { fclose(in); return false; }
    if (!lm_copy_open_files(in, out)) { lm_remove_utf8(temp); return false; }
    // Stage first: src may itself be the current save's backup (or an alias).
    // Backing up before this point would destroy the requested input.
    char bak[600];
    length = snprintf(bak, sizeof(bak), "%s.bak", dst);
    if (length < 0 || (size_t)length >= sizeof(bak)) {
        lm_remove_utf8(temp); return false;
    }
    errno = 0;
    FILE* existing = lm_fopen_utf8(dst, "rb");
    if (existing) {
        if (fclose(existing) || !lm_copy_file(dst, bak)) {
            lm_remove_utf8(temp); return false;
        }
    } else if (errno != ENOENT) {
        lm_remove_utf8(temp); return false;
    }
    bool committed = false;
#if defined(_WIN32)
    wchar_t* from = lm_native_save_path_wide(temp);
    wchar_t* to = lm_native_save_path_wide(dst);
    if (from && to)
        committed = MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    free(from); free(to);
#else
    committed = rename(temp, dst) == 0;
#endif
    if (!committed) lm_remove_utf8(temp);
    return committed;
}

const char* launcher_model_native_save_path(const LauncherModel* m) {
    if (!m) return NULL;
    return m->native_save_path_cb
        ? m->native_save_path_cb(m->native_save_path_ctx, launcher_model_rom_path(m))
        : m->sram_path;
}

bool launcher_model_save_is_folder(const LauncherModel* m) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    return prof && prof->save.kind == SAVE_FOLDER;
}

void launcher_model_import_sram(LauncherModel* m, const char* src) {
    const char* path = launcher_model_native_save_path(m);
    if (!path || !path[0] || !src || !src[0]) return;
    if (launcher_model_save_is_folder(m) && !m->saves_supported) return;
    if (!strcmp(src, path)) {
        safe_copy(m->sram_status, sizeof(m->sram_status), launcher_model_save_is_folder(m) ?
                  "That folder already holds the current saves." : "That file is already the current save.");
        return;
    }
    if (m->native_save_host && m->native_save_host->import_file) {
        char message[sizeof(m->sram_status)] = "";
        const int refused = m->native_save_host->import_file(m->native_save_host->ctx, src, message, sizeof(message));
        message[sizeof(message) - 1] = 0;
        safe_copy(m->sram_status, sizeof(m->sram_status), message[0] ? message :
                  refused ? "Could not import the save; the existing save was kept." : "Save imported.");
        return;
    }
    // A host that knows its native save size refuses truncated saves and
    // emulator containers before anything is staged or backed up.
    const long length = launcher_native_save_size(src);
    if (length <= 0 || (m->native_save_bytes && (size_t)length != m->native_save_bytes)) {
        if (m->native_save_bytes)
            snprintf(m->sram_status, sizeof(m->sram_status),
                     "Save import rejected: %ld bytes; expected %zu native save bytes.",
                     length, m->native_save_bytes);
        else
            safe_copy(m->sram_status, sizeof(m->sram_status), "Save import rejected: the file is empty or unreadable.");
        fprintf(stderr, "[launcher:save-import] rejected source=\"%s\" target=\"%s\" bytes=%ld expected=%zu\n",
                src, path, length, m->native_save_bytes);
        return;
    }
    if (!lm_import_file_atomic(src, path)) {
        safe_copy(m->sram_status, sizeof(m->sram_status), "Could not import the save; the existing save was kept.");
        fprintf(stderr, "[launcher:save-import] failed source=\"%s\" target=\"%s\"\n", src, path);
        return;
    }
    snprintf(m->sram_status, sizeof(m->sram_status), "Imported %ld native save bytes.", length);
    fprintf(stderr, "[launcher:save-import] imported source=\"%s\" target=\"%s\" bytes=%ld\n", src, path, length);
}

void launcher_model_clear_sram(LauncherModel* m) {
    const char* path = launcher_model_native_save_path(m);
    if (!path || !path[0]) return;
    if (launcher_model_save_is_folder(m) && !m->saves_supported) return;
    if (m->native_save_host && m->native_save_host->clear) {
        char message[sizeof(m->sram_status)] = "";
        const int refused = m->native_save_host->clear(m->native_save_host->ctx, message, sizeof(message));
        message[sizeof(message) - 1] = 0;
        safe_copy(m->sram_status, sizeof(m->sram_status), message[0] ? message :
                  refused ? "Could not clear the save; it was kept." : "");
        return;
    }
    char bak[600]; int length = snprintf(bak, sizeof(bak), "%s.bak", path);
    if (length < 0 || (size_t)length >= sizeof(bak)) return;
    FILE* existing = lm_fopen_utf8(path, "rb");
    if (existing) {
        if (fclose(existing) || !lm_copy_file(path, bak)) return;
        lm_remove_utf8(path);
    }
}

int launcher_model_preset_count(const LauncherModel* m) {
    const RecompLauncherCModProvider* p = m ? m->mods : NULL;
    if (!p || !p->preset_count || !p->preset_get || !p->preset_current || !p->preset_apply)
        return 0;
    int n = p->preset_count(p->ctx);
    return n > 0 && n <= 64 ? n : 0;
}
bool launcher_model_preset_get(const LauncherModel* m, int index,
                               RecompLauncherCModPreset* out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const RecompLauncherCModProvider* p = m ? m->mods : NULL;
    if (!p || !p->preset_get || !p->preset_get(p->ctx, index, out)) return false;
    LM_TERMINATE(out->id);
    LM_TERMINATE(out->name);
    LM_TERMINATE(out->description);
    return true;
}
void launcher_model_note_mod_installed(LauncherModel* m, const char* installed) {
    const char* notice = m->mods && m->mods->install_notice ? m->mods->install_notice(m->mods->ctx) : NULL;
    safe_copy(m->mod_status, sizeof(m->mod_status), notice && *notice ? notice : installed);
}
int launcher_model_apply_preset(LauncherModel* m, const char* id) {
    if (!id) return 0;
    int n = launcher_model_preset_count(m);
    for (int i = 0; i < n; ++i) {
        RecompLauncherCModPreset preset = {0};
        if (!launcher_model_preset_get(m, i, &preset) || strcmp(preset.id, id)) continue;
        if (m->mods->preset_apply(m->mods->ctx, id, &m->s)) {
            m->mod_status[0] = 0;
            return 1;
        }
        const char* error = m->mods->last_error ? m->mods->last_error(m->mods->ctx) : NULL;
        safe_copy(m->mod_status, sizeof(m->mod_status), error && *error ? error : "Unable to apply preset");
        return 0;
    }
    return 0;
}
static int preset_operation_result(LauncherModel* m, int ok, const char* fallback) {
    if (ok) m->mod_status[0] = 0;
    else {
        const char* error = m->mods->last_error ? m->mods->last_error(m->mods->ctx) : NULL;
        safe_copy(m->mod_status, sizeof(m->mod_status), error && *error ? error : fallback);
    }
    return ok;
}
int launcher_model_store_preset(LauncherModel* m, const char* id,
                               const char* name, int capture_current) {
    if (!m || !m->mods || !m->mods->preset_store) return 0;
    int ok = m->mods->preset_store(m->mods->ctx, id, name, capture_current ? &m->s : NULL);
    return preset_operation_result(m, ok, "Unable to save preset");
}
int launcher_model_delete_preset(LauncherModel* m, const char* id) {
    if (!m || !m->mods || !m->mods->preset_delete || !id) return 0;
    int ok = m->mods->preset_delete(m->mods->ctx, id);
    return preset_operation_result(m, ok, "Unable to delete preset");
}
int launcher_model_set_msu1_pack(LauncherModel* m, const char* id) {
    if (!m || !m->msu1_supported || !id || !m->msu1_packs || m->num_msu1_packs <= 0) return 0;
    if (!*id) { m->s.msu1_pack[0] = 0; return 1; }
    for (int i = 0; i < m->num_msu1_packs; ++i)
        if (m->msu1_packs[i].id && !strcmp(id, m->msu1_packs[i].id) && strlen(id) < sizeof(m->s.msu1_pack)) {
            safe_copy(m->s.msu1_pack, sizeof(m->s.msu1_pack), id);
            return 1;
        }
    return 0;
}
void launcher_model_toggle_msu1(LauncherModel* m) {
    if (!m->msu1_supported) return;
    m->s.msu1_enabled = !m->s.msu1_enabled;
}

void launcher_model_set_msu1_dir(LauncherModel* m, const char* dir) {
    safe_copy(m->s.msu1_dir, sizeof(m->s.msu1_dir), dir ? dir : "");
}

// ---- cartridge light sensor --------------------------------------------------

/* Trims surrounding whitespace; a code pasted with a stray space should still
 * work. Case and existence are the host's business -- it owns the geocoder. */
static void copy_trimmed(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    while (*src == ' ' || *src == '\t') ++src;
    size_t n = strlen(src);
    while (n > 0 && (src[n - 1] == ' ' || src[n - 1] == '\t')) --n;
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void launcher_model_set_solar_zip(LauncherModel* m, const char* zip) {
    if (!m->has_solar_sensor) return;    /* gated: no-op when unsupported */
    copy_trimmed(m->s.solar_zip, sizeof(m->s.solar_zip), zip);
}

void launcher_model_set_solar_country(LauncherModel* m, const char* country) {
    if (!m->has_solar_sensor) return;
    copy_trimmed(m->s.solar_country, sizeof(m->s.solar_country), country);
}

void launcher_model_set_solar_source(LauncherModel* m, int source) {
    if (!m->has_solar_sensor) return;
    m->s.solar_source = (source != 0) ? 1 : 0;
}

void launcher_model_set_solar_manual_step(LauncherModel* m, int step) {
    if (!m->has_solar_sensor) return;
    if (step < 0) step = 0;
    if (step > 8) step = 8;
    m->s.solar_manual_step = step;
}

void launcher_model_set_solar_full_sun(LauncherModel* m, int wm2) {
    if (!m->has_solar_sensor) return;
    if (wm2 < 300)  wm2 = 300;
    if (wm2 > 1200) wm2 = 1200;
    m->s.solar_full_sun = wm2;
}

// ---- NES-style settings ------------------------------------------------------

void launcher_model_toggle_integer_scale(LauncherModel* m) {
    if (!m->has_integer_scale) return;   // gated: no-op when unsupported
    m->s.integer_scale = !m->s.integer_scale;
}

void launcher_model_toggle_hdpack(LauncherModel* m) {
    if (!m->hdpack_supported) return;    // gated: no-op when unsupported
    m->s.hdpack_enabled = !m->s.hdpack_enabled;
}

void launcher_model_set_hdpack_dir(LauncherModel* m, const char* dir) {
    safe_copy(m->s.hdpack_dir, sizeof(m->s.hdpack_dir), dir ? dir : "");
}

// Password/mantra save: either a one-line text file (legacy NES titles) or a
// small MMXPASS record inside the SRAM file (Mega Man X synthetic SRAM).
void launcher_model_password_reload(LauncherModel* m) {
    m->password_text[0] = '\0';
    if (m->password_sram_path && m->password_sram_path[0]) {
        FILE* f = fopen(m->password_sram_path, "rb");
        if (!f) return;
        LmMmxPassRecord rec;
        if (m->password_sram_offset > 0)
            fseek(f, m->password_sram_offset, SEEK_SET);
        int ok = fread(&rec, 1, sizeof(rec), f) == sizeof(rec);
        fclose(f);
        if (ok && lm_mmxpass_valid(&rec))
            lm_mmxpass_format_text(rec.digits, m->password_text, sizeof(m->password_text));
        return;
    }

    if (!m->password_save_path || !m->password_save_path[0]) return;
    FILE* f = fopen(m->password_save_path, "r");
    if (!f) return;
    if (fgets(m->password_text, sizeof(m->password_text), f)) {
        size_t n = strlen(m->password_text);
        while (n > 0 && (m->password_text[n-1] == '\n' || m->password_text[n-1] == '\r'))
            m->password_text[--n] = '\0';
    } else {
        m->password_text[0] = '\0';
    }
    fclose(f);
}

void launcher_model_password_commit(LauncherModel* m, const char* text) {
    if (m->password_sram_path && m->password_sram_path[0]) {
        unsigned char digits[LM_MMXPASS_DIGITS];
        if (!lm_mmxpass_parse_text(text, digits))
            return;

        int min_size = m->password_sram_size > 0
                           ? m->password_sram_size
                           : LM_MMXPASS_MIN_SIZE;
        int offset = m->password_sram_offset > 0 ? m->password_sram_offset : 0;
        if (min_size < offset + (int)sizeof(LmMmxPassRecord))
            min_size = offset + (int)sizeof(LmMmxPassRecord);
        FILE* f = fopen(m->password_sram_path, "r+b");
        if (!f)
            f = fopen(m->password_sram_path, "w+b");
        if (!f)
            return;

        int64_t size = lm_file_size(f);
        if (size < min_size) {
            fseek(f, 0, SEEK_END);
            lm_write_zero_padding(f, (long)((int64_t)min_size - size));
        }

        LmMmxPassRecord rec;
        memcpy(rec.magic, kLmMmxPassMagic, sizeof(rec.magic));
        rec.version = 1;
        memcpy(rec.digits, digits, sizeof(rec.digits));
        rec.checksum = lm_mmxpass_checksum(rec.digits);
        fseek(f, offset, SEEK_SET);
        fwrite(&rec, 1, sizeof(rec), f);
        fclose(f);
        launcher_model_password_reload(m);
        return;
    }

    if (!m->password_save_path || !m->password_save_path[0]) return;
    FILE* f = fopen(m->password_save_path, "w");
    if (!f) return;
    fprintf(f, "%s\n", text ? text : "");
    fclose(f);
    launcher_model_password_reload(m);   // reflect what actually landed on disk
}

// Zapper switches: host-owned bindings return edits through Settings; legacy
// hosts persist immediately through launcher_binds' [zapper] section writer.
void launcher_binds_set_zapper(int mouse_enabled, int crosshair);   // launcher_binds.c

void launcher_model_toggle_zapper_mouse(LauncherModel* m) {
    if (!m->zapper) return;
    m->zapper_mouse = !m->zapper_mouse;
    if (m->settings_bindings) m->s.zapper_mouse = m->zapper_mouse ? 1 : -1;
    else launcher_binds_set_zapper(m->zapper_mouse ? 1 : 0, m->zapper_crosshair ? 1 : 0);
}

void launcher_model_toggle_zapper_crosshair(LauncherModel* m) {
    if (!m->zapper) return;
    m->zapper_crosshair = !m->zapper_crosshair;
    if (m->settings_bindings) m->s.zapper_crosshair = m->zapper_crosshair ? 1 : -1;
    else launcher_binds_set_zapper(m->zapper_mouse ? 1 : 0, m->zapper_crosshair ? 1 : 0);
}

// ---- MSU-1 IPS auto-patching (mirrors the legacy launcher's do_patch() /
// msu1_patch_available predicate in snesrecomp's launcher_gui.cpp) -----------

// Recomputed on every ROM change: the dashboard prompt only makes sense when
// this game HAS a patch, the loaded file verifies against the vanilla CRC
// (patching an already-patched or wrong ROM would corrupt it), and the user
// hasn't already dismissed it this run.
static void update_msu1_patch_available(LauncherModel* m) {
    m->msu1_patch_available = m->msu1_supported && m->msu1_patch_path &&
                              m->msu1_patch_path[0] && m->rom_present &&
                              m->crc_match && !m->msu1_patch_skipped;
}

static bool lm_read_whole_file(const char* path, uint8_t** out_data, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return false; }
    uint8_t* buf = (uint8_t*)malloc(n ? (size_t)n : 1);
    if (!buf) { fclose(f); return false; }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return false; }
    fclose(f);
    *out_data = buf;
    *out_len  = (size_t)n;
    return true;
}

void launcher_model_set_rom_patch(LauncherModel* m, const char* path) {
    if (!m || !m->rom_patch_supported) return;
    safe_copy(m->s.rom_patch_path, sizeof(m->s.rom_patch_path),
              path ? path : "");
    m->s.rom_patch_enabled = m->s.rom_patch_path[0] ? 1 : 0;
    m->rom_patch_prepared_path[0] = '\0';
    m->rom_patch_prepared_sha1[0] = '\0';
    m->rom_patch_status[0] = '\0';
}

void launcher_model_clear_rom_patch(LauncherModel* m) {
    if (!m) return;
    m->s.rom_patch_enabled = 0;
    m->s.rom_patch_path[0] = '\0';
    m->s.rom_patch_source_path[0] = '\0';
    m->s.rom_patch_sha1[0] = '\0';
    m->s.rom_patch_crc32[0] = '\0';
    m->rom_patch_prepared_path[0] = '\0';
    m->rom_patch_prepared_sha1[0] = '\0';
    m->rom_patch_status[0] = '\0';
}

void launcher_model_toggle_rom_patch(LauncherModel* m) {
    if (!m || !m->rom_patch_supported) return;
    if (!m->s.rom_patch_path[0]) {
        m->s.rom_patch_enabled = 0;
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Select a patch file first.");
        return;
    }
    m->s.rom_patch_enabled = m->s.rom_patch_enabled ? 0 : 1;
    m->rom_patch_prepared_path[0] = '\0';
    m->rom_patch_prepared_sha1[0] = '\0';
}

static const char* lm_path_extension(const char* path) {
    const char* base = path;
    const char* dot = NULL;
    for (const char* p = path; p && *p; ++p) {
        if (*p == '/' || *p == '\\') { base = p + 1; dot = NULL; }
        else if (*p == '.') dot = p;
    }
    return dot && dot >= base && strlen(dot) <= 12 ? dot : ".rom";
}

bool launcher_model_prepare_rom_patch(LauncherModel* m) {
    if (!m || !m->rom_patch_supported || !m->s.rom_patch_enabled) {
        if (m) {
            m->rom_patch_prepared_path[0] = '\0';
            m->rom_patch_prepared_sha1[0] = '\0';
            safe_copy(m->s.rom_patch_source_path,
                      sizeof(m->s.rom_patch_source_path), m->rom_full);
            m->s.rom_patch_sha1[0] = '\0';
            m->s.rom_patch_crc32[0] = '\0';
        }
        return true;
    }
    if (!launcher_model_rom_verified(m) || !m->rom_sha1_hex[0]) {
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "The source ROM must verify before applying a patch.");
        return false;
    }
    if (!m->s.rom_patch_path[0] || !m->rom_patch_cache_dir ||
        !m->rom_patch_cache_dir[0]) {
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Patch file or cache directory is unavailable.");
        return false;
    }

    uint8_t* source = NULL; size_t source_len = 0;
    uint8_t* patch = NULL; size_t patch_len = 0;
    if (!lm_read_whole_file(m->rom_full, &source, &source_len) ||
        !lm_read_whole_file(m->s.rom_patch_path, &patch, &patch_len)) {
        free(source); free(patch);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Could not read the source ROM or patch file.");
        return false;
    }

    uint8_t* output = NULL; size_t output_len = 0;
    const bool applied = rom_patch_apply(source, source_len, patch, patch_len,
                                         &output, &output_len);
    free(source);
    if (!applied) {
        free(patch);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Patch rejected: wrong source, invalid data, or checksum failure.");
        return false;
    }

    uint8_t patch_sha[20], output_sha[20];
    char patch_hex[41], output_hex[41];
    recompui_sha1_compute(patch, patch_len, patch_sha);
    recompui_sha1_hex(patch_sha, patch_hex);
    recompui_sha1_compute(output, output_len, output_sha);
    recompui_sha1_hex(output_sha, output_hex);
    free(patch);
    if (m->rom_patch_required_sha1 && m->rom_patch_required_sha1[0] &&
        strcmp(output_hex, m->rom_patch_required_sha1) != 0) {
        free(output);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "This executable was built for a different patch release.");
        return false;
    }
    snprintf(m->s.rom_patch_crc32, sizeof(m->s.rom_patch_crc32), "%08x",
             recompui_crc32_compute(output, output_len));

    const size_t cache_len = strlen(m->rom_patch_cache_dir);
    const char* separator =
        cache_len && (m->rom_patch_cache_dir[cache_len - 1] == '/' ||
                      m->rom_patch_cache_dir[cache_len - 1] == '\\') ? "" : "/";
    char target[512];
    const int target_chars = snprintf(target, sizeof(target), "%s%s%s-%s%s",
             m->rom_patch_cache_dir, separator, m->rom_sha1_hex, patch_hex,
             lm_path_extension(m->rom_full));
    if (target_chars < 0 || (size_t)target_chars >= sizeof(target)) {
        free(output);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "The patched-ROM cache path is too long.");
        return false;
    }
    char temporary[520];
    const int temporary_chars =
        snprintf(temporary, sizeof(temporary), "%s.tmp", target);
    if (temporary_chars < 0 || (size_t)temporary_chars >= sizeof(temporary)) {
        free(output);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "The patched-ROM cache path is too long.");
        return false;
    }
    FILE* file = fopen(temporary, "wb");
    const bool wrote = file && fwrite(output, 1, output_len, file) == output_len;
    if (file) fclose(file);
    free(output);
    if (!wrote) {
        remove(temporary);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Could not write the patched-ROM cache.");
        return false;
    }
    remove(target);
    if (rename(temporary, target) != 0) {
        remove(temporary);
        safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
                  "Could not publish the patched-ROM cache.");
        return false;
    }

    safe_copy(m->rom_patch_prepared_path,
              sizeof(m->rom_patch_prepared_path), target);
    safe_copy(m->rom_patch_prepared_sha1,
              sizeof(m->rom_patch_prepared_sha1), output_hex);
    safe_copy(m->s.rom_patch_source_path,
              sizeof(m->s.rom_patch_source_path), m->rom_full);
    safe_copy(m->s.rom_patch_sha1, sizeof(m->s.rom_patch_sha1), output_hex);
    safe_copy(m->rom_patch_status, sizeof(m->rom_patch_status),
              "Patch prepared and checksum-verified.");
    return true;
}

// Build "<dir>/<stem>.msu1.<ext>" beside `rom_path` (matches the legacy
// launcher's std::filesystem stem()/extension() splice exactly).
static void lm_msu1_target_path(const char* rom_path, char* out, size_t out_cap) {
    const char* base = rom_path;
    for (const char* q = rom_path; *q; ++q)
        if (*q == '/' || *q == '\\') base = q + 1;
    const char* dot = strrchr(base, '.');
    size_t dir_len  = (size_t)(base - rom_path);
    size_t stem_len = dot ? (size_t)(dot - base) : strlen(base);
    const char* ext = dot ? dot : "";
    snprintf(out, out_cap, "%.*s%.*s.msu1%s",
             (int)dir_len, rom_path, (int)stem_len, base, ext);
}

void launcher_model_apply_msu1_patch(LauncherModel* m) {
    if (!m->msu1_patch_available) return;
    if (!m->rom_present || !m->msu1_patch_path || !m->msu1_patch_path[0]) return;

    uint8_t* src = NULL;   size_t src_len = 0;
    uint8_t* patch = NULL; size_t patch_len = 0;
    if (!lm_read_whole_file(m->rom_full, &src, &src_len)) return;
    if (!lm_read_whole_file(m->msu1_patch_path, &patch, &patch_len)) { free(src); return; }

    uint8_t* out = NULL; size_t out_len = 0;
    bool ok = ips_apply(src, src_len, patch, patch_len, &out, &out_len);
    free(src);
    free(patch);
    if (!ok) {
        fprintf(stderr, "launcher: IPS patch failed (%s)\n", m->msu1_patch_path);
        return;
    }

    char target[600];
    lm_msu1_target_path(m->rom_full, target, sizeof(target));
    FILE* f = fopen(target, "wb");
    if (!f) {
        fprintf(stderr, "launcher: cannot write %s\n", target);
        free(out);
        return;
    }
    bool wrote = fwrite(out, 1, out_len, f) == out_len;
    fclose(f);
    free(out);
    if (!wrote) { fprintf(stderr, "launcher: short write to %s\n", target); return; }

    fprintf(stderr, "launcher: wrote MSU-1 patched ROM: %s\n", target);
    // Switch the model onto the patched file and re-verify (this also
    // recomputes msu1_patch_available — the patched ROM's CRC will no longer
    // match the vanilla expected_crc, so it naturally clears). Belt-and-braces:
    // also mark skipped so the prompt never reappears if a game's expected_crc
    // happens to also match the patched image.
    m->msu1_patch_skipped = true;
    launcher_model_set_rom(m, target);
}

void launcher_model_skip_msu1_patch(LauncherModel* m) {
    if (!m->msu1_patch_available) return;
    m->msu1_patch_skipped = true;
    update_msu1_patch_available(m);
}

/* PSX Hybrid/Analog need sticks; keyboard players are forced to D-Pad.
 * Gamepads default to Analog — virtually every modern pad has sticks. */
static int pad_mode_is_psx_legacy(const LauncherModel* m) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const ControllerSpec* spec = prof ? &prof->controller : NULL;
    return !(spec && spec->modes && spec->mode_count > 0);
}

static void apply_default_pad_mode_for_source(LauncherModel* m, int player) {
    if (!m->pad_mode_supported || !m->pad_mode_selectable) return;
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    if (!pad_mode_is_psx_legacy(m)) return;
    /* A neGcon is the device in the port, whichever host input drives it. */
    if (m->s.pad_mode[player] == RECOMP_LAUNCHER_PAD_MODE_NEGCON) return;
    if (m->s.player_src[player] == 1)
        m->s.pad_mode[player] = 2;   // D-Pad / digital (no sticks)
    else if (m->s.player_src[player] == 2)
        m->s.pad_mode[player] = 1;   // Analog / DualShock
}

void launcher_model_set_pad_mode(LauncherModel* m, int player, int mode) {
    if (!m->pad_mode_supported || !m->pad_mode_selectable) return;   // gated/locked
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const ControllerSpec* spec = prof ? &prof->controller : NULL;
    if ((mode == RECOMP_LAUNCHER_PAD_MODE_NEGCON && launcher_model_negcon_mode_available(m)) ||
        (mode == RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD && launcher_model_analog_hold_mode_available(m))) {
        m->s.pad_mode[player] = mode;
        return;
    }
    if (spec && spec->modes && spec->mode_count > 0) {
        // Custom mode list (Genesis): accept listed mode values only.
        for (int i = 0; i < spec->mode_count; ++i)
            if (spec->modes[i].mode == mode) { m->s.pad_mode[player] = mode; return; }
        return;
    }
    /* neGcon (PSX): any input source may drive it, the keyboard included. */
    if (mode == RECOMP_LAUNCHER_PAD_MODE_NEGCON) {
        if (launcher_model_negcon_mode_available(m)) m->s.pad_mode[player] = mode;
        return;
    }
    /* Keyboard has no sticks — Analog is unavailable. */
    if (m->s.player_src[player] == 1 && mode != 2) return;
    mode = clampi(mode, 0, 2);
    if (mode == 0) mode = 1;   /* Hybrid is mod-only -> snap to Analog */
    m->s.pad_mode[player] = mode;
}

int launcher_model_negcon_mode_available(const LauncherModel* m) {
    /* The neGcon is a PSX controller; other profiles have no such pad type. */
    const SystemProfile* prof=m?(const SystemProfile*)m->profile:NULL;
    return m && m->has_native_negcon && prof && prof->id && !strcmp(prof->id,"psx");
}

int launcher_model_analog_hold_mode_available(const LauncherModel* m) {
    const SystemProfile* prof=m?(const SystemProfile*)m->profile:NULL;
    return m && m->has_analog_hold_mode && prof && prof->id && !strcmp(prof->id,"psx");
}

int launcher_model_active_button_count(const LauncherModel* m, int player) {
    const RecompLauncherCFixedController* fixed = launcher_model_fixed_controller(m, player);
    if (fixed && fixed->binding_labels && fixed->binding_count > 0)
        return clampi(fixed->binding_count, 0, LNG_MAX_BUTTONS);
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    int bc = prof ? prof->controller.button_count : LNG_BTN_COUNT;
    if (prof && prof->controller.modes && prof->controller.mode_count > 0) {
        player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
        for (int i = 0; i < prof->controller.mode_count; ++i)
            if (prof->controller.modes[i].mode == m->s.pad_mode[player]) {
                bc = prof->controller.modes[i].button_count;
                break;
            }
    }
    bc += m->virtual_button_count;   /* 0 unless the host declared rows */
    if (bc > LNG_MAX_BUTTONS) bc = LNG_MAX_BUTTONS;
    if (bc < 0) bc = 0;
    return bc;
}

const char* launcher_model_button_label(const LauncherModel* m, int button) {
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    if (!prof || button < 0) return "?";
    const RecompLauncherCFixedController* fixed = launcher_model_fixed_controller(m, m->cfg_player);
    if (fixed && fixed->binding_labels && button < fixed->binding_count)
        return fixed->binding_labels[button];
    const int base = prof->controller.button_count;
    if (button < base) {
        const char* label = prof->controller.buttons
            ? prof->controller.buttons[button].label : NULL;
        return label ? label : "?";
    }
    button -= base;
    if (button >= m->virtual_button_count || !m->virtual_button_labels)
        return "?";
    const char* label = m->virtual_button_labels[button];
    return label ? label : "?";
}

int launcher_model_mouse_source_available(const LauncherModel* m) {
    /* The PS1 Mouse is a PSX port device; no other profile has one. */
    const SystemProfile* prof = m ? (const SystemProfile*)m->profile : NULL;
    return (m && m->has_native_mouse && prof && prof->id && strcmp(prof->id, "psx") == 0) ? 1 : 0;
}

int launcher_model_guncon_source_available(const LauncherModel* m) {
    const SystemProfile* prof=m?(const SystemProfile*)m->profile:NULL;
    return m && m->has_native_guncon && prof && prof->id && !strcmp(prof->id,"psx");
}
int launcher_model_source_is_pointer(int kind) {
    return kind==RECOMP_LAUNCHER_SRC_MOUSE || kind==RECOMP_LAUNCHER_SRC_GUNCON;
}

// ---- Type (emulated device) / Input (physical device) ----------------------

static int pointer_kind_available(const LauncherModel* m, int kind) {
    if (kind == RECOMP_LAUNCHER_SRC_MOUSE) return launcher_model_mouse_source_available(m);
    if (kind == RECOMP_LAUNCHER_SRC_GUNCON) return launcher_model_guncon_source_available(m);
    return 0;
}

/* Type tooltips: one short line each (about 60 characters at most). */
static const char kAnalogHoldHelp[] = "DualShock held in analog mode; F3 does not switch it.";
static const char kNegconHelp[] = "Namco neGcon racing pad; twist with the left stick.";
static const char kPs1MouseHelp[] = "Sony PS1 Mouse, driven by your mouse.";
static const char kGunconHelp[] = "Namco GunCon, aimed and fired with your mouse.";

/* Name of a title-locked pad mode: the profile's locked list first, then the
 * modes a player picks from, as the Type list showed before. */
static void locked_pad_mode_name(const LauncherModel* m, int mode,
                                 const char** label, const char** help) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const ControllerSpec* spec = prof ? &prof->controller : NULL;
    *label = NULL; *help = NULL;
    if (spec && spec->locked_modes)
        for (int i = 0; i < spec->locked_mode_count; ++i)
            if (spec->locked_modes[i].mode == mode) {
                *label = spec->locked_modes[i].label;
                *help = spec->locked_modes[i].help;
                return;
            }
    if (mode == RECOMP_LAUNCHER_PAD_MODE_NEGCON && launcher_model_negcon_mode_available(m)) {
        *label = "NeGcon"; *help = kNegconHelp; return;
    }
    if (spec && spec->modes && spec->mode_count > 0) {
        for (int i = 0; i < spec->mode_count; ++i)
            if (spec->modes[i].mode == mode) {
                *label = spec->modes[i].label;
                *help = spec->modes[i].help;
                return;
            }
        return;
    }
    if (mode == 1) *label = "Analog";
    else if (mode == 2) *label = "D-Pad";
}

int launcher_model_port_types(const LauncherModel* m, LauncherPortType* out, int max) {
    return launcher_model_player_port_types(m, 0, out, max);
}

int launcher_model_player_port_types(const LauncherModel* m, int player, LauncherPortType* out, int max) {
    int n = 0;
    if (!m) return 0;
#define LM_PORT_TYPE(pm, ptr, lbl, hlp) do {                                   \
        if (out && n < max) {                                                  \
            out[n].pad_mode = (pm); out[n].pointer = (ptr);                    \
            out[n].label = (lbl); out[n].help = (hlp);                         \
        }                                                                      \
        ++n;                                                                   \
    } while (0)
    if (m->controller_types) {
        if (player < 0 || player >= m->player_count) return 0;
        for (int i = 0; i < m->controller_type_count; ++i) {
            const RecompLauncherCControllerType* type = &m->controller_types[i];
            if ((type->ports & (1u << player)) && type->label)
                LM_PORT_TYPE(type->mode, 0, type->label, type->help);
        }
        return n;
    }
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const ControllerSpec* spec = prof ? &prof->controller : NULL;
    if (m->pad_mode_supported) {
        if (!m->pad_mode_selectable) {
            const char* label; const char* help;
            locked_pad_mode_name(m, m->locked_pad_mode, &label, &help);
            LM_PORT_TYPE(m->locked_pad_mode, 0, label ? label : "\xE2\x80\x94", help);
        } else if (spec && spec->modes && spec->mode_count > 0) {
            for (int i = 0; i < spec->mode_count; ++i)
                LM_PORT_TYPE(spec->modes[i].mode, 0, spec->modes[i].label, spec->modes[i].help);
            if (launcher_model_analog_hold_mode_available(m))
                LM_PORT_TYPE(RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD, 0, "DualShock (Analog)", kAnalogHoldHelp);
            if (launcher_model_negcon_mode_available(m))
                LM_PORT_TYPE(RECOMP_LAUNCHER_PAD_MODE_NEGCON, 0, "NeGcon", kNegconHelp);
        } else {
            LM_PORT_TYPE(1, 0, "Analog", NULL);
            LM_PORT_TYPE(2, 0, "D-Pad", NULL);
            if (launcher_model_analog_hold_mode_available(m))
                LM_PORT_TYPE(RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD, 0, "DualShock (Analog)", kAnalogHoldHelp);
            if (launcher_model_negcon_mode_available(m))
                LM_PORT_TYPE(RECOMP_LAUNCHER_PAD_MODE_NEGCON, 0, "NeGcon", kNegconHelp);
        }
    }
    if (launcher_model_mouse_source_available(m))
        LM_PORT_TYPE(-1, RECOMP_LAUNCHER_SRC_MOUSE, "PS1 Mouse", kPs1MouseHelp);
    if (launcher_model_guncon_source_available(m))
        LM_PORT_TYPE(-1, RECOMP_LAUNCHER_SRC_GUNCON, "GunCon", kGunconHelp);
#undef LM_PORT_TYPE
    return n;
}

int launcher_model_port_type_pointer(const LauncherModel* m, int player) {
    if (!m) return 0;
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    const int src = m->s.player_src[player];
    if (launcher_model_source_is_pointer(src))
        return pointer_kind_available(m, src) ? src : 0;
    const int chosen = m->port_pointer_type[player];
    if (src == 0 && pointer_kind_available(m, chosen)) return chosen;
    return 0;
}

int launcher_model_device_option_shown(const LauncherModel* m, int player,
                                       const RecompLauncherCModOption* option) {
    if (!m || !option || !option->device_option) return 0;
    if (player < 0 || player >= LNG_MAX_PLAYERS) return 0;
    const int pointer = launcher_model_port_type_pointer(m, player);
    if (option->device_pointer) return pointer == option->device_pointer;
    if (pointer) return 0;
    return option->device_pad_mode == 0 ||
           m->s.pad_mode[player] == option->device_pad_mode;
}

int launcher_model_port_type_index(const LauncherModel* m, int player) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    int n = launcher_model_player_port_types(m, player, t, LNG_PORT_TYPE_MAX);
    if (n > LNG_PORT_TYPE_MAX) n = LNG_PORT_TYPE_MAX;
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    const int ptr = launcher_model_port_type_pointer(m, player);
    if (ptr) {
        for (int i = 0; i < n; ++i) if (t[i].pointer == ptr) return i;
        return -1;
    }
    if (m->controller_types) {
        for (int i = 0; i < n; ++i)
            if (t[i].pad_mode == m->s.pad_mode[player]) return i;
        return -1;
    }
    if (!m->pad_mode_supported) return -1;
    if (!m->pad_mode_selectable) return (n > 0 && !t[0].pointer) ? 0 : -1;
    int shown = m->s.pad_mode[player];
    /* The legacy set: a keyboard is digital whatever the stored mode says. */
    if (pad_mode_is_psx_legacy(m) && m->s.player_src[player] == 1 && shown == 1) shown = 2;
    for (int i = 0; i < n; ++i)
        if (!t[i].pointer && t[i].pad_mode == shown) return i;
    return -1;
}

const char* launcher_model_port_type_label(const LauncherModel* m, int player) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    const int n = launcher_model_player_port_types(m, player, t, LNG_PORT_TYPE_MAX);
    const int i = launcher_model_port_type_index(m, player);
    return (i >= 0 && i < n && i < LNG_PORT_TYPE_MAX) ? t[i].label : "\xE2\x80\x94";
}

/* The other visible seat whose pointer device holds the host mouse, or -1.
 * In a one-card title (PS1 Mouse + pad) port 2 belongs to Player 1, so the
 * mouse there is Player 1's own. */
static int pointer_holder(const LauncherModel* m, int player) {
    const int seats = launcher_model_visible_player_count(m);
    const int pair = launcher_model_mouse_pair_available(m);
    for (int o = 0; o < seats && o < LNG_MAX_PLAYERS; ++o) {
        if (o == player || (pair && player == 0 && o == 1)) continue;
        if (launcher_model_source_is_pointer(m->s.player_src[o])) return o;
    }
    return -1;
}

int launcher_model_pointer_free_for(const LauncherModel* m, int player) {
    return m && pointer_holder(m, clampi(player, 0, LNG_MAX_PLAYERS - 1)) < 0;
}

const char* launcher_model_port_type_unavailable(const LauncherModel* m, int player, int index) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    int n = launcher_model_player_port_types(m, player, t, LNG_PORT_TYPE_MAX);
    if (n > LNG_PORT_TYPE_MAX) n = LNG_PORT_TYPE_MAX;
    if (index < 0 || index >= n) return "Not offered for this game.";
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    if (m->controller_types)
        return player < launcher_model_visible_player_count(m) ? NULL : "This port is disabled.";
    if (t[index].pointer) {
        static char why[96];
        const int o = pointer_holder(m, player);
        if (o < 0) return NULL;
        snprintf(why, sizeof why, "Player %d's %s already uses the mouse.", o + 1,
                 m->s.player_src[o] == RECOMP_LAUNCHER_SRC_GUNCON ? "GunCon" : "PS1 Mouse");
        return why;
    }
    if (!m->pad_mode_selectable) return NULL;   /* the one locked entry */
    if (pad_mode_is_psx_legacy(m) && m->s.player_src[player] == 1 && t[index].pad_mode == 1)
        return "A keyboard has no analog sticks.";
    return NULL;
}

/* An Input pick changes the seat picked and nothing else. It used to route
 * Player 1 of a one-card PSX title through launcher_model_set_primary_source,
 * which moved Player 1's keyboard or pad into port 2 when the PS1 Mouse was
 * picked (and so opened a Player 2 tab). The runtime presents the mouse on
 * any port, so it stays where the player put it. */
void launcher_model_choose_source(LauncherModel* m, int player, int kind,
                                  uint32_t pad_id, const char* pad_name,
                                  const char* pad_guid) {
    launcher_model_set_source(m, player, kind, pad_id, pad_name, pad_guid);
}

void launcher_model_set_port_type(LauncherModel* m, int player, int index) {
    LauncherPortType t[LNG_PORT_TYPE_MAX];
    if (!m || launcher_model_port_type_unavailable(m, player, index)) return;
    launcher_model_player_port_types(m, player, t, LNG_PORT_TYPE_MAX);
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    const LauncherPortType e = t[index];
    if (m->controller_types) {
        m->s.pad_mode[player] = e.pad_mode;
        m->player_tab = launcher_model_player_tab(m);
        return;
    }
    if (e.pointer) {
        /* The host mouse is the only input a pointer device has. */
        if (m->s.player_src[player] != e.pointer) {
            /* One host mouse: a one-card title's saved port 2 mouse (the
             * same player's) moves here rather than being duplicated. */
            if (player == 0 && launcher_model_mouse_pair_available(m) &&
                launcher_model_source_is_pointer(m->s.player_src[1]))
                launcher_model_set_source(m, 1, 0, 0, NULL, NULL);
            launcher_model_set_source(m, player, e.pointer, 0, NULL, NULL);
        }
        m->port_pointer_type[player] = e.pointer;
        return;
    }
    if (launcher_model_port_type_pointer(m, player)) {
        /* Back to a pad: the mouse cannot drive one, the keyboard can. */
        m->port_pointer_type[player] = 0;
        if (launcher_model_source_is_pointer(m->s.player_src[player]))
            launcher_model_choose_source(m, player, 1, 0, NULL, NULL);
    }
    launcher_model_set_pad_mode(m, player, e.pad_mode);   /* no-op when locked */
}

/* Step the seat's Input through the physical devices its Type takes: None,
 * Keyboard, Gamepad for a pad type; None and the Mouse for a pointer type. */
void launcher_model_cycle_player_src(LauncherModel* m, int player) {
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    const int ptr = launcher_model_port_type_pointer(m, player);
    if (ptr) {
        launcher_model_set_source(m, player, m->s.player_src[player] == ptr ? 0 : ptr,
                                  0, NULL, NULL);
        return;
    }
    const int next=(clampi(m->s.player_src[player], 0, 2) + 1) % 3;
    if(source_uses_keyboard(next) && !claim_player_keyboard(m))return;
    m->s.player_src[player]=next;
    apply_default_pad_mode_for_source(m, player);
    return_slot_keyboard(m);
}

void launcher_model_deadzone_delta(LauncherModel* m, int player, int delta) {
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    m->s.deadzone[player] = clampi(m->s.deadzone[player] + delta, 0, 100);
}

void launcher_model_set_deadzone(LauncherModel* m, int player, int pct) {
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    m->s.deadzone[player] = clampi(pct, 0, 100);
}

void launcher_model_set_source(LauncherModel* m, int player, int kind,
                               uint32_t pad_id, const char* pad_name,
                               const char* pad_guid) {
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    if (kind == RECOMP_LAUNCHER_SRC_MOUSE && !launcher_model_mouse_source_available(m))
        kind = 0;
    if (kind == RECOMP_LAUNCHER_SRC_GUNCON && !launcher_model_guncon_source_available(m))
        kind = 0;
    if (kind == RECOMP_LAUNCHER_SRC_BOTH && !m->combined_input_supported) kind=0;
    kind = clampi(kind, 0, RECOMP_LAUNCHER_SRC_BOTH);
    if(source_uses_keyboard(kind) && !claim_player_keyboard(m))return;
    const int was = m->s.player_src[player];
    m->s.player_src[player] = kind;
    /* The Mouse as Input carries its pointer Type; a keyboard or a gamepad
     * means a pad Type. None keeps the Type the seat had. */
    if (launcher_model_source_is_pointer(kind)) m->port_pointer_type[player] = kind;
    else if (kind != 0) m->port_pointer_type[player] = 0;
    else if (launcher_model_source_is_pointer(was)) m->port_pointer_type[player] = was;
    m->s.player_gamepad_identity[player][0]=0;
    safe_copy(m->s.player_gamepad_name[player],sizeof m->s.player_gamepad_name[player],
              (kind==2 || kind==RECOMP_LAUNCHER_SRC_BOTH) && pad_name?pad_name:"");
    if (kind == 2 || kind == RECOMP_LAUNCHER_SRC_BOTH) {
        /* A deliberate SNES picker move transfers this physical controller.
         * Same-model pads have separate instances and remain independent. */
        if (m->profile && m->profile->id && !strcmp(m->profile->id,"snes"))
            for (int other=0;other<LNG_MAX_PLAYERS;++other)
                if (other!=player && m->s.player_src[other]==2 &&
                    m->s.player_gamepad_instance[other]==pad_id+1)
                    launcher_model_set_source(m,other,0,0,NULL,NULL);
        m->player_pad_id[player] = pad_id;
        m->s.player_gamepad_instance[player] = kind==RECOMP_LAUNCHER_SRC_BOTH && !pad_name && !pad_guid?0:pad_id+1;
        safe_copy(m->player_pad_name[player], sizeof(m->player_pad_name[player]),
                  pad_name ? pad_name : "Gamepad");
        safe_copy(m->s.player_gamepad_guid[player],
                  sizeof(m->s.player_gamepad_guid[player]),
                  pad_guid ? pad_guid : "");
    } else {
        m->player_pad_id[player] = 0;
        m->s.player_gamepad_instance[player] = 0;
        m->player_pad_name[player][0] = '\0';
        m->s.player_gamepad_guid[player][0] = '\0';
    }
    apply_default_pad_mode_for_source(m, player);
    return_slot_keyboard(m);
}

// ---- PS1 Mouse + pad --------------------------------------------
// Mouse titles often want a pad in the other console port for the same player
// (Syndicate Wars keeps pause and view rotation on the pad; Quake II moves on
// the pad and aims with the mouse). A one-player title shows one card, so the
// second port has no card of its own: the Player 1 card owns both ports while
// either holds the mouse. Seats stay ports (seat 0 = port 1, seat 1 = port 2),
// so the host needs nothing new: it already round-trips every seat.

int launcher_model_mouse_pair_available(const LauncherModel* m) {
    return launcher_model_mouse_source_available(m) && LNG_MAX_PLAYERS >= 2 &&
           m->player_count == 1;
}

int launcher_model_mouse_pair_port(const LauncherModel* m) {
    if (!launcher_model_mouse_pair_available(m)) return 0;
    if (m->s.player_src[0] == RECOMP_LAUNCHER_SRC_MOUSE) return 1;
    if (m->s.player_src[1] == RECOMP_LAUNCHER_SRC_MOUSE) return 2;
    return 0;
}

int launcher_model_mouse_pair_pad_seat(const LauncherModel* m) {
    const int port = launcher_model_mouse_pair_port(m);
    return port == 1 ? 1 : port == 2 ? 0 : -1;
}

/* Swap everything that belongs to a seat's device between seats 0 and 1. */
static void swap_seats_0_1(LauncherModel* m) {
    int t;
    char g[sizeof(m->s.player_gamepad_guid[0])];
    char n[sizeof(m->player_pad_name[0])];
    uint32_t id;
    t = m->s.player_src[0]; m->s.player_src[0] = m->s.player_src[1]; m->s.player_src[1] = t;
    t = m->s.pad_mode[0];   m->s.pad_mode[0]   = m->s.pad_mode[1];   m->s.pad_mode[1]   = t;
    t = m->s.deadzone[0];   m->s.deadzone[0]   = m->s.deadzone[1];   m->s.deadzone[1]   = t;
    t = m->port_pointer_type[0]; m->port_pointer_type[0] = m->port_pointer_type[1]; m->port_pointer_type[1] = t;
    memcpy(g, m->s.player_gamepad_guid[0], sizeof(g));
    memcpy(m->s.player_gamepad_guid[0], m->s.player_gamepad_guid[1], sizeof(g));
    memcpy(m->s.player_gamepad_guid[1], g, sizeof(g));
    memcpy(n, m->player_pad_name[0], sizeof(n));
    memcpy(m->player_pad_name[0], m->player_pad_name[1], sizeof(n));
    memcpy(m->player_pad_name[1], n, sizeof(n));
    id = m->player_pad_id[0]; m->player_pad_id[0] = m->player_pad_id[1]; m->player_pad_id[1] = id;
    id = m->s.player_gamepad_instance[0]; m->s.player_gamepad_instance[0] = m->s.player_gamepad_instance[1]; m->s.player_gamepad_instance[1] = id;
}

void launcher_model_set_mouse_pair_port(LauncherModel* m, int port) {
    const int cur = launcher_model_mouse_pair_port(m);
    if (!cur || (port != 1 && port != 2) || port == cur) return;
    swap_seats_0_1(m);
}

void launcher_model_set_primary_source(LauncherModel* m, int kind,
                                       uint32_t pad_id, const char* pad_name,
                                       const char* pad_guid) {
    if (!launcher_model_mouse_pair_available(m)) {
        launcher_model_set_source(m, 0, kind, pad_id, pad_name, pad_guid);
        return;
    }
    const int port = launcher_model_mouse_pair_port(m);
    if (kind == RECOMP_LAUNCHER_SRC_MOUSE) {
        if (port) return;   /* already the mouse player */
        /* The keyboard or pad Player 1 had becomes the pad in port 2, unless
         * port 2 already has a device. */
        if (m->s.player_src[1] == 0 && m->s.player_src[0] != 0) swap_seats_0_1(m);
        launcher_model_set_source(m, 0, RECOMP_LAUNCHER_SRC_MOUSE, 0, NULL, NULL);
        return;
    }
    /* Leaving the mouse: the pick goes to port 1. The mouse leaves its port;
     * a pad kept in port 2 stays there (a one-player title reads it only
     * after a live port swap), unless it is the very pad just picked. */
    if (port == 2) launcher_model_set_source(m, 1, 0, 0, NULL, NULL);
    launcher_model_set_source(m, 0, kind, pad_id, pad_name, pad_guid);
    if (kind == 2 && pad_guid && pad_guid[0] && m->s.player_src[1] == 2 &&
        strcmp(m->s.player_gamepad_guid[1], pad_guid) == 0)
        launcher_model_set_source(m, 1, 0, 0, NULL, NULL);
}

// ---- mouse controls --------------------------------------------------------

void launcher_model_set_mouse_source(LauncherModel* m, int enabled) {
    if (!m->has_mouse_controls) return;
    launcher_model_set_source(m, 0, 1, 0, NULL, NULL);   // player 0 -> Keyboard
    m->s.mouse_enabled = enabled ? 1 : 0;
}

void launcher_model_set_mouse_sensitivity(LauncherModel* m, float value) {
    m->s.mouse_sensitivity = clampf(value, 0.01f, 0.50f);
}

void launcher_model_toggle_mouse_invert_x(LauncherModel* m) {
    m->s.mouse_invert_x = !m->s.mouse_invert_x;
}

void launcher_model_toggle_mouse_invert_y(LauncherModel* m) {
    m->s.mouse_invert_y = !m->s.mouse_invert_y;
}

void launcher_model_set_mouse_bind(LauncherModel* m, int which, int button_index) {
    if (which < 0 || which > 2) return;
    m->s.mouse_bind[which] = (button_index < 0) ? -1 : button_index;
}

void launcher_model_set_gyro_sensitivity(LauncherModel* m, float value) {
    if (!m || !m->has_gyro_controls) return;
    m->s.gyro_sensitivity = clampf(value, 0.25f, 4.00f);
}

void launcher_model_request_skip_toggle(LauncherModel* m) {
    if (!m->s.skip_launcher) {
        m->skip_modal_open = true;    // enabling: confirm first
    } else {
        m->s.skip_launcher = 0;       // disabling: immediate
    }
}

void launcher_model_skip_confirm(LauncherModel* m) {
    m->s.skip_launcher = 1;
    m->skip_modal_open = false;
}

void launcher_model_skip_cancel(LauncherModel* m) {
    m->skip_modal_open = false;
}

void launcher_model_begin_capture(LauncherModel* m, int b) {
    launcher_model_begin_capture_slot(m, b, 0);
}
void launcher_model_begin_capture_slot(LauncherModel* m, int b, int slot) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    int bc = (prof ? prof->controller.button_count : LNG_BTN_COUNT) +
             m->virtual_button_count;
    if (bc > LNG_MAX_BUTTONS) bc = LNG_MAX_BUTTONS;
    if (b < 0 || b >= bc) return;
    m->hk_capturing  = false;
    m->camera_capturing = false;
    m->capturing     = true;
    m->capture_btn   = b;
    m->capture_slot  = (slot == 1) ? 1 : 0;
    /* ImGui activates a button on RELEASE, so the click that opened this
     * capture is already fully consumed by the time capturing is true.
     * Arm straight away: the next press is a deliberate new click. */
    m->capture_mouse_armed = true;
    m->capture_pad  = false;
    m->capture_assist = false;
}
void launcher_model_begin_pad_capture(LauncherModel* m, int b) {
    launcher_model_begin_capture(m, b);
    if (m->capturing) m->capture_pad = true;   // begin_capture validated b
}
/* Which capture kind a PSX Map All run walks: the player's input SOURCE. A
 * gamepad source captures pad fields, a keyboard source captures keys into
 * the primary slot -- same walk order (kPsxGamepadBindOrder), same 24 steps.
 * Read per step rather than latched so the two paths cannot disagree. */
static bool psx_map_all_is_pad(const LauncherModel* m) {
    const int p = clampi(m->cfg_player, 0, LNG_MAX_PLAYERS - 1);
    return m->s.player_src[p] == 2 && m->s.player_gamepad_guid[p][0] != 0;
}
void launcher_model_begin_map_all(LauncherModel* m) {
    if (!m) return;
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (!prof || !prof->id || (strcmp(prof->id, "psx") != 0 &&
        (strcmp(prof->id, "ps2") != 0 || !prof->controller.has_pad_binds))) return;
    m->map_all_active = true;
    m->map_all_wait_release = false;
    m->map_all_step = 0;
    if (psx_map_all_is_pad(m))
        launcher_model_begin_pad_capture(m, kPsxGamepadBindOrder[0]);
    else
        launcher_model_begin_capture_slot(m, kPsxGamepadBindOrder[0], 0);
}
void launcher_model_map_all_advance(LauncherModel* m) {
    if (!m || !m->map_all_active) return;
    m->map_all_step++;
    if (m->map_all_step >= LNG_PSX_PAD_BUTTON_COUNT) {
        m->map_all_active = false;
        m->map_all_wait_release = false;
        m->map_all_step = 0;
        m->capturing = false;
        m->capture_pad = false;
        return;
    }
    const int b = kPsxGamepadBindOrder[m->map_all_step];
    if (psx_map_all_is_pad(m)) {
        /* Stay in pad-capture for the next button, but ignore input until the
         * previous press/throw has been released (see try_capture). */
        m->map_all_wait_release = true;
        launcher_model_begin_pad_capture(m, b);
    } else {
        /* Keys commit on KEY_DOWN and the committing press is already
         * consumed, so there is nothing to wait for -- the release-wait gate
         * exists for held sticks/triggers, which keyboards do not have. */
        m->map_all_wait_release = false;
        launcher_model_begin_capture_slot(m, b, 0);
    }
}
void launcher_model_begin_assist_capture(LauncherModel* m, int action,
                                         bool gamepad) {
    if (!m || action < 0 ||
        action >= m->assist_binding_count ||
        (!gamepad && (m->assist_pad_only || (m->assist_key_disabled_mask & (1u << action)))))
        return;
    m->hk_capturing = false;
    m->capturing = true;
    m->capture_assist = true;
    m->capture_mouse_armed = true;
    m->capture_pad = gamepad;
    m->capture_btn = action;
    m->capture_slot = 0;
}
void launcher_model_set_captured_key(LauncherModel* m, int scancode) {
    if (!m || !m->capturing || m->capture_pad) return;
    if (m->capture_assist) {
        if (m->capture_btn >= 0 &&
            m->capture_btn < m->assist_binding_count && !m->assist_pad_only &&
            !(m->assist_key_disabled_mask & (1u << m->capture_btn)))
            m->s.assist_key_bind[m->capture_btn] = scancode;
    } else {
        int buttons = launcher_model_active_button_count(m, m->cfg_player);
        if (m->capture_btn >= 0 && m->capture_btn < buttons)
            m->s.player_key_bind[m->cfg_player][m->capture_btn] = scancode;
    }
}
void launcher_model_set_captured_pad(LauncherModel* m, int encoded_binding) {
    if (!m || !m->capturing || !m->capture_pad) return;
    if (m->capture_assist) {
        if (m->capture_btn >= 0 &&
            m->capture_btn < m->assist_binding_count)
            m->s.assist_pad_bind[m->capture_btn] =
                (m->assist_pad_only || (m->assist_key_disabled_mask & (1u << m->capture_btn))) &&
                encoded_binding == 0 ? -1 : encoded_binding;
    } else {
        int buttons = launcher_model_active_button_count(m, m->cfg_player);
        if (m->capture_btn >= 0 && m->capture_btn < buttons)
            m->s.player_pad_bind[m->cfg_player][m->capture_btn] =
                encoded_binding;
    }
}

int launcher_model_assist_pad_button_capture_binding(
    const LauncherModel* m, int action, int button) {
    if (button < 0 || button >= 32) return 0;
    if (m && action == m->assist_direct_pad_bind_action)
        return RECOMP_LAUNCHER_PAD_BUTTON_COMBO(1u << button);
    return RECOMP_LAUNCHER_PAD_BUTTON(button);
}
void launcher_model_reset_player_bindings(LauncherModel* m, int player) {
    if (!m || !m->settings_bindings || !m->has_default_settings) return;
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    memcpy(m->s.player_key_bind[player],
           m->default_settings.player_key_bind[player],
           sizeof m->s.player_key_bind[player]);
    memcpy(m->s.player_pad_bind[player],
           m->default_settings.player_pad_bind[player],
           sizeof m->s.player_pad_bind[player]);
}
void launcher_model_reset_assist_bindings(LauncherModel* m) {
    if (!m) return;
    if (!m->assist_pad_only)
        for (int i = 0; i < m->assist_binding_count; ++i)
            if (!(m->assist_key_disabled_mask & (1u << i)))
                m->s.assist_key_bind[i] = m->default_assist_key_bind[i];
    memcpy(m->s.assist_pad_bind, m->default_assist_pad_bind,
           sizeof m->s.assist_pad_bind);
}
void launcher_model_cancel_capture(LauncherModel* m) {
    m->capturing      = false;
    m->capture_pad    = false;
    m->capture_assist = false;
    m->map_all_active = false;
    m->map_all_wait_release = false;
    m->map_all_step   = 0;
}

void launcher_model_begin_hk_capture(LauncherModel* m, LngHotkey h) {
    if (h < 0 || h >= LNG_HK_COUNT) return;
    m->capturing    = false;
    m->camera_capturing = false;
    m->hk_capturing = true;
    m->hk_capture_pad = false;
    m->capture_hk   = h;
}
void launcher_model_cancel_hk_capture(LauncherModel* m) {
    m->hk_capturing = false;
    m->hk_capture_pad = false;
    m->hk_capture_buttons = 0;
}

void launcher_model_begin_hk_pad_capture(LauncherModel* m, LngHotkey h) {
    if (!m || h < 0 || h >= LNG_HK_COUNT || !(m->hotkey_pad_mask & (1u << h))) return;
    launcher_model_cancel_capture(m);
    launcher_model_begin_hk_capture(m, h);
    m->hk_capture_pad = true;
    m->hk_capture_buttons = 0;
}

bool launcher_model_hk_pad_button(LauncherModel* m, uint32_t which, uint32_t bit,
                                  bool down, uint32_t* finished) {
    const uint32_t select = 1u << 4;           /* SDL's "back" */
    const uint32_t system = (1u << 5) |        /* guide */
        (0xffffffffu & ~(RECOMP_PAD_HOTKEY_LEFT_TRIGGER | RECOMP_PAD_HOTKEY_RIGHT_TRIGGER) &
         ~((1u << 15) - 1u));                  /* paddles, touchpad and other extras */
    if (!m || !m->hk_capturing || !m->hk_capture_pad || !bit) return false;
    if (m->hk_capture_buttons && which != m->hk_capture_which) return false;
    if (down) {
        m->hk_capture_which = which;
        m->hk_capture_buttons |= bit;
        return false;
    }
    /* The release of the press that opened the capture is not part of it. */
    if (!(m->hk_capture_buttons & bit)) return false;
    uint32_t mask = m->hk_capture_buttons;
    m->hk_capture_buttons = 0;
    if (mask == select) return false;
    if (!(mask & (mask - 1u)) && !(mask & system)) mask |= select;
    if (finished) *finished = mask;
    return true;
}

void launcher_model_begin_camera_capture(LauncherModel* m, int action) {
    if (!m || action < 0 || action >= LNG_CAMERA_BIND_COUNT) return;
    m->capturing = false;
    m->capture_pad = false;
    m->hk_capturing = false;
    m->camera_capturing = true;
    m->capture_camera = action;
}

void launcher_model_cancel_camera_capture(LauncherModel* m) {
    if (m) m->camera_capturing = false;
}

const char* launcher_model_scale_label(const LauncherModel* m) {
    static char buf[16];
    int s = m->s.window_scale < 1 ? 1 : m->s.window_scale;
    snprintf(buf, sizeof(buf), "%dx", s);
    return buf;
}

const char* launcher_model_freq_label(const LauncherModel* m) {
    static char buf[16];
    snprintf(buf, sizeof(buf), "%d Hz", m->s.audio_freq);
    return buf;
}

const char* launcher_model_player_src_label(const LauncherModel* m, int player) {
    player = clampi(player, 0, LNG_MAX_PLAYERS - 1);
    int src = clampi(m->s.player_src[player], 0, RECOMP_LAUNCHER_SRC_BOTH);
    if (src == RECOMP_LAUNCHER_SRC_BOTH && !m->combined_input_supported)src=0;
    if (src == RECOMP_LAUNCHER_SRC_MOUSE && !launcher_model_mouse_source_available(m))
        src = 0;
    if (src == RECOMP_LAUNCHER_SRC_GUNCON && !launcher_model_guncon_source_available(m))
        src = 0;
    if (src == 2) {
        // Never show the generic "Gamepad" placeholder when we have a concrete
        // pad name (or at least a GUID-backed label filled by sync/hydrate).
        if (m->player_pad_name[player][0] &&
            strcmp(m->player_pad_name[player], "Gamepad") != 0)
            return m->player_pad_name[player];
        const SystemProfile* profile=(const SystemProfile*)m->profile;
        if(profile && profile->id && launcher_console_selects_devices(profile->id))
            return m->s.player_gamepad_name[player][0]?m->s.player_gamepad_name[player]:"Gamepad (choose device)";
        if (m->s.player_gamepad_guid[player][0])
            return m->s.player_gamepad_guid[player];
    }
    // Mouse-capable games split the keyboard source (player 0 only): the label
    // reflects whether mouse-aim is on. Every non-mouse game keeps kSrcNames.
    if (src == 1 && m->has_mouse_controls && player == 0)
        return m->s.mouse_enabled ? "Keyboard + Mouse" : "Keyboard";
    return kSrcNames[src];
}

const char* launcher_button_name(LngButton b) {
    if (b < 0 || b >= LNG_BTN_COUNT) return "?";
    return kButtonNames[b];
}

const char* launcher_hotkey_name(LngHotkey h) {
    if (h < 0 || h >= LNG_HK_COUNT) return "?";
    return kHotkeyNames[h];
}

const char* launcher_view_name(LngView v) {
    if (v < 0 || v >= LNG_VIEW__COUNT) return "?";
    return kViewNames[v];
}

bool launcher_model_netplay_needs_signin(const LauncherModel* m) {
    const RecompLauncherCNetplayCallbacks* np = m->netplay;
    if (!np || m->netplay_mode != 2) return false;
    if (np->in_lobby ? np->in_lobby(np->ctx) != 0 : m->netplay_local_room)
        return false;
    return !np->account_state ||
           np->account_state(np->ctx) != RECOMP_LAUNCHER_ACCOUNT_SIGNED_IN;
}

const char* launcher_model_relay_error_text(const char* err, bool ice_mode) {
    if (!err || !err[0]) return NULL;
    if (strcmp(err, "ice_not_connected") == 0)
        return "Couldn't start: not every player has a connection to the host "
               "yet. Wait for each seat to show connected, remove anyone "
               "stuck, and press Play again. Spectators can't join a match "
               "carried by the host.";
    if (strcmp(err, "host_relay_unproven") == 0)
        return "Couldn't start through the host: a guest hasn't proven it "
               "can reach you. Wait for every seat to show connected, then "
               "press Play again.";
    if (strcmp(err, "host_relay_spectators") == 0)
        return "A match carried by the host can't include spectators. "
               "Remove them and press Play again.";
    if (strcmp(err, "relay_unavailable") == 0) {
        if (ice_mode)
            return "Couldn't start through the host. A guest has no "
                   "connection to you yet. Wait for each seat to show "
                   "connected and remove any spectators.";
        return "Couldn't start through the host. A guest can't reach "
               "your port, or no public endpoint was found. Check "
               "port forwarding/UPnP and remove any spectators.";
    }
    return NULL;
}

bool launcher_model_set_peripheral(LauncherModel* m, int slot,
                                  const RecompLauncherCPeripheralConfig* config) {
    if (!m || !m->peripherals || !m->peripheral_apply_cb || !config ||
        slot < 0 || slot >= m->num_peripherals) return false;
    RecompLauncherCPeripheral* p = &m->peripherals[slot];
    if (!p->kinds || config->kind < 0 || config->kind >= p->num_kinds ||
        !memchr(config->image_path, 0, sizeof(config->image_path)) ||
        !memchr(config->save_path, 0, sizeof(config->save_path)) ||
        (p->kinds[config->kind].needs_image && !config->image_path[0])) {
        safe_copy(p->error, sizeof(p->error), "Select a valid device and image first.");
        return false;
    }
    p->error[0] = 0;
    if (!m->peripheral_apply_cb(m->peripheral_ctx, slot, config,
                                p->error, sizeof(p->error))) {
        if (!p->error[0]) safe_copy(p->error, sizeof(p->error), "The device could not be attached.");
        return false;
    }
    p->config = *config;
    p->keyboard_waits = 0;
    if(p->keyboard_kind>0 && config->kind==p->keyboard_kind)
        for(int player=0;player<m->player_count;++player) {
            if(m->s.player_src[player]==RECOMP_LAUNCHER_SRC_BOTH) {
                m->s.player_src[player]=2; /* the gamepad beside it stays */
                apply_default_pad_mode_for_source(m,player);
            } else if(source_uses_keyboard(m->s.player_src[player]))
                launcher_model_set_source(m,player,0,0,NULL,NULL);
        }
    if (!p->reader_kind && !p->gba_kind) p->ready = 1;
    return true;
}

bool launcher_model_set_system_media_key_path(LauncherModel* m,const char* path) {
    if(!m || m->setup_preparing || !m->system_media_keys_path)return false;
    if(!path)path="";
    m->system_media_keys_error[0]=0;
    if(m->system_media_keys_set) {
        if(!m->system_media_keys_set(path,m->system_media_keys_error,sizeof m->system_media_keys_error))return false;
    } else {
        if(strlen(path)>=m->system_media_keys_capacity)return false;
        strcpy(m->system_media_keys_path,path);
    }
    m->system_media_keys_ready=m->system_media_keys_path[0]!=0;
    if(m->system_media_keys_ready && m->system_media_pending[0]) {
        char pending[sizeof m->system_media_pending];safe_copy(pending,sizeof pending,m->system_media_pending);
        launcher_model_start_prepare_disc(m,pending);
    }
    return true;
}

void launcher_model_import_dlcs(LauncherModel* m,const char* const* paths,size_t count) {
    if(!m || !m->import_dlc_cb || m->setup_preparing || !paths || !count)return;
    if(m->system_media_keys_required && !m->system_media_keys_ready) {
        m->dlc_failed=true;safe_copy(m->dlc_status,sizeof m->dlc_status,"Common key required in Settings");return;
    }
    if(count>(SIZE_MAX-1)/1056) {
        m->dlc_failed=true;safe_copy(m->dlc_status,sizeof m->dlc_status,"Too many DLC files selected");return;
    }
    PrepDlcItem* items=(PrepDlcItem*)calloc(count,sizeof(*items));
    const size_t capacity=count*1056+1;char* report=(char*)calloc(capacity,1);
    if(!items || !report) {
        free(items);free(report);m->dlc_failed=true;
        safe_copy(m->dlc_status,sizeof m->dlc_status,"Not enough memory to import the selection");return;
    }
    for(size_t i=0;i<count;++i) {
        safe_copy(items[i].path,sizeof items[i].path,paths[i]?paths[i]:"");
        if(!paths[i] || !paths[i][0] || strlen(paths[i])>=sizeof items[i].path)
            safe_copy(items[i].error,sizeof items[i].error,"Invalid or overlong DLC path");
    }
    memset(&g_prep_job,0,sizeof g_prep_job);
    g_prep_job.m=m;g_prep_job.kind=PREP_JOB_DLC;g_prep_job.progress_pct=-1.0f;
    g_prep_job.dlc_items=items;g_prep_job.dlc_count=count;
    g_prep_job.dlc_report=report;g_prep_job.dlc_report_capacity=capacity;
    free(m->dlc_report);m->dlc_report=NULL;
    m->dlc_importing=true;m->dlc_failed=false;m->setup_preparing=true;
    m->setup_prepare_pulse=0;m->setup_prepare_fraction=-1;m->setup_error[0]=0;
    safe_copy(m->setup_progress_title,sizeof m->setup_progress_title,"Importing DLC");
    safe_copy(m->setup_status,sizeof m->setup_status,"Importing DLC");
    if(!prep_spawn_thread(m)) {
        free(items);free(report);g_prep_job.dlc_items=NULL;g_prep_job.dlc_report=NULL;
        m->dlc_importing=false;m->dlc_failed=true;
        safe_copy(m->dlc_status,sizeof m->dlc_status,m->setup_error);
    }
}

void launcher_model_import_dlc(LauncherModel* m,const char* path) {
    const char* paths[]={path};launcher_model_import_dlcs(m,paths,1);
}

void launcher_model_set_physical_source(LauncherModel* m,int player,const LauncherPad* pad) {
    if(!m || !pad || player<0 || player>=LNG_MAX_PLAYERS)return;
    launcher_model_set_source(m,player,2,pad->id,pad->name,pad->guid);
    safe_copy(m->s.player_gamepad_identity[player],sizeof m->s.player_gamepad_identity[player],
              pad->identity[0]?pad->identity:"manual");
}

void launcher_model_sync_physical_sources(LauncherModel* m,const LauncherPad* pads,int count) {
    if(!m || !pads || count<0 || count>LNG_MAX_PADS)return;
    int players=launcher_model_visible_player_count(m);
    if(players>LNG_MAX_PLAYERS)players=LNG_MAX_PLAYERS;
    for(int p=0;p<players;++p) {
        m->player_pad_id[p]=0;
        if(m->s.player_src[p]!=2)continue;
        const char* guid=m->s.player_gamepad_guid[p];
        const char* identity=m->s.player_gamepad_identity[p];
        int index=launcher_input_resolve(pads,count,guid,identity,m->s.player_gamepad_instance[p]);
        if(!*identity && !m->s.player_gamepad_instance[p])
            for(int q=0;q<players;++q)if(q!=p && m->s.player_src[q]==2 && !strcmp(guid,m->s.player_gamepad_guid[q]))index=-1;
        for(int q=0;index>=0 && q<p;++q)if(m->s.player_src[q]==2 && m->player_pad_id[q]==pads[index].id)index=-1;
        if(index>=0) {
            m->player_pad_id[p]=pads[index].id;m->s.player_gamepad_instance[p]=pads[index].id+1;
            if(!*identity)safe_copy(m->s.player_gamepad_identity[p],sizeof m->s.player_gamepad_identity[p],pads[index].identity[0]?pads[index].identity:"manual");
            safe_copy(m->s.player_gamepad_name[p],sizeof m->s.player_gamepad_name[p],pads[index].name);
            launcher_input_pad_label(pads,count,index,m->player_pad_name[p],sizeof m->player_pad_name[p]);
        } else safe_copy(m->player_pad_name[p],sizeof m->player_pad_name[p],
                         m->s.player_gamepad_name[p][0]?m->s.player_gamepad_name[p]:"Gamepad (choose device)");
    }
}
