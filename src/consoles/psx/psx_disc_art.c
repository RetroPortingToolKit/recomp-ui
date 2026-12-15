// psx_disc_art.c — see psx_disc_art.h.
//
// References: ECMA-119 (ISO 9660 directories), the CD-ROM XA sector layout,
// psx-spx "MDEC" (RLE codes, quantisation, colour order) and the MPEG-1 video
// standard's DCT coefficient table (ISO/IEC 11172-2, table B.14), which BS
// frames reuse.

#include "psx_disc_art.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#endif

// ---- the disc image --------------------------------------------------------

struct PsxDisc {
    FILE* f;
    long sector_size;   // 2352 raw or 2048 cooked
    long data_offset;   // where the 2048 bytes of user data start in a sector
};

static FILE* open_utf8(const char* path) {
#if defined(_WIN32)
    const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t* wide = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
    if (!wide) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, n);
    FILE* f = _wfopen(wide, L"rb");
    free(wide);
    return f;
#else
    return fopen(path, "rb");
#endif
}

static int ends_with_ci(const char* s, const char* tail) {
    const size_t n = strlen(s), t = strlen(tail);
    if (n < t) return 0;
    for (size_t i = 0; i < t; ++i)
        if (tolower((unsigned char)s[n - t + i]) != tolower((unsigned char)tail[i])) return 0;
    return 1;
}

// The first FILE of a cue sheet, resolved next to the sheet. 1 when found.
static int cue_first_file(const char* cue, char* out, size_t cap) {
    FILE* f = open_utf8(cue);
    if (!f) return 0;
    char line[1024];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        const char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (strncmp(p, "FILE", 4) != 0 || (p[4] != ' ' && p[4] != '\t')) continue;
        p += 4;
        while (*p == ' ' || *p == '\t') ++p;
        const char *b = p, *e;
        if (*p == '"') {
            b = p + 1;
            e = strchr(b, '"');
        } else {
            e = b;
            while (*e && *e != ' ' && *e != '\t' && *e != '\r' && *e != '\n') ++e;
        }
        if (!e || e == b) break;
        // Directory of the cue, then the name.
        size_t dir = 0;
        for (size_t i = 0; cue[i]; ++i)
            if (cue[i] == '/' || cue[i] == '\\') dir = i + 1;
        const size_t name = (size_t)(e - b);
        if (dir + name + 1 > cap) break;
        memcpy(out, cue, dir);
        memcpy(out + dir, b, name);
        out[dir + name] = '\0';
        found = 1;
    }
    fclose(f);
    return found;
}

static int seek_to(FILE* f, long long at) {
#if defined(_WIN32)
    return _fseeki64(f, at, SEEK_SET);
#else
    return fseek(f, (long)at, SEEK_SET);   // long is 64-bit off Windows
#endif
}

static int read_sector(PsxDisc* d, uint32_t lba, uint8_t* out) {
    if (seek_to(d->f, (long long)lba * d->sector_size + d->data_offset) != 0) return 0;
    return fread(out, 1, 2048, d->f) == 2048;
}

PsxDisc* psx_disc_open(const char* path) {
    if (!path || !path[0] || ends_with_ci(path, ".chd")) return NULL;
    char data[1024];
    if (ends_with_ci(path, ".cue")) {
        if (!cue_first_file(path, data, sizeof data)) return NULL;
        path = data;
    }
    FILE* f = open_utf8(path);
    if (!f) return NULL;
    PsxDisc* d = (PsxDisc*)calloc(1, sizeof *d);
    if (!d) { fclose(f); return NULL; }
    d->f = f;
    // Sector 16 holds the volume descriptor: try raw first (sync pattern and
    // mode byte), then cooked.
    uint8_t raw[2352];
    static const uint8_t sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    if (seek_to(f, 16LL * 2352) == 0 && fread(raw, 1, sizeof raw, f) == sizeof raw && memcmp(raw, sync, 12) == 0) {
        d->sector_size = 2352;
        d->data_offset = raw[15] == 1 ? 16 : 24;
    } else {
        d->sector_size = 2048;
        d->data_offset = 0;
    }
    uint8_t pvd[2048];
    if (!read_sector(d, 16, pvd) || pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) {
        psx_disc_close(d);
        return NULL;
    }
    return d;
}

