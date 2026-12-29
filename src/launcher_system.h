// launcher_system.h — SystemProfile aggregator: one row per console.
//
// The TYPES (SystemProfile + its module specs) live in
// src/common/launcher_system_types.h; each BUILT-OUT console's row lives in
// its own unit under src/consoles/<id>/<id>_profile.h (pad vocabulary +
// panel composition + profile row + ABI capability defaults, one file per
// console). This header aggregates them and provides the by-id / inference
// lookups, plus stub rows for consoles nobody ships on yet.
//
// Adding a system = adding src/consoles/<id>/<id>_profile.h (copy a built-out
// console — PSX is the deep-surface model, GBA the cartridge-handheld model),
// including it here, and registering it in the two lookups below + the
// dispatch in src/launcher_profile.h. Nothing else in the core changes.
//
// ---- how a game's SystemProfile is chosen -----------------------------------
// The public C ABI (RecompLauncherCGameInfo, recomp_launcher.h) is NOT changed
// by this refactor — hosts keep calling launcher_profile_apply(name, gi) (or
// hand-building `gi`) exactly as before, and that keeps writing the same ABI
// capability flags it always has. launcher_system_infer() below derives the
// matching SystemProfile FROM those already-set ABI fields (primarily
// `platform`, with a capability-flag fallback for callers that build `gi` by
// hand without going through launcher_profile_apply). launcher_model_init()
// calls it once and caches the result on the model so panels never re-infer.

#ifndef LAUNCHER_NG_SYSTEM_H
#define LAUNCHER_NG_SYSTEM_H

#include "launcher_system_types.h"

#include "consoles/snes/snes_profile.h"
#include "consoles/psx/psx_profile.h"
#include "consoles/ps2/ps2_profile.h"
#include "consoles/ps3/ps3_profile.h"
#include "consoles/psp/psp_profile.h"
#include "consoles/psvita/psvita_profile.h"
#include "consoles/gba/gba_profile.h"
#include "consoles/n64/n64_profile.h"
#include "consoles/nes/nes_profile.h"
#include "consoles/genesis/genesis_profile.h"
#include "consoles/gb/gb_profile.h"
#include "consoles/nds/nds_profile.h"
#include "consoles/gamecube/gamecube_profile.h"
#include "consoles/wii/wii_profile.h"
#include "consoles/wiiu/wiiu_profile.h"
#include "consoles/switch/switch_profile.h"
#include "consoles/3ds/3ds_profile.h"
#include "consoles/dreamcast/dreamcast_profile.h"
#include "consoles/xbox/xbox_profile.h"
#include "consoles/xbox360/xbox360_profile.h"
#include "consoles/vb/vb_profile.h"
#include "consoles/cdi/cdi_profile.h"
#include "consoles/3do/3do_profile.h"
#include "consoles/smsgg/smsgg_profile.h"
#include "consoles/saturn/saturn_profile.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- stub rows: identity only, minimal composition, NOT verified today --------
// These never get selected by launcher_system_infer() unless a host sets
// `platform` to exactly match (launcher_profile_apply already does, per name)
// — no game ships on these yet, so they render with the same minimal
// (legacy/SNES-shaped) settings surface as a safe default. Promoting a stub
// to a real console = moving it to src/consoles/<id>/ (see header comment).
#define LNG_STUB_PROFILE(ID, PLATFORM, ROM_NOUN)                                   \
    static const SystemProfile kSystemProfile_##ID = {                            \
        #ID, PLATFORM, NULL, ROM_NOUN,                                             \
        { kSnesPadButtons, LNG_SNES_PAD_BUTTON_COUNT, "pad.tga", NULL, NULL, 2, 0 },\
        { SAVE_NONE, 0, NULL },                                                    \
        { 1, 0, 1, 0, 0,0,0,0,0, 0,0,0,0,0, 0,0 },                                 \
        { 0, NULL },                                                               \
        LNG_HOTKEYS_ALL,                                                           \
        kPanelsDashboardCommon, kPanelsSettingsStub, kPanelsControllerCommon,      \
    }


#undef LNG_STUB_PROFILE

