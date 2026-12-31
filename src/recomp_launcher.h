// recomp_launcher.h — C-callable entry point for the recomp-ui launcher.
//
// A host app's C main() can't speak the C++ Dear ImGui launcher internals
// directly, so this shim wraps it: it creates or borrows an SDL window, runs
// the launcher, maps a plain-C settings struct in/out, and releases its GL context —
// leaving the host to just seed/read the struct and pick up the chosen ROM
// path.

#ifndef RECOMP_LAUNCHER_H
#define RECOMP_LAUNCHER_H
#include "recomp_card_manager.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Mod support is framework-available but developer opt-in. The integration
 * helper defines this from its default-OFF RECOMP_UI_ENABLE_MODS CMake option.
 * Keep a source-level default for hosts that compile the launcher sources
 * without recomp_ui.cmake. The public provider ABI remains visible either way
 * so enabling the option never changes C struct layouts. */
#ifndef RECOMP_UI_ENABLE_MODS
#define RECOMP_UI_ENABLE_MODS 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Storage ceiling, not a default: each SystemProfile supplies its console
// ceiling and each game supplies num_players (for example SMW Co-op remains
// 2). Consoles/games with fewer players never touch the upper slots. Hosts
// that predate the widening only ever wrote [0]/[1], and their memset(0)
// leaves new slots in the same "none" state they had implicitly before.
// Every consumer compiles this header from source (submodule pin), so the
// layout change is absorbed by the consumer's normal rebuild on a pin bump.
#define RECOMP_LAUNCHER_MAX_PLAYERS 16
/* Host may #ifdef this when reading player_gamepad_guid[] from settings. */
#define RECOMP_LAUNCHER_HAS_PLAYER_GAMEPAD_GUID 1
/* player_src value 3: the port holds a mouse device driven by the host
 * pointer (PSX: the Sony PS1 Mouse). Offered only by profiles that support it
 * (launcher_model_mouse_source_available); hosts #ifdef the macro so an older
 * launcher is never handed a value it would clamp to Gamepad. */
#define RECOMP_LAUNCHER_HAS_MOUSE_SOURCE 1
#define RECOMP_LAUNCHER_HAS_NATIVE_MOUSE_CAP 1
#define RECOMP_LAUNCHER_HAS_NEGCON_MODE 1
#define RECOMP_LAUNCHER_PAD_MODE_NEGCON 3
/* pad_mode 4: a DualShock held in analog mode (no Analog-button toggle), the
 * per-seat form of a title's analog lock. Offered only when the host sets
 * RecompLauncherCGameInfo.has_analog_hold_mode. */
#define RECOMP_LAUNCHER_HAS_ANALOG_HOLD_MODE 1
#define RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD 4
#define RECOMP_LAUNCHER_HAS_GUNCON_SOURCE 1
#define RECOMP_LAUNCHER_SRC_GUNCON 4
#define RECOMP_LAUNCHER_HAS_NATIVE_PERIPHERAL_CAPS 1
#define RECOMP_LAUNCHER_SRC_MOUSE 3
/* Distinct from the pointer sources, used by hosts supporting both devices. */
#define RECOMP_LAUNCHER_SRC_BOTH 5
/* Host may #ifdef this when reading multitap_enabled from settings. */
#define RECOMP_LAUNCHER_HAS_MULTITAP_ENABLED 1
/* Host may #ifdef this when reading multitap_analog (DualShock-on-tap hack). */
#define RECOMP_LAUNCHER_HAS_MULTITAP_ANALOG 1
/* Host may #ifdef this when setting GameInfo.has_record_replay and reading
 * Settings.record_replay (the "Record replay" checkbox). */
#define RECOMP_LAUNCHER_HAS_RECORD_REPLAY 1
/* Host may #ifdef this when reading Settings.rewind_depth. */
#define RECOMP_LAUNCHER_HAS_REWIND_DEPTH 1
/* Host may #ifdef this when reading Settings.rewind_interval. */
#define RECOMP_LAUNCHER_HAS_REWIND_INTERVAL 1
/* Host may #ifdef this when reading Settings.rewind_enabled. */
#define RECOMP_LAUNCHER_HAS_REWIND_ENABLED 1
/* Host may #ifdef this when reading Settings.run_ahead. */
#define RECOMP_LAUNCHER_HAS_RUN_AHEAD 1
/* Host may #ifdef this when reading Settings.vsync. */
#define RECOMP_LAUNCHER_HAS_VSYNC 1
/* Host may #ifdef this when reading Settings.virtual_stylus. */
#define RECOMP_LAUNCHER_HAS_VIRTUAL_STYLUS 1
/* Host may #ifdef this when filling GameInfo.rom_revisions / rom_help /
 * rom_describe (RecompLauncherCRomRevision). */
#define RECOMP_LAUNCHER_HAS_ROM_REVISIONS 1
#define RECOMP_LAUNCHER_MAX_BINDINGS 24
#define RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS 16
#define RECOMP_LAUNCHER_HAS_MOD_RESOURCE_IMPORT 1

/* Portable encoding used by host-owned controller bindings. Button and axis
 * numbers are SDL's standard game-controller indices; zero remains unbound. */
#define RECOMP_LAUNCHER_PAD_BUTTON(code) (1 + (code))
#define RECOMP_LAUNCHER_PAD_AXIS(code, positive) \
    (100 + ((code) * 2) + ((positive) ? 1 : 0))
#define RECOMP_LAUNCHER_PAD_BUTTON_COMBO(mask) (1000 + (mask))
#define RECOMP_LAUNCHER_PAD_IS_BUTTON(value) ((value) > 0 && (value) < 100)
#define RECOMP_LAUNCHER_PAD_IS_AXIS(value) ((value) >= 100 && (value) < 1000)
#define RECOMP_LAUNCHER_PAD_IS_BUTTON_COMBO(value) ((value) >= 1000)
#define RECOMP_LAUNCHER_PAD_BUTTON_CODE(value) ((value) - 1)
#define RECOMP_LAUNCHER_PAD_AXIS_CODE(value) (((value) - 100) / 2)
#define RECOMP_LAUNCHER_PAD_AXIS_POSITIVE(value) (((value) - 100) & 1)
#define RECOMP_LAUNCHER_PAD_BUTTON_COMBO_MASK(value) ((value) - 1000)
#define RECOMP_LAUNCHER_HAS_PLAYER_GAMEPAD_INSTANCE 1

// N64 Transfer Pak slots — one per controller port.
#define RECOMP_LAUNCHER_MAX_TPAKS 4

/* Netplay lobby membership ceiling (party games up to 8). Players only. */
#define RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS 8
/* Spectator seats a host may open, a separate pool on top of the players --
 * so a full room can still be watched. */
#define RECOMP_LAUNCHER_NETPLAY_MAX_SPECTATORS 4

#define RECOMP_LAUNCHER_HAS_AUTOMATIC_QUALITY 1

typedef struct RecompLauncherCSettings RecompLauncherCSettings;

typedef struct RecompLauncherCNetplayLobby {
    char lobby_id[40];
    char name[64];
    char game_name[64];
    char game_version[32];
    int  player_count;
    int  max_slots;
    int  has_password;
    /* Round-trip ms to the lobby host; -1 when unknown / timed out. */
    int  latency_ms;
    /* 0 standard, 1 PSX-Link (browser badge; 0 when the server predates it). */
    int  lobby_kind;
    /* Host's country, ISO 3166-1 alpha-2 (e.g. "JP"), from the server's GeoIP
     * on the host's address. Empty when unknown, private, or LAN. */
    char host_country[4];
    /* Gallery, for the browser's Spectators column: allow_spectators 0 draws
     * "No"; otherwise "<spectator_count>/<max_spectators>". A backend that
     * predates the field leaves all three 0, which also reads as "No". */
    int  allow_spectators;
    int  max_spectators;
    int  spectator_count;
    /* 1 when latency_ms is a through-the-server estimate rather than a timed
     * direct link to the host (drawn with a "~"). 0 from a backend that
     * predates the field, which reads as measured. */
    int  latency_is_estimate;
} RecompLauncherCNetplayLobby;

/* One player connected to the lobby server, seated or just browsing -- the
 * browser's "players online" panel. */
typedef struct RecompLauncherCNetplayOnlinePlayer {
    char display_name[64];
    /* Opaque, stable id for the ACCOUNT behind this player; "" for a guest.
     *
     * Not a name and not a Discord identifier -- the server's own row key,
     * published precisely so a client can keep a list that survives the other
     * player reconnecting or renaming. Never render it; it is a key, not a
     * label. A guest has none, so a guest can only be muted for as long as
     * their connection lasts. */
    char account[40];

    char country[4];     /* alpha-2 from the server's GeoIP; "" unknown */
    char lobby_name[64]; /* room they are in; "" while browsing */
    int  in_lobby;
    int  hosting;
    int  is_local;       /* this client */
} RecompLauncherCNetplayOnlinePlayer;

typedef struct RecompLauncherCNetplayMember {
    int  slot;
    char display_name[64];
    /* Opaque, stable id for the ACCOUNT behind this player; "" for a guest.
     *
     * Not a name and not a Discord identifier -- the server's own row key,
     * published precisely so a client can keep a list that survives the other
     * player reconnecting or renaming. Never render it; it is a key, not a
     * label. A guest has none, so a guest can only be muted for as long as
     * their connection lasts. */
    char account[40];

    int  ready;
    int  is_host;
    /* Round-trip ms from the local peer *to* this seat; -1 unknown / self. */
    int  latency_ms;
    /* 1 when this row is the local client's seat (never show self-RTT). */
    int  is_local;
    /* Peer BIOS offer from set_ready (0 if legacy / missing). */
    int  bios_offer_valid;
    int  bios_can_scph1001;
    int  bios_prefer_openbios;
    /* 1 when this row is a spectator rather than a player. `slot` stays the
     * seat index to pass back to move_member / kick_member either way -- the
     * two roles share one index namespace, so the UI never has to translate.
     * Always 0 against a host that predates spectators. */
    int  is_spectator;
    /* Peer memory-card offer (append-only; 0 = legacy / not advertised).
     * memcard_has_card: a slot-1 card is enabled on that peer.
     * memcard_share: that peer opted in to bring it. Drawn on seat 2 (P2):
     * the match uses P2's card as its slot-2 card when P2 offers it AND the
     * host allows it (guest_memcard_get). */
    int  memcard_offer_valid;
    int  memcard_has_card;
    int  memcard_share;
    /* Country, ISO 3166-1 alpha-2, from the server's GeoIP on this peer's
     * address. Empty when unknown, private, or LAN. Drawn as a flag. */
    char country[4];
    /* Mod readiness against the lobby's plan (append-only), from this peer's
     * announced offer. Valid only when mod_readiness_valid: 0 for LAN/Direct
     * rooms, which carry no offer, and when there is no plan.
     *   mods_missing      plan packages the peer does not have
     *   mod_files_missing plan features it has the package for but has not
     *                     provided a required file (a source ROM) for
     *   mod_files_what    those features, ';'-separated "package/feature" */
    int  mod_readiness_valid;
    int  mods_missing;
    int  mod_files_missing;
    char mod_files_what[256];
} RecompLauncherCNetplayMember;

typedef struct RecompLauncherCNetplayNeedMod {
    char id[96];
    char version[32];
    char name[64];
    int  builtin;
    uint32_t size;
} RecompLauncherCNetplayNeedMod;

/* One entry of the lobby's host-authoritative mod plan, as seen by THIS
 * peer. `installed` is local: a guest missing a package still sees the row,
 * so it knows what to download instead of silently failing to seat. */
typedef struct RecompLauncherCNetplayLobbyMod {
    char id[96];
    char version[32];
    char name[64];
    int  installed;
    /* Why `installed` is 0 — "not installed" vs "does not match your game
     * image". Empty when installed. */
    char reason[96];
    int  builtin;
    uint32_t size;
    /* How the HOST has this package configured: the enabled features and the
     * option values it resolved them to, e.g. "localization language=en".
     *
     * Shown to guests because it is what they will actually run -- the host's
     * configuration is adopted before launch, so a guest reading its own local
     * settings here would be reading the wrong ones. Refreshed from the host's
     * published caps, so it tracks a host changing a dropdown without the
     * guest doing anything. Empty when the host published no configuration. */
    char options[192];
    /* The plan's enabled feature ids for this package, comma-separated
     * (append-only). A peer checks these against its own mod catalog to find
     * owner files (a source ROM) it still has to provide before the match. */
    char features[192];
} RecompLauncherCNetplayLobbyMod;

/* One lobby chat line, oldest first. Backends keep a short ring (the last
 * 64 or so); the UI redraws the whole ring every frame, so `seq` only has to
 * be monotonic so the UI can notice a new line and scroll to it. */
/* One automatch queue type, as the server advertises it. The caps summary is
 * a short human line the server builds ("Delay 2 - Rollback on"), NOT a
 * parsed settings blob: the launcher shows what the player is signing up for
 * and the server remains the only thing that writes match_caps. */
typedef struct RecompLauncherCNetplayRuleset {
    char id[48];
    char label[64];
    char caps_summary[128];
    /* Empty when the ruleset accepts any release. */
    char game_version[48];
    int  max_slots;
} RecompLauncherCNetplayRuleset;

/* The opponent offered at the accept gate. */
typedef struct RecompLauncherCNetplayFound {
    char handle[64];
    /* Discord @handle, shown small under the name -- display names are not
     * unique, so this is the disambiguator. Empty when unknown. */
    char username[64];
    /* ISO 3166-1 alpha-2, drawn as a flag. Empty when the server has none. */
    char country[4];
    char ruleset_label[64];
    /* Round-trip estimate through the relay, summed for both peers. <0 when
     * the server did not offer one. */
    int  est_rtt_ms;
    /* Seconds left to answer. Counts down; 0 means it is about to lapse. */
    int  accept_secs_left;
} RecompLauncherCNetplayFound;

typedef struct RecompLauncherCNetplayChatMessage {
    char     from[64];   /* display name; empty for a system line */
    /* The SERVER's id for this line. A report names this and never the text:
     * chat already passes through the server, so it has the words, and
     * letting a report carry them would let anyone compose a message,
     * attribute it to somebody, and have them sanctioned for words they never
     * typed. Empty when the server predates ids -- such a line simply cannot
     * be reported, because there is no agreed referent for it. */
    char     mid[40];
    /* Opaque, stable id for the ACCOUNT behind this player; "" for a guest.
     *
     * Not a name and not a Discord identifier -- the server's own row key,
     * published precisely so a client can keep a list that survives the other
     * player reconnecting or renaming. Never render it; it is a key, not a
     * label. A guest has none, so a guest can only be muted for as long as
     * their connection lasts. */
    char account[40];

    char     text[256];
    int      is_local;   /* sent by this client */
    int      is_system;  /* join/leave/notice, not a player */
    uint32_t seq;
} RecompLauncherCNetplayChatMessage;

#define RECOMP_LAUNCHER_HAS_SESSION_VARIANT 1
typedef struct RecompLauncherCNetplayLaunch {
    int      enabled;
    int      local_slot;
    /* Host PlayerInput index to sample for this peer. -1 = auto (prefer
     * dashboard P1 / NETPLAY card; else seat card; else sole assigned). */
    int      input_player;
    char     bind_hostport[64];
    char     peer_hostport[64];
    uint32_t session_id;
    int      input_delay;
    /* Rollback invent runway (P). Unused when rollback == 0. Clamped 2..16. */
    int      input_prediction;
    int      max_slots; /* lobby seat ceiling (2..RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS) */
    /* Seated players at launch — delay-sync slot_count. 0 = unknown / use max_slots. */
    int      player_count;
    /* Bit i = lobby seat i occupied at launch. 0 = treat all seats occupied.
     * Sparse rooms (moved seats) must set holes clear so netplay does not
     * wait on empty remotes. */
    uint32_t occupied_mask;
    /* Host match_caps: lobby UDP SFU star (0/1). Online WS start always
     * opens the SFU; this flag stays for launch/diagnostics. LAN/direct
     * keeps host-as-relay / P2P when unset. */
    int      force_input_relay;
    /* Host match_caps: Force TURN delay-floor hint (0/1). Online transport
     * is always lobby SFU (§108) — this no longer selects ICE relay. */
    int      force_turn;
    /* Host match_caps: rollback invent/episode path (0/1; lobby default on). */
    int      rollback;
    /* Lobby kind (match_caps.lobby_kind): 0 = standard; 1 = PSX-Link (two
     * consoles over the serial cable — 4 seats split into console A = {0,1}
     * and console B = {2,3}; each client runs its console visibly and drives
     * a headless follower for the other). Link behavior only engages when a
     * console-B seat is occupied at launch; otherwise the session degrades to
     * a standard lobby of the seated players. */
    int      lobby_kind;
    /* 1 when this client launches into the gallery: it runs the same
     * simulation from the same start and displays it, and contributes no
     * input to anybody. Its own controllers must not reach the guest.
     *
     * player_count / occupied_mask above stay PLAYERS ONLY. A spectator
     * counted there is a seat every peer waits on and nobody ever fills. */
    int      is_spectator;
    /* Spectator only: this client's slot in the input relay's namespace,
     * which is NOT local_slot (a lobby seat index) and NOT a player seat.
     * It sits at or above the relay's player count, which is what makes the
     * relay refuse to forward anything this peer sends.
     *
     * <= 0 with is_spectator set means the host published no relay base; the
     * engine must refuse to launch rather than fall back to a player slot. */
    int      spectator_wire_slot;
    /* 1 = seat 2 (P2) brings its own memory card this match: its local slot-1
     * card is uploaded to the host at launch and becomes every peer's slot-2
     * card. 0 = the host's slot choices only (default). Settled by the host
     * at start and delivered to every peer with the launch, so all peers
     * agree even if the toggle raced the start. */
    int      guest_memcard;
    /* 1 = the host watches from the gallery and still runs the match: it
     * holds session slot 0 with its pad muted (every host-only path keys on
     * slot 0), and player seats sit at lobby seat + 1. Settled by the server
     * at start; backends fold it into local_slot / occupied_mask. */
    int      host_spectates;
    /* Session slot -> controller port, when slot_port_valid. The lobby host
     * is always session slot 0 (the sim authority every host-only path keys
     * on) whatever seat it holds; the other players follow in lobby-seat
     * order; each drives the port of its LOBBY seat, so the game sees a
     * player where the lobby seated them. -1 = no port (a host in the
     * gallery). Without it, session slot == lobby seat == port. */
    int      slot_port_valid;
    int      slot_port[RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS + 1];
    /* Opaque engine-defined session hardware/rules selection, set by host. */
    int      session_variant;
    /* 1 = the launch said transport "host": the lobby server opened no relay;
     * the host carries the match on bind_hostport (the port it advertised and
     * held while the room waited) and every guest dials peer_hostport = that
     * endpoint. force_input_relay is 0. The host accepts the first packet (2
     * seats) or runs recomp-net's LAN hub (3+). 0 = the server's relay (SFU)
     * or a LAN / direct room. recomp-ui docs/HOST_NETPLAY.md "Host relay". */
    int      transport_host;
    /* 1 = the launch said transport "host" AND relay_via "ice" (host-as-relay
     * over ICE). transport_host is ALSO 1 in that case, so test this first.
     * No port is bound and nothing is dialled: bind_hostport is a placeholder
     * and peer_hostport is empty. The engine takes the connected ICE agents
     * from recomp-net (host: rnet_lobby_ice_take_hub + rnet_session_start_
     * ice_hub_adopt; guest: rnet_lobby_ice_take_guest_agent + rnet_session_
     * adopt_ice_agent) BEFORE rnet_lobby_clear_launch_pending(). 0 = legacy
     * endpoint relay, the server's relay, or LAN. */
    int      transport_ice_hub;
} RecompLauncherCNetplayLaunch;

/* Dense position of session slot `slot` in LOBBY-SEAT order: the rank of its
 * seat (slot_port[slot]) among the seats every player slot holds. A lobby
 * with seats 0, 1 and 3 taken yields positions 0, 1 and 2 for those seats --
 * what an engine whose players are machines on a bus with no holes (the GBA
 * link cable: parent = position 0, children 1..n-1) must number them by,
 * rather than by the sparse seat or by the host-first session slot.
 *
 * Slots are 0..player_count-1 (player_count <= 0 falls back to max_slots).
 * Without slot_port_valid, session slot == seat, and the rank is taken over
 * the occupied_mask seats instead (0 = all occupied). Returns -1 for a slot
 * outside the players or one with no seat (a host watching from the gallery,
 * slot_port -1). Pure; safe on any peer, every peer gets the same answer. */
#define RECOMP_LAUNCHER_HAS_NETPLAY_DENSE_POSITION 1
static inline int recomp_launcher_netplay_dense_position(
    const RecompLauncherCNetplayLaunch* l, int slot) {
    int n, i, seat, rank = 0;
    if (!l) return -1;
    n = l->player_count > 0 ? l->player_count : l->max_slots;
    if (n > RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS + 1)
        n = RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS + 1;
    if (slot < 0 || slot >= n) return -1;
    if (l->slot_port_valid) {
        seat = l->slot_port[slot];
        if (seat < 0) return -1;
        for (i = 0; i < n; ++i)
            if (l->slot_port[i] >= 0 && l->slot_port[i] < seat) ++rank;
        return rank;
    }
    if (l->occupied_mask == 0) return slot;
    if (slot >= 32 || !(l->occupied_mask & (1u << slot))) return -1;
    for (i = 0; i < slot; ++i)
        if (l->occupied_mask & (1u << i)) ++rank;
    return rank;
}

typedef struct RecompLauncherCNetplayLocalAddress {
    /* Numeric address advertised to clients, currently normally IPv4. */
    char address[64];
    /* User-facing interface name, for example "Wi-Fi" or "Ethernet". */
    char label[64];
} RecompLauncherCNetplayLocalAddress;

/* Engines test this to wire relay_host_get/set, relay_status and
 * RecompLauncherCNetplayLaunch.transport_host only against a recomp-ui that
 * has them (older pins compile the wiring out). */
#define RECOMP_LAUNCHER_HAS_HOST_RELAY 1
/* Present since RecompLauncherCNetplayLaunch.transport_ice_hub and
 * relay_via_ice_get/set were appended (host relay over ICE). */
#define RECOMP_LAUNCHER_HAS_HOST_RELAY_ICE 1

