// psx_disc_art.h — pictures read straight from the player's own PS1 disc.
//
// A title's theme can name still images that live on its disc (a world map,
// unlockable postcards) so the launcher can show them without shipping a
// byte of the game. This reads them from the disc image the player chose:
// nothing is copied, cached or written anywhere.
//
// Disc images: a .cue (its first FILE is the data track), or a raw .bin/.img
// (2352-byte sectors, Mode 1 or Mode 2 Form 1) or a cooked .iso (2048-byte
// sectors). CHD is not read here; the image just doesn't show.
//
// Image formats: PS1 MDEC still frames ("BS", versions 1 and 2), the format
// most games use for full-screen pictures and FMV frames.

#ifndef RECOMPUI_PSX_DISC_ART_H
#define RECOMPUI_PSX_DISC_ART_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PsxDisc PsxDisc;

// Opens a disc image read-only; NULL if it can't be read as an ISO 9660 disc.
PsxDisc* psx_disc_open(const char* path);
void psx_disc_close(PsxDisc* d);

// Reads `len` bytes at `offset` into the file `name` (ISO 9660 path such as
// "GAME.BAF" or "BIN/MENU.BIK", case-insensitive, ";1" optional). Returns the
// number of bytes read: less than `len` past the file's end, 0 on error.
size_t psx_disc_read_file(PsxDisc* d, const char* name, uint32_t offset, void* out, size_t len);

// Decodes a BS (MDEC still, version 1 or 2) frame of `w` x `h` pixels (both
// multiples of 16) into `rgba` (w*h*4 bytes, opaque). Returns 1 on success,
// 0 if the data isn't a frame of that size.
int psx_bs_decode(const uint8_t* bs, size_t len, int w, int h, uint8_t* rgba);

#ifdef __cplusplus
}
#endif

#endif