// Sega CD keeps the Genesis theme, input bridge, saves and video controls.
// Only its image verification differs. Model/profile selection runs on the
// window's UI thread; each translation unit retains its initialized view.
static inline const SystemProfile* launcher_system_segacd_profile(void) {
    static SystemProfile profile;
    static const char* const settings[] = { "system", "video", "audio", NULL };
    if (!profile.id) {
        profile = kSystemProfileGenesis;
        profile.platform = "SEGA CD";
        profile.rom_noun = "Disc";
        profile.verify.mode = 1;
        profile.verify.image_hash_only = 1;
        // The named BIOS picker lives in Settings > System. The card's
        // availability hides it for the BIOS-only title, which needs no donor.
        profile.panels_settings = settings;
    }
    return &profile;
}

// Consoles whose Input list names each connected controller as a device of its
// own, by its physical identity, and whose hosts keep the bindings.
static inline int launcher_console_selects_devices(const char* id) {
    return launcher_console_is_wii(id) || launcher_console_is_gamecube(id) || launcher_console_is_wiiu(id) ||
           launcher_console_is_switch(id);
}

// Resolve a SystemProfile by its short id ("psx", "snes", ...) — same names
// launcher_profile_apply() accepts. Returns NULL if unknown.
static inline const SystemProfile* launcher_system_by_id(const char* name) {
    if (!name || !name[0]) return NULL;
    if (launcher_console_is_psvita(name)) return &kSystemProfileVita;
    if (launcher_console_is_psp(name)) return &kSystemProfilePsp;
    if (launcher_console_is_saturn(name)) return &kSystemProfileSaturn;
    if (launcher_console_is_ps2(name)) return &kSystemProfilePs2;
    if (launcher_console_is_ps3(name)) return &kSystemProfilePs3;
    if (lps_streq_ci(name, "dreamcast-bios")) return &kSystemProfileDreamcastBios;
    if (launcher_console_is_psx(name))  return &kSystemProfilePsx;
    if (launcher_console_is_snes(name)) return &kSystemProfileSnes;
    if (launcher_console_is_gba(name))  return &kSystemProfileGba;
    if (launcher_console_is_n64(name))  return &kSystemProfileN64;
    if (launcher_console_is_nes(name))  return &kSystemProfileNes;
    if (launcher_console_is_genesis(name)) return &kSystemProfileGenesis;
    if (launcher_console_is_gbc(name))  return &kSystemProfileGbc;
    if (launcher_console_is_gb(name))   return &kSystemProfileGb;
    if (launcher_console_is_nds(name))  return &kSystemProfileNds;
    if (launcher_console_is_gamecube(name)) return &kSystemProfileGameCube;
    if (launcher_console_is_wii(name)) return &kSystemProfileWii;
    if (launcher_console_is_wiiu(name)) return &kSystemProfileWiiU;
    if (launcher_console_is_switch(name)) return &kSystemProfileSwitch;
    if (launcher_console_is_3ds(name))  return &kSystemProfile3ds;
    if (launcher_console_is_cdi(name))  return &kSystemProfileCdi;
    if (launcher_console_is_3do(name))  return &kSystemProfile3do;
    if (launcher_console_is_dreamcast(name)) return &kSystemProfileDreamcast;
    if (launcher_console_is_xbox(name)) return &kSystemProfileXbox;
    if (launcher_console_is_xbox360(name)) return &kSystemProfileXbox360;
    if (lps_streq_ci(name, "smsgg") || lps_streq_ci(name, "sms") || lps_streq_ci(name, "gg"))
        return &kSystemProfile_smsgg;
    if (lps_streq_ci(name, "vb") || lps_streq_ci(name, "virtualboy")) return &kSystemProfile_vb;
    return NULL;
}