typedef struct RecompLauncherCNetplayCallbacks {
    void* ctx;
    /* Configuration and connection state are host-owned and may be persisted. */
    const char* (*default_url)(void* ctx);
    void (*set_lobby_url)(void* ctx, const char* url);
    int  (*connect)(void* ctx);
    int  (*connected)(void* ctx);
    void (*pump)(void* ctx);
    void (*set_player_name)(void* ctx, const char* name);
    const char* (*player_name)(void* ctx);
    /* list_* merges remote server lobbies with any same-machine LAN registry
     * row. Hosts advertise to exactly one channel (see create lan_only). */
    void (*request_list)(void* ctx);
    int  (*list_count)(void* ctx);
    int  (*list_get)(void* ctx, int index, RecompLauncherCNetplayLobby* out);
    /* Address discovery used by the Host Lobby modal. */
    int  (*local_ip)(void* ctx, char* out, size_t out_len);
    int  (*external_ip)(void* ctx, char* out, size_t out_len);
    /* Lobby operations return 0 when the request was accepted.
     * create: host_endpoint is in/out (capacity >= 64). recomp-ui applies the
     * universal UDP port policy before calling this — LAN keeps the exact port
     * (UI blocks create when busy); online may already have rewritten the port
     * to the first free value in preferred..preferred+31. Hosts should publish
     * the given endpoint as-is. Returns -4 only as a defensive fallback when
     * the host itself cannot use the port (UI surfaces the same messages).
     * lan_only != 0: publish only the local LAN registry (no lobby server).
     * lan_only == 0: publish only on the lobby server (no LAN registry). */
    /* max_slots: 2..RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS, clamped by the host
     * to the game's supported player count. */
    int  (*create)(void* ctx, const char* lobby_name, char* host_endpoint,
                   const char* password, const RecompLauncherCSettings* settings,
                   int lan_only, int max_slots);
    /* join: guest_bind is in/out (capacity >= 64). recomp-ui applies the
     * universal guest UDP bind policy before calling — prefer 7778, then
     * 7778+1 .. +31, written as "0.0.0.0:<port>". Hosts should advertise that
     * bind on the lobby join (never rewrite to :0). Engines may still normalize
     * NULL/empty/host:0 as a defensive fallback. */
    int  (*join)(void* ctx, const char* lobby_id, const char* password,
                 char* guest_bind);
    int  (*leave)(void* ctx);
    int  (*in_lobby)(void* ctx);
    int  (*is_host)(void* ctx);
    int  (*member_count)(void* ctx);
    int  (*member_get)(void* ctx, int index, RecompLauncherCNetplayMember* out);
    int  (*move_member)(void* ctx, int from_slot, int to_slot);
    int  (*local_ready)(void* ctx);
    int  (*all_ready)(void* ctx);
    int  (*set_ready)(void* ctx, int ready);
    int  (*request_start)(void* ctx, const RecompLauncherCSettings* settings);
    /* All peers launch only after the host's start request becomes pending. */
    int  (*launch_pending)(void* ctx);
    void (*clear_launch_pending)(void* ctx);
    int  (*fill_launch)(void* ctx, RecompLauncherCNetplayLaunch* out);
    /*
     * Optional multi-interface address discovery. Called with indices starting
     * at zero until it returns 0. The launcher clears out before each call;
     * address must be non-empty on success and label may be empty. Append-only
     * for compatibility with positional callback-table initializers; local_ip
     * remains the fallback.
     */
    int  (*local_address_get)(void* ctx, int index,
                              RecompLauncherCNetplayLocalAddress* out);
    /* Host-only: remove the player in `slot` (not the host). Optional. */
    int  (*kick_member)(void* ctx, int slot);
    /* Optional: latest lobby error code (need_players, missing_endpoints, …).
     * Cleared by the host after the UI reads it, or when a later op succeeds. */
    const char* (*last_error)(void* ctx);
    void (*clear_last_error)(void* ctx);
    /* Optional host waiting-room settings. input_delay is frames, clamped 2..20. */
    int  (*input_delay_get)(void* ctx);
    int  (*input_delay_set)(void* ctx, int delay_frames);
    /* Optional: lobby UDP SFU preference (0/1). Online start always SFU;
     * LAN/direct may clear this for host-as-relay. */
    int  (*force_input_relay_get)(void* ctx);
    int  (*force_input_relay_set)(void* ctx, int force);
    /* Optional: current room seat ceiling (2..RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS).
     * 0 when not in a lobby / unknown. Prefer this over game num_players. */
    int  (*lobby_max_slots)(void* ctx);
    /* Optional: host Force TURN delay-floor hint (0/1). Server lobbies only;
     * published in match_caps.force_turn. Does not change online transport. */
    int  (*force_turn_get)(void* ctx);
    int  (*force_turn_set)(void* ctx, int force);
    /* Optional: host Rollback (0/1). Published in match_caps.rollback;
     * peers apply via PSX_NET_MODE / launch.rollback. Lobby default on. */
    int  (*rollback_get)(void* ctx);
    int  (*rollback_set)(void* ctx, int enable);
    /* Optional host invent runway (P), frames, clamped 2..16. Rollback only. */
    int  (*input_prediction_get)(void* ctx);
    int  (*input_prediction_set)(void* ctx, int prediction_frames);
    /* Optional: DualShock-on-multitap-tap hack (0/1). Host publishes in
     * match_caps.multitap_analog; peers apply at match start. */
    int  (*multitap_analog_get)(void* ctx);
    int  (*multitap_analog_set)(void* ctx, int enable);
    /* Optional: 1 while lobby DNS/TCP/WS upgrade runs off-thread. */
    int  (*connecting)(void* ctx);
    /* Optional pre-join missing-mod handshake. Join returns last_error
     * "need_mods" without seating; the peer is prompted to download. */
    int  (*need_mods_count)(void* ctx);
    int  (*need_mods_get)(void* ctx, int index, RecompLauncherCNetplayNeedMod* out);
    int  (*need_mods_can_transfer)(void* ctx);
    int  (*mod_xfer_start)(void* ctx);
    void (*mod_xfer_cancel)(void* ctx);
    /* -1 idle, -2 fail, 0..100 in flight. */
    int  (*mod_xfer_progress)(void* ctx);
    int  (*mod_xfer_failed)(void* ctx, char* err, size_t err_cap);
    /* Optional PSX-Link lobby type (append-only: positional initializers).
     * link_lobby_supported: 1 when this title offers the PSX-Link kind
     * (game.toml [netplay] link_lobby). lobby_kind_get/set: host-side kind
     * for the room being created / currently joined (0 standard, 1 link). */
    int  (*link_lobby_supported)(void* ctx);
    int  (*lobby_kind_get)(void* ctx);
    int  (*lobby_kind_set)(void* ctx, int kind);
    /* Optional (append-only): re-publish the host's match capabilities —
     * including the required-mod plan built from the currently enabled mod
     * features — to the lobby right now. The lobby Mods picker calls this
     * after every toggle so peers see the host's plan without waiting for an
     * unrelated settings change. No-op for guests. */
    void (*push_match_caps)(void* ctx);
    /* Optional (append-only): the lobby's required mod plan as seen by this
     * peer, live (works after seating, unlike the join-time need_mods flow).
     * lobby_mods_missing counts entries this peer does not have installed;
     * lobby_mods_download asks the host to send them over the lobby's mod
     * transfer channel (0 = started, <0 = unavailable). */
    int  (*lobby_mods_count)(void* ctx);
    int  (*lobby_mods_get)(void* ctx, int index,
                           RecompLauncherCNetplayLobbyMod* out);
    int  (*lobby_mods_missing)(void* ctx);
    int  (*lobby_mods_download)(void* ctx);
    /* Optional (append-only): would lobby_mods_download actually start a
     * transfer right now? 1 yes, 0 no. Asked BEFORE the button is drawn, so a
     * peer is never offered a download that cannot happen.
     *
     * This is a question about the current state, not about the build. The
     * lobby server grants a mod-transfer channel only to a peer it REFUSED to
     * seat (`pending_mod_lobby` is set on the need_mods rejection and cleared
     * the moment the peer is seated), so a peer that is already sitting in the
     * lobby has no channel even in a build that fully implements transfers —
     * mod_xfer_start would come back `need_mods`. That is the case this panel
     * shows when the host edits the plan mid-lobby.
     *
     * Absent (NULL) means "unknown": the button is drawn and the answer comes
     * from lobby_mods_download's return, which is how it behaved before. */
    int  (*lobby_mods_can_download)(void* ctx);
    /* Optional (append-only): per-row transfer, so a peer can pull one package
     * without re-fetching the ones it already has.
     *   lobby_mods_download_one : start row `index`; 0 started, <0 not started
     *   lobby_mods_progress_one : -1 idle, -2 failed, 0..100 in flight
     * A row's button is drawn only when lobby_mods_can_download says yes AND
     * the row is not installed, so neither call is a way to ask "is this
     * possible" -- that question has its own callback above. */
    int  (*lobby_mods_download_one)(void* ctx, int index);
    int  (*lobby_mods_progress_one)(void* ctx, int index);
    /* Optional (append-only): seat self-service. A player may move ITSELF to
     * a free seat; taking a seat somebody occupies requires that player's
     * consent, so it is a request/approve exchange rather than a move.
     *   seat_move_self(to)      : 0 ok, <0 refused (occupied/unsupported)
     *   seat_swap_request(to)   : ask the player in `to` to trade seats
     *   seat_swap_incoming(...) : 1 when somebody asked THIS player to trade;
     *                             fills their display name and seat
     *   seat_swap_respond(ok)   : answer the incoming request
     *   seat_swap_outgoing(...) : 0 idle, 1 waiting, 2 accepted, -1 declined
     *   seat_swap_clear()       : drop a finished outgoing result */
    int  (*seat_move_self)(void* ctx, int to_slot);
    int  (*seat_swap_request)(void* ctx, int target_slot);
    int  (*seat_swap_incoming)(void* ctx, char* who, size_t who_cap,
                               int* from_slot);
    int  (*seat_swap_respond)(void* ctx, int accept);
    int  (*seat_swap_outgoing)(void* ctx);
    void (*seat_swap_clear)(void* ctx);

    /* ---- spectators -----------------------------------------------------
     * Optional, and every one of them reports "no gallery" against a host or
     * server that predates the feature -- so the UI gates its whole spectator
     * section on lobby_allow_spectators() and otherwise renders as before.
     *
     * A spectator watches the match in sync and cannot affect it. The relay
     * enforces that; the launcher only has to stop offering it a controller.
     *
     *   allow_spectators_get/set : host toggle, applied on the NEXT create
     *   lobby_allow_spectators   : what the CURRENT lobby actually has
     *   lobby_max_spectators     : gallery seat count (0 = none)
     *   lobby_spectator_count    : occupied gallery seats
     *   local_is_spectator       : 1 when this client is watching
     *   spectator_slot           : seat index for gallery position `index`,
     *                              to pass to move_member / kick_member;
     *                              <0 when out of range.
     *
     * Moving between the tables is move_member(from_slot, to_slot) with a
     * seat index from either side -- there is no separate promote/demote
     * call, because a promotion IS a move and giving it its own path is how
     * the two end up behaving differently. */
    int  (*allow_spectators_get)(void* ctx);
    int  (*allow_spectators_set)(void* ctx, int allow);
    int  (*lobby_allow_spectators)(void* ctx);
    int  (*lobby_max_spectators)(void* ctx);
    int  (*lobby_spectator_count)(void* ctx);
    int  (*local_is_spectator)(void* ctx);
    int  (*spectator_slot)(void* ctx, int index);
    /* ---- bring-your-own memory card (PSX) ------------------------------
     * Optional (append-only).
     *   memcard_offer_set(has_card, share): publish THIS peer's offer.
     *       has_card = a slot-1 card is enabled locally (the UI knows; the
     *       backend does not read launcher state). share < 0 keeps the
     *       current opt-in; 0/1 sets it. Cheap to call every frame — the
     *       backend re-advertises only on change.
     *   guest_memcard_get()      : host's allow flag (1 unless the host
     *                              turned it off; host-authoritative).
     *   guest_memcard_set(allow) : host only; <0 refused otherwise.
     * Effective = seat-2 offer (has_card && share) && host allow. */
    int  (*memcard_offer_set)(void* ctx, int has_card, int share);
    int  (*guest_memcard_get)(void* ctx);
    int  (*guest_memcard_set)(void* ctx, int allow);
    /* ---- lobby chat --------------------------------------------------
     * Optional (append-only). Everyone seated (players and spectators) sees
     * every line. chat_send returns 0 when the line was accepted; the line
     * shows up through chat_get once the room has it (online: the server's
     * echo, so order is the server's; LAN: the host's relay), so the UI
     * never appends locally. chat_count/chat_get read the backend's ring,
     * oldest first; the ring is cleared on join/leave. */
    int  (*chat_send)(void* ctx, const char* text);
    int  (*chat_count)(void* ctx);
    int  (*chat_get)(void* ctx, int index, RecompLauncherCNetplayChatMessage* out);
    /* Optional (append-only): 1 when this backend can run the match with the
     * host seated in the gallery (host_spectates above). The UI lets the host
     * drag itself into the spectator table only when this says yes. */
    int  (*host_can_spectate)(void* ctx);

    /* ---- players online (optional, append-only) --------------------------
     * Everyone connected to the lobby server (the `players` array the server
     * sends with each lobby_list), for the browser's side panel. A backend
     * with no server presence (LAN-only) leaves both NULL and the panel is
     * not drawn. */
    int  (*online_count)(void* ctx);
    int  (*online_get)(void* ctx, int index, RecompLauncherCNetplayOnlinePlayer* out);

    /* ---- server chat (optional, append-only) ------------------------------
     * Per-game chat outside any room, for everyone on the lobby server
     * playing this title. Same contract as the lobby chat callbacks: send
     * returns 0 when queued and the line arrives through get; no history.
     * NULL (or send returning <0 while offline) hides the panel. */
    int  (*server_chat_send)(void* ctx, const char* text);
    int  (*server_chat_count)(void* ctx);
    int  (*server_chat_get)(void* ctx, int index, RecompLauncherCNetplayChatMessage* out);

    /* ---- name policy (optional, append-only) ------------------------------
     * 1 when `name` may not be used -- it trips the same word list the chat
     * filter uses (recomp-net's rnet_chat_filter). Asked for BOTH a player's
     * display name and a room title.
     *
     * Unlike a chat line, a refused name is NOT masked: a line is a moment
     * and a mask reads as one, while a player name sits in the seat table and
     * in front of every line that player sends, and a room title sits in the
     * lobby browser in front of everyone shopping for a game. Masking either
     * just publishes the same word with stars in it, so the client is asked
     * for a different one instead.
     *
     * The UI asks BEFORE it accepts a name, so the answer is immediate and
     * works in a LAN room with no server. This is a courtesy check, not the
     * gate: the lobby server refuses the name itself (a modified or older
     * client can send what this would stop) and answers `name_rejected` /
     * `lobby_name_rejected`, which arrive through last_error and reopen the
     * matching prompt. NULL leaves the local check off and the server's
     * refusal still lands. */
    int  (*name_rejected)(void* ctx, const char* name);

    /* ---- Discord account (optional, append-only) --------------------------
     * A host compiles against whatever recomp-ui its game pins, which may
     * predate these fields. RECOMP_LAUNCHER_HAS_ACCOUNT (below the struct)
     * lets a host wire them up when they exist and compile clean when they do
     * not, so a runner and a UI can be updated in either order.
     * Sign-in is OPTIONAL, always. A build with these NULL, a lobby server
     * that offers no logins, and a player who never signs in are all ordinary
     * supported cases: the launcher keeps its locally-typed player name and
     * plays as a guest, which is what it has always done. Nothing in the seat
     * table, the lobby list or the match path may be made to require an
     * account.
     *
     * The host owns the HTTP: the launcher only opens a URL in a browser and
     * asks the host how it is going. The flow, as the lobby server implements
     * it (POST /auth/discord/start, GET /auth/discord/callback, POST
     * /auth/discord/poll), is:
     *
     *   account_login_begin()  -> host asks the server to start a login, gets
     *                             back a URL, and opens it in the player's
     *                             browser. 0 = started; <0 = could not, and
     *                             account_error says why.
     *   account_state()        -> polled every frame while the modal is open.
     *   account_handle()       -> the seat name the SERVER owns once signed in.
     *   account_username()     -> the Discord @handle, shown as the
     *                             disambiguator when two players present the
     *                             same handle (Discord display names are not
     *                             unique).
     *   account_error()        -> one line for a human, when state is FAILED.
     *   account_sign_out()     -> forget the stored session. Returns to guest;
     *                             never fails in a way the player cares about.
     *   account_set_handle()   -> ask the server to change the presentational
     *                             handle. 0 = accepted; <0 = refused (it trips
     *                             the word list), and the player picks another.
     *
     * account_available() reports whether the CONFIGURED lobby server offers
     * logins at all -- the server answers 503 to a start when its operator has
     * not set up Discord. Draw no sign-in affordance when this says no, rather
     * than offering a button that cannot work. */
    int         (*account_available)(void* ctx);
    int         (*account_login_begin)(void* ctx);
    int         (*account_state)(void* ctx); /* RecompLauncherCAccountState */
    const char* (*account_handle)(void* ctx);
    const char* (*account_username)(void* ctx);
    const char* (*account_error)(void* ctx);
    int         (*account_sign_out)(void* ctx);
    int         (*account_set_handle)(void* ctx, const char* handle);

    /* ---- automatch (optional, append-only) --------------------------------
     * Server-run pairing: two players who want a match and do not care which
     * lobby it happens in. The server creates the room, owns its match_caps
     * (a named ruleset, not a host's settings) and is its host. Protocol:
     * recomp-net-server `docs/AUTOMATCH.md`.
     *
     * automatch_available() reports whether the CONFIGURED server offers it --
     * a deployment with no rulesets loaded has automatch off, and a signed-out
     * player cannot queue at all, because the dodge cost the accept gate
     * charges has to survive a reconnect and an ephemeral connection id does
     * not. Online netplay draws the ⚡ Automatch button from this answer.
     *
     * The queue / accept callbacks land with the flow itself; this one is
     * here first so the button is gated on a real capability rather than
     * offered and then found not to work. */
    /* Which lobbies the browser should be shown: 0 = every source (the
     * historical behaviour), 1 = LAN / Direct IP only, 2 = the lobby server
     * only.
     *
     * The backend merges its LAN registry and beacon rows with the server's
     * list, and only the UI knows which fork the player took on the way in --
     * so the scope has to travel. Without it a player who chose "LAN / Direct
     * IP" was shown online rooms they had no connection for, and a player who
     * chose online was shown LAN rooms from their own machine.
     *
     * Appended for ABI stability; a backend without it keeps merging. */
    /* Report chat lines for moderation. `mids` are RecompLauncherCNetplay-
     * ChatMessage.mid values -- several at once, because harassment is
     * usually a burst rather than a line, and making somebody file six
     * reports for one incident produces six rows that each look minor.
     *
     * `reason` is a category string; anything unrecognised is filed as
     * "other" rather than refused. `note` is optional.
     *
     * 0 means handed to the server, NOT accepted: it refuses a line that has
     * scrolled out of its ring, one from a signed-out sender, one that is
     * your own, and anything over the per-account rate limit.
     *
     * NULL hides the report affordance entirely. Appended for ABI stability. */
    int         (*chat_report)(void* ctx, const char* const* mids, int mid_count,
                               const char* reason, const char* note);

    /* Hand the backend the accounts this player has blocked, ';'-separated,
     * replacing the whole set. The server needs them because two of a
     * block's three effects cannot be done client-side: it must not pair the
     * two in automatch, and the blocked player must not see or be able to
     * join the blocker's room. A client can hide what it was sent; it cannot
     * know it was blocked. NULL/"" clears. Appended for ABI stability. */
    int         (*set_blocks)(void* ctx, const char* accounts);

    int         (*list_scope_set)(void* ctx, int scope);

    int         (*automatch_available)(void* ctx);
    /* The queue types this server offers for this title. Zero is a valid
     * answer and means the same as automatch_available saying no. */
    int         (*automatch_ruleset_count)(void* ctx);
    int         (*automatch_ruleset_get)(void* ctx, int index,
                                         RecompLauncherCNetplayRuleset* out);
    /* Join the queue for `ruleset_id` (NULL / "" = the first one). 0 =
     * queued; <0 = refused and automatch_error() has the line to show. The
     * launcher builds the opted-in title list, not the host: standalone
     * recomp-ui offers the running game and nothing else, and a multi-title
     * launcher offers what the player ticked. */
    int         (*automatch_queue)(void* ctx, const char* ruleset_id);
    int         (*automatch_cancel)(void* ctx);
    /* RecompLauncherCAutomatchState. Polled every frame while the page is up. */
    int         (*automatch_state)(void* ctx);
    /* Seconds this ticket has been waiting, and how many others are in the
     * same bucket. The population is what makes a wait legible rather than
     * indistinguishable from a broken feature, so show it. */
    int         (*automatch_queued_secs)(void* ctx);
    int         (*automatch_pool)(void* ctx);
    /* 1 when a pair is on offer and `out` was filled. */
    int         (*automatch_found_get)(void* ctx, RecompLauncherCNetplayFound* out);
    /* Answer the accept gate. Declining (or letting it lapse) costs a queue
     * cooldown that survives a reconnect, which is why automatch needs an
     * account at all -- so the button says "Decline", not "Skip". */
    int         (*automatch_accept)(void* ctx, int accept);
    /* One line for a human when state is FAILED, or after a refused queue. */
    const char* (*automatch_error)(void* ctx);
    /* Optional (append-only): engine-defined connection types. IDs are stable
     * wire values, not indices. Guests read the host choice; only the host
     * may set it. Leave NULL for the existing single-variant behavior. */
    int  (*session_variant_count)(void* ctx);
    const char* (*session_variant_label)(void* ctx, int index, int* value);
    int  (*session_variant_get)(void* ctx);
    int  (*session_variant_set)(void* ctx, int value);
    /* Optional (append-only): the largest max_slots create(lan_only) will
     * honour for this title -- the player-seat ceiling of a room of that kind,
     * 2..RECOMP_LAUNCHER_NETPLAY_MAX_MEMBERS, or 0 = unknown.
     *
     * This is a NETPLAY ceiling, independent of GameInfo.num_players (which
     * counts LOCAL controller cards). A handheld linked by cable seats more
     * players online than it draws cards: a GBA title declares num_players 1
     * and four link seats here. The Host panel's Max Players offers 2..this.
     *
     * recomp_netplay_host answers LAN / Direct IP = 2 (recomp-net's LAN room
     * carries one joiner) and online = RecompNetplayHostHooks.
     * netplay_max_players -- the one number the engine sets, which is then
     * also the lobby server's ceiling and create's clamp -- or 0 when the
     * engine left it unset (its engine-wide max_players is not a per-title
     * seat count: SNES passes 4 for two-player games).
     *
     * NULL, or a return < 2, keeps the launcher's older ceiling, derived from
     * num_players, unchanged. */
    int  (*create_max_slots)(void* ctx, int lan_only);
    /* Optional title preference for a new room of max_slots seats: 1 =
     * rollback, 0 = delay-sync, -1 = use the historical rollback default. */
    int  (*create_default_rollback)(void* ctx, int max_slots);
    /* Optional (append-only): a match negotiated OUTSIDE this process.
     *
     * The Retro hub seats the player with its own lobby client. When the
     * server launches the match the hub writes a launch record -- the server
     * messages that seated this player, verbatim -- and starts the game with
     * RECOMP_NETPLAY_LAUNCH=<record path> (retcomm-launcher
     * docs/NETPLAY_HANDOFF.md). recomp_launcher_run_window hands the record's
     * text here before any window opens. The engine adopts those messages as
     * if they had arrived on its own lobby socket, so fill_launch then answers
     * exactly as it would have in-game: the hub settles nothing itself.
     *
     * 0 = adopted. Nonzero = refused; `why` says why in a sentence a player
     * can act on, and the launch is abandoned (never started unsettled). */
    int  (*ingest_launch)(void* ctx, const char* record_json,
                          char* why, size_t why_cap);
    /* Optional (append-only): host relay for ONLINE rooms (docs/HOST_NETPLAY.md
     * "Host relay"). 1 = the host carries the match on its own UDP port and
     * guests dial it; the lobby server's relay (SFU) is the fallback when a
     * guest cannot reach the host. 0 = always the server's relay. The host's
     * preference, published in match_caps.relay for the room it hosts; a
     * guest's getter answers what the host published. Default 1. */
    int  (*relay_host_get)(void* ctx);
    int  (*relay_host_set)(void* ctx, int on);
    /* Optional: one line of live host-relay state for the waiting room --
     * the host: the port's reachability result and how many guests have
     * proven the path; a guest: whether its probe reached the host. Returns
     * 1 when there is something to show, 0 when idle (not a host-relay room,
     * LAN, or not seated). */
    int  (*relay_status)(void* ctx, char* out, size_t out_cap);
    /* Optional (append-only): can THIS peer boot the game right now -- the
     * same answer that enables PLAY (launcher_model_can_launch: a present,
     * verified game image). The lobby view calls it every frame it is seated.
     * 0 makes the engine announce not-ready and keep announcing it, so the
     * host's PLAY stays disabled and names this player until the image is
     * chosen; nothing launches into a match without one. NULL = the engine
     * cannot hold a seat back, and the launch backstop alone refuses. */
    void (*local_launch_gate_set)(void* ctx, int can_launch);
    /* Optional (append-only): host relay over ICE. 1 (default) = with the host
     * relay on, guests reach the host through ICE and nobody forwards a port;
     * 0 = the legacy advertised-UDP-port relay. The host's preference,
     * published in match_caps.relay_via; a guest's getter answers what the
     * host published. Unavailable (always 0 effective) in a build without ICE.
     * Servers that predate it simply keep the legacy path. */
    int  (*relay_via_ice_get)(void* ctx);
    int  (*relay_via_ice_set)(void* ctx, int on);
    /* Optional (append-only): the caption of the session-variant selector;
     * NULL or "" = "Connection type". */
    const char* (*session_variant_title)(void* ctx);
} RecompLauncherCNetplayCallbacks;

/* recomp_launcher_run_window honours RECOMP_NETPLAY_LAUNCH through
 * RecompLauncherCNetplayCallbacks.ingest_launch. */
#define RECOMP_LAUNCHER_HAS_NETPLAY_HANDOFF 1

/* Present since create_max_slots was appended. */
#define RECOMP_LAUNCHER_HAS_CREATE_MAX_SLOTS 1
#define RECOMP_LAUNCHER_HAS_CREATE_DEFAULT_ROLLBACK 1

