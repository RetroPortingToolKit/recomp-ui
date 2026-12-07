/* recomp_cartridge_store.h - the player's one per-user library of the
 * cartridge files they supply (owner rule: set once, offered everywhere).
 *
 * A cartridge chosen in any picker of any title is remembered here by its
 * identity, and every title that declares that identity finds it without a
 * new pick. Only references are kept: a path, the file's SHA-256 and size,
 * and a friendly name. Never a copy of the file, never anything derived from
 * it. Saves and other per-seat choices stay with the seat.
 *
 * Location (per user, outside every launcher profile):
 *   Windows  %APPDATA%\RetroPortingToolkit\Game Boy cartridges\library.txt
 *   other    SDL_GetPrefPath("RetroPortingToolkit", "Game Boy cartridges")
 *            + library.txt
 * This is the file n64llr's Transfer Pak library already uses, in its format,
 * so a cartridge set in an N64 title is found here and the reverse:
 *   N64-GB-CARTRIDGES-1
 *   <key>\t<SHA-256 of the file's bytes, hex>\t<UTF-8 path>
 * Keys written by this API are "sha256:<hex>:<size>:<friendly name>"; keys of
 * other hosts (n64llr: "<GB header>|<region>", "n64:<sha256>") are kept
 * verbatim. A newer format version is never overwritten; an unreadable file is
 * ignored with a developer warning and set aside on the next write. Writers
 * lock library.txt.lock, re-read, and atomically replace the file.
 *
 * Every function is safe to call from any thread and never shows UI. A host
 * that does not call it sees no change anywhere in the launcher.
 */
#ifndef RECOMP_CARTRIDGE_STORE_H
#define RECOMP_CARTRIDGE_STORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RECOMP_LAUNCHER_HAS_CARTRIDGE_STORE 1
#define RECOMP_CARTRIDGE_STORE_FORMAT "N64-GB-CARTRIDGES-1"

typedef enum RecompCartridgeState {
    RECOMP_CARTRIDGE_NONE = 0,        /* nothing remembered for it */
    RECOMP_CARTRIDGE_VALID = 1,       /* the file is there with that size and SHA-256 */
    RECOMP_CARTRIDGE_MISSING = 2,     /* its folder is there, the file is not */
    RECOMP_CARTRIDGE_CHANGED = 3,     /* the file is there with other bytes */
    RECOMP_CARTRIDGE_UNREACHABLE = 4  /* its drive or folder is absent, or it did not answer in time */
} RecompCartridgeState;

/* One remembered file. Borrowed for the duration of a list callback only. */
typedef struct RecompCartridgeEntry {
    const char *key;     /* the entry's key, as stored */
    const char *sha256;  /* lowercase hex of the file's bytes */
    const char *path;    /* UTF-8 */
    uint64_t size;       /* 0 when the entry does not record it (other hosts' keys) */
    const char *name;    /* friendly name; "" when the entry does not record one */
} RecompCartridgeEntry;

/* `store` in every call below: NULL is the per-user file; otherwise the UTF-8
 * path of a store file to use instead (tests; hosts with their own place). */

/* The per-user store file as UTF-8. Returns its length, or 0 when there is no
 * per-user location or it does not fit `cap`. */
size_t recomp_cartridge_store_file(char *out, size_t cap);

/* The file remembered for `sha256` (64 hex digits, any case). Every entry
 * whose SHA-256 field matches is considered (this API's own first, then other
 * hosts'); the first that verifies is returned. Otherwise the state and path
 * of the first candidate. The path is written only if it fits `path_cap`
 * (else NONE). Never removes anything. */
RecompCartridgeState recomp_cartridge_store_lookup(const char *store, const char *sha256,
                                                   char *path_out, size_t path_cap);

/* Remember `path` as the file with this identity, replacing what was
 * remembered for that SHA-256 by this API. The file is checked against
 * `sha256` and `size` first; nothing is written when it does not match.
 * `name` may be NULL. Returns 1 on success, else 0 with a reason in `error`
 * (when given). */
int recomp_cartridge_store_remember(const char *store, const char *path, const char *sha256,
                                    uint64_t size, const char *name, char *error, size_t error_cap);

/* The explicit removal rule: entries this API wrote for `sha256` whose file is
 * MISSING or CHANGED are removed. UNREACHABLE ones (a removed drive, an absent
 * share) are kept. Returns the number removed. */
int recomp_cartridge_store_forget_invalid(const char *store, const char *sha256);

/* Calls `visit` for every entry, in file order, without touching the files.
 * Returning 0 from `visit` stops the walk. Returns the number visited. */
int recomp_cartridge_store_list(const char *store,
                                int (*visit)(void *ctx, const RecompCartridgeEntry *entry),
                                void *ctx);

/* Keyed access for hosts that name their cartridges by a declared key (n64llr:
 * "<GB header>|<region>", "n64:<sha256>"): the same lookup/record contract
 * as their own library, on the same file. remember_key hashes the file itself. */
RecompCartridgeState recomp_cartridge_store_lookup_key(const char *store, const char *key,
                                                       char *path_out, size_t path_cap);
int recomp_cartridge_store_remember_key(const char *store, const char *key, const char *path);

#ifdef __cplusplus
}
#endif

#endif