// Infer the SystemProfile for a game built through the C ABI. Primary signal
// is `platform` (the same console-subtitle string launcher_profile_apply()
// already sets per system — a de facto system id already present in the ABI).
// Falls back to a capability-flag heuristic for hosts that hand-build
// RecompLauncherCGameInfo without a recognized platform string (matches
// today's ONLY two real capability shapes: the PSX "deep settings" surface,
// or the legacy/SNES-shaped minimal surface).
static inline const SystemProfile* launcher_system_infer(const RecompLauncherCGameInfo* gi) {
    if (gi && gi->platform && gi->platform[0]) {
        if (launcher_console_is_saturn(gi->platform)) return &kSystemProfileSaturn;
        if (lps_streq_ci(gi->platform, "PHILIPS CD-I")) return &kSystemProfileCdi;
        if (lps_streq_ci(gi->platform, "PLAYSTATION VITA")) return &kSystemProfileVita;
        if (lps_streq_ci(gi->platform, "PSP")) return &kSystemProfilePsp;
        if (lps_streq_ci(gi->platform, "PLAYSTATION 2")) return &kSystemProfilePs2;
        if (launcher_console_is_ps3(gi->platform)) return &kSystemProfilePs3;
        if (lps_streq_ci(gi->platform, "DREAMCAST BIOS")) return &kSystemProfileDreamcastBios;
        if (lps_streq_ci(gi->platform, "PLAYSTATION"))       return &kSystemProfilePsx;
        if (lps_streq_ci(gi->platform, "SUPER NINTENDO"))    return &kSystemProfileSnes;
        if (lps_streq_ci(gi->platform, "NINTENDO 64"))       return &kSystemProfileN64;
        // Both spellings: launcher_profile_apply_genesis sets "SEGA GENESIS";
        // "GENESIS" was the pre-buildout stub label (kept for host compat).
        if (lps_streq_ci(gi->platform, "SEGA GENESIS"))      return &kSystemProfileGenesis;
        if (lps_streq_ci(gi->platform, "GENESIS"))           return &kSystemProfileGenesis;
        // A 32X cartridge uses the same Genesis controllers and SRAM.
        if (lps_streq_ci(gi->platform, "SEGA 32X"))          return &kSystemProfileGenesis;
        if (lps_streq_ci(gi->platform, "SEGA CD"))           return launcher_system_segacd_profile();
        if (lps_streq_ci(gi->platform, "GAME BOY ADVANCE"))  return &kSystemProfileGba;
        // Both the built-out label and the old stub's "NINTENDO" resolve to
        // the NES row, so hosts built against the stub-era string keep working.
        if (lps_streq_ci(gi->platform, "NINTENDO ENTERTAINMENT SYSTEM"))
            return &kSystemProfileNes;
        if (lps_streq_ci(gi->platform, "NINTENDO"))          return &kSystemProfileNes;
        // The Famicom and its Disk System run on the NES row: the same pad and
        // host shape; the host names its media (GameInfo.rom_noun/rom_patterns).
        if (lps_streq_ci(gi->platform, "FAMICOM"))           return &kSystemProfileNes;
        if (lps_streq_ci(gi->platform, "FAMICOM DISK SYSTEM")) return &kSystemProfileNes;
        if (lps_streq_ci(gi->platform, "GAME BOY COLOR"))    return &kSystemProfileGbc;
        if (lps_streq_ci(gi->platform, "GAME BOY"))          return &kSystemProfileGb;
        if (lps_streq_ci(gi->platform, "NINTENDO DS"))       return &kSystemProfileNds;
        if (lps_streq_ci(gi->platform,"NINTENDO GAMECUBE")) return &kSystemProfileGameCube;
        if (lps_streq_ci(gi->platform,"NINTENDO WII")) return &kSystemProfileWii;
        if (lps_streq_ci(gi->platform,"NINTENDO WII U")) return &kSystemProfileWiiU;
        if (lps_streq_ci(gi->platform, "NINTENDO SWITCH"))   return &kSystemProfileSwitch;
        if (lps_streq_ci(gi->platform, "NINTENDO 3DS"))      return &kSystemProfile3ds;
        if (lps_streq_ci(gi->platform, "3DO"))               return &kSystemProfile3do;
        if (lps_streq_ci(gi->platform, "MASTER SYSTEM") ||
            lps_streq_ci(gi->platform, "GAME GEAR"))         return &kSystemProfile_smsgg;
        if (lps_streq_ci(gi->platform, "SEGA DREAMCAST"))    return &kSystemProfileDreamcast;
        if (launcher_console_is_xbox(gi->platform)) return &kSystemProfileXbox;
        if (launcher_console_is_xbox360(gi->platform)) return &kSystemProfileXbox360;
        if (lps_streq_ci(gi->platform, "VIRTUAL BOY"))       return &kSystemProfile_vb;
    }
    if (gi && (gi->pad_mode_supported || gi->has_window_size || gi->has_renderer ||
               gi->has_bios || gi->has_supersampling))
        return &kSystemProfilePsx;
    return &kSystemProfileSnes;   // default: today's minimal/legacy surface
}

#ifdef __cplusplus
}
#endif

#endif // LAUNCHER_NG_SYSTEM_H