/* Present since the account callbacks were added. A host guards its wiring
 * with `#ifdef RECOMP_LAUNCHER_HAS_ACCOUNT` so it builds against an older
 * recomp-ui too -- the runner and the UI then land in either order. */
#define RECOMP_LAUNCHER_HAS_ACCOUNT 1

/* Present since automatch_available was added. Guarded the same way, for
 * the same reason: a game pins a recomp-ui and the two move separately. */
#define RECOMP_LAUNCHER_HAS_AUTOMATCH 1

/* Host may #ifdef this when wiring list_scope_set. */
#define RECOMP_LAUNCHER_HAS_LIST_SCOPE 1

/* Host may #ifdef this when filling the `account` key on player rows. */
#define RECOMP_LAUNCHER_HAS_PLAYER_ACCOUNT 1

/* Host may #ifdef this when wiring chat_report / filling ChatMessage.mid. */
#define RECOMP_LAUNCHER_HAS_CHAT_REPORT 1
/* Host may #ifdef this when wiring set_blocks. */
#define RECOMP_LAUNCHER_HAS_SET_BLOCKS 1
/* The categories the server matches on. Same list on every console; an
 * unrecognised one is stored as "other" rather than refused. */
#define RECOMP_LAUNCHER_REPORT_HARASSMENT     "harassment"
#define RECOMP_LAUNCHER_REPORT_HATE_SPEECH    "hate_speech"
#define RECOMP_LAUNCHER_REPORT_SEXUAL_CONTENT "sexual_content"
#define RECOMP_LAUNCHER_REPORT_SPAM           "spam"
#define RECOMP_LAUNCHER_REPORT_THREATS        "threats"
#define RECOMP_LAUNCHER_REPORT_CHEATING       "cheating_claim"
#define RECOMP_LAUNCHER_REPORT_OTHER          "other"
#define RECOMP_LAUNCHER_REPORT_NOTE_MAX 500
enum {
    RECOMP_LAUNCHER_LIST_SCOPE_ANY = 0,
    RECOMP_LAUNCHER_LIST_SCOPE_LAN = 1,
    RECOMP_LAUNCHER_LIST_SCOPE_ONLINE = 2
};

/* account_state() values. Guest is not an error and not a lesser state: it is
 * the launcher's original behaviour, and most players will sit in it. */
enum {
    RECOMP_LAUNCHER_ACCOUNT_GUEST = 0,
    RECOMP_LAUNCHER_ACCOUNT_WAITING = 1, /* browser open, polling */
    RECOMP_LAUNCHER_ACCOUNT_SIGNED_IN = 2,
    RECOMP_LAUNCHER_ACCOUNT_FAILED = 3   /* account_error() has one line */
};

/* automatch_state() values. IDLE is the resting state and covers "this build
 * has no automatch" -- a page that never queues sits in it forever. */
enum {
    RECOMP_LAUNCHER_AUTOMATCH_IDLE = 0,
    RECOMP_LAUNCHER_AUTOMATCH_QUEUED = 1,   /* waiting for a pair */
    RECOMP_LAUNCHER_AUTOMATCH_FOUND = 2,    /* accept gate open; found_get fills */
    RECOMP_LAUNCHER_AUTOMATCH_ACCEPTED = 3, /* answered, waiting on the peer */
    RECOMP_LAUNCHER_AUTOMATCH_FAILED = 4    /* automatch_error() has one line */
};

/* ---- schema-driven mods --------------------------------------------------
 * The host owns package parsing, persistence, dependency resolution, and
 * installation. recomp-ui only renders this stable query/mutation surface.
 * All strings are copied into fixed buffers so provider implementations may
 * rebuild their catalogs after any mutation without dangling UI pointers. */
#define RECOMP_LAUNCHER_MOD_ID_MAX 96
#define RECOMP_LAUNCHER_MOD_VALUE_MAX 128
#define RECOMP_LAUNCHER_MOD_AUTHOR_LINK_MAX 8
#define RECOMP_LAUNCHER_MOD_PATH_MAX 1024

typedef struct RecompLauncherCModAuthorLink {
    char name[64];
    char url[256];
} RecompLauncherCModAuthorLink;

typedef enum RecompLauncherCModOptionType {
    RECOMP_MOD_OPTION_BOOLEAN = 0,
    RECOMP_MOD_OPTION_CHOICE = 1,
    RECOMP_MOD_OPTION_INTEGER = 2,
    /* Free-text row (single line). The host's set_option is the validator:
     * the edited value is committed when the field loses focus after an
     * edit, and a rejected commit reverts the row to the model's value (the
     * host should surface why via last_error). Appended additively; only
     * games whose providers supply a TEXT option ever render one. */
    RECOMP_MOD_OPTION_TEXT = 3,
    RECOMP_MOD_OPTION_BINDING = 4,
} RecompLauncherCModOptionType;
#define RECOMP_LAUNCHER_HAS_MOD_OPTION_TEXT 1

typedef struct RecompLauncherCModPackage {
    char id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char version[32];
    char name[128];
    char author[96];
    RecompLauncherCModAuthorLink author_links[RECOMP_LAUNCHER_MOD_AUTHOR_LINK_MAX];
    int  author_link_count;
    char description[512];
    char license[64];
    char source_name[128];
    char source_url[256];
    char status[256];
    int  enabled;
    int  option_count;
    int  removable;
    int  has_error;
} RecompLauncherCModPackage;

/* A package may contribute any number of independently configurable features.
 * Feature identity is the (package_id, id) pair; feature ids only need to be
 * unique within their owning package. */
/* How finished a feature is. Zero is stable, so a provider that predates this
 * field reports every feature as stable under zero-init. */
typedef enum RecompLauncherCModChannel {
    RECOMP_MOD_CHANNEL_STABLE = 0,
    RECOMP_MOD_CHANNEL_EXPERIMENTAL = 1,
    RECOMP_MOD_CHANNEL_DEVELOPER = 2,
} RecompLauncherCModChannel;

typedef struct RecompLauncherCModFeature {
    char id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char package_id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char package_version[32];
    char package_name[128];
    char name[128];
    char author[96];
    RecompLauncherCModAuthorLink author_links[RECOMP_LAUNCHER_MOD_AUTHOR_LINK_MAX];
    int  author_link_count;
    char description[512];
    char source_name[128];
    char source_url[256];
    char group[96];
    char status[256];
    int  enabled;
    int  option_count;
    int  has_error;
    /* Feature exposes a live 3D camera. When enabled, the Controller page
     * conditionally presents camera bindings and the Mods detail links there.
     * Appended for ABI stability; zero keeps every existing feature unchanged. */
    int  camera_controls;
    /* Hidden features are omitted from normal picker lists while disabled.
     * Providers still expose them so an explicitly-enabled hidden feature can
     * be shown and turned off again -- unless the provider sets
     * hide_hidden_features, which never presents them at all (see
     * launcher_mod_visibility.h). */
    int  hidden;
    /* RecompLauncherCModChannel. Stable is 0, so zero-init and older providers
     * both mean "stable" and need no special case. Developer-channel features
     * never reach a shipped build at all -- when one appears here, this is a
     * local developer build. Appended for ABI stability. */
    int  channel;
    /* Listed in the dashboard's Quick Mods card (GameInfo.
     * dashboard_quick_controls): the player's saved choice, else the
     * manifest's quick flag. See feature_set_quick. Appended for ABI
     * stability; zero keeps a feature off the card. */
    int  quick;
    /* While enabled, this feature presents with driver vsync off (frame
     * interpolation, native frame pacing above the panel rate), so the
     * Display card's VSync row shows as overridden by it instead of offering
     * a choice that would not apply. The provider reports the manifest's
     * declaration and anything it saw a feature do. Appended for ABI
     * stability; zero leaves the row alone. */
    int  forces_vsync_off;
    /* Optional warning for the next toggle. The provider chooses the
     * message based on the current state. Empty means apply immediately. */
    char toggle_warning[512];
} RecompLauncherCModFeature;
#define RECOMP_LAUNCHER_HAS_MOD_TOGGLE_WARNING 1

typedef struct RecompLauncherCModOption {
    char id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char label[128];
    char description[512];
    char group[96];
    char value[RECOMP_LAUNCHER_MOD_VALUE_MAX];
    char default_value[RECOMP_LAUNCHER_MOD_VALUE_MAX];
    int  type;          /* RecompLauncherCModOptionType */
    int64_t min_value;
    int64_t max_value;
    int64_t step;
    int  choice_count;
    /* Non-zero when another option in the same feature currently overrides
     * this one (manifest key: disabled_by). The provider resolves it, so the
     * UI only has to grey the control out -- it never cross-references
     * options itself. Example: ticking "Instant" makes the speed box inert. */
    int  disabled;
    /* Additive presentation hints; zero preserves the existing widgets. */
    int  slider;
    int  allow_wheel;
    /* Decimal slider display; stored values remain integers. Zero means 1. */
    int64_t display_divisor;
    /* Controller-device option. Zero (the default) is an ordinary option.
     * Non-zero: the option configures one controller Type, so the Settings
     * pages and the Mods detail page leave it out and the Controller page's Configure view shows
     * it, under its group heading, for a seat whose Type matches: the pointer
     * Type device_pointer when that is non-zero (a player_src value, e.g.
     * RECOMP_LAUNCHER_SRC_MOUSE), else the pad Type device_pad_mode, or any
     * pad Type when that is 0. A host lists a device option only when it
     * offers the device. Appended; RECOMP_LAUNCHER_HAS_DEVICE_OPTIONS. */
    int device_option;
    int device_pointer;
    int device_pad_mode;
} RecompLauncherCModOption;
#define RECOMP_LAUNCHER_HAS_DEVICE_OPTIONS 1

typedef struct RecompLauncherCModChoice {
    char value[RECOMP_LAUNCHER_MOD_VALUE_MAX];
    char label[128];
} RecompLauncherCModChoice;

typedef struct RecompLauncherCModVersion {
    char version[32];
    int selected;
    int removable;
} RecompLauncherCModVersion;

typedef enum RecompLauncherCModDiagnosticSeverity {
    RECOMP_MOD_DIAGNOSTIC_INFO = 0,
    RECOMP_MOD_DIAGNOSTIC_WARNING = 1,
    RECOMP_MOD_DIAGNOSTIC_ERROR = 2,
} RecompLauncherCModDiagnosticSeverity;

typedef struct RecompLauncherCModDiagnostic {
    int  severity; /* RecompLauncherCModDiagnosticSeverity */
    char resource[192];
    char message[512];
    char related_package_id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char related_feature_id[RECOMP_LAUNCHER_MOD_ID_MAX];
} RecompLauncherCModDiagnostic;

/* Owner-supplied files used by a feature, such as a source ROM or save file.
 * Providers validate identity; the UI chooses a path and displays the verdict.
 * Optional resources (required=0) can clear their selection via an empty path
 * passed to feature_resource_set_path; the provider decides the default.
 * Paths are never copied into a package. */
typedef struct RecompLauncherCModResource {
    char id[RECOMP_LAUNCHER_MOD_ID_MAX];
    char label[128];
    char description[512];
    char path[RECOMP_LAUNCHER_MOD_PATH_MAX];
    char status[256];
    /* Comma-separated native-dialog patterns, e.g. "*.z64,*.v64,*.n64". */
    char file_patterns[128];
    char file_description[128];
    int required;
    int verified;
    /* "file" (default), "directory", "file-or-directory" (both pickers),
     * or "managed" for converter-owned output. Managed resources remain in
     * provider enumeration, identity and replay metadata. Launchers omit their
     * controls and never prompt for them; import the original media through its
     * separate selectable resource. Appended for source compatibility. */
    char format[64];
    /* Import this file through feature_resource_import on a background job.
     * Ordinary path selections leave this zero. */
    int import_on_select;
} RecompLauncherCModResource;

static inline int recomp_mod_resource_is_managed(const RecompLauncherCModResource* resource) {
    return resource && strcmp(resource->format, "managed") == 0;
}
/* Optional host-defined settings recipes. IDs are stable; empty current ID
 * means Custom. Apply only the settings owned by the recipe. */
typedef struct RecompLauncherCModPreset {
    char id[64];
    char name[96];
    char description[512];
    int editable; /* Nonzero for a user-owned preset. */
} RecompLauncherCModPreset;

typedef struct RecompLauncherCMsuPack {
    const char* id;
    const char* name;
} RecompLauncherCMsuPack;

typedef struct RecompLauncherCModProvider {
    void* ctx;
    int (*package_count)(void* ctx);
    int (*package_get)(void* ctx, int index, RecompLauncherCModPackage* out);
    int (*option_get)(void* ctx, const char* package_id, int index,
                      RecompLauncherCModOption* out);
    int (*choice_get)(void* ctx, const char* package_id, const char* option_id,
                      int index, RecompLauncherCModChoice* out);
    int (*version_count)(void* ctx, const char* package_id);
    int (*version_get)(void* ctx, const char* package_id, int index,
                       RecompLauncherCModVersion* out);
    /* Mutations return 1 on success and 0 on failure. */
    /* Optional. NULL hides installation in both feature and package views. */
    int (*install_archive)(void* ctx, const char* archive_path);
    int (*remove_package)(void* ctx, const char* package_id, const char* version);
    int (*set_enabled)(void* ctx, const char* package_id, int enabled);
    int (*select_version)(void* ctx, const char* package_id, const char* version);
    int (*set_option)(void* ctx, const char* package_id, const char* option_id,
                      const char* value);
    /* Resolve and persist the staged selection. Called before PLAY commits.
     * image_path is the ROM/disc currently selected in the launcher. */
    int (*commit)(void* ctx, const char* image_path);
    const char* (*last_error)(void* ctx);
    /* Feature-oriented surface. Appended for ABI stability. New providers
     * should implement this complete group; package callbacks above remain the
     * secondary install/version/removal surface. Feature identity is always
     * (package_id, feature_id). */
    int (*feature_count)(void* ctx);
    int (*feature_get)(void* ctx, int index, RecompLauncherCModFeature* out);
    int (*feature_option_get)(void* ctx, const char* package_id,
                              const char* feature_id, int index,
                              RecompLauncherCModOption* out);
    int (*feature_choice_get)(void* ctx, const char* package_id,
                              const char* feature_id, const char* option_id,
                              int index, RecompLauncherCModChoice* out);
    int (*feature_enable)(void* ctx, const char* package_id,
                          const char* feature_id, int enabled);
    int (*feature_set_option)(void* ctx, const char* package_id,
                              const char* feature_id, const char* option_id,
                              const char* value);
    int (*diagnostic_count)(void* ctx, const char* package_id,
                            const char* feature_id);
    int (*diagnostic_get)(void* ctx, const char* package_id,
                          const char* feature_id, int index,
                          RecompLauncherCModDiagnostic* out);
    /* Optional package vocabulary. NULL keeps the historical PSX defaults.
     * extension includes its leading dot, e.g. ".gbamod". */
    const char* archive_extension;
    const char* archive_description;
    /* Optional. Netplay lobbies (hosted / LAN / direct) call this instead of
     * commit() so matches stay vanilla. Must clear any in-session mod plan
     * without mutating the user's persisted offline selection. NULL means
     * "skip commit entirely" (no mods applied for that launch). Appended for
     * ABI stability — zero-init leaves it NULL. */
    int (*commit_netplay)(void* ctx, const char* image_path);
    /* Optional owner-resource surface. Appended for source compatibility in
     * the statically paired runner/UI build; this struct does not yet expose a
     * negotiated byte size for loading an older binary provider object.
     * Feature enable and commit remain authoritative gates; the UI verdict
     * alone is never sufficient. */
    int (*feature_resource_count)(void* ctx, const char* package_id,
                                  const char* feature_id);
    int (*feature_resource_get)(void* ctx, const char* package_id,
                                const char* feature_id, int index,
                                RecompLauncherCModResource* out);
    int (*feature_resource_set_path)(void* ctx, const char* package_id,
                                     const char* feature_id,
                                     const char* resource_id,
                                     const char* path);
    /* Problems with the CATALOG rather than with any one feature: a manifest
     * that could not be parsed, a legacy tree that could not be migrated.
     *
     * These need their own channel because the per-feature diagnostics above
     * are keyed on (package_id, feature_id), and a package that failed to
     * parse has neither -- which is why such failures used to be dropped in
     * silence, leaving an author with a mod that simply did not exist and
     * nothing anywhere explaining why. `resource` carries the path.
     *
     * Appended for ABI stability; NULL means the provider has none to report. */
    int (*catalog_diagnostic_count)(void* ctx);
    int (*catalog_diagnostic_get)(void* ctx, int index,
                                  RecompLauncherCModDiagnostic* out);
    /* Title opt-in: non-zero never presents a hidden feature (not even
     * while enabled), leaves it out of "Disable all", and
     * omits a package whose every feature is hidden. The feature still runs
     * as its package and the saved state say. Zero keeps the default rule
     * above. Appended for ABI stability. */
    int hide_hidden_features;
    /* Explicit opt-in for preboot offline PLAY: commit and last_error may
     * run on an owned worker while the UI excludes ALL other provider access.
     * The host guarantees ctx/callback lifetime until the launcher returns,
     * no main-thread/SDL/GL affinity, and no concurrent runtime access. Zero
     * retains synchronous behavior, as do netplay and in-session commits.
     * Earlier preparation requires the additional callbacks below.
     * Source compatibility for statically paired builds, not an older binary
     * provider object: this struct has no negotiated byte size. */
    int commit_worker_safe;
    /* Optional warm-launch/preparation contract, paired with commit_worker_safe
     * or prepare_with_progress.
     * try_commit never prepares resources or performs heavy reads. For legacy
     * worker commits, 1 means an authoritative prepared plan was committed;
     * with prepare_with_progress it means media-ready only, with the ordinary
     * UI-thread commit still required for PLAY. Zero requests the selected
     * worker callback; -1 reports failure through last_error. A UI path match
     * is not proof of readiness. Validate the complete input ticket.
     * preparation_revision is a cheap, non-mutating generation for selection,
     * options, sources and catalog changes; it stays stable during commit.
     * With BOTH callbacks present, the preboot offline UI may run the selected
     * worker callback when the effective image or revision changes, before PLAY.
     * Such preparation does not launch. Provider access remains exclusive while
     * the owned worker runs; close joins before ctx can die. NULL callbacks
     * preserve commit-only behavior, as do netplay and in-session launches.
     * Appended for statically paired source compatibility, not binary sizing. */
    int (*try_commit)(void* ctx, const char* image_path);
    unsigned long long (*preparation_revision)(void* ctx);
    /* Add a feature to (quick=1) or remove it from (0) the dashboard's Quick
     * Mods card. Presentation only; activation is unchanged. NULL hides the
     * "Show in Quick Mods" switch. Appended for ABI stability. */
    int (*feature_set_quick)(void* ctx, const char* package_id,
                             const char* feature_id, int quick);
    /* Optional cooperative preboot preparation. report returns zero after
     * cancellation; the provider must check it between bounded work units and
     * before publishing its selection. Text is copied by the launcher and is
     * borrowed only for the callback. fraction < 0 requests an indefinite bar.
     * Appended for statically paired source compatibility. No binary ABI claim. */
    int (*commit_with_progress)(void* ctx, const char* image_path,
        int (*report)(void* report_ctx, float fraction, const char* text),
        void* report_ctx);
    /* Optional expensive owner-input conversion, run away from the UI thread.
     * The UI blocks other provider operations until completion. Implementations
     * must retain the previous selection on failure. No shell is involved.
     * image_path is a snapshot of the selected game image, never replaced by
     * the import result. Only resources with import_on_select use this hook. */
    int (*feature_resource_import)(void* ctx, const char* package_id,
                                   const char* feature_id, const char* resource_id,
                                   const char* path, const char* image_path,
                                   void (*progress)(void*, float, const char*),
                                   void* progress_user, char* error, size_t error_size);
    /* Optional preboot offline preparation-only worker. This takes precedence
     * over commit_with_progress and commit_worker_safe: only this callback
     * and last_error run on the joined worker; ordinary commit always runs on
     * the UI thread for PLAY, after preparation succeeds. Automatic preparation
     * does not call commit. Close, cancellation or failure never calls commit.
     * In-session and netplay commits remain synchronous and do not use this.
     *
     * With this callback, try_commit's result 1 means the complete media ticket
     * is ready (not that settings were committed); 0 requests this preparation
     * callback, and -1 reports failure. For PLAY it is checked again after the
     * worker joins and before commit; a changed ticket refuses launch without
     * committing settings. It remains cheap and must not prepare or perform
     * heavy reads. Automatic preparation needs try_commit plus
     * preparation_revision; explicit PLAY also supports this callback alone.
     * The report/cancellation and exclusive-access contract matches
     * commit_with_progress above. Source-compatible for statically paired
     * builds only: this struct does not negotiate an older binary size. */
    int (*prepare_with_progress)(void* ctx, const char* image_path,
        int (*report)(void* report_ctx, float fraction, const char* text),
        void* report_ctx);
    /* Opt-in: all four callbacks and a positive count are required to show
     * the picker. Existing hosts get no presets or UI by default. Apply is
     * transactional on failure; normal provider commit persists mod changes. */
    int (*preset_count)(void* ctx);
    int (*preset_get)(void* ctx, int index, RecompLauncherCModPreset* out);
    const char* (*preset_current)(void* ctx, const RecompLauncherCSettings* settings);
    int (*preset_apply)(void* ctx, const char* id, RecompLauncherCSettings* settings);
    /* Optional persistent user presets. A NULL id creates a preset from the
     * supplied name and settings. With an existing id, NULL name preserves
     * the name and NULL settings preserve the stored mod choices. Failed
     * operations leave the library and the currently applied mods intact. */
    int (*preset_store)(void* ctx, const char* id, const char* name,
                        const RecompLauncherCSettings* settings);
    int (*preset_delete)(void* ctx, const char* id);
    /* Optional. After install_archive succeeded: one sentence for the player
     * when the package is not all there (parts this game does not offer), or
     * NULL/"" when it is. Borrowed until the next provider call. Appended for
     * ABI stability. */
    const char* (*install_notice)(void* ctx);
    /* Opt-in: Cancel in the preparation of PLAY leads back to the page PLAY was
     * pressed on, for a preparation that is not about mods. 0: to the Mods page
     * with "Preparation canceled.", as before. Appended for ABI stability. */
    int cancel_keeps_view;
} RecompLauncherCModProvider;
#define RECOMP_LAUNCHER_HAS_MOD_INSTALL_NOTICE 1
#define RECOMP_LAUNCHER_HAS_QUICK_MODS 1
/* RecompLauncherCModFeature carries forces_vsync_off. */
#define RECOMP_LAUNCHER_HAS_MOD_VSYNC_OFF 1
#define RECOMP_LAUNCHER_HAS_WORKER_MOD_COMMIT 1
#define RECOMP_LAUNCHER_HAS_PREPARED_MOD_COMMIT 1
#define RECOMP_LAUNCHER_HAS_MOD_PREPARATION_PROGRESS 1
#define RECOMP_LAUNCHER_HAS_PREPARE_ONLY_MODS 1

/* ---- opt-in custom content ----------------------------------------------
 * Games own content formats, conversion, installation and paths. This surface
 * presents their cached catalog and asynchronous importer; it is independent
 * of the schema-driven Mods view and never assumes a package format. */
#define RECOMP_LAUNCHER_HAS_CUSTOM_CONTENT 1
#define RECOMP_LAUNCHER_CONTENT_ID_MAX 96
#define RECOMP_LAUNCHER_CONTENT_PATH_MAX 1024
#define RECOMP_LAUNCHER_HAS_CUSTOM_CONTENT_REVIEW 1
#define RECOMP_LAUNCHER_CONTENT_REVIEW_MAX_FIELDS 256

typedef struct RecompLauncherCCustomContentType {
    char id[RECOMP_LAUNCHER_CONTENT_ID_MAX];
    char label[128];
    char description[512];
    /* Comma-separated picker patterns, e.g. "*.json,*.zip". Advisory only:
     * the host must validate selected input, including folder contents. */
    char file_patterns[128];
    char file_description[128];
    int directory; /* 1 selects a folder; 0 selects a file. */
    int review_only; /* Optional: begin a host review without an initial source picker. */
} RecompLauncherCCustomContentType;