void psx_disc_close(PsxDisc* d) {
    if (!d) return;
    if (d->f) fclose(d->f);
    free(d);
}

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Finds `name` (one path component, `len` bytes) in the directory at
// [lba, size); fills its extent. `want_dir` picks a directory or a file.
static int find_entry(PsxDisc* d, uint32_t lba, uint32_t size, const char* name, size_t len,
                      int want_dir, uint32_t* out_lba, uint32_t* out_size) {
    uint8_t sec[2048];
    for (uint32_t done = 0; done < size; done += 2048, ++lba) {
        if (!read_sector(d, lba, sec)) return 0;
        for (size_t at = 0; at < 2048;) {
            const uint8_t rec = sec[at];
            if (rec == 0 || at + rec > 2048 || rec < 34) break;   // the rest of the sector is padding
            const uint8_t* r = sec + at;
            const size_t nlen = r[32];
            const char* n = (const char*)r + 33;
            size_t cmp = nlen;
            for (size_t i = 0; i < nlen; ++i)
                if (n[i] == ';') { cmp = i; break; }
            if (cmp > 0 && n[cmp - 1] == '.') --cmp;   // "NAME." for a name with no extension
            const int is_dir = (r[25] & 2) != 0;
            if (cmp == len && is_dir == want_dir && 33 + nlen <= rec) {
                size_t i = 0;
                while (i < len && toupper((unsigned char)n[i]) == toupper((unsigned char)name[i])) ++i;
                if (i == len) {
                    *out_lba = le32(r + 2);
                    *out_size = le32(r + 10);
                    return 1;
                }
            }
            at += rec;
        }
    }
    return 0;
}

size_t psx_disc_read_file(PsxDisc* d, const char* name, uint32_t offset, void* out, size_t len) {
    if (!d || !name || !out) return 0;
    uint8_t pvd[2048];
    if (!read_sector(d, 16, pvd)) return 0;
    uint32_t lba = le32(pvd + 156 + 2), size = le32(pvd + 156 + 10);   // the root directory
    const char* p = name;
    while (*p == '/' || *p == '\\') ++p;
    for (;;) {
        const char* slash = p;
        while (*slash && *slash != '/' && *slash != '\\' && *slash != ';') ++slash;
        const int last = *slash != '/' && *slash != '\\';
        if (slash == p || !find_entry(d, lba, size, p, (size_t)(slash - p), !last, &lba, &size)) return 0;
        if (last) break;
        p = slash + 1;
    }
    if (offset >= size) return 0;
    if (len > size - offset) len = size - offset;
    uint8_t sec[2048];
    uint8_t* dst = (uint8_t*)out;
    size_t got = 0;
    while (got < len) {
        const uint32_t at = offset + (uint32_t)got;
        if (!read_sector(d, lba + at / 2048, sec)) break;
        size_t n = 2048 - at % 2048;
        if (n > len - got) n = len - got;
        memcpy(dst + got, sec + at % 2048, n);
        got += n;
    }
    return got;
}

// ---- BS frames ---------------------------------------------------------------

typedef struct {
    const uint8_t* p;
    size_t bits;   // bits available
    size_t at;     // next bit
} Bits;

// The stream is 16-bit little-endian words, each read from its top bit down.
static unsigned peek_bits(const Bits* b, int n) {
    unsigned v = 0;
    for (int i = 0; i < n; ++i) {
        const size_t k = b->at + (size_t)i;
        unsigned bit = 0;
        if (k < b->bits) {
            const unsigned w = (unsigned)b->p[(k >> 4) * 2] | (unsigned)b->p[(k >> 4) * 2 + 1] << 8;
            bit = (w >> (15 - (k & 15))) & 1;
        }
        v = v << 1 | bit;
    }
    return v;
}
static unsigned get_bits(Bits* b, int n) {
    const unsigned v = peek_bits(b, n);
    b->at += (size_t)n;
    return v;
}
static int signed_bits(unsigned v, int n) {
    return (v & (1u << (n - 1))) ? (int)v - (1 << n) : (int)v;
}