typedef struct RecompLauncherCCustomContentEntry {
    char id[RECOMP_LAUNCHER_CONTENT_ID_MAX];
    char name[128];
    char kind[96];
    char description[512];
    char path[RECOMP_LAUNCHER_CONTENT_PATH_MAX];
    char status[256];
    int has_error;
    /* Optional informational notice; independent of a pack validation error. */
    char notice[128];
    char notice_tooltip[1024];
    int removable;
} RecompLauncherCCustomContentEntry;

typedef enum RecompLauncherCCustomContentState {
    RECOMP_CONTENT_IDLE = 0,
    RECOMP_CONTENT_BUSY = 1,
    RECOMP_CONTENT_SUCCEEDED = 2,
    RECOMP_CONTENT_FAILED = 3,
    RECOMP_CONTENT_NEEDS_INPUT = 4,
} RecompLauncherCCustomContentState;

typedef struct RecompLauncherCCustomContentStatus {
    int state; /* RecompLauncherCCustomContentState */
    int progress; /* -1 indeterminate, otherwise 0..100. */
    char message[256];
    char detail[1024];
} RecompLauncherCCustomContentStatus;

typedef enum RecompLauncherCCustomContentFieldType {
    RECOMP_CONTENT_FIELD_TEXT = 0,
    RECOMP_CONTENT_FIELD_CHOICE = 1,
    RECOMP_CONTENT_FIELD_FILE = 2,
} RecompLauncherCCustomContentFieldType;

typedef struct RecompLauncherCCustomContentField {
    char id[RECOMP_LAUNCHER_CONTENT_ID_MAX];
    char label[128];
    char description[512];
    char value[256];
    int type; /* RecompLauncherCCustomContentFieldType */
    int option_count; /* CHOICE only; review_option_get copies each option. */
    /* FILE only. TEXT/CHOICE continue to use value unchanged. */
    char path[RECOMP_LAUNCHER_CONTENT_PATH_MAX];
    char file_patterns[128];
    char file_description[128];
} RecompLauncherCCustomContentField;

typedef struct RecompLauncherCCustomContentOption {
    char value[256];
    char label[256];
} RecompLauncherCCustomContentOption;

typedef struct RecompLauncherCCustomContentValue {
    char id[RECOMP_LAUNCHER_CONTENT_ID_MAX];
    char value[256];
    char path[RECOMP_LAUNCHER_CONTENT_PATH_MAX]; /* FILE only */
} RecompLauncherCCustomContentValue;

typedef struct RecompLauncherCCustomContentProvider {
    void* ctx;
    const char* description;
    int (*type_count)(void* ctx);
    int (*type_get)(void* ctx, int index, RecompLauncherCCustomContentType* out);
    int (*entry_count)(void* ctx);
    int (*entry_get)(void* ctx, int index, RecompLauncherCCustomContentEntry* out);
    /* Return 1 once queued, 0 on rejection (last_error explains why).
     * Called on the UI thread: copy arguments and start a host-owned worker;
     * never parse, convert or copy content here. image_path is the launcher's
     * selected base image, possibly empty, for host identity/conversion gates.
     * display_name is the user's title only, never a destination path. The
     * host validates it and uses an independent safe installation identifier.
     * One job at a time; reject a second start while BUSY or NEEDS_INPUT. */
    int (*import_start)(void* ctx, const char* type_id, const char* source_path,
                        const char* image_path, const char* display_name);
    /* Copy a cached, synchronized snapshot; return 1 on success. Queries and
     * count/get above run on the UI thread and must remain cheap while a worker
     * runs. Successful imports update the host's cached installed catalog.
     * BUSY and NEEDS_INPUT prevent PLAY. Host keeps ctx alive and joins workers before
     * destroying the provider, including when the launcher window is closed. */
    int (*import_status)(void* ctx, RecompLauncherCCustomContentStatus* out);
    /* Optional. Empty entry_id opens the content root; otherwise open the
     * containing folder for that stable catalog id. Return 1 on success, 0
     * with last_error on failure. The host owns platform/path decisions. */
    int (*open_folder)(void* ctx, const char* entry_id);
    const char* (*last_error)(void* ctx);
    /* Optional interactive review. Count/get copy cached snapshots and stay
     * cheap on the UI thread. Publish at most REVIEW_MAX_FIELDS fields before
     * entering NEEDS_INPUT; keep their identities/schema stable until review
     * exits. UI copies defaults once and preserves edits during polling and
     * validation failures. This group is invisible when callbacks are NULL.
     * CHOICE fields additionally require review_option_get. */
    int (*review_field_count)(void* ctx);
    int (*review_field_get)(void* ctx, int index, RecompLauncherCCustomContentField* out);
    int (*review_option_get)(void* ctx, const char* field_id, int index,
                             RecompLauncherCCustomContentOption* out);
    /* Return 1 after copying values and queueing work (set BUSY before return).
     * Return 0 on validation failure, retain NEEDS_INPUT, and explain through
     * last_error. Never run conversion or installation on the UI thread. */
    int (*review_submit)(void* ctx, const RecompLauncherCCustomContentValue* values,
                         int count);
    /* Return 1 after cancelling review (publish IDLE before return), 0 with
     * last_error on failure. Closing the launcher still uses host lifecycle. */
    int (*review_cancel)(void* ctx);
    /* Explicit user removal; host protects bundled content and validates paths. */
    int (*remove_entry)(void* ctx, const char* entry_id);
    /* Optional cheap UI-thread query after SUCCEEDED. Refreshes the selected
     * image through ordinary fingerprinting; never bypasses launch checks. */
    int (*resolve_image)(void* ctx, char* out, size_t capacity);
} RecompLauncherCCustomContentProvider;

/* Copy live choices so import refreshes never invalidate UI-owned strings. */
typedef struct RecompLauncherCMusicChoice {
    char id[96];
    char name[128];
} RecompLauncherCMusicChoice;
typedef struct RecompLauncherCMusicProvider {
    void* ctx;
    int (*choice_count)(void* ctx);
    int (*choice_get)(void* ctx, int index, RecompLauncherCMusicChoice* out);
    const char* (*selected)(void* ctx);
    int (*select)(void* ctx, const char* id);
    const char* description;
    const char* import_type_id;
    const char* folder_type_id;
} RecompLauncherCMusicProvider;

// Plain-C mirror of the launcher's internal settings (bools as int).
struct RecompLauncherCSettings {
    int  output_method;     // 0 SDL, 1 SDL-software, 2 OpenGL
    int  window_scale;      // 1..N
    int  fullscreen;        // 0 off, 1 borderless, 2 exclusive
    int  ignore_aspect;     // bool
    int  linear_filter;     // bool
    int  widescreen;        // bool (EXPERIMENTAL, default 0)
    int  widescreen_hud;    // bool
    int  enable_audio;      // bool
    int  audio_freq;        // Hz (the Sample rate row; SystemProfile.hide_audio_freq hides it)
    int  volume;            // percentage, host-declared maximum
    int  player_src[RECOMP_LAUNCHER_MAX_PLAYERS];  // 0 none, 1 keyboard, 2 gamepad, 5 both (where supported)
    int  deadzone[RECOMP_LAUNCHER_MAX_PLAYERS];    // 0..100
    int  skip_launcher;     // bool: boot straight to the game next time
    int  msu1_enabled;      // bool
    char msu1_dir[512];
    int  pad_mode[RECOMP_LAUNCHER_MAX_PLAYERS];    // per player: 0=Hybrid, 1=Analog(DualShock), 2=D-Pad(digital), 3=neGcon (PSX, RECOMP_LAUNCHER_PAD_MODE_NEGCON), 4=DualShock held analog (PSX, RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD)
    int  aspect_index;      // 0 = 4:3, 1 = 16:9, 2 = 21:9

    // ---- deeper PSX-style settings (capability-gated; see RecompLauncherCGameInfo
    // has_* flags below — consoles that don't set the flags leave these unused) ----
    int  window_width;        // px window width (height follows aspect)
    int  renderer;            // 0 = software, 1 = OpenGL
    int  supersampling;       // 1..4 (legacy cycle; see internal_resolution)
    int  antialiasing;        // MSAA sample count: 0 = off, else 2/4/8 (x). (A
                              // legacy on/off host may still write 0/1.)
    int  texture_filter;      // 0 = nearest, 1 = bilinear
    int  screen_kind;         // 0 raw, 1 CRT, 2 composite, 3 trinitron
    int  frame_interp;        // bool
    int  frame_interp_fps;    // 0=display, else a target the host supports
    int  spu_hq;              // bool
    int  auto_skip_fmv;       // bool
    int  turbo_loads;         // bool
    int  language_index;      // selected index into GameInfo.languages
    char bios_path[512];      // BIOS file path (empty = default)

    // ---- PSX-style memory-card save slots (SAVE_MEMCARD; see launcher_system.h
    // SaveSpec) — appended at the end to keep this struct additive/ABI-stable.
    // Per-slot card-image file path (empty = none picked yet), editable via the
    // Save panel's Browse/New controls; mirrors bios_path's pattern exactly.
    char memcard_path[2][512];
    // Per-slot enable/disable (mirrors the legacy PSX launcher's per-card
    // "Enabled" switch / SIO-port concept: a disabled slot reports no card
    // present). Tri-state on the way IN: 1 = enabled, -1 = disabled, 0 = unset
    // (host predates this field) -> the model defaults it to enabled at init.
    // The model normalizes to 0/1 and hands back 0/1; hosts should read the
    // result as `> 0` so a -1 passed through an older launcher still reads as
    // off. Appended additively; see launcher_model_toggle_memcard().
    int  memcard_enabled[2];

    // ---- audio output device (GameInfo.audio_device_labels consoles) --------
    // The chosen device's display name as enumerated by the HOST (SDL device
    // names are stable across runs on the same machine, not across machines —
    // exactly the contract the N64 SS Anne launcher's launcher.cfg used).
    // "" = system default. Appended additively.
    char audio_device[128];

    // ---- N64 Transfer Pak slots (GameInfo.tpak_slots consoles) --------------
    // Per controller port: the GB cartridge ROM inserted into that port's
    // Transfer Pak, its battery-save file, and whether the pak responds at
    // all. Mirrors the SS Anne launcher's per-player card set (launcher.cfg
    // pN_rom/pN_save/pN_enabled). Empty rom path = no cartridge inserted.
    // tpak_enabled: 0 = unset (host predates the field / fresh config) -> the
    // model defaults a slot WITH a rom to enabled; use -1 for explicit off.
    //
    // This is also the legacy Transfer Pak / None setting for hosts that
    // do not pass explicit per-port choices to the accessory picker.
    char tpak_rom_path[RECOMP_LAUNCHER_MAX_TPAKS][512];
    char tpak_save_path[RECOMP_LAUNCHER_MAX_TPAKS][512];
    int  tpak_enabled[RECOMP_LAUNCHER_MAX_TPAKS];

    // ---- mouse controls (GameInfo.has_mouse_controls games; Snap) -----------
    // Opt-in mouse-aim for a keyboard-family source. Only meaningful for
    // player 0 and only when the game sets has_mouse_controls; every other
    // consumer leaves these zero (memset default) and is byte-for-byte
    // unaffected. Appended additively at the end to keep the struct ABI-stable.
    int   mouse_enabled;      // 1 = "Keyboard + Mouse" source (mouse-aim on),
                              // 0 = plain "Keyboard" (mouse off). 0 = also the
                              // unset default; the host seeds the real default.
    float mouse_sensitivity;  // aim rate per mouse-pixel; default 0.06 (host
                              // seeds it). Model clamps to [0.01, 0.50].
                              // 0 = unset -> the model seeds 0.06.
    int   mouse_invert_x;     // bool: invert horizontal mouse aim
    int   mouse_invert_y;     // bool: invert vertical mouse aim (Snap default 1)
    // Left/Right/Middle mouse button -> index into the active profile's
    // ControllerSpec.buttons[] (0..button_count-1), or -1 = none/unbound.
    // NOTE: 0 is a VALID index (the n64 profile's "A"), so 0 is NOT "unset"
    // here — the host seeds real defaults ({A, Z, none} = {0, 2, -1}).
    int   mouse_bind[3];
    // ---- NES-style settings (capability-gated; see has_integer_scale /
    // hdpack_supported below) — appended additively, same ABI convention. ----
    int  integer_scale;       // bool: snap the game image to integer multiples
    int  hdpack_enabled;      // bool: load a Mesen-format HD texture pack
    char hdpack_dir[512];     // folder containing the pack's hires.txt
    // ---- Genesis-style widescreen width (SystemProfile.video.widescreen_cells
    // consoles only) — how many extra 8-px background cells EACH SIDE renders
    // while `widescreen` is on. 0 = unset (host predates this field) -> the
    // model defaults it to 8, the Genesis engine default. Appended additively.
    int  widescreen_cells;    // 1..16

    // ---- live aspect-driven extended view ---------------------------------
    // In a window, the fixed aspect selects the initial size before live
    // resizing takes over. Adaptive + fullscreen ignores the fixed aspect.
    int  adaptive_view;       // bool: logical width follows host drawable aspect

    // ---- netplay launch result (capability-gated by GameInfo.netplay_supported)
    // player_name is persistent host-owned identity; netplay_launch is a
    // transient output and is cleared by the launcher when it initializes.
    char netplay_player_name[64];
    RecompLauncherCNetplayLaunch netplay_launch;

    // ---- per-player SDL gamepad GUID (player_src==2). Empty when none/keyboard.
    // Appended additively; see RECOMP_LAUNCHER_HAS_PLAYER_GAMEPAD_GUID. Hosts
    // persist these as pN_device in settings.toml so multi-pad assignments
    // survive relaunches (instance IDs do not).
    char player_gamepad_guid[RECOMP_LAUNCHER_MAX_PLAYERS][40];

    // ---- controller motion (GameInfo.has_gyro_controls games) ------------
    // Multiplier applied by the host to a controller's angular-rate sensor.
    // 0 means unset and is seeded to 1.0 by the launcher model.
    float gyro_sensitivity;    // 0.25..4.00, 1.00 = game default

    // ---- optional presentation enhancements (capability-gated) -----------
    // Appended additively so zero-initialized existing consumers keep their
    // current settings surface and behavior.
    int sharp_filter;           // integer prescale + fractional linear finish
    int affine_filter;          // selective game-authorized affine smoothing

    // ---- cartridge light sensor (GameInfo.has_solar_sensor games) ---------
    // Appended additively. A few GBA cartridges carry a photodiode the game
    // reads as gameplay input -- Boktai's Gun del Sol charges from real
    // sunlight -- so "how bright is it where the player is" is a launch
    // setting, not an emulator preference.
    //
    // solar_zip is a POSTAL CODE, deliberately text: many are not numeric
    // ("SW1A", "K1A"). Empty means the host must not consult any network.
    char solar_zip[16];
    char solar_country[8];      // Zippopotam-style code: us, ca, gb, de, ...
    int  solar_source;          // 0 = live local weather, 1 = fixed level
    int  solar_manual_step;     // 0..8, used when solar_source == 1
    int  solar_full_sun;        // W/m^2 that reads as full sun; 0 = host default

    // ---- multi-display layout --------------------------------------------
    // Index into GameInfo.display_layout_labels. This is intentionally
    // independent of aspect/widescreen: it describes physical host windows,
    // not how a game's camera is rendered inside one of them.
    int display_layout;
    // ---- PSX geometry-precision settings (capability-gated by
    // GameInfo.has_geometry_precision) — appended additively, same ABI
    // convention as every block above. ----
    // The PS1's GTE projects in 16.16 and then discards the fraction when it
    // saturates screen coordinates to whole pixels, so a moving mesh shimmers;
    // and the GPU interpolates UVs affinely, so large floor/wall textures swim.
    // These are the two opt-in corrections. Both are visual only — the
    // guest-visible GTE screen coordinates stay integer and fully faithful.
    // 0 = off (the faithful default on a fresh config).
    int  geometry_correction;    // bool: sub-pixel vertex precision
    int  perspective_texturing;  // bool: perspective-correct UVs

    // ---- PSX multitap (SCPH-1070) ----------------------------------------
    // Appended additively. When a PSX game advertises num_players >= 3, the
    // launcher can hide seats beyond the two native ports until multitap is
    // on. 0 = off, 1 = on. Hosts should seed from settings (psxrecomp
    // defaults ON when unset). Netplay lobbies with more than 2 seats always
    // arm multitap in the runtime regardless of this flag.
    int  multitap_enabled;

    // Opt-in DualShock-on-multitap-tap hack (0 off, 1 on). Persisted to
    // settings.toml and game.toml [controller] multitap_analog. Hosts may
    // also publish it in match_caps for the session.
    int  multitap_analog;

    // ---- optional host assist/cheat gate ---------------------------------
    // A game that sets GameInfo.has_assist_tools exposes this value in a
    // dedicated launcher view. The host decides which runtime actions it
    // gates. Appended additively so existing consumers remain unchanged.
    int  assist_tools;        // bool: host-defined assists/cheats are enabled

    /* Optional host-consumed bindings. A GameInfo with settings_bindings=1
     * exposes keyboard + standard-controller chips on the Controller page.
     * Keyboard values are SDL scancodes; pad values use the encoding above. */
    int player_key_bind[RECOMP_LAUNCHER_MAX_PLAYERS]
                       [RECOMP_LAUNCHER_MAX_BINDINGS];
    int player_pad_bind[RECOMP_LAUNCHER_MAX_PLAYERS]
                       [RECOMP_LAUNCHER_MAX_BINDINGS];

    // Fast-forward speed as a multiplier of real time, for hosts whose
    // assist page offers a speed slider rather than a fixed rate. 0 = unset;
    // the model seeds it from GameInfo.assist_fast_forward_min. Appended for
    // ABI stability.
    int  assist_fast_forward_multiplier;

    /* Named host shortcuts are independent of settings_bindings: a host can
     * retain its legacy gameplay binding store and still consume these. */
    int assist_key_bind[RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS];
    int assist_pad_bind[RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS];

    /* Local rewind snap-ring capacity (PSX). UI offers 50/100/150/200;
     * 0 = unset -> model seeds 50. See RECOMP_LAUNCHER_HAS_REWIND_DEPTH. */
    int  rewind_depth;
    /* Frames between local rewind snaps. UI offers 1/4/8/12/15; 0 => 15. */
    int  rewind_interval;

    // ---- online identity (GameInfo.has_player_name games) -----------------
    // Persistent host-owned display name (the DS firmware nickname on NDS);
    // empty = the runtime's default. Edited on the dashboard IDENTITY card;
    // the host validates on use and persists it like bios_path. Appended
    // additively, same ABI convention as every block above.
    char player_name[64];

    /* GLSL .glsl/.glslp path selected from Display settings. Empty = disabled.
     * Appended for ABI stability; see GameInfo.has_shader. */
    char shader_path[512];

    /* How a low-res FMV is reconstructed when it is scaled up to the window.
     * Separate from texture_filter: that one is about the 3D rasterizer's
     * texture sampling, this one is about a decoded video frame, and the right
     * answer differs (a movie wants reconstruction, a PSX texture usually wants
     * the native look). Only consulted while antialiasing is on.
     *   0 = unset -> the model seeds RECOMP_LAUNCHER_FMV_FILTER_BICUBIC
     *   1 nearest, 2 bilinear, 3 sharp-bilinear, 4 bicubic
     * Stored 1-based so a zero-initialized host predating the field gets the
     * default rather than silently pinning "nearest". See GameInfo.has_fmv_filter.
     * Appended additively. */
    int  fmv_filter;

    /* Driver vsync at present time (GameInfo.has_vsync consoles).
     *   RECOMP_LAUNCHER_VSYNC_ON (1)        tear-free, swap waits on the panel
     *   RECOMP_LAUNCHER_VSYNC_OFF (2)       immediate swap, lowest display latency
     *   RECOMP_LAUNCHER_VSYNC_ADAPTIVE (3)  vsync above the refresh, immediate below
     * 0 = unset -> the model seeds ON. Deliberately NOT stored as the host's
     * own 1/0/-1 encoding: 0 is a meaningful value there ("off"), which a
     * zero-initialized host predating this field could not be told apart from
     * "no opinion". Appended additively. */
    int  vsync;
    // ---- optional source-ROM patch --------------------------------------
    // The launcher always verifies rom_patch_source_path as the stock image,
    // then prepares a cached effective image from rom_patch_path. The host
    // uses rom_patch_sha1 as the effective runtime identity gate.
    int  rom_patch_enabled;
    char rom_patch_path[512];
    char rom_patch_source_path[512];
    char rom_patch_sha1[41];
    char rom_patch_crc32[9];

    /* Local rewind on/off (GameInfo.has_rewind_depth consoles).
     *   0 = off, 1 = on.
     * Stored plainly rather than 1-based like vsync, because here "unset" and
     * "off" are the same answer: the host default is off, so a zero-initialized
     * host predating this field gets the default it would have picked anyway.
     * The ring holds whole-machine snapshots on a frame cadence, which is why
     * it is opt-in. Appended additively. */
    int  rewind_enabled;

    /* ---- selected disc (GameInfo.discs titles) ---------------------------
     * 1-based number of the disc the player has selected, so the choice is an
     * ordinary persisted setting the host writes to its settings file
     * alongside every other row here — which is what lets an external
     * launcher manage it, and what makes the last-played disc come back next
     * session. 0 = unset: the launcher seeds it by matching initial_rom
     * against the roster, falling back to disc 1. Appended additively. */
    int  disc_index;

    /* NDS virtual stylus overlay. 0 is unset and means the launcher default
     * for the console, which is enabled; 1 is explicitly enabled, -1 is
     * explicitly disabled. Bindings live in assist_key_bind/assist_pad_bind so
     * they appear in the Controller page with the rest of host-owned binds. */
    int  virtual_stylus;

    /* Presentation frame blending (GameInfo.has_frame_blend consoles):
     * average each presented frame with the previous one, so a game's
     * alternate-frame flicker "transparency" (thrusters, explosions) reads
     * as steady translucency instead of breaking up on a tear or on the
     * duplicated frame a 60.00 Hz panel makes of the 60.0988 Hz guest.
     * Costs half a frame of motion ghosting. 0 = off (the faithful
     * default). Appended for ABI stability. */
    int  frame_blend;

    /* Run-ahead depth in frames (GameInfo.has_run_ahead consoles): how many
     * frames the runtime speculates past the one being shown, so that the
     * game's own internal input latency is hidden. The runtime advances the
     * machine, snapshots, runs N more frames with the same input, presents
     * the last one, then restores -- so the picture the player sees is the
     * one their input will have produced N frames from now.
     *
     * Costs N extra emulated frames per displayed frame, and it is strictly
     * a LOCAL prediction: a peer cannot be speculated about, so a host must
     * refuse it during netplay regardless of this value.
     *
     * 0 = off, which is both "unset" and the faithful default -- a
     * zero-initialized host predating this field gets exactly the behavior
     * it had. RECOMP_LAUNCHER_RUN_AHEAD_MAX bounds what the UI offers.
     * Appended for ABI stability. */
    int  run_ahead;

    /* The committed renderer, by ID rather than by index (GameInfo
     * .renderer_ids). Empty = unset: the launcher then picks a default from
     * the host's list and writes the ID back here.
     *
     * WHY A NAME AND NOT `renderer` ABOVE. `renderer` is an INDEX into a list
     * the host supplies at run time. Persist an index and the meaning of a
     * saved settings file changes the day the host adds, removes or reorders
     * a renderer -- a player who chose the last entry silently gets a
     * different one. The ID is the host's own stable name for the backend
     * (n64lle: "software" / "opengl"), which is also the string its engine
     * understands, so the round trip is lossless and reorder-proof. This is
     * the same contract `audio_device` already uses for device names.
     *
     * `renderer` is still maintained beside it for every existing host.
     * Appended for ABI stability; a zero-initialized host reads as unset. */
    char renderer_id[64];
    // Live device selection returned to the host; SDL instance ID plus one,
    // zero = unspecified. Never persist across processes (use the GUID above).
    uint32_t player_gamepad_instance[RECOMP_LAUNCHER_MAX_PLAYERS];
    /* Scanline post-process on/off (GameInfo.has_scanlines consoles). 0 = off
     * (also the unset default, like rewind_enabled — the host default is off, so
     * a zero-initialized host predating this field gets the right answer), 1 =
     * on. Appended additively. */
    int  scanlines;
    /* Scanline dark-gap depth as a percent. 0 = unset -> the model seeds 50; the
     * effective range is 1..100. Stored as a percent (not 0..1) so the whole
     * settings struct stays plain-int. Appended additively. */
    int  scanline_strength_pct;
    // Local display choice from GameInfo.netplay_view_labels. Persisted by
    // the host, separate from single-player aspect and match capabilities.
    int netplay_view_index;
    /* Internal resolution chosen from the host's vocabulary
     * (GameInfo.internal_resolution_labels/_values). The encoding is the
     * host's, but the convention is: 0 = unset (a host that predates this
     * field, or none chosen: the legacy `supersampling` stands), 1 = native,
     * -1 = match the display, -2 = auto (match the display, stepping down
     * while the game would miss frames: what used to be a separate Dynamic
     * resolution switch), N >= 2 = target output lines (720, 1080, 1440,
     * 2160, 2880, 4320, or a host-synthesized legacy entry).
     * Only meaningful when the host supplied a vocabulary. Appended
     * additively; a zero-initialized host reads as unset. (psxrecomp no
     * longer offers the row: its built-in Internal Resolution mod owns the
     * value, docs/SETTINGS_STANDARD.md. The field stays for other hosts.) */
    int  internal_resolution;
    /* Host-owned NES Zapper switches when GameInfo.settings_bindings is set.
     * 0 = unset (enabled), 1 = enabled, -1 = disabled. */
    int zapper_mouse, zapper_crosshair;
    /* (dynamic_resolution / dynamic_resolution_min were removed: dynamic
     * resolution is internal_resolution = -2, auto, and its floor is the
     * host's own.) */
    /* Host rendering pipeline (GameInfo.has_render_pipeline), 0/1 each.
     * render_thread runs the renderer on its own thread; present_thread and
     * frame_generation only take effect with it on. Applied at next launch.
     * Appended additively; a zero-initialized host reads as off. */
    int  render_thread;
    int  present_thread;
    int  frame_generation;
    /* (quality_preset / quality_base were removed with the Graphics preset
     * row.) */
    /* Used only by hosts declaring assist_fast_forward_divisor > 1. */
    int  fast_forward_toggle_mode;
    /* Host-owned policy: resolution/SSAA may be reduced to keep up. */
    int  automatic_quality;

    /* "Record replay" (GameInfo.has_record_replay consoles): 1 = the host
     * records the next session as a replay from power-on, for automated
     * testing. A per-launch choice, not a preference: hosts seed it from
     * their own session state and should not persist it, so a tick is never
     * left on by accident. 0 = off (the default, and what a zero-initialized
     * host predating this field gets). Appended for ABI stability. */
    int  record_replay;
    /* Stable OS device identity (SHA-256 of model + path/serial), never an
     * SDL instance number. "manual" requires a fresh explicit selection when
     * no stable physical identity is available. Empty keeps legacy GUID lookup.
     * Friendly names remain useful while a saved device is disconnected.
     * Tail-only extension: existing settings offsets remain unchanged. */
    char player_gamepad_identity[RECOMP_LAUNCHER_MAX_PLAYERS][65];
    char player_gamepad_name[RECOMP_LAUNCHER_MAX_PLAYERS][64];
    /* Host-defined bundled MSU pack ID; empty means the custom path above.
     * Only used by hosts supplying GameInfo.msu1_packs. */
    char msu1_pack[64];
    char base_aspect[16]; /* Original picture W:H, independent of view expansion. */
    int wii_remote_audio_fallback; /* Use normal game output if the controller has no speaker. */
};
#define RECOMP_LAUNCHER_HAS_PLAYER_GAMEPAD_IDENTITY 1
#define RECOMP_LAUNCHER_HAS_ZAPPER_SETTINGS 1

/* Largest run-ahead depth the launcher will offer for
 * RecompLauncherCSettings.run_ahead. Deeper than this and the cost (one full
 * extra emulated frame each) buys latency the player cannot feel, while the
 * mispredictions a deep speculation makes become visible. A host whose
 * runtime clamps lower still clamps on read; the UI never offers more. */
#define RECOMP_LAUNCHER_RUN_AHEAD_MAX 4

/* Values for RecompLauncherCSettings.vsync (1-based; 0 = unset). */
#define RECOMP_LAUNCHER_VSYNC_ON       1
#define RECOMP_LAUNCHER_VSYNC_OFF      2
#define RECOMP_LAUNCHER_VSYNC_ADAPTIVE 3
#define RECOMP_LAUNCHER_VSYNC_VRR      4
#define RECOMP_LAUNCHER_VSYNC_COUNT    4

/* Values for RecompLauncherSettings.fmv_filter (1-based; 0 = unset). */
#define RECOMP_LAUNCHER_FMV_FILTER_NEAREST  1
#define RECOMP_LAUNCHER_FMV_FILTER_BILINEAR 2
#define RECOMP_LAUNCHER_FMV_FILTER_SHARP    3
#define RECOMP_LAUNCHER_FMV_FILTER_BICUBIC  4
#define RECOMP_LAUNCHER_FMV_FILTER_COUNT    4
/* Hosts can #ifdef on this to stay source-compatible with older recomp-ui. */
#define RECOMP_LAUNCHER_HAS_FMV_FILTER 1

/* Hosts can #ifdef on this to stay source-compatible with older recomp-ui. */
#define RECOMP_LAUNCHER_HAS_FRAME_BLEND 1
/* Scanline post-process (Settings.scanlines / scanline_strength_pct,
 * GameInfo.has_scanlines). Hosts #ifdef on this to stay source-compatible with
 * older recomp-ui that lacks the fields. */
#define RECOMP_LAUNCHER_HAS_SCANLINES 1

// ---- host verification/inspection results (filled by the callbacks below) ----
// Plain-C structs so a host can implement the callbacks with zero launcher
// internal types. Mirror what the legacy launcher computed inline.
#define RECOMP_LAUNCHER_HAS_SBI_STATUS 1
enum { RECOMP_SBI_NA = 0, RECOMP_SBI_MISSING = 1, RECOMP_SBI_OK = 2 };
/* Whether the disc's serial is one this build lists. Hosts #ifdef on this to
 * stay source-compatible with older recomp-ui that lacks the fields. A host
 * that does not say (0) gets the old Serial row: a tick for any serial read. */
#define RECOMP_LAUNCHER_HAS_SERIAL_STATUS 1
enum { RECOMP_SERIAL_UNSAID = 0, RECOMP_SERIAL_LISTED = 1, RECOMP_SERIAL_NOT_LISTED = 2 };
typedef struct RecompLauncherCDiscVerify {
    char serial[16];   // e.g. "SCUS-94423"; "" = unknown/unread
    char region[8];    // e.g. "NTSC-U"; "" = unknown
    int  iso_ok;       // ISO9660 / system header present
    int  verdict;      // 0 none, 1 ok, 2 warn, 3 bad
    /* Appended for ABI: TOC / netplay mount gate (memset 0 = legacy host). */
    int  track_count;      // mounted iso_track_count; 0 if TOC not opened
    int  netplay_ok;       // 1 = mount satisfies game.toml [netplay] policy
    char disc_fp[65];      // lowercase hex SHA-256 TOC fingerprint; "" if none
    char netplay_detail[160];
    int sbi_status; // RECOMP_SBI_*; zero means no requirement recorded by host.
    int profile_handoff; // host verified another shipped backend; close without committing edits
    /* Appended for ABI (memset 0 = a host that does not say). With
     * RECOMP_SERIAL_NOT_LISTED, `serial` holds what was read from the disc
     * ("" when nothing was read), never the serial the build expects. */
    int  serial_status;         // RECOMP_SERIAL_*
    char expected_serials[96];  // what this build lists, e.g. "SLES-03396"; "" if unknown
} RecompLauncherCDiscVerify;

/* Host BIOS check for the first-run setup wizard (has_bios games). */
typedef struct RecompLauncherCBiosVerify {
    int  ok;           // 1 = usable BIOS present (linked / ready to Play)
    int  warn;         // 1 = size/CRC soft mismatch (still ok to boot)
    char detail[160];  // short status for the UI
    /* 1 = file looks valid but is not compiled into this binary — player must
     * Generate & rebuild (or switch back to a linked BIOS like OpenBIOS).
     * Appended for ABI compatibility; older hosts leave it 0 via memset. */
    int  needs_regen;
    /* 1 = the selected image needs no BIOS at all (a cartridge in a build that
     * also runs disk images): the SYSTEM card and the dashboard's "required"
     * notice hide and PLAY is not gated. Only bios_verify_for_rom, which sees
     * the image, can know this. Appended; older hosts leave it 0. */
    int  not_needed;
} RecompLauncherCBiosVerify;

/* Optional progress callback for prepare_with_progress (worker thread).
 * pct is 0..1 when known; negative means indeterminate. message may be NULL. */
typedef void (*RecompLauncherCPrepareProgressFn)(void* ctx, float pct,
                                                 const char* message);
/* Cooperative preparation reports return zero after Cancel/window close.
 * Hosts check between bounded work units and before publishing their cache. */
typedef int (*RecompLauncherCPrepareReportFn)(void* ctx, float pct,
                                             const char* message);

typedef struct RecompLauncherCMemcard {
    int           valid;          // 128 KB + "MC" magic present
    int           used_blocks;    // 0..15
    unsigned char block_used[15]; // per-block: 1 = occupied
} RecompLauncherCMemcard;

/* Host-owned card images, without the PS1 block editor/formatter contract.
 * SAVE_HOST_MEMCARD uses the existing Settings.memcard_path slots. All strings,
 * descriptors and callback context are borrowed for the launcher call. */
typedef struct RecompLauncherCCardPathSlot {
    const char* label;                 /* e.g. "Card 1" */
    const char* empty_label;           /* host meaning of an empty path */
    const char* const* patterns;       /* native/in-app file picker filters */
    int pattern_count;
    const char* filter_description;
} RecompLauncherCCardPathSlot;

/* One host card inspection (RecompLauncherCCardPaths.inspect). */
typedef struct RecompLauncherCCardInfo {
    int  valid;        /* 1: the host can use this card; 0: refused (status says why) */
    int  capacity;     /* units the card holds (blocks); 0 = unknown: no usage bar */
    int  used;         /* units in use, 0..capacity */
    char status[160];  /* UTF-8 line shown under the usage bar; may be empty */
} RecompLauncherCCardInfo;
#define RECOMP_LAUNCHER_HAS_HOST_CARD_INSPECT 1

/* A save that is more than one raw file, or that the host has to check, behind
 * the ordinary Save row (sram_path / native_save_path names what the row shows).
 * The row, its Import and Clear buttons, the file picker and the status line
 * stay as they are; the host does what the launcher otherwise does with one
 * file. Both calls return 0 on success. A nonzero return leaves the save that is
 * there as it was. message is the status line either way, UTF-8. The original
 * file is only read. Borrowed for the launcher call. */
typedef struct RecompLauncherCNativeSaveHost {
    void* ctx;
    const char* const* patterns;       /* file picker filter; NULL: *.srm, *.sav */
    int pattern_count;
    const char* filter_description;
    int (*import_file)(void* ctx, const char* source, char* message, size_t message_size);
    int (*clear)(void* ctx, char* message, size_t message_size);
    const char* said;                  /* the status line that the row begins with, until the player does something there; NULL: none. Appended. */
    const char* import_label;          /* what the row's first button says; NULL: Import. Appended. */
    /* For a console whose save is a folder of files, and a game may have several
     * (SystemProfile save kind SAVE_FOLDER): what the row says of the saves that
     * are there, such as "3 saves"; NULL or "": no save yet. The first button
     * picks a folder, and import_file gets that folder. Appended. */
    const char* (*shown)(void* ctx);
} RecompLauncherCNativeSaveHost;
#define RECOMP_LAUNCHER_HAS_SAVE_FOLDER 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_SAID 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_LABEL 1

/* What a host says of a picked game file that it identifies itself
 * (GameInfo.rom_identify): the card's marked line and the reason below it. On a
 * disc console the two stand with disc_verify's checklist. */
typedef struct RecompLauncherCRomIdentity {
    char headline[64];                 /* "" keeps the launcher's own words */
    char detail[512];
    /* A refused file that only lacks another one: the id of that system file
     * (GameInfo.system_files) and what to say. The launcher then asks for it at
     * once, in the same step as the pick, until the host accepts the pair or
     * the player cancels, which brings back the file chosen before, if any. */
    char companion[64];
    char companion_ask[512];
    /* An accepted pick that stands for another file, such as one part of an
     * extracted game: the file to remember and to launch. "" keeps the pick. */
    char path[1024];
} RecompLauncherCRomIdentity;
#define RECOMP_LAUNCHER_HAS_ROM_COMPANION 1

typedef struct RecompLauncherCCardPaths {
    const RecompLauncherCCardPathSlot* slots;
    int slot_count;                    /* 1..2, the Settings storage capacity */
    void* ctx;
    /* Required. 0 accepts; nonzero refuses and fills UTF-8 error. Empty paths
     * also pass through validation. No dialogs, creation or persistence here. */
    int (*validate)(void* ctx, int slot, const char* path,
                    char* error, size_t error_size);
    /* Optional: enables New. Called only after an explicit destination pick.
     * 0 succeeds; nonzero preserves the current path and fills error. The host
     * owns formatting and must refuse overwriting an existing card. The new
     * file is validated before its path is adopted. No built-in formatting. */
    int (*create)(void* ctx, int slot, const char* path,
                  char* error, size_t error_size);
    /* Optional, appended: nonzero gives every slot the Enabled switch of the
     * PlayStation card screen, with its meaning. The state is
     * Settings.memcard_enabled[slot] with that field's encoding (in: 1 on,
     * -1 off, 0 unset = on; back: read it as > 0). A disabled slot keeps its
     * path and the host presents no card to the guest. A switched slot has
     * no Eject button: turning Enabled off is how its card is disconnected,
     * and Restore Defaults clears the path. Zero (older hosts): no switch,
     * Eject clears the path, and this mode never reads memcard_enabled. */
    int enable_switch;
    /* Optional, appended: reads the card at a non-empty path and fills info
     * (capacity, used, status). Return 0 when info is filled; nonzero when
     * the host has nothing to report (the slot then draws as without an
     * inspector and never blocks). Read only: no dialogs, writes or creation.
     * An enabled slot whose card reports valid = 0 disables PLAY and shows
     * the status as the reason. Called at launcher start, after each accepted
     * path, after Restore Defaults and before a launch. */
    int (*inspect)(void* ctx, int slot, const char* path,
                   RecompLauncherCCardInfo* info);
    /* Optional: resolve an enabled empty slot to a host-owned default card.
     * The host may reuse or exclusively create its default image, returning 0
     * and a non-empty UTF-8 path, or nonzero with error. Called at startup,
     * when enabling an empty slot, after defaults and before launch; never in
     * session. Explicit paths are never passed here. Failure blocks PLAY.
     * Hosts without this callback retain their existing empty-slot meaning. */
    int (*resolve_empty)(void* ctx, int slot, char* path, size_t path_size,
                         char* error, size_t error_size);
    /* Optional import of a player-selected card/save into a host-owned card.
     * Called only for a non-empty Browse selection, before validate. Return
     * zero and a non-empty output path on success. The original stays read-only.
     * Null preserves direct path selection. Creation never calls this hook. */
    int (*import_file)(void* ctx, int slot, const char* source,
                       char* output, size_t output_size,
                       char* error, size_t error_size);
} RecompLauncherCCardPaths;

// One Transfer Pak slot's inspection result (filled by the tpak_inspect
// callback below). The HOST owns all cartridge knowledge — header sniffing,
// which Gen-1 charmap decodes the trainer name (ASCII for Stadium US, kana
// for Pocket Monsters Stadium J), what the cart is called on screen — so the
// launcher stays console-generic and just renders these facts.
/* Optional cartridge library shared by offline accessories and netplay. */
typedef struct RecompLauncherCCartridgeLibrary {
    void *ctx;
    int count;
    int (*get)(void *ctx, int index, char *label, size_t label_cap,
               char *path, size_t path_cap, int *verified);
    int (*set_path)(void *ctx, int index, const char *path);
    int (*choice_get)(void *ctx);
    int (*choice_set)(void *ctx, int choice);
    const char *(*save_get)(void *ctx);
    int (*save_set)(void *ctx, const char *path);
    int (*ready)(void *ctx);
    const char *(*status)(void *ctx);
    int (*locked)(void *ctx);
    const char *room_notice;
    /* Optional title layout: share the room's side panel between Cartridges
     * (initially selected) and Chat. Other titles keep the ordinary layout. */
    int tabbed_room;
    /* Optional: the player's game and save for a room are not chosen in the
     * room but imported from a launcher setting the title names (for example
     * the Player 1 card's Transfer Pak cartridge and battery save). When set,
     * the room shows this text where the game and save pickers would be, and
     * offers neither picker; choice_get/save_get still report what is
     * imported. NULL keeps the pickers. */
    const char *(*import_note)(void *ctx);
} RecompLauncherCCartridgeLibrary;
#define RECOMP_LAUNCHER_HAS_CARTRIDGE_IMPORT 1

typedef struct RecompLauncherCTpak {
    int  valid;             // recognized GB cartridge
    char cart_label[96];    // display name, UTF-8 (kana ok; "" => show the file name)
    char trainer_name[32];  // decoded save-file trainer name ("" = no/unreadable save)
    char trainer_id[16];    // decoded trainer ID, ready to display ("" = none)
    // Cartridge art tint drawn by the launcher's native cart glyph:
    // 0 unknown/other (gray), 1 red, 2 blue, 3 yellow, 4 green.
    int  cart_kind;
    // Optional host validation (RECOMP_LAUNCHER_HAS_TPAK_VALIDATION). A
    // cartridge or battery save the player picks that the host refuses is not
    // taken: the card keeps the previous file and shows `refusal`. A refused
    // file already in the profile (saved by an older build) blocks Play.
    int  rom_refused;
    int  save_refused;
    char refusal[192];      // why, for the player (UTF-8)
} RecompLauncherCTpak;
#define RECOMP_LAUNCHER_HAS_TPAK_VALIDATION 1

// One image of a multi-image title, as the BUILD knows it. A PSX game built
// from a 3-disc set publishes three of these, in disc order, and the launcher
// renders a "Disc Selection" dropdown so the player picks which one Play
// boots. This is the build's roster — the discs the game was compiled
// against — not a scan of the player's folder; a player who moved one image
// still browses for it, and that browse rebinds only the selected slot.
typedef struct RecompLauncherCDisc {
    // Disc number as printed on the media (1-based). 0 => use the array
    // position + 1, so a host may leave this unset for an ordinary 1..N set.
    int         number;
    // Optional display name for the dropdown row. NULL/"" => the launcher
    // shows "Disc <number>". Borrowed; must outlive the run_window call.
    const char* label;
    // The image the build was made against (a .cue where one exists).
    // Borrowed; must outlive the run_window call.
    const char* path;
} RecompLauncherCDisc;

/* One catalogued dump of a cartridge title, so the launcher can say WHICH ROM
 * the player picked instead of only "not recognized". A port lists the dump
 * it was built from (supported = 1) and the ones players commonly confuse it
 * with: other revisions, other regions, collection re-releases, even sibling
 * games. Digests cover the image with any copier/iNES header stripped, as
 * hex (any case); NULL/"" leaves a digest out. An entry matches when every
 * digest it gives equals the file's, so give at least one. A supported match
 * verifies the ROM; any other match is reported by label, with `note`. */
typedef struct RecompLauncherCRomRevision {
    const char* label;       /* "Mega Man X (USA) (Rev 1)" */
    const char* sha256_hex;
    const char* sha1_hex;
    const char* crc32_hex;
    int         supported;   /* 1 = this build runs it */
    const char* note;        /* shown when this one is picked; NULL: none */
} RecompLauncherCRomRevision;

#define RECOMP_LAUNCHER_HAS_ROM_SOURCES 1
#define RECOMP_LAUNCHER_MAX_ROM_SOURCES 8
enum {
    RECOMP_LAUNCHER_ROM_SOURCE_MISSING = 0,
    RECOMP_LAUNCHER_ROM_SOURCE_VERIFIED = 1,
    RECOMP_LAUNCHER_ROM_SOURCE_INVALID = 2
};
/* Optional Home source tabs. The host reuses its existing image verifier and
 * persistence; get is a lightweight snapshot, not a new verification pass.
 * Exactly one source is primary and uses the launcher's existing ROM model.
 * Other sources never replace the ROM returned by the launcher. */
typedef struct RecompLauncherCRomSource {
    char label[128];
    char path[1024];
    char status_text[256];
    char boxart_path[1024]; /* absolute, or relative to the launcher assets */
    int required;
    int primary;
    int status;
    const char* const* patterns;
    int num_patterns;
    const char* filter_desc;
} RecompLauncherCRomSource;
typedef struct RecompLauncherCRomSourceProvider {
    void* ctx;
    int (*count)(void* ctx); /* 1..RECOMP_LAUNCHER_MAX_ROM_SOURCES */
    int (*get)(void* ctx, int index, RecompLauncherCRomSource* out);
    /* 1 accepted, 0 refused. get must expose the attempted path/status on
     * refusal so the tab can explain an invalid selection. Borrowed filter
     * strings and this provider must outlive the launcher call. */
    int (*set_path)(void* ctx, int index, const char* path);
    const char* (*last_error)(void* ctx);
} RecompLauncherCRomSourceProvider;

#define RECOMP_LAUNCHER_HAS_SAVE_IMPORTS 1
enum {
    RECOMP_LAUNCHER_SAVE_IMPORT_EMPTY = 0,
    RECOMP_LAUNCHER_SAVE_IMPORT_INVALID = 1,
    RECOMP_LAUNCHER_SAVE_IMPORT_READY = 2,
    RECOMP_LAUNCHER_SAVE_IMPORT_DONE = 3
};
typedef struct RecompLauncherCSaveImportFile {
    int number;                 /* positive host-defined native source number */
    int valid;
    char label[128];
    char summary[256];
} RecompLauncherCSaveImportFile;
typedef struct RecompLauncherCSaveImportPreview {
    int available;              /* this ROM source supports native import */
    int state;
    int target_exists;          /* destination saved progress already exists */
    char path[1024];
    char status_text[512];
    int file_count;
    const RecompLauncherCSaveImportFile* files; /* host-owned span of file_count entries */
    const char* const* patterns;
    int num_patterns;
    const char* filter_desc;
} RecompLauncherCSaveImportPreview;
/* Optional native-save importer, indexed by Home ROM source. The host owns
 * format validation, conversion, locking and transactional replacement.
 * get is a cached snapshot on the UI thread. preview and commit run on the
 * launcher's existing owned preparation worker, with all other provider
 * access excluded until it joins. preview with an empty path clears only the
 * cached picker selection. preview never changes native progress;
 * commit revalidates and changes only the declared destination save. A started
 * commit must finish its transaction even if the player closes the window.
 * The provider and borrowed filter strings outlive the launcher call. The files
 * span remains valid until the next preview/commit begins; release all views
 * before starting that worker. Labels and summaries are NUL-terminated. */
typedef struct RecompLauncherCSaveImportProvider {
    void* ctx;
    int (*get)(void* ctx, int source, RecompLauncherCSaveImportPreview* out);
    int (*preview)(void* ctx, int source, const char* path);
    int (*commit)(void* ctx, int source, int source_file);
    const char* (*last_error)(void* ctx);
} RecompLauncherCSaveImportProvider;

#define RECOMP_LAUNCHER_HAS_VERIFIED_ROM_CHANGED 1
typedef struct RecompLauncherCDeviceTest {
    int running;
    float level;             // normalized 0..1, optional live input meter
    char message[512];       // optional host-owned test feedback
    char level_label[128];   // optional measured level / clipping feedback
} RecompLauncherCDeviceTest;

typedef struct RecompLauncherCFixedController {
    int port;                 // zero-based physical controller port
    const char* name;
    const char* status;       // optional host device status
    const char* hint;         // optional player instructions
    const char* image_path;   // optional launcher artwork, relative to bundle
    // The host owns the labels and selection during recomp_launcher_run_window.
    // A choice changes an input of the fixed device, never its physical port.
    const char* choice_label;
    const char* const* choices;
    int choice_count;
    int* selected_choice;
    // Optional host input test. action: 0 poll, 1 start, 2 stop. The host
    // owns capture and reports errors; the UI never opens an input device.
    void* test_context;
    void (*test_input)(void* context, int action, int selected_choice,
                       RecompLauncherCDeviceTest* state);
    int* input_gain_db;      // optional host-owned input boost, 0..30 dB
    // Optional physical input on a fixed accessory. These rows use the
    // normal player_key_bind / player_pad_bind arrays for this port.
    const char* const* binding_labels;
    int binding_count;
} RecompLauncherCFixedController;
/* Optional host-backed peripherals. The host owns persistence and device I/O;
 * the launcher commits a selection only after apply returns success. All
 * borrowed storage must outlive run_window. A zero-initialized host has no UI. */