// MPEG-1 DCT coefficients (table B.14, without the first-coefficient form):
// code, its length without the sign bit, run, level.
static const struct { unsigned short code; unsigned char len, run, level; } kAc[] = {
    {0x3,2,0,1}, {0x4,4,0,2}, {0x5,5,0,3}, {0x6,7,0,4}, {0x26,8,0,5}, {0x21,8,0,6},
    {0xa,10,0,7}, {0x1d,12,0,8}, {0x18,12,0,9}, {0x13,12,0,10}, {0x10,12,0,11}, {0x1a,13,0,12},
    {0x19,13,0,13}, {0x18,13,0,14}, {0x17,13,0,15}, {0x1f,14,0,16}, {0x1e,14,0,17}, {0x1d,14,0,18},
    {0x1c,14,0,19}, {0x1b,14,0,20}, {0x1a,14,0,21}, {0x19,14,0,22}, {0x18,14,0,23}, {0x17,14,0,24},
    {0x16,14,0,25}, {0x15,14,0,26}, {0x14,14,0,27}, {0x13,14,0,28}, {0x12,14,0,29}, {0x11,14,0,30},
    {0x10,14,0,31}, {0x18,15,0,32}, {0x17,15,0,33}, {0x16,15,0,34}, {0x15,15,0,35}, {0x14,15,0,36},
    {0x13,15,0,37}, {0x12,15,0,38}, {0x11,15,0,39}, {0x10,15,0,40}, {0x3,3,1,1}, {0x6,6,1,2},
    {0x25,8,1,3}, {0xc,10,1,4}, {0x1b,12,1,5}, {0x16,13,1,6}, {0x15,13,1,7}, {0x1f,15,1,8},
    {0x1e,15,1,9}, {0x1d,15,1,10}, {0x1c,15,1,11}, {0x1b,15,1,12}, {0x1a,15,1,13}, {0x19,15,1,14},
    {0x13,16,1,15}, {0x12,16,1,16}, {0x11,16,1,17}, {0x10,16,1,18}, {0x5,4,2,1}, {0x4,7,2,2},
    {0xb,10,2,3}, {0x14,12,2,4}, {0x14,13,2,5}, {0x7,5,3,1}, {0x24,8,3,2}, {0x1c,12,3,3},
    {0x13,13,3,4}, {0x6,5,4,1}, {0xf,10,4,2}, {0x12,12,4,3}, {0x7,6,5,1}, {0x9,10,5,2},
    {0x12,13,5,3}, {0x5,6,6,1}, {0x1e,12,6,2}, {0x14,16,6,3}, {0x4,6,7,1}, {0x15,12,7,2},
    {0x7,7,8,1}, {0x11,12,8,2}, {0x5,7,9,1}, {0x11,13,9,2}, {0x27,8,10,1}, {0x10,13,10,2},
    {0x23,8,11,1}, {0x1a,16,11,2}, {0x22,8,12,1}, {0x19,16,12,2}, {0x20,8,13,1}, {0x18,16,13,2},
    {0xe,10,14,1}, {0x17,16,14,2}, {0xd,10,15,1}, {0x16,16,15,2}, {0x8,10,16,1}, {0x15,16,16,2},
    {0x1f,12,17,1}, {0x1a,12,18,1}, {0x19,12,19,1}, {0x17,12,20,1}, {0x16,12,21,1}, {0x1f,13,22,1},
    {0x1e,13,23,1}, {0x1d,13,24,1}, {0x1c,13,25,1}, {0x1b,13,26,1}, {0x1f,16,27,1}, {0x1e,16,28,1},
    {0x1d,16,29,1}, {0x1c,16,30,1}, {0x1b,16,31,1},
};