typedef struct {
    const char* label;
    int needs_image;
} RecompLauncherCPeripheralKind;
typedef struct {
    int kind;
    int read_only;
    char image_path[1024];
    char save_path[1024]; /* optional cartridge battery save */
} RecompLauncherCPeripheralConfig;
typedef struct {
    const char* label;
    const RecompLauncherCPeripheralKind* kinds;
    int num_kinds;
    RecompLauncherCPeripheralConfig config;
    int ready; /* host validated; unavailable saved images block Launch */
    char status[160];
    char error[256];
    int controller_port; /* one-based fixed controller tab, zero for the peripherals panel */
    int reader_kind; /* positive kind with a ROM selector; host supplies ready */
    int gba_kind; /* positive kind for a GBA cartridge with separate save on a controller tab */
    int off_when_zero; /* kind 0 disables this socket instead of using a pad */
    char cartridge_art[256]; /* optional launcher-relative image of the complete cartridge front */
    int keyboard_kind; /* positive kind that exclusively owns the host keyboard */
    /* Set by the launcher on a console whose profile has keyboard_returns: a
     * player's Input took the keyboard, and the slot has keyboard_kind again once
     * no player has it. Cleared when somebody picks a kind here. The host can keep
     * it, to tell a slot that waits from one that somebody disconnected. */
    int keyboard_waits;
} RecompLauncherCPeripheral;

/* Additional host-owned firmware/system inputs. The host validates original
 * files, owns persistence and extraction, and reports the current verdict.
 * Callbacks and their context must outlive the launcher. */
#define RECOMP_LAUNCHER_HAS_SYSTEM_FILES 1
#define RECOMP_LAUNCHER_MAX_SYSTEM_FILES 16
typedef struct RecompLauncherCSystemFile {
    char id[64];
    char label[128];
    char path[1024];
    char status[512];
    char file_patterns[256]; /* comma-separated picker globs */
    int required;
    int verified;
    /* Optional: what the Browse button calls this file, as rom_noun does for
     * the ROM ("Patch" gives "Browse For Patch"). "" => "File". Appended. */
    char noun[32];
    /* Nonzero: the player meets this file only when a picked image asks for it
     * (RecompLauncherCRomIdentity.companion); it has no row. Appended. */
    int asked_only;
} RecompLauncherCSystemFile;
#define RECOMP_LAUNCHER_HAS_SYSTEM_FILE_NOUN 1
typedef struct RecompLauncherCSystemFiles {
    void* ctx;
    int (*count)(void* ctx);
    int (*get)(void* ctx, int index, RecompLauncherCSystemFile* out);
    int (*set)(void* ctx, const char* id, const char* original_path);
} RecompLauncherCSystemFiles;

/* Opt-in, host-defined controller choices, independent of physical Input.
 * The host owns this list for the launcher lifetime. The first matching
 * choice is the default. A single match is displayed as a fixed label. */
typedef struct RecompLauncherCControllerType {
    int mode;                /* value in settings.pad_mode[port] */
    unsigned ports;          /* bit 0 = Player 1 */
    int player_limit;        /* when selected on port 1, 0 keeps all seats */
    const char* label;
    const char* help;
    const char* image_path;  /* optional asset, defaults to console pad */
    /* Appended; zero keeps what a list without it does. Nonzero: this
     * controller has a screen of its own. As soon as one entry of the list
     * sets it, the "Screen layout" row (GameInfo.display_layout_labels) is
     * greyed while no visible player has such a controller, and says so.
     * Settings.display_layout keeps its value meanwhile. */
    int second_screen;
} RecompLauncherCControllerType;