static const unsigned char kZigzag[64] = {
    0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
   12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
   35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
   58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// The PS1's standard quantisation table, in natural order.
static const unsigned char kQuant[64] = {
     2, 16, 19, 22, 26, 27, 29, 34,
    16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48,
    26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69,
    27, 29, 35, 38, 46, 56, 69, 83};

static int clamp_coef(int v) { return v < -1024 ? -1024 : v > 1023 ? 1023 : v; }

// One 8x8 block: its coefficients from the stream, then the inverse DCT.
static int decode_block(Bits* b, int qscale, const float cosines[8][8], float out[64]) {
    if (b->at + 10 > b->bits) return 0;
    int coef[64] = {0};
    coef[0] = clamp_coef(signed_bits(get_bits(b, 10), 10) * kQuant[0]);
    int k = 0;
    for (;;) {
        if (b->at >= b->bits) return 0;
        if (peek_bits(b, 2) == 0x2) { b->at += 2; break; }   // end of block
        int run, level;
        if (peek_bits(b, 6) == 0x1) {   // escape: 6-bit run, 10-bit level
            b->at += 6;
            run = (int)get_bits(b, 6);
            level = signed_bits(get_bits(b, 10), 10);
        } else {
            size_t i = 0;
            const size_t count = sizeof kAc / sizeof kAc[0];
            for (; i < count; ++i)
                if (peek_bits(b, kAc[i].len) == kAc[i].code) break;
            if (i == count) return 0;
            b->at += kAc[i].len;
            run = kAc[i].run;
            level = get_bits(b, 1) ? -(int)kAc[i].level : (int)kAc[i].level;
        }
        k += run + 1;
        if (k > 63) return 0;
        const int pos = kZigzag[k];
        coef[pos] = clamp_coef((level * kQuant[pos] * qscale + 4) / 8);
    }
    float tmp[64];
    for (int y = 0; y < 8; ++y)      // rows
        for (int x = 0; x < 8; ++x) {
            float s = 0.0f;
            for (int u = 0; u < 8; ++u) s += cosines[x][u] * (float)coef[y * 8 + u];
            tmp[y * 8 + x] = s;
        }
    for (int x = 0; x < 8; ++x)      // columns
        for (int y = 0; y < 8; ++y) {
            float s = 0.0f;
            for (int v = 0; v < 8; ++v) s += cosines[y][v] * tmp[v * 8 + x];
            out[y * 8 + x] = s;
        }
    return 1;
}

static uint8_t clamp_byte(float v) {
    const int i = (int)lrintf(v);
    return (uint8_t)(i < 0 ? 0 : i > 255 ? 255 : i);
}

int psx_bs_decode(const uint8_t* bs, size_t len, int w, int h, uint8_t* rgba) {
    if (!bs || !rgba || len < 8 || w <= 0 || h <= 0 || w % 16 || h % 16) return 0;
    const unsigned magic = (unsigned)bs[2] | (unsigned)bs[3] << 8;
    const int qscale = bs[4] | bs[5] << 8;
    const unsigned version = (unsigned)bs[6] | (unsigned)bs[7] << 8;
    if (magic != 0x3800 || (version != 1 && version != 2) || qscale <= 0 || qscale > 63) return 0;
    float cosines[8][8];   // [x][u] = C(u)/2 * cos((2x+1)u pi/16)
    for (int x = 0; x < 8; ++x)
        for (int u = 0; u < 8; ++u)
            cosines[x][u] = (u == 0 ? 0.70710678f : 1.0f) * 0.5f * cosf((2 * x + 1) * u * 3.14159265f / 16.0f);
    Bits b = {bs + 8, ((len - 8) / 2) * 16, 0};
    // Macroblocks run down each column of the picture, then across.
    for (int mx = 0; mx < w; mx += 16)
        for (int my = 0; my < h; my += 16) {
            float cr[64], cb[64], y[4][64];
            if (!decode_block(&b, qscale, cosines, cr) || !decode_block(&b, qscale, cosines, cb)) return 0;
            for (int i = 0; i < 4; ++i)
                if (!decode_block(&b, qscale, cosines, y[i])) return 0;
            for (int py = 0; py < 16; ++py)
                for (int px = 0; px < 16; ++px) {
                    const float l = y[(py >> 3) * 2 + (px >> 3)][(py & 7) * 8 + (px & 7)] + 128.0f;
                    const int c = (py >> 1) * 8 + (px >> 1);
                    uint8_t* o = rgba + ((size_t)(my + py) * (size_t)w + (size_t)(mx + px)) * 4;
                    o[0] = clamp_byte(l + 1.402f * cr[c]);
                    o[1] = clamp_byte(l - 0.3437f * cb[c] - 0.7143f * cr[c]);
                    o[2] = clamp_byte(l + 1.772f * cb[c]);
                    o[3] = 255;
                }
        }
    return 1;
}