typedef struct RecompLauncherCGameInfo {
    const char*    name;
    const char*    region;
    uint32_t       expected_crc;
    int            has_expected_crc;
    const uint8_t (*known_sha256)[32];
    size_t         num_known_sha256;
    /* Accepted SHA-1 fingerprints as 40-char lowercase hex strings — the
     * identity cartridge consoles (GBA, SNES) actually gate on. The launcher
     * computes SHA-1 over the picked ROM and matches any entry, so its
     * "verified" check agrees with the game runtime's real gate. NULL/0 =>
     * no SHA-1 check. Preferred over expected_crc for those consoles (a
     * CRC32 is dump-specific; SHA-1 is the canonical ROM identity). */
    const char* const* known_sha1_hex;
    size_t         num_known_sha1;
    int            widescreen_supported;   /* hide Widescreen settings when 0 */
    /* How many players the GAME supports (1..RECOMP_LAUNCHER_MAX_PLAYERS),
     * additionally capped by the active console profile. The launcher hides
     * Player N+ rows when this is N — e.g. SMW Co-op is 2-player even though
     * the shared ABI can store 5. 0 means "unset" and is treated as 2 for
     * backward compatibility with callers that predate this field. */
    int            num_players;
    int            msu1_supported;
    const char*    msu1_note;          /* shown under MSU-1 settings (which patch) */
    const char*    msu1_patch_path;
    const char*    sram_path;          /* "saves/<title>.srm" (exe-anchored) for SAVES panel */
    const char*    platform;           /* console subtitle under the title, e.g. "PLAYSTATION",
                                          "SUPER NINTENDO". NULL => no subtitle. */
    const char*    theme;              /* built-in theme name: "psx" for the PlayStation look,
                                          NULL/other => default CRT-console theme. */
    /* config.ini path for hotkeys and SNES/Wii launcher settings (surgical edits).
     * NULL => "config.ini" in cwd (exe-anchored by main). These settings are
     * loaded and edited keys saved by recomp_launcher_run_window itself on
     * Play, Quit, and Relaunch, even if the host does not write the result.
     * Games pass their --config override here so all edits follow it.
     * Other consoles retain their host-owned settings formats. */
    const char*    config_path;
    /* Keyboard-bind file path the Controller rebind page persists to. NULL
     * => "keybinds.ini" in cwd (exe-anchored), matching each runtime's own
     * default (recompui_keybinds_init(NULL) / psx_keybinds_init(NULL)) so the
     * launcher and the game agree on one file without a host having to set
     * this. The ON-DISK FORMAT is chosen automatically from the active
     * SystemProfile (launcher_system.h) — not from a separate flag here:
     * PSX games get psxrecomp's own psx_keybinds.c format (24 keys, section
     * [player1]/[player2], names up/down/.../rs_right) so rebinds actually
     * reach the game; every other console keeps this launcher's generic
     * keybinds.c format exactly as before. Pass a host-specific path only
     * when the game's cwd won't match the launcher's (e.g. a differently
     * anchored --keybinds override). */
    const char*    keybinds_path;

    // Controller pad-mode (PlayStation-style analog/digital emulation). Consoles
    // without pad modes (SNES) leave pad_mode_supported = 0 and the selector + the
    // analog/digital art are never shown (the generic pad.tga is used).
    int            pad_mode_supported;    // 0 = no pad-mode UI at all; 1 = show the selector + swapping art
    int            pad_mode_selectable;   // 0 = hide selector, force locked_pad_mode (game.lock_mode)
    int            locked_pad_mode;       // forced mode when !pad_mode_selectable
    int            lock_device;           // 1 = hide the player controller cards entirely (fixed pad)
    // Aspect ratios offered. bit0 = 4:3 (implied/always), bit1 = 16:9, bit2 = 21:9.
    // 0 = fall back to the legacy widescreen_supported bool (SNES: 16:9 toggle).
    int            aspect_mask;

    // ---- deeper PSX-style settings capability flags ----
    // 0 => that control is hidden entirely; SNES/other consoles that leave all
    // of these 0 keep exactly today's minimal settings surface.
    int  has_window_size;       // px window-size control (else the legacy window_scale cycle stays)
    int  has_renderer;          // Software/OpenGL toggle
    int  has_supersampling;
    int  has_antialiasing;
    int  has_texture_filter;    // Nearest/Bilinear (else the legacy Linear filtering checkbox stays)
    int  has_screen_kind;       // CRT/screen-model filter
    int  has_frame_interp;
    int  has_spu_hq;
    int  has_skip_fmv;          // Skip FMVs
    int  has_turbo_loads;
    int  has_fullscreen_toggle; // DEPRECATED, ignored: the Fullscreen row is universal
                                // (every console, tri-state 0 off/1 borderless/2 exclusive).
                                // Kept only for ABI layout compatibility.
    int  has_bios;              // BIOS path picker
    int  has_deadzone_pct;      // single analog-deadzone % control
    const char* rom_noun;       // "ROM" (default/NULL) | "Disc" | "Cartridge" — the Change-<noun>
                                 // button label + File row
    // Languages (Localization menu shown only when num_languages > 0).
    const char* const* language_labels;  // e.g. {"English","Japanese"}
    int  num_languages;

    // ---- host verification/inspection callbacks (optional; PSX uses them) ----
    // When set, the launcher shows REAL disc/memcard facts and RE-runs the
    // callback whenever the user changes the disc / a memory card (matching the
    // legacy launcher). NULL => the launcher falls back to a placeholder verdict
    // / empty card summary. `disc_verify` gets the current disc path; return 1
    // if `out` was filled. `memcard_inspect` gets one slot's card path; return
    // 1 if `out` was filled.
    int (*disc_verify)(const char* disc_path, RecompLauncherCDiscVerify* out);
    int (*memcard_inspect)(const char* card_path, RecompLauncherCMemcard* out);

    /* Box-art image path relative to the assets dir. NULL/"" => the default
     * "assets/img/boxart.tga". Multi-variant repos whose variants share one
     * build dir stage one file per variant (e.g. "assets/img/boxart_firered
     * .tga") and point each exe's GameInfo here. */
    const char* boxart_path;

    /* Game-supplied aspect vocabulary: overrides the built-in PSX-style
     * 4:3/16:9/21:9 set. Settings.aspect_index cycles 0..num_aspect_labels-1;
     * index 0 should be the native aspect. The host maps the committed index
     * onto its own render parameter (e.g. gbarecomp --view-width).
     * aspect_experimental=1 draws the amber EXPERIMENTAL tag next to the
     * cycle (the snesrecomp/psxrecomp widescreen convention for per-game
     * enhancement surfaces that are still maturing). */
    const char* const* aspect_labels;
    int  num_aspect_labels;
    int  aspect_experimental;

    /* ---- audio output device picker (N64/RT64 hosts) --------------------
     * When num_audio_devices > 0, Settings->Audio grows an "Output device"
     * dropdown over these HOST-enumerated display names (the host queries
     * SDL_GetAudioDeviceName itself, pre-launcher, exactly as the SS Anne
     * launcher did). The pick round-trips through Settings.audio_device by
     * NAME; a "(system default)" row is always offered first and commits "".
     * NULL/0 => no device row (every existing console unchanged). */
    const char* const* audio_device_labels;
    int  num_audio_devices;

    /* ---- renderer vocabulary override ------------------------------------
     * When set, the has_renderer cycle walks these 0..num_renderers-1 labels
     * instead of the built-in Software/OpenGL pair — e.g. the RT64 hosts'
     * {"Auto","Vulkan","D3D12"} graphics-API pick. Settings.renderer holds
     * the committed index. NULL/0 => the legacy 2-value toggle. */
    const char* const* renderer_labels;
    int  num_renderers;

    /* ---- renderer IDS, and the note under the dropdown -------------------
     * `renderer_ids[i]` is the stable name the HOST's engine understands for
     * `renderer_labels[i]` -- e.g. n64lle passes {"software","opengl"} beside
     * {"Software (reference rasterizer)", "OpenGL (experimental ...)"}. The
     * committed choice round-trips through Settings.renderer_id by NAME, so a
     * saved settings file survives the host adding or reordering a backend.
     *
     * RECOMP-UI STAYS CONSOLE-AGNOSTIC (README, docs/RUNTIME_UI.md): it knows
     * nothing about what any of these names mean, and it draws whatever list
     * it is handed. A PSX or SNES port hands over a different list, or none.
     *
     * SUPPLYING IDS ALSO HANDS OVER THE COUNT, zero included: with
     * renderer_ids non-NULL, num_renderers is authoritative and 0 means THIS
     * BUILD HAS NO SELECTABLE RENDERER -- the row does not compose at all,
     * rather than composing as an empty dropdown. NULL keeps every existing
     * host's behaviour exactly (labels-or-profile-or-legacy-pair, count 2).
     *
     * renderer_note is one line of host prose drawn under the dropdown --
     * when the choice takes effect, what "experimental" costs. It is the
     * HOST's to write, so the wording can follow the backend's maturity
     * without a recomp-ui change. NULL = no note. Appended additively. */
    const char* const* renderer_ids;
    const char* renderer_note;

    /* ---- N64 Transfer Pak (dashboard "tpak" panel) ------------------------
     * tpak_slots (0..4): how many controller ports offer a Transfer Pak GB
     * cartridge card. 0 => the panel never composes (Snap, Pikachu). Stadium
     * passes 4. The launcher edits Settings.tpak_* (ROM/save paths + enabled)
     * and calls tpak_inspect — the HOST's cartridge brain — on every change
     * to refresh the card's label/trainer/tint facts. tpak_inspect may be
     * NULL: cards then show file names with the neutral tint. */
    int  tpak_slots;
    int (*tpak_inspect)(const char* rom_path, const char* save_path,
                        RecompLauncherCTpak* out);

    /* ---- rebind-page opt-out ---------------------------------------------
     * 1 = hide the keyboard/controller bindings grid on the Configure page
     * (input source + deadzone remain). For games whose runtime consumes no
     * bind file at all (PMS-J today) an editor that writes a file nothing
     * reads would be a lying UI. 0 (default/memset) keeps the grid. */
    int  hide_rebind;

    /* ---- mouse controls (opt-in; Pokemon Snap) ---------------------------
     * 1 = this game supports mouse-aim: the input-source dropdown grows a
     * "Keyboard + Mouse" entry (the keyboard source with mouse-aim on) beside
     * the plain "Keyboard" one, and a "MOUSE" card (sensitivity / invert /
     * three rebindable mouse buttons) appears on the Controller page whenever
     * a keyboard-family source is selected. Drives Settings.mouse_* above.
     * 0 (default/memset) => none of that surface exists and every non-mouse
     * consumer (SNES/PSX/GBA/PSR/PMS-J) is byte-for-byte unchanged. */
    int  has_mouse_controls;
    // ---- NES-style capability flags (appended additively) ----
    int  has_integer_scale;   // Integer-scale checkbox in Display settings
    // HD texture packs (Mesen hires.txt format): 1 shows the HD-pack toggle +
    // folder picker in Display settings (NES defaults this ON per game; a
    // stock build that must not load packs passes 0 — e.g. unpatched Zelda).
    int  hdpack_supported;
    // Password/mantra save (e.g. Faxanadu): when password_save_path is
    // non-NULL the SAVES row shows the password text (read-only, editable
    // behind an Edit + confirm step) instead of the binary SRAM file UI.
    // The file is a single line of text. Independent of sram_path.
    const char* password_save_path;   // abs path to the 1-line password file
    const char* password_save_label;  // row label, e.g. "Password" / "Mantra"
    // Binary SRAM-backed password record. When password_sram_path is non-NULL
    // the same SAVES row reads/edits a MMXPASS v1 record inside the SRAM file.
    // password_sram_size is the minimum file size to create/maintain.
    const char* password_sram_path;
    const char* password_sram_label;
    int         password_sram_size;
    int         password_sram_offset;
    // Light-gun (NES Zapper) game: the controller config page shows a Zapper
    // block (mouse-as-gun + crosshair toggles, persisted to the engine's
    // keybinds.ini [zapper] section) alongside the pad UI.
    int  zapper;

    // Cartridge light sensor: 1 adds a Solar sensor panel to Settings, where
    // the player sets the location its brightness is read from. Games without
    // the hardware pass 0 and the panel never composes, so every existing
    // consumer is byte-for-byte unchanged.
    int  has_solar_sensor;

    // Live aspect-driven view capability. When present, Display settings show
    // an Adaptive view toggle. Adaptive + fullscreen leaves the fixed aspect
    // control visible but disabled because the display chooses the live width.
    int  adaptive_view_supported;
    // Netplay is a title/developer capability, not a user setting. When set,
    // the dashboard exposes lobby host/join controls through host-owned
    // callbacks.
    int netplay_supported;
    const RecompLauncherCNetplayCallbacks* netplay;
    /* Soft-return from a netplay match: open Netplay + LOBBY room if still
     * seated (WS or LAN). Optional resume_netplay_endpoint is "ip:port" for
     * LAN room header (NULL/empty => online Lobby Server URL). */
    int resume_netplay_room;
    const char* resume_netplay_endpoint;

    /* ---- first-run setup wizard -------------------------------------------
     * Opt-in product surface. When setup_wizard_supported is 0 (default), the
     * launcher never opens the first-run modal and never shows Generate /
     * rebuild — even if prepare_* callbacks are non-NULL. Hosts that ship a
     * self-build flow set this to 1 and fill prepare/rebuild/toolchain fields.
     *
     * When supported AND (needs_setup is 1 OR the launcher detects a missing
     * ROM/disc, and missing BIOS when has_bios), a blocking setup modal opens
     * before the dashboard. Cart-only games (has_bios=0) only prompt for a ROM.
     *
     * bios_verify (optional): host checks BIOS size/CRC. Return 1 and fill
     * `out` (ok/warn/detail). Called with an empty path when the player has
     * not chosen a dump — host should accept that when a bundled BIOS
     * (e.g. OpenBIOS) is available, or set ok=0 when a retail dump is
     * required. NULL => empty path = bundled OK; non-empty path must exist.
     *
     * prepare_disc (optional): convert a raw dump into a playable image.
     * Blocking host callback; the UI shows a busy state while it runs.
     * Return 1 and write the playable .cue/.bin/.img/.iso/.car path into out_disc_path.
     * prepare_disc_label / prepare_disc_note are button + help text (NULL =>
     * "Convert raw dump…" / default note).
     *
     * Path persistence: the moment the wizard's picks are confirmed (Confirm
     * disc / Continue to launcher), the launcher writes rom.cfg, disc.cfg and
     * bios.cfg beside the executable and in the cwd, and calls persist_setup
     * (or persist_setup_discs), so quitting without PLAY -- or a host relaunch
     * -- still remembers them and the wizard does not ask again. The same
     * flush runs on a BIOS change, before Generate and after a rebuild.
     * persist_setup lets the host also flush its own config (project-root
     * sidecars, config.ini); return 0 on success. */
    int needs_setup;
    int (*bios_verify)(const char* bios_path, RecompLauncherCBiosVerify* out);
    int (*prepare_disc)(const char* source_path, char* out_disc_path, size_t out_cap,
                        char* err_msg, size_t err_cap);
    const char* prepare_disc_label;
    const char* prepare_disc_note;
    const char* rom_cache_path; /* NULL => "rom.cfg" next to cwd/exe */
    int (*persist_setup)(void* ctx, const char* rom_path, const char* bios_path);
    void* persist_setup_ctx;

    /* Optional schema-driven mod provider. Appended for ABI stability. The
     * Mods view requires both RECOMP_UI_ENABLE_MODS=1 and a non-NULL provider;
     * default builds therefore remain inert even if a caller populates this
     * field. Features are the primary user-facing surface; packages are the
     * secondary installation/maintenance surface. */
    const RecompLauncherCModProvider* mods;

    /* ---- controller motion ----------------------------------------------
     * 1 adds a MOTION card to the Controller configuration page with a gyro
     * sensitivity slider. The launcher only edits Settings.gyro_sensitivity;
     * discovery, sensor selection, and axis mapping remain host-owned. */
    int has_gyro_controls;

    /* Add independent checkboxes to Display settings. The host maps their
     * committed Settings values onto renderer configuration. */
    int has_sharp_filter;
    int has_affine_filter;

    /* ---- multi-display layout -------------------------------------------
     * Optional host-defined Display row. Settings.display_layout is one of
     * these labels. Nintendo DS uses {"Stacked window","Separate windows"}.
     * NULL/0 keeps every existing single-display launcher unchanged. */
    const char* const* display_layout_labels;
    int num_display_layouts;

    /* ---- prepare job UX (appended; disc convert / local codegen) ---------
     * prepare_use_selected_rom: 1 = the prepare button uses the already-
     * picked ROM/disc (no second file picker). Cart codegen hosts use this.
     * prepare_section_title / prepare_busy_status / prepare_success_status
     * override the default "Convert raw dump…" copy when non-NULL.
     *
     * prepare_with_progress: when non-NULL, preferred over prepare_disc.
     * Same success contract (return 1 + out_path); may invoke on_progress
     * from the worker thread. Zero-init leaves legacy prepare_disc behavior. */
    int prepare_use_selected_rom;
    const char* prepare_section_title;
    const char* prepare_busy_status;
    const char* prepare_success_status;
    int (*prepare_with_progress)(const char* source_path,
                                 char* out_path, size_t out_cap,
                                 char* err_msg, size_t err_cap,
                                 RecompLauncherCPrepareProgressFn on_progress,
                                 void* progress_ctx);

    /* ---- rebuild + relaunch after prepare (local codegen hosts) ----------
     * rebuild_with_progress: compile the project after sources are generated.
     * Return 1 and write the new/updated executable path into out_exe_path.
     * rebuild_after_prepare: when 1 and rebuild_with_progress is set, the
     * setup wizard auto-starts rebuild after a successful prepare.
     * relaunch_after_rebuild: when 1, a successful rebuild makes
     * recomp_launcher_run_window return RECOMP_LAUNCHER_RESULT_RELAUNCH (3);
     * call recomp_launcher_relaunch_exe() for the path to exec. */
    int (*rebuild_with_progress)(const char* rom_path,
                                 char* out_exe_path, size_t out_cap,
                                 char* err_msg, size_t err_cap,
                                 RecompLauncherCPrepareProgressFn on_progress,
                                 void* progress_ctx);
    int rebuild_after_prepare;
    int relaunch_after_rebuild;
    const char* rebuild_busy_status;     /* NULL => "Building game…" */
    const char* rebuild_success_status;  /* NULL => "Build complete." */

    /* ---- optional PGO optimize (MotK FMV; skip generate / setup wizard) ---
     * pgo_optimize_with_progress: instrument → train (video) → PGO use rebuild
     * on existing generated C. Same success/relaunch contract as rebuild. */
    int (*pgo_optimize_with_progress)(const char* rom_path,
                                      char* out_exe_path, size_t out_cap,
                                      char* err_msg, size_t err_cap,
                                      RecompLauncherCPrepareProgressFn on_progress,
                                      void* progress_ctx);
    const char* pgo_busy_status;         /* NULL => "Optimizing FMV…" */
    const char* pgo_success_status;      /* NULL => "FMV optimize complete." */

    /* ---- optional FMV timing opt (MotK VLC load-charge batch; regen+rebuild)
     * Unlike PGO, this regenerates C from game.toml then rebuilds (no train). */
    int (*fmv_timing_optimize_with_progress)(const char* rom_path,
                                             char* out_exe_path, size_t out_cap,
                                             char* err_msg, size_t err_cap,
                                             RecompLauncherCPrepareProgressFn on_progress,
                                             void* progress_ctx);
    const char* fmv_timing_busy_status;     /* NULL => "Applying FMV timing…" */
    const char* fmv_timing_success_status;  /* NULL => "FMV timing applied." */

    /* When 1, the setup modal hides "Continue to launcher" and requires
     * prepare (and rebuild when rebuild_after_prepare is set). Local codegen
     * first-run: Generate & rebuild, then relaunch — Quit is the only other exit.
     * When 0 but prepare_* is still wired (sources already generated), the
     * wizard opens only for a cleared BIOS/disc pick and shows a media-confirm
     * prompt instead of the full Generate & rebuild first-run page. */
    int prepare_required_before_continue;

    /* Retired toolchain setup fields. Kept for source/ABI compatibility;
     * launchers ignore them and never install or probe player build tools. */
    int setup_needs_toolchain;
    int (*toolchain_is_ready)(void);
    int (*ensure_toolchain_with_progress)(
        int download, const char* zip_path, char* err_msg, size_t err_cap,
        RecompLauncherCPrepareProgressFn on_progress, void* progress_ctx);
    /* PSX geometry-precision controls (Settings.geometry_correction /
     * perspective_texturing). No longer drawn: psxrecomp's PGXP Precision mod
     * (psx.enhancement.pgxp, the Mods page) owns both, and a Settings row
     * beside it was a second switch for the same thing. The flag and the two
     * Settings fields stay for ABI layout and older hosts, the same as
     * has_turbo_loads; a launcher ignores them. Appended for ABI stability. */
    int  has_geometry_precision;

    /* Local rewind buffer size control (Settings.rewind_depth). PSX only. */
    int  has_rewind_depth;

    /* Driver-vsync control (Settings.vsync). 0 => no row drawn, so a console
     * that leaves this unset keeps exactly today's settings surface. Appended
     * for ABI stability. */
    int  has_vsync;

    /* Master switch for the first-run setup wizard + Generate & rebuild UI.
     * Appended for ABI stability; zero-init keeps every existing host dark. */
    int  setup_wizard_supported;

    /* Retired toolchain update callback; retained for source/ABI layout and
     * never called by the launcher. */
    int (*toolchain_update_available)(char* local_ver, size_t local_cap,
                                      char* remote_ver, size_t remote_cap);

    /* Retired toolchain repair callback; retained for source/ABI layout and
     * never called by the launcher. */
    const char* (*toolchain_repair_note)(void);

    /* Optional copy for a host-defined aspect cycle. When NULL, the row keeps
     * the historical "View mode" label and has no explanatory tooltip. These
     * are appended so older zero-initialized hosts retain their exact UI. */
    const char* aspect_setting_label;
    const char* aspect_setting_help;

    /* Optional complete host-owned defaults snapshot. When non-NULL, the
     * Settings footer exposes a confirmed "Restore Defaults" action that
     * copies this value into the launcher's editable settings. The launcher
     * copies the snapshot during initialization. ROM and save files are not
     * part of this structure and are never deleted. */
    const RecompLauncherCSettings* default_settings;

    /* Optional top-level launcher sections. `has_assist_tools` exposes a
     * dedicated opt-in page backed by Settings.assist_tools. `credits_text`
     * exposes a read-only Credits page and remains host-owned UTF-8 text. */
    int  has_assist_tools;
    const char* assist_tools_note;
    const char* credits_text;
    /* Host-owned binding mode. The active console profile supplies player
     * button names; assist_binding_labels supplies the optional global action
     * names (for example Rewind and Fast-forward). */
    int settings_bindings;
    const char* const* assist_binding_labels;
    int assist_binding_count;

    /* ---- online identity (opt-in, appended additively) ------------------
     * has_player_name: the game supports an online display name (a console
     * nickname the runtime applies at launch). Renders the dashboard
     * IDENTITY card for profiles whose panels_dashboard lists "identity" --
     * composition + availability, both layers, like has_bios. Most titles
     * have no online play and never set this (owner directive: shared
     * launcher features are per-game opt-in).
     * identity_detail: optional host-owned read-only line shown under the
     * name field (e.g. "Console MAC: 00:09:BF:xx:xx:xx"). NULL hides it. */
    int has_player_name;
    const char* identity_detail;

    /* Display row for Settings.shader_path. Appended for ABI stability. */
    int has_shader;

    /* Display row for Settings.fmv_filter. Only meaningful for a console whose
     * runtime decodes full-motion video into a low-res buffer it then scales
     * (PSX and friends); everything else leaves this 0 and the row is absent.
     * Appended for ABI stability. */
    int has_fmv_filter;

    /* Optional defaults for the assist bindings above, each an array of
     * assist_binding_count entries (keyboard = SDL scancodes, pad = the
     * portable encoding). NULL leaves a binding unbound until the user sets
     * it. Appended for ABI stability. */
    const int* assist_default_key_bind;
    const int* assist_default_pad_bind;
    /* Inclusive bounds for Settings.assist_fast_forward_multiplier. Both 0
     * hides the speed slider and leaves fast-forward at the host's fixed
     * rate. Units are divided by assist_fast_forward_divisor (0/1 = integers).
     * Appended for ABI stability. */
    int assist_fast_forward_min;
    int assist_fast_forward_max;

    /* Optional general ROM-patch surface. recomp-ui applies classic IPS,
     * IPS32, and checksum-verified BPS to a verified stock image. The cache
     * directory must already exist and should be owned by the host beside its
     * other mod data. NULL note uses the shared compatibility warning. */
    int rom_patch_supported;
    const char* rom_patch_note;
    const char* rom_patch_cache_dir;
    const char* rom_patch_required_sha1;

    /* ---- multi-image titles (appended additively) ------------------------
     * The roster of discs this build was made from, in disc order. When
     * num_discs > 1 the game panel grows a "Disc Selection" dropdown above
     * the identity checklist, the browse button names the selected disc
     * ("Browse For Disc 2"), and Play boots whichever disc is selected —
     * the chosen number rides back out in Settings.disc_index and the
     * chosen path in out_rom_path. NULL/0 (every single-image title, and
     * every host that predates this field) leaves the panel exactly as it
     * is today apart from the button's verb. */
    const RecompLauncherCDisc* discs;
    int num_discs;

    /* ---- window / taskbar icon (appended additively) ---------------------
     * Path to the image the HOST's own runtime applies as its window icon
     * (PNG/TGA/JPEG). The launcher applies the SAME file so the two windows
     * are one product in the task switcher instead of the game carrying the
     * real art and the launcher the toolkit's placeholder. The host resolves
     * it rather than the launcher guessing, because the file's name and
     * location are the host's convention.
     *
     * On Windows the executable's embedded .ico already covers the whole
     * process, so this mainly matters on Linux and macOS -- but it is applied
     * everywhere so the two windows can never disagree.
     *
     * NULL/"" (and every host that predates this field) leaves the launcher
     * window with the toolkit default, exactly as before. Borrowed; must
     * outlive the run_window call. */
    const char* window_icon_path;

    /* ---- multi-disc setup flush (appended additively) --------------------
     * persist_setup carries ONE path, which is all a single-image title has.
     * A multi-disc set needs every image the player located, not just the one
     * the wizard happened to have selected -- otherwise the other discs are
     * re-browsed on the next run, or worse, silently missing when the game
     * asks for disc 2.
     *
     * When this is non-NULL and num_discs > 1, the launcher calls it INSTEAD
     * of persist_setup after the wizard's picks are confirmed. disc_paths is
     * disc-ordered with disc_count entries; a slot the player has not located
     * is "" rather than NULL, so the host can still write a placeholder line
     * and keep the file's disc ordering intact.
     *
     * Hosts that predate this field, and single-image titles, keep going
     * through persist_setup unchanged -- so leaving this NULL is not a
     * degraded path, it is the correct one for a one-disc game.
     *
     * Return 0 on success, like persist_setup. Uses persist_setup_ctx. */
    int (*persist_setup_discs)(void* ctx, const char* const* disc_paths,
                               int disc_count, const char* bios_path);

    /* NDS input convenience setting. When set, Settings shows a Virtual Stylus
     * opt-out and the Controller page may expose host-owned bindings for it. */
    int has_virtual_stylus;
    /* Optional host import: attach user-selected SBI to the current disc.
     * Return a private mounted-disc path; never replace the disc with the SBI. */
    int (*import_sbi)(const char* disc, const char* sbi, char* out_disc,
                      size_t out_cap, char* error, size_t error_cap);

    /* Display row (checkbox) for Settings.frame_blend. 0 => no row drawn,
     * so a console that leaves this unset keeps exactly today's settings
     * surface. Appended for ABI stability. */
    int has_frame_blend;

    /* Display row (cycle) for Settings.run_ahead. 0 => no row drawn, so a
     * console whose runtime cannot snapshot-and-restore a frame keeps
     * exactly today's settings surface. Appended for ABI stability. */
    int has_run_ahead;

    /* Opt in to SNES DisplayAspect INI persistence for aspect_index:
     * 0 = 4:3 CRT, 1 = 8:7 square pixels, 2 = 1:1 square frame.
     * Leave zero for game-defined aspect_labels (e.g. camera/view modes). */
    int has_snes_display_aspect;

    /* ---- in-session launcher (appended for ABI stability) ---------------
     * in_session: the host opened this launcher from a running game, with the
     * game frozen behind it. PLAY reads RESUME; closing the window resumes
     * rather than quits; a QUIT GAME button is the explicit way out, and
     * returns RECOMP_LAUNCHER_RESULT_QUIT. The host decides which edits apply
     * live and which need a restart -- the launcher does not know that.
     * In session the launcher does not re-read the settings file: the
     * host's seeded Settings are the running game's, and they win.
     * has_open_launcher_hotkey: show the [KeyMap] OpenLauncher row, for a host
     * that offers the hotkey. Both zero keep every existing launcher as-is. */
    int in_session;
    int has_open_launcher_hotkey;
    /* Display row for Settings.scanlines / scanline_strength_pct: a present-time
     * scanline post-process (a checkbox plus a strength slider). Only meaningful
     * for a console whose runtime implements it (PSX); everything else leaves
     * this 0 and the rows are absent. Appended for ABI stability. */
    int has_scanlines;
    // Optional local-only netplay display choices. The host must authorize
    // only rendering that cannot change synchronized game state. Index zero
    // is the native/default view; omit adaptive for games where it is unsafe.
    const char* const* netplay_view_labels;
    int num_netplay_view_labels;
    /* ---- media picker override (appended for ABI stability) -------------
     * The file types the ROM picker offers, and its description, when this
     * game's media are not its console profile's usual ones -- e.g. a
     * Famicom Disk System title (".fds", ".qd") under the NES profile, whose
     * own filter is ".nes". NULL/0 keeps the profile's filter. Borrowed. */
    const char* const* rom_patterns;
    int  num_rom_patterns;
    const char* rom_filter_desc;
    /* ---- a required system file (appended for ABI stability) -------------
     * For a game whose image needs a system file this build cannot ship and
     * the player supplies (e.g. the Famicom Disk System's disksys.rom), with
     * has_bios set:
     *   bios_name        what to call it ("FDS BIOS") on the
     *                    SYSTEM card, the picker's title, the dashboard's
     *                    "required" notice and PLAY's tooltip. NULL keeps the
     *                    PSX / GBA wording.
     *   bios_patterns / num_bios_patterns / bios_filter_desc
     *                    the picker's file types (NULL/0: *.bin, *.rom).
     *   bios_verify_for_rom (+ bios_verify_ctx)
     *                    used instead of bios_verify, and also given the image
     *                    the launcher has selected ("" for none); re-run when
     *                    it changes. For a host whose lookup depends on the
     *                    image (a BIOS beside it) or whose images do not all
     *                    need one (out->not_needed). The empty bios_path asks
     *                    for the host's own lookup, as with bios_verify; an
     *                    ok=0 there is the "required" state, and PLAY stays
     *                    disabled until a pick verifies.
     *   host_persists_paths
     *                    1: the host keeps the picks in its own settings file
     *                    (Settings.bios_path read back on return, and/or
     *                    persist_setup), so the launcher writes no rom.cfg /
     *                    disc.cfg / bios.cfg sidecars when the BIOS changes.
     * Zero / NULL keeps every existing launcher as it is. Borrowed. */
    const char* bios_name;
    const char* const* bios_patterns;
    int  num_bios_patterns;
    const char* bios_filter_desc;
    int (*bios_verify_for_rom)(void* ctx, const char* bios_path, const char* rom_path,
                               RecompLauncherCBiosVerify* out);
    void* bios_verify_ctx;
    int  host_persists_paths;
    /* Host vocabulary for the Internal resolution row (Settings
     * .internal_resolution). When num_internal_resolutions > 0 and both arrays
     * are set, the has_supersampling row draws as an "Internal resolution"
     * dropdown of these labels, storing the parallel value; the host's note,
     * if any, is drawn under it verbatim (e.g. a GPU clamp). Otherwise the
     * legacy Supersampling cycle is drawn, unchanged. All borrowed; the host
     * keeps them alive for the launcher's lifetime. Appended for ABI
     * stability. */
    const char* const* internal_resolution_labels;
    const int*         internal_resolution_values;
    int                num_internal_resolutions;
    const char*        internal_resolution_note;
    /* (has_dynamic_resolution was removed: a host offers dynamic resolution
     * as an entry of the vocabulary above, internal_resolution = -2.) */
    /* Nonzero: the host offers Settings.render_thread / present_thread /
     * frame_generation (Display rows, OpenGL only); shown as "Smooth motion". Appended for ABI
     * stability. */
    int                has_render_pipeline;
    /* Entering the netplay flow / returning to the offline dashboard.
     * Optional title policy (e.g. stage required co-op mods). The callback
     * remains active through controller/settings subviews and a match launch.
     * Hosts must release their temporary policy if the launcher is dismissed
     * without a netplay launch. No simulation or network work belongs here. */
    void (*netplay_mode_changed)(int enabled);

    /* ---- BIOS prepare: add a backend for the staged BIOS without Generate --
     * A shipped (bundled) psxrecomp build links only OpenBIOS and compiles a
     * player's retail BIOS into a loadable backend on their machine. When
     * bios_prepare_with_progress is set, a bios_verify that reports
     * needs_regen for a pick is resolved by THIS job instead of Generate &
     * rebuild: no disc, no toolchain page, no rebuild, no relaunch. It runs
     * on the worker thread with the staged bios_path, may report progress,
     * and returns 1 when the BIOS is ready; the launcher then re-verifies
     * (the host now reports ok) and continues the wizard / the Play click.
     * The strings replace the Generate & rebuild wording wherever the BIOS
     * row is concerned; NULL keeps a default. Appended for ABI stability;
     * older hosts leave everything 0 via memset and keep Generate. */
    int (*bios_prepare_with_progress)(const char* bios_path,
                                      char* err_msg, size_t err_cap,
                                      RecompLauncherCPrepareProgressFn on_progress,
                                      void* progress_ctx);
    const char* bios_prepare_title;          /* "Prepare this BIOS" */
    const char* bios_prepare_note;           /* one line under the title */
    const char* bios_prepare_button;         /* "Prepare BIOS" */
    const char* bios_prepare_busy_status;    /* "Compiling your BIOS…" */
    const char* bios_prepare_success_status; /* "BIOS ready." */

    /* Optional assist action index whose single-button capture is stored as
     * an explicit one-button combination (RECOMP_LAUNCHER_PAD_BUTTON_COMBO of
     * one bit) instead of the implicit-Select button encoding. The host
     * decides what a one-button combination means at run time (e.g. a direct
     * shortcut only while the title allows it, else Select+button); the
     * launcher only keeps the two encodings distinct. Zero leaves the
     * historical implicit-Select capture unchanged; otherwise the value is the
     * action index plus one. The title supplies its defaults through
     * assist_default_pad_bind. Appended for ABI stability. */
    int                assist_direct_pad_bind_action;

    /* ---- Texture filtering vocabulary (Settings.texture_filter) ------------
     * The host's own values for the texture-filtering row, e.g. a PSX runtime
     * offering {"Nearest","Bilinear","xBR"} = {0,1,3}. When
     * num_texture_filters > 0 and both arrays are set, the row cycles these
     * labels storing the parallel value, and a Settings value the host passes
     * in that is one of them is kept as is (startup and soft return alike);
     * anything else becomes values[0]. Otherwise the row stays the legacy
     * Nearest/Bilinear toggle (0/1). Borrowed for the launcher's lifetime.
     * In-game menu providers read the same catalog, so every frontend offers
     * and preserves the same values. Appended for ABI stability. */
    const char* const* texture_filter_labels;
    const int*         texture_filter_values;
    int                num_texture_filters;

    /* ---- ROM identification (cartridge consoles) ---------------------------
     * rom_revisions: catalog of known dumps (see RecompLauncherCRomRevision).
     * Supported entries verify alongside expected_crc / known_sha256 /
     * known_sha1_hex; the others turn "not recognized" into "this is X, this
     * build needs Y (SHA-256 ...)". Borrowed for the launcher's lifetime.
     * rom_help: one line added whenever a picked ROM is not accepted, e.g.
     * which headers are fine. NULL: none.
     * rom_describe: optional host probe for a ROM no entry matches; given the
     * header-stripped image, write a short description of what it appears to
     * be (an internal header's title and version) and return 1, else 0.
     * Appended for ABI stability. */
    const RecompLauncherCRomRevision* rom_revisions;
    int                num_rom_revisions;
    const char*        rom_help;
    int (*rom_describe)(void* ctx, const uint8_t* image, size_t len,
                        char* out, size_t out_size);
    void*              rom_describe_ctx;

    /* 0/1: historical integer multiplier. 10: tenths (10..50 = 1.0..5.0).
     * Also exposes hold/toggle choice on the host-shortcut panel. */
    int                assist_fast_forward_divisor;

    /* ---- Preselected media, covers and dashboard quick controls -----------
     * disc_selection_locked: the host already chose and verified the disc
     * (e.g. a regional package's entry); the launcher offers no other disc
     * and ignores the remembered one. artwork_root: UTF-8 folder holding one
     * <disc serial>/ cover folder per disc; NULL = <launcher dir>/artwork.
     * Borrowed for the launcher's lifetime, never persisted.
     * dashboard_quick_controls: show the Quick Mods card next to the memory
     * cards. All zero keeps the existing launcher. Appended for
     * ABI stability. */
    int                disc_selection_locked;
    const char*        artwork_root;
    int                dashboard_quick_controls;

    /* Nonzero: draw no "Linear filtering" row. A console without
     * has_texture_filter (or has_sharp_filter) otherwise gets that legacy
     * checkbox; a host whose image filtering lives elsewhere (psxrecomp: the
     * Image Filtering mod) sets this so no control that nothing applies is
     * drawn. Appended for ABI stability; zero keeps the row. */
    int                linear_filter_hidden;
    /* Optional two-card editor, borrowed for the launcher session. */
    const RecompCardManager* card_manager;
    /* Additional VSync choice supported by the host. Zero keeps On/Off/Adaptive. */
    int                has_vsync_vrr;
    /* Keep failed or mod-owned frame generation out of the pipeline settings. */
    int                frame_generation_hidden;

    /* Memory-card slots the game uses (SAVE_MEMCARD), capped by the console
     * profile: 1 hides slot 2 for a title that only talks to port 1. 0 = unset
     * (callers that predate the field) keeps the profile's count. Appended for
     * ABI stability. */
    int                memcard_slots;
    /* Optional current native-save target, queried for the selected ROM and
     * staged mod choices before display/import/clear. Borrowed UTF-8 result
     * valid until the next query; null disables save operations. Never opens
     * dialogs or commits mods. Null callback retains sram_path unchanged.
     * Called every frame for display: keep it read-only. Import creates the
     * target's missing parent folders itself. */
    const char* (*native_save_path)(void* ctx, const char* rom_path);
    void* native_save_path_ctx;
    /* Optional cartridge byte reader. Decode without changing the selected
     * path; the host must use identical decoding when launching that path.
     * On success return 1 and a nonempty buffer. Release it with rom_read_free
     * after identification (also on failure if non-null). Callbacks never open
     * dialogs. Null keeps the existing raw-file path; disc hosts ignore this.
     * Appended for source compatibility with older hosts. */
    int (*rom_read)(void* ctx, const char* path, uint8_t** bytes, size_t* len,
                    char* error, size_t error_size);
    void (*rom_read_free)(void* ctx, uint8_t* bytes);
    void* rom_read_ctx;
    /* Native port device implemented by the host; independent of mouse-to-stick. */
    int has_native_mouse;
    int has_native_guncon;
    int has_native_negcon;
    /* Opt-in Graphics control; hosts own persistence and live quality. */
    int                has_automatic_quality;
    /* Dashboard footer checkbox for Settings.record_replay. 0 => no checkbox,
     * so a console without a replay recorder keeps today's footer. Appended
     * for ABI stability. */
    int has_record_replay;
    /* Optional hover text for the "Record replay" checkbox, UTF-8, host-owned
     * and localised by the host; must outlive the launcher. Null or empty
     * shows a neutral built-in default. Appended for ABI stability. */
    const char* record_replay_tooltip;
    /* PlayStation only. Where the launcher's Fetch cover button gets a cover
     * from: an https address template with the disc serial as "{serial}",
     * e.g. "https://example.org/covers/{serial}.jpg" (serial as "SLUS-04321").
     * Letters, digits and / . - _ only, apart from the placeholder. Borrowed
     * for the life of the launcher. NULL/""/unusable: the host names no
     * source, there is NO built-in one, and the button is not shown. The
     * button is also not shown once the title has box art (its own, or a
     * fetched launcher-cover.jpg). Appended for source compatibility. */
    const char*        cover_url_template;
    /* Show named host shortcuts as controller-only rows when keyboard
     * shortcuts already have their own editor. Capture, clear, defaults and
     * persistence still use assist_pad_bind; zero preserves existing hosts.
     * Appended for source/ABI stability. */
    int assist_pad_only;
    /* Show Screenshot in the ordinary hotkey editor only when the host
     * implements capture. Zero retains existing hosts. Appended for ABI stability. */
    int has_screenshot_hotkey;
    /* Optional notification after cartridge validation. NULL clears it. */
    int (*verified_rom_changed_cb)(const char* path);
    /* The host reads Mouse1 through Mouse5 in its single-slot input map.
     * Zero leaves existing keyboard-only hosts unchanged. */
    int has_mouse_button_binds;
    /* Optional ceiling for the frame interpolation choices. Zero retains the
     * standard choices through 240 Hz. */
    int frame_interp_max_fps;
    /* A selected Transfer Pak requires a readable cartridge and battery save. */
    int require_tpak_files;
    /* Dashboard ports in ascending physical order. Zero uses num_players and
     * the system's normal controller layout. Bit 0 is physical port 1. */
    unsigned controller_port_mask;
    /* Optional fixed device shown in place of one controller card. Borrowed
     * throughout the launcher call. The host enforces the runtime binding. */
    const RecompLauncherCFixedController* fixed_controller;
    /* Named shortcut rows whose keyboard editor is owned elsewhere. */
    unsigned assist_key_disabled_mask;
    const RecompLauncherCCartridgeLibrary *cartridge_library;
    /* Optional native cartridge-save byte count; zero accepts any nonempty
     * raw save. A host can reject truncated/container exports before copying. */
    size_t native_save_bytes;
    /* Optional host-managed card path provider for SAVE_HOST_MEMCARD. The
     * console/host composes the ordinary save panel and opts into card tabs
     * through ControllerSpec.player_tabs. No PS1 inspector/formatter is used. */
    const RecompLauncherCCardPaths* card_paths;
    /* Optional additional-content pack beside the main game picker. A NULL
     * callback hides the entire row, including for legacy/multi-disc hosts.
     * import_dlc runs on the existing prepare worker: return 1 only after
     * validation/install/persistence succeeds, or 0 and an error message.
     * The host owns pack identity, native saves, licenses and path persistence;
     * the launcher never substitutes the DLC path for the boot image. The
     * callback/context and borrowed filter strings must outlive run_window.
     * dlc_path/status seed the row from the host's persisted installed state.
     * NULL patterns use an all-files filter. Zero-init keeps old behavior. */
    int (*import_dlc)(void* ctx, const char* path, char* error, size_t error_cap);
    void* dlc_ctx;
    const char* dlc_path;
    const char* dlc_status;
    const char* const* dlc_patterns;
    int num_dlc_patterns;
    const char* dlc_filter_desc;
    /* System-media dashboard: friendly installed identity replaces the raw
     * boot filename. Browse/import uses the existing prepare worker, without
     * replacing a working boot path until import succeeds. Folder sources are
     * optional. This capability does not enable code generation or a wizard. */
    const char* system_media_title;
    const char* system_media_status;
    const char* system_media_note;
    /* Called on the UI owner, after the prepare worker joins and before the
     * returned boot image is verified. Safe place to refresh host identity. */
    void (*system_media_imported)(const char* boot_path);
    int system_media_folders;
    /* Optional user-supplied console-key backup path for encrypted NAND
     * sources without embedded keys. The host owns this mutable buffer. */
    char* system_media_keys_path;
    size_t system_media_keys_capacity;
    /* Code-native channel-grid artwork, for a system launcher rather than a
     * boxed game. Zero retains the existing per-game boxart behavior. */
    int channel_grid_art;
    const char* peripherals_title;
    RecompLauncherCPeripheral* peripherals;
    int num_peripherals;
    int (*peripheral_apply)(void* ctx, int slot,
                           const RecompLauncherCPeripheralConfig* config,
                           char* error, size_t error_cap);
    void* peripheral_ctx;
    /* Optional bundled soundtracks. NULL/0 retains the folder-only MSU UI.
     * Hosts own defaults, persistence, paths and music adapters. Custom is
     * appended by the UI and preserves Settings.msu1_dir when switching. */
    const RecompLauncherCMsuPack* msu1_packs;
    int num_msu1_packs;
    /* Opt-in host-managed discovery. The host resolves installed music; an
     * optional managed_music provider adds live choices and import shortcuts.
     * Without it show only the checkbox/note. Zero keeps the legacy picker. */
    int msu1_managed;
    /* NULL hides Custom Content. Opt-in is per game, independent of Mods;
     * all provider strings and ctx must outlive the launcher call. */
    const RecompLauncherCCustomContentProvider* custom_content;
    const RecompLauncherCMusicProvider* managed_music;
    /* ---- native host roles and virtual gameplay bindings (appended) -------
     * native_player_count: players the host itself runs (e.g. two Game Boys
     * sharing one world), used instead of the console profile's player
     * ceiling; clamped to 1..RECOMP_LAUNCHER_MAX_PLAYERS. 0 keeps num_players
     * clamped to the profile, exactly as before.
     * virtual_button_labels / virtual_button_count: extra per-player gameplay
     * bindings after the profile's own buttons, stored in the same
     * Settings.player_key_bind / player_pad_bind rows. Only honoured with
     * settings_bindings=1 on a profile without pad modes; the count is
     * clamped so that profile buttons plus virtual buttons fit
     * RECOMP_LAUNCHER_MAX_BINDINGS. Labels are borrowed NUL-terminated UTF-8
     * and must outlive the launcher call; a NULL entry is drawn as "?".
     * NULL/0 adds nothing. */
    int native_player_count;
    const char* const* virtual_button_labels;
    int virtual_button_count;
    /* NULL retains the existing one-image Home panel and launch behavior. */
    const RecompLauncherCRomSourceProvider* rom_sources;
    /* NULL retains the existing native-save UI and import behavior. */
    const RecompLauncherCSaveImportProvider* save_imports;
    /* Optional system-media key vocabulary. Required keys appear in Settings
     * and gate Play; zero retains the optional console-backup row.
     * The host validates/imports keys and owns the existing mutable path.
     * Borrowed strings/patterns outlive the launcher call. No code generation
     * or first-run wizard is enabled by these fields. */
    const char* system_media_keys_name;
    const char* system_media_keys_note;
    const char* const* system_media_keys_patterns;
    int num_system_media_keys_patterns;
    const char* system_media_keys_filter_desc;
    int system_media_keys_required;
    /* Required media keys live in Settings. The host owns the path buffer,
     * imports/forgets explicit choices and supplies initial availability. */
    int system_media_keys_ready;
    int (*system_media_keys_set)(const char* source,char* error,size_t capacity);
    /* Optional, host-owned visibility preference. Zero hides original-system
     * import and file details until explicitly enabled in Settings. */
    int* system_media_advanced;
    int (*system_media_advanced_set)(int enabled);
    /* Original source name, distinct from an imported/extracted boot image.
     * Borrowed host buffers are sampled on entry and after the worker joins.
     * Optional DLC count describes successfully imported source files in the
     * active profile; NULL lets the UI summarize the latest successful batch. */
    const char* system_media_source_path;
    const size_t* dlc_file_count;
    /* Optional original-media preparation in the normal launcher. A selected
     * or prefilled source is staged before verification and PLAY, using the
     * existing preparation worker/progress surface without enabling setup or
     * build tools. On success return the ORIGINAL source in out_path; extracted
     * data stays host-owned. Failure/cancellation retains the previous pick.
     * report returns zero after Cancel/close; return without publishing then.
     * Keep callbacks/context alive until the launcher returns. Appended for
     * statically paired source compatibility, not an older-binary size claim. */
    int prepare_on_select;
    int (*prepare_with_cancel)(const char* source_path,
                               char* out_path, size_t out_cap,
                               char* err_msg, size_t err_cap,
                               RecompLauncherCPrepareReportFn report,
                               void* report_ctx);
    /* Optional extracted-folder picker beside the original-image picker.
     * One leaf filename (e.g. "default.xbe"), never a path. The resulting
     * file uses the same selection/preparation/verification flow. */
    const char* rom_directory_entry;
    /* NULL preserves the existing launcher. Required entries gate normal Play.
     * Selection uses normal Settings and, on a console whose profile opts in
     * (SystemProfile.home_system_files), Home right below the ROM; this never
     * enables setup/build flows. */
    const RecompLauncherCSystemFiles* system_files;
    /* PSX: the host implements pad_mode 4 (RECOMP_LAUNCHER_PAD_MODE_ANALOG_HOLD,
     * a DualShock held in analog mode). 0 hides that Type. Appended. */
    int has_analog_hold_mode;
    /* Optional replacement for the console's Type list. */
    const RecompLauncherCControllerType* controller_types;
    int controller_type_count;
    /* Optional preflight for native-save compatibility changes. Return
     * a warning to pause Play, or NULL to proceed. A confirmed call
     * authorizes this launch only. Neither call should write the save. */
    const char* (*native_save_warning)(const char* path, int confirmed);
    /* Optional live local player limit, sampled when drawing controller tabs.
     * The host can enable extra ports via Mods without recreating the model.
     * Does not change the online slot limit or discard hidden assignments. */
    int (*local_player_limit)(void* context);
    void* local_player_context;
    /* Return the first player number needing a controller, or zero to play.
     * Bit zero represents Player 1. Applies to local Play only. */
    int (*missing_local_controller)(void* context, unsigned connected);
    /* Optional local multi-console labels and full missing-port advice.
     * Player indices are zero-based. Write empty text for ordinary layouts. */
    void (*local_port_label)(void* context, int player, char* text, size_t size);
    void (*local_port_help)(void* context, unsigned connected, char* text, size_t size);
    /* Optional per-launch Player 1 source. The host owns this UTF-8 path
     * buffer through launcher return. Never copied into saved settings. */
    char* replay_input_path;
    size_t replay_input_capacity;
    int* replay_show_inputs; /* Optional one-launch playback overlay. */
    /* Optional display setting. Supply a null-terminated list of W:H
     * presets (first is the default) and validate complete custom edits. */
    const char* const* base_aspect_presets;
    int (*valid_base_aspect)(const char*);
    const char* base_aspect_hint;
    /* Optional live camera controls on this mod feature. The host owns
     * scene eligibility and camera geometry. A nonzero pixel base selects
     * integer pixel stops 1..8 instead of relative zoom. */
    const char* camera_zoom_feature;
    int camera_zoom_pixel_base;
    int combined_input_supported; /* keyboard and gamepad on the same seat */
    int volume_max_percent; /* zero = 100 */
    /* Optional: the config.ini [KeyMap] actions this host can also run from a
     * controller, by [KeyMap] name ("Fullscreen", "QuickSave", ...), ending
     * with NULL. Each gets a Controller button on the Hotkeys page, unbound
     * until the player sets one, saved in config.ini [PadMap] and read back
     * with recomp_pad_hotkeys_load(). */
    const char* const* pad_hotkey_actions;
    /* Optional: the host itself takes in and clears the save of the Save row.
     * See RecompLauncherCNativeSaveHost. NULL keeps the raw file copy. */
    const RecompLauncherCNativeSaveHost* native_save_host;
    /* Optional: the host says whether the picked file is the game, for images
     * that are too large to hash or that need another file to be read. Returns 1
     * for the right one. Asked again after a system file was picked, since that
     * can make the same image readable; with "" when no image is picked any
     * more. NULL keeps the fingerprints above. */
    int (*rom_identify)(void* ctx, const char* path, RecompLauncherCRomIdentity* out);
    void* rom_identify_ctx;
    /* Optional: what the folder button of rom_directory_entry says. With it that
     * button stands beside Browse, half the width each; NULL keeps its own line. */
    const char* rom_directory_label;
    /* Optional: when to use Browse and the folder button, and what to look for.
     * Each puts a "(?)" behind its button that says it while the mouse is on it
     * or the keyboard or controller has selected it. NULL: no marker. */
    const char* rom_browse_help;
    const char* rom_directory_help;
} RecompLauncherCGameInfo;
#define RECOMP_LAUNCHER_HAS_ROM_DIRECTORY_LABEL 1
#define RECOMP_LAUNCHER_HAS_ROM_BROWSE_HELP 1
#define RECOMP_LAUNCHER_HAS_ROM_IDENTIFY 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_HOST 1
#define RECOMP_LAUNCHER_HAS_CONTROLLER_SCREENS 1 /* RecompLauncherCControllerType.second_screen */
#define RECOMP_LAUNCHER_HAS_COMBINED_INPUT 1
#define RECOMP_LAUNCHER_HAS_VOLUME_MAX 1
#define RECOMP_LAUNCHER_HAS_CAMERA_ZOOM 1
#define RECOMP_LAUNCHER_HAS_BASE_ASPECT 1
#define RECOMP_LAUNCHER_HAS_REPLAY_INPUT 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_WARNING 1
#define RECOMP_LAUNCHER_HAS_CONTROLLER_TYPES 1
#define RECOMP_LAUNCHER_HAS_SELECTION_PREPARATION 1
#define RECOMP_LAUNCHER_HAS_SYSTEM_MEDIA_KEY_OPTIONS 1
#define RECOMP_LAUNCHER_HAS_VIRTUAL_BUTTONS 1
#define RECOMP_LAUNCHER_HAS_HOST_CARD_PATHS 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_BYTES 1
#define RECOMP_LAUNCHER_HAS_ASSIST_KEY_MASK 1

enum {
    RECOMP_LAUNCHER_PAK_TRANSFER = 1,
    RECOMP_LAUNCHER_PAK_RUMBLE = 2,
};

// Supply the supported accessory flags and per-port choices for the next
// launcher window. The four choices use 0 for None and otherwise a Pak flag.
// Keep the array valid until the window returns. Pass NULL to restore the
// legacy Transfer Pak picker.
void recomp_launcher_set_n64_pak_options(unsigned options, int* choices);
#define RECOMP_LAUNCHER_HAS_MOUSE_BUTTON_BINDS 1
#define RECOMP_LAUNCHER_HAS_SCREENSHOT_HOTKEY 1
#define RECOMP_LAUNCHER_HAS_COVER_URL_TEMPLATE 1
#define RECOMP_LAUNCHER_HAS_ROM_READER 1
#define RECOMP_LAUNCHER_HAS_NATIVE_SAVE_PATH_PROVIDER 1
#define RECOMP_LAUNCHER_HAS_VSYNC_VRR 1
#define RECOMP_LAUNCHER_HAS_FRAME_GENERATION_HIDDEN 1
#define RECOMP_LAUNCHER_HAS_CARD_MANAGER 1
/* RecompLauncherCGameInfo carries linear_filter_hidden. */
#define RECOMP_LAUNCHER_HAS_LINEAR_FILTER_HIDDEN 1
#define RECOMP_LAUNCHER_HAS_ARTWORK_GALLERY 1

/* RecompLauncherCGameInfo carries texture_filter_labels / _values. */
#define RECOMP_LAUNCHER_HAS_TEXTURE_FILTER_CATALOG 1
#define RECOMP_LAUNCHER_HAS_FRACTIONAL_FAST_FORWARD 1
#define RECOMP_LAUNCHER_HAS_MEMCARD_SLOTS 1
#define RECOMP_LAUNCHER_HAS_NETPLAY_VIEW 1
#define RECOMP_LAUNCHER_HAS_ROM_PATTERNS 1
/* Hosts #ifdef on this to stay source-compatible with older recomp-ui that
 * lacks Settings.internal_resolution and the GameInfo vocabulary. */
#define RECOMP_LAUNCHER_HAS_INTERNAL_RESOLUTION 1
/* (RECOMP_LAUNCHER_HAS_DYNAMIC_RESOLUTION and RECOMP_LAUNCHER_HAS_QUALITY_PRESETS
 * are gone with the fields they announced; hosts that tested them simply
 * stop compiling that code.) */
#define RECOMP_LAUNCHER_HAS_RENDER_PIPELINE 1
#define RECOMP_LAUNCHER_HAS_DLC_PICKER 1
#define RECOMP_LAUNCHER_HAS_NETPLAY_MODE_POLICY 1
#define RECOMP_LAUNCHER_HAS_SNES_DISPLAY_ASPECT 1
#define RECOMP_LAUNCHER_HAS_IN_SESSION 1
/* Host may #ifdef this when setting assist_direct_pad_bind_action. */
#define RECOMP_LAUNCHER_HAS_DIRECT_ASSIST_BIND 1
#define RECOMP_LAUNCHER_HAS_PAD_ONLY_SHORTCUTS 1

/* recomp_launcher_run_window return codes */
#define RECOMP_LAUNCHER_RESULT_LAUNCH       0
#define RECOMP_LAUNCHER_RESULT_QUIT         1
#define RECOMP_LAUNCHER_RESULT_UNAVAILABLE  2
#define RECOMP_LAUNCHER_RESULT_RELAUNCH     3
#define RECOMP_LAUNCHER_RESULT_PROFILE      4

// *io always comes back carrying the player's edits, whichever way the
// launcher closed -- a setting changed and then dismissed is still a setting
// changed, and a host that persists *io on quit keeps it. Only netplay_launch
// is exempt: it is a transient output and is cleared on anything but a real
// lobby launch.
//
// RECOMP_NETPLAY_LAUNCH=<record> in the environment (consumed: it is unset
// on the way in, so a rematch launcher opens normally) skips the window and
// starts the match the record carries, through the game's ingest_launch,
// fill_launch and, when the mod provider has one, commit_netplay. It returns
// LAUNCH with io->netplay_launch filled, or QUIT when any of those refused.
// Either way it writes "<record>.status" -- {"ok":true} or
// {"ok":false,"why":"..."} -- for the process that wrote the record.
//
// assets_dir: where the launcher finds its artwork/fonts/etc. Either the assets
// folder itself (any name; the long-standing contract) or the base directory
// that CONTAINS an `assets/` folder, e.g. the exe dir. If <assets_dir>/assets
// is a directory it is taken as the base; otherwise assets_dir is the assets
// folder. Trailing separators are ignored. NULL/"" = next to the executable.
// UTF-8. See src/common/launcher_assets_dir.h.
//
// Returns: 0 = LAUNCH (boot out_rom_path with the edited *io),
//          1 = QUIT (caller should exit; *io still holds the edits),
//          2 = UNAVAILABLE (assets/GL failed — caller boots as if skipped),
//          3 = RELAUNCH (host should exec recomp_launcher_relaunch_exe()).
int recomp_launcher_run_window(const char* window_title,
                             RecompLauncherCSettings* io,
                             const RecompLauncherCGameInfo* game,
                             const char* assets_dir,
                             const char* initial_rom,
                             char* out_rom_path, size_t out_rom_path_len);

/* Same launcher, Play validation, edited-settings outputs and result codes as
 * run_window, on a caller-owned persistent window. The host must initialize
 * SDL video and create a window with SDL_WINDOW_OPENGL using the same SDL
 * library/backend as the launcher. The window and its size, caption, visibility
 * and focus remain host-owned, including hidden scripted runs. The launcher
 * creates/deletes its own GL context and restores any prior current GL context;
 * it never destroys the borrowed window or calls SDL_Quit, on any return path.
 * The host can create its gameplay renderer on that same window after return.
 * A NULL window or failed GL attachment returns UNAVAILABLE without creating a
 * replacement window. window_title is retained for signature parity; the host
 * sets the borrowed window's caption. Calls must run on the window's UI thread.
 */
#define RECOMP_LAUNCHER_HAS_BORROWED_WINDOW 1
struct SDL_Window;
int recomp_launcher_run_on_window(struct SDL_Window* window,
                                 const char* window_title,
                                 RecompLauncherCSettings* io,
                                 const RecompLauncherCGameInfo* game,
                                 const char* assets_dir,
                                 const char* initial_rom,
                                 char* out_rom_path, size_t out_rom_path_len);

/* Optional host adoption: consume only launcher switches before the host's
 * own argument parser. Stop at --; leave every other argument in order.
 * Last launcher switch wins. These helpers never edit/persist Settings. */
#define RECOMP_LAUNCHER_HAS_LAUNCH_OPTIONS 1
enum {
    RECOMP_LAUNCHER_CLI_DEFAULT = 0,
    RECOMP_LAUNCHER_CLI_SHOW = 1,
    RECOMP_LAUNCHER_CLI_SKIP = 2
};
int recomp_launcher_parse_cli_args(int* argc, char** argv);
int recomp_launcher_cli_should_skip(int mode, int saved_skip_launcher);
/* Start straight into one online room: RECOMP_JOIN_LOBBY=<lobby_id> in the
 * environment, the id being the one the lobby server lists. The launcher opens
 * Online Netplay and presses that row's Join once, so sign-in, the room's
 * password, version and mod checks are the ones a player always gets. A saved
 * "skip launcher" does not apply to such a start. Anything that is not a
 * server lobby id (letters, digits and '-', below 64) is ignored, which
 * leaves LAN rooms and addresses out.
 * Returns the id still to be joined, or "" when there is none. It is asked for
 * once per process: after recomp_launcher_join_lobby_done() a launcher shown
 * again, after a match, does not go back to that room. */
#define RECOMP_LAUNCHER_HAS_JOIN_LOBBY 1
const char* recomp_launcher_join_lobby(void);
void recomp_launcher_join_lobby_done(void);
/* Let SDL read controller layouts from gamecontrollerdb.txt beside the program
 * (or beside the AppImage). The launcher calls this before it starts SDL; a
 * host that can skip the launcher calls it before its own SDL_Init. Returns
 * nonzero when a mapping file is in use. */
#define RECOMP_LAUNCHER_HAS_CONTROLLER_DB 1
int recomp_launcher_use_controller_db(void);
/* Controller shortcuts of the Hotkeys page (GameInfo.pad_hotkey_actions).
 * A shortcut is a set of buttons that are all held: bit N is SDL game-controller
 * button N, plus the two triggers. config.ini stores SDL's button names, e.g.
 *   [PadMap]
 *   Fullscreen = back+start
 * recomp_pad_hotkeys_load() fills masks[i] for actions[i] (0 = unbound) and
 * returns how many are bound. recomp_pad_hotkeys_pressed() takes the buttons
 * held now, once per frame, and returns bit i when shortcut i has just been
 * completed; *previous is the host's zero-initialised state. Neither needs SDL. */
#define RECOMP_LAUNCHER_HAS_PAD_HOTKEYS 1
#define RECOMP_PAD_HOTKEY_LEFT_TRIGGER  (1u << 30)
#define RECOMP_PAD_HOTKEY_RIGHT_TRIGGER (1u << 31)
uint32_t recomp_pad_hotkey_parse(const char* text);
void recomp_pad_hotkey_format(uint32_t mask, char* out, size_t capacity);
int recomp_pad_hotkeys_load(const char* config_ini, const char* const* actions,
                            uint32_t* masks, int count);
uint32_t recomp_pad_hotkeys_pressed(const uint32_t* masks, int count,
                                    uint32_t held, uint32_t* previous);
/* A host that starts the game without the launcher window (its Skip Launcher
 * setting, a ROM argument, another launcher) calls this once instead of
 * recomp_launcher_run_window, with the same settings and game info. It sets up
 * what the window otherwise leaves behind for play: camera zoom controls, their
 * saved bindings and the remembered zoom. */
#define RECOMP_LAUNCHER_HAS_SKIP_WINDOW 1
void recomp_launcher_skip_window(const RecompLauncherCSettings* settings,
                                 const RecompLauncherCGameInfo* game);
/* Copied process-local metadata; set before opening the launcher, NULL clears.
 * Existing hosts remain unchanged until they supply their game build version. */
void recomp_launcher_set_game_version(const char* version);
const char* recomp_launcher_get_game_version(void);

/* Additive, fixed-layout extension: existing provider/option structs are not
 * enlarged. Register only TEXT options, before opening the UI; feature_id is
 * NULL/empty for package-level options. IDs/filters are copied, provider is an
 * identity key borrowed until unregister. Register NULL to remove one entry;
 * unregister before destroying/reusing a provider. All calls are on the UI
 * thread, or while the launcher is closed. V1's layout will not be extended.
 * Filters affect Browse only; providers validate/persist all chosen/typed
 * values through their ordinary setters. Paths retain MOD_VALUE_MAX's limit. */
#define RECOMP_LAUNCHER_HAS_MOD_TEXT_PATH_V1 1
#define RECOMP_LAUNCHER_TEXT_PATH_PATTERNS 8
typedef struct RecompLauncherCModTextPathV1 {
    char filter_description[128];
    int pattern_count;
    char patterns[RECOMP_LAUNCHER_TEXT_PATH_PATTERNS][64];
} RecompLauncherCModTextPathV1;
int recomp_launcher_register_mod_text_path_v1(
    const RecompLauncherCModProvider* provider, const char* package_id,
    const char* feature_id, const char* option_id,
    const RecompLauncherCModTextPathV1* metadata);
int recomp_launcher_get_mod_text_path_v1(
    const RecompLauncherCModProvider* provider, const char* package_id,
    const char* feature_id, const char* option_id,
    RecompLauncherCModTextPathV1* out);
void recomp_launcher_unregister_mod_text_paths(
    const RecompLauncherCModProvider* provider);
/* Owner-thread integration: phase0 before draw services model actions while
 * no preparation worker owns the provider;
 * phase1 after GL rendering/before swap permits requested capture only.
 * Opaque model/platform pointers are borrowed during callback only. */
/* Optional host-owned storage and gameplay-input adapter. Register before
 * run_window, clear after it returns. The host retains the provider, fields,
 * buffers and context for that call's lifetime. NULL restores standard UI.
 * UI only edits the supplied fields; persistence and runtime translation stay
 * with the host. No SDL handles cross this interface. */
typedef struct RecompLauncherCHostField {
    const char *label, *help;
    char *value;
    size_t capacity;
    int locked;
} RecompLauncherCHostField;
typedef struct RecompLauncherCHostInput {
    int source; /* 0 automatic, 1 keyboard, 2 legacy XInput, 3 none, 4 exact SDL */
    int gamepad_index;
    char controller_guid[33], controller_path[1025], controller_name[256];
} RecompLauncherCHostInput;
typedef struct RecompLauncherCHostControls {
    void *ctx;
    const char *system_title, *system_help, *input_help;
    RecompLauncherCHostField *fields;
    int field_count;
    /* Optional new image path after a field edit; copied immediately by UI. */
    const char *(*field_changed)(void *ctx, int field_index);
    int (*get_input)(void *ctx, RecompLauncherCHostInput *out);
    int (*set_input)(void *ctx, const RecompLauncherCHostInput *selection);
    int legacy_xinput; /* Reserved for ABI compatibility; numbered slots are no longer offered. */
    int show_audio_enable;
    int hide_skip_launcher;
} RecompLauncherCHostControls;
#define RECOMP_LAUNCHER_HAS_HOST_CONTROLS 1
void recomp_launcher_set_host_controls(const RecompLauncherCHostControls *controls);

typedef void (*RecompLauncherCHostFrame)(void*,void*,void*,unsigned);
void recomp_launcher_set_host_frame_hook(RecompLauncherCHostFrame hook,void* context);
void recomp_launcher_set_window_hidden(int hidden);

/* Shared app startup surface. poll returns 0 while loading, 1 when the
 * native runtime is ready, or -1 after failure/cancellation. Closing or
 * Cancel sets cancel_requested on every subsequent poll; the surface stays
 * alive until the worker acknowledges it. No startup or no-progress deadline.
 * All calls occur on the UI thread. Uses the same theme, art and DPI policy
 * as Home. The host retains the worker and any error reporting. */
typedef int (*RecompLauncherCLoadingPoll)(void* context, int cancel_requested,
                                        char* status, size_t status_capacity);
int recomp_launcher_run_loading(const char* window_title,
                               const RecompLauncherCGameInfo* game,
                               const char* assets_dir,
                               RecompLauncherCLoadingPoll poll, void* context);

/* Valid after run_window returns RECOMP_LAUNCHER_RESULT_RELAUNCH. Copies the
 * executable path produced by rebuild_with_progress. Returns 1 on success. */
int recomp_launcher_relaunch_exe(char* out, size_t out_cap);

/* When preserve != 0, the launcher tears down its window/GL context but does
 * NOT call SDL_Quit(), so an in-process host can keep SDL subsystems across
 * launcher → game (and rematch soft-return). Default is 0 (full Quit). */
#define RECOMP_LAUNCHER_HAS_PRESERVE_SDL 1
void recomp_launcher_set_preserve_sdl(int preserve);

#ifdef __cplusplus
}
#endif

#endif // RECOMP_LAUNCHER_H
