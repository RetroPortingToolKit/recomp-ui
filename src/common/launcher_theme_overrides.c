#include "launcher_theme_overrides.h"

#include <ctype.h>
#include <stddef.h>
#if defined(_WIN32)
#include <windows.h>
#ifndef SPI_GETCLIENTAREAANIMATION   /* older SDK headers gate it behind Vista */
#define SPI_GETCLIENTAREAANIMATION 0x1042
#endif
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OVERRIDE_SECTION "colors"
#define OVERRIDE_MAX_FILE_BYTES (64 * 1024)
#define OVERRIDE_WARN_PREFIX "recomp-ui: theme_game.ini: "

typedef struct {
    const char* key;
    size_t offset;
} OverrideToken;

// Order defines the bit in LauncherThemeOverrides.set_mask.
static const OverrideToken k_tokens[LAUNCHER_THEME_OVERRIDE_TOKENS] = {
    {"background", offsetof(LauncherTheme, background)},
    {"background2", offsetof(LauncherTheme, background2)},
    {"panel", offsetof(LauncherTheme, panel)},
    {"panel_hovered", offsetof(LauncherTheme, panel_hovered)},
    {"control", offsetof(LauncherTheme, control)},
    {"control_hovered", offsetof(LauncherTheme, control_hovered)},
    {"border", offsetof(LauncherTheme, border)},
    {"accent", offsetof(LauncherTheme, accent)},
    {"accent_dim", offsetof(LauncherTheme, accent_dim)},
    {"accent_text", offsetof(LauncherTheme, accent_text)},
    {"accent2", offsetof(LauncherTheme, accent2)},
    {"text", offsetof(LauncherTheme, text)},
    {"text_muted", offsetof(LauncherTheme, text_muted)},
    {"good", offsetof(LauncherTheme, good)},
    {"warn", offsetof(LauncherTheme, warn)},
    {"focus_ring", offsetof(LauncherTheme, focus_ring)},
};

static LauncherThemeOverrides g_game_overrides;
static int g_game_overrides_loaded;
static LauncherAmbient g_game_ambient = {"motes", 1.0f, 0u, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, -1.0f, 0};
static LauncherSound g_game_sound = {"soft", 0.5f};
static LauncherShell g_game_shell;
static LauncherMap g_game_map;

static void trim(const char** begin, const char** end) {
    while (*begin < *end && isspace((unsigned char)**begin)) ++*begin;
    while (*end > *begin && isspace((unsigned char)(*end)[-1])) --*end;
}

// Drops a trailing comment from a value: ';' anywhere, or '#' after whitespace.
// The value's own leading '#' (the color) is never a comment.
static void strip_inline_comment(const char* begin, const char** end) {
    for (const char* p = begin + 1; p < *end; ++p) {
        if (*p == ';' || (*p == '#' && isspace((unsigned char)p[-1]))) {
            *end = p;
            break;
        }
    }
    trim(&begin, end);
}

static int token_index(const char* key, size_t len) {
    for (int i = 0; i < LAUNCHER_THEME_OVERRIDE_TOKENS; ++i)
        if (strlen(k_tokens[i].key) == len && strncmp(k_tokens[i].key, key, len) == 0) return i;
    return -1;
}

static int hex_byte(const char* s, float* out) {
    if (!isxdigit((unsigned char)s[0]) || !isxdigit((unsigned char)s[1])) return 0;
    const char pair[3] = {s[0], s[1], 0};
    *out = (float)strtoul(pair, NULL, 16) / 255.0f;
    return 1;
}

// "#RRGGBB" or "#RRGGBBAA"; anything else is rejected.
static int parse_color(const char* v, size_t len, LngColor* out) {
    if ((len != 7 && len != 9) || v[0] != '#') return 0;
    LngColor c = lng_rgba(0, 0, 0, 1.0f);
    if (!hex_byte(v + 1, &c.r) || !hex_byte(v + 3, &c.g) || !hex_byte(v + 5, &c.b)) return 0;
    if (len == 9 && !hex_byte(v + 7, &c.a)) return 0;
    *out = c;
    return 1;
}

static int parse_entry(const char* line, const char* end, LauncherThemeOverrides* out) {
    const char* eq = memchr(line, '=', (size_t)(end - line));
    if (!eq) return 0;
    const char *kb = line, *ke = eq, *vb = eq + 1, *ve = end;
    trim(&kb, &ke);
    trim(&vb, &ve);
    strip_inline_comment(vb, &ve);
    const int index = token_index(kb, (size_t)(ke - kb));
    LngColor color;
    if (index < 0 || !parse_color(vb, (size_t)(ve - vb), &color)) {
        fprintf(stderr, OVERRIDE_WARN_PREFIX "skipped \"%.*s\"\n", (int)(end - line), line);
        return 0;
    }
    out->color[index] = color;
    out->set_mask |= 1u << index;
    return 1;
}

int launcher_theme_overrides_parse(const char* text, LauncherThemeOverrides* out) {
    memset(out, 0, sizeof *out);
    int count = 0, in_section = 0;
    for (const char* p = text; p && *p;) {
        const char* nl = strchr(p, '\n');
        const char* end = nl ? nl : p + strlen(p);
        const char *b = p, *e = end;
        trim(&b, &e);
        if (b < e && *b == '[')
            in_section = (size_t)(e - b) == strlen(OVERRIDE_SECTION) + 2 &&
                         strncmp(b + 1, OVERRIDE_SECTION, strlen(OVERRIDE_SECTION)) == 0;
        else if (b < e && *b != ';' && in_section)
            count += parse_entry(b, e, out);
        p = nl ? nl + 1 : end;
    }
    return count;
}

// ---- [ambient]
static int ambient_entry(const char* line, const char* end, LauncherAmbient* out) {
    const char* eq = memchr(line, '=', (size_t)(end - line));
    if (!eq) return 0;
    const char *kb = line, *ke = eq, *vb = eq + 1, *ve = end;
    trim(&kb, &ke);
    trim(&vb, &ve);
    strip_inline_comment(vb, &ve);
    const size_t klen = (size_t)(ke - kb), vlen = (size_t)(ve - vb);
    if (klen == 5 && strncmp(kb, "style", 5) == 0 && vlen > 0 && vlen < sizeof out->style) {
        memcpy(out->style, vb, vlen);
        out->style[vlen] = '\0';
        return 1;
    }
    if (klen == 4 && strncmp(kb, "time", 4) == 0) {
        static const struct { const char* name; float hour; } times[] = {
            {"clock", -1.0f}, {"dawn", 7.0f}, {"day", 13.0f}, {"dusk", 19.0f}, {"night", 23.0f},
        };
        for (size_t i = 0; i < sizeof times / sizeof times[0]; ++i)
            if (vlen == strlen(times[i].name) && strncmp(vb, times[i].name, vlen) == 0) {
                out->hour = times[i].hour;
                return 1;
            }
    }
    if (klen == 6 && strncmp(kb, "motion", 6) == 0) {
        if (vlen == 4 && strncmp(vb, "full", 4) == 0) { out->reduced_motion = 0; return 1; }
        if (vlen == 7 && strncmp(vb, "reduced", 7) == 0) { out->reduced_motion = 1; return 1; }
    }
    if (klen == 7 && strncmp(kb, "density", 7) == 0 && vlen > 0 && vlen < 16) {
        char num[16];
        memcpy(num, vb, vlen);
        num[vlen] = '\0';
        char* stop = NULL;
        const double d = strtod(num, &stop);
        if (stop && *stop == '\0' && d >= 0.0 && d <= 2.0) { out->density = (float)d; return 1; }
    }
    static const struct { const char* key; uint32_t bit; size_t offset; } colors[] = {
        {"mote", LAUNCHER_AMBIENT_MOTE, offsetof(LauncherAmbient, mote)},
        {"glow", LAUNCHER_AMBIENT_GLOW, offsetof(LauncherAmbient, glow)},
        {"beam", LAUNCHER_AMBIENT_BEAM, offsetof(LauncherAmbient, beam)},
    };
    for (size_t i = 0; i < sizeof colors / sizeof colors[0]; ++i) {
        LngColor c;
        if (klen == strlen(colors[i].key) && strncmp(kb, colors[i].key, klen) == 0 &&
            parse_color(vb, vlen, &c)) {
            *(LngColor*)((char*)out + colors[i].offset) = c;
            out->set_mask |= colors[i].bit;
            return 1;
        }
    }
    fprintf(stderr, OVERRIDE_WARN_PREFIX "skipped \"%.*s\"\n", (int)(end - line), line);
    return 0;
}

int launcher_ambient_parse(const char* text, LauncherAmbient* out) {
    memset(out, 0, sizeof *out);
    memcpy(out->style, "motes", 6);
    out->density = 1.0f;
    out->hour = -1.0f;
    int count = 0, in_section = 0;
    for (const char* p = text; p && *p;) {
        const char* nl = strchr(p, '\n');
        const char* end = nl ? nl : p + strlen(p);
        const char *b = p, *e = end;
        trim(&b, &e);
        if (b < e && *b == '[')
            in_section = (size_t)(e - b) == 9 && strncmp(b, "[ambient]", 9) == 0;
        else if (b < e && *b != ';' && in_section)
            count += ambient_entry(b, e, out);
        p = nl ? nl + 1 : end;
    }
    return count;
}

const LauncherAmbient* launcher_theme_game_ambient(void) { return &g_game_ambient; }

int launcher_os_reduced_motion(void) {
#if defined(_WIN32)
    static int cached = 0, calls = 0;
    if (calls++ % 120 == 0) {   // the player can flip it while we run
        BOOL animate = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0))
            cached = animate ? 0 : 1;
    }
    return cached;
#else
    return 0;
#endif
}

int launcher_reduced_motion(void) {
    return g_game_ambient.reduced_motion || launcher_os_reduced_motion();
}

// ---- [sound]
static int sound_entry(const char* line, const char* end, LauncherSound* out) {
    const char* eq = memchr(line, '=', (size_t)(end - line));
    if (!eq) return 0;
    const char *kb = line, *ke = eq, *vb = eq + 1, *ve = end;
    trim(&kb, &ke);
    trim(&vb, &ve);
    strip_inline_comment(vb, &ve);
    const size_t klen = (size_t)(ke - kb), vlen = (size_t)(ve - vb);
    if (klen == 7 && strncmp(kb, "palette", 7) == 0 && vlen > 0 && vlen < sizeof out->palette) {
        memcpy(out->palette, vb, vlen);
        out->palette[vlen] = '\0';
        return 1;
    }
    if (klen == 6 && strncmp(kb, "volume", 6) == 0 && vlen > 0 && vlen < 16) {
        char num[16];
        memcpy(num, vb, vlen);
        num[vlen] = '\0';
        char* stop = NULL;
        const double v = strtod(num, &stop);
        if (stop && *stop == '\0' && v >= 0.0 && v <= 1.0) { out->volume = (float)v; return 1; }
    }
    fprintf(stderr, OVERRIDE_WARN_PREFIX "skipped \"%.*s\"\n", (int)(end - line), line);
    return 0;
}

int launcher_sound_parse(const char* text, LauncherSound* out) {
    memset(out, 0, sizeof *out);
    memcpy(out->palette, "soft", 5);
    out->volume = 0.5f;
    int count = 0, in_section = 0;
    for (const char* p = text; p && *p;) {
        const char* nl = strchr(p, '\n');
        const char* end = nl ? nl : p + strlen(p);
        const char *b = p, *e = end;
        trim(&b, &e);
        if (b < e && *b == '[')
            in_section = (size_t)(e - b) == 7 && strncmp(b, "[sound]", 7) == 0;
        else if (b < e && *b != ';' && in_section)
            count += sound_entry(b, e, out);
        p = nl ? nl + 1 : end;
    }
    return count;
}

const LauncherSound* launcher_theme_game_sound(void) { return &g_game_sound; }

// ---- [shell]
/* A relative path inside assets/: no drive, no leading slash, no "..". */
static int shell_path_ok(const char* v, size_t n) {
    if (n == 0 || v[0] == '/' || v[0] == '\\' || memchr(v, ':', n)) return 0;
    for (size_t i = 0; i + 1 < n; ++i)
        if (v[i] == '.' && v[i + 1] == '.') return 0;
    return 1;
}

static int shell_entry(const char* line, const char* end, LauncherShell* out) {
    const char* eq = memchr(line, '=', (size_t)(end - line));
    if (!eq) return 0;
    const char *kb = line, *ke = eq, *vb = eq + 1, *ve = end;
    trim(&kb, &ke);
    trim(&vb, &ve);
    strip_inline_comment(vb, &ve);
    const size_t klen = (size_t)(ke - kb), vlen = (size_t)(ve - vb);
    struct { const char* key; char* dst; size_t cap; int path; } keys[] = {
        {"style", out->style, sizeof out->style, 0},
        {"scene", out->scene, sizeof out->scene, 1},
        {"logo", out->logo, sizeof out->logo, 1},
        {"icon", out->icon, sizeof out->icon, 1},
        {"display_font", out->display_font, sizeof out->display_font, 1},
        {"kicker_font", out->kicker_font, sizeof out->kicker_font, 1},
        {"brand", out->brand, sizeof out->brand, 0},
        {"kicker", out->kicker, sizeof out->kicker, 0},
        {"headline", out->headline, sizeof out->headline, 0},
        {"best_resolution", out->best_resolution, sizeof out->best_resolution, 0},
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        if (klen != strlen(keys[i].key) || strncmp(kb, keys[i].key, klen) != 0) continue;
        if (vlen == 0 || vlen >= keys[i].cap || (keys[i].path && !shell_path_ok(vb, vlen))) break;
        memcpy(keys[i].dst, vb, vlen);
        keys[i].dst[vlen] = '\0';
        return 1;
    }
    fprintf(stderr, OVERRIDE_WARN_PREFIX "skipped \"%.*s\"\n", (int)(end - line), line);
    return 0;
}

int launcher_shell_parse(const char* text, LauncherShell* out) {
    memset(out, 0, sizeof *out);
    int count = 0, in_section = 0;
    for (const char* p = text; p && *p;) {
        const char* nl = strchr(p, '\n');
        const char* end = nl ? nl : p + strlen(p);
        const char *b = p, *e = end;
        trim(&b, &e);
        if (b < e && *b == '[')
            in_section = (size_t)(e - b) == 7 && strncmp(b, "[shell]", 7) == 0;
        else if (b < e && *b != ';' && in_section)
            count += shell_entry(b, e, out);
        p = nl ? nl + 1 : end;
    }
    return count;
}

const LauncherShell* launcher_theme_game_shell(void) { return &g_game_shell; }

// ---- [map]
static void copy_field(char* dst, size_t cap, const char* b, const char* e) {
    trim(&b, &e);
    size_t n = (size_t)(e - b);
    if (n >= cap) n = cap - 1;
    memcpy(dst, b, n);
    dst[n] = '\0';
}

static int parse_unit(const char* b, const char* e, float* out) {
    char num[32];
    trim(&b, &e);
    const size_t n = (size_t)(e - b);
    if (n == 0 || n >= sizeof num) return 0;
    memcpy(num, b, n);
    num[n] = '\0';
    char* stop = NULL;
    const double v = strtod(num, &stop);
    if (!stop || *stop != '\0' || v < 0.0 || v > 1.0) return 0;
    *out = (float)v;
    return 1;
}

// "Name, x, y, b.b[=Part], ..." -- one stop.
static int map_stop(const char* b, const char* e, LauncherMapStop* s) {
    memset(s, 0, sizeof *s);
    const char* field[2 + 2 + LAUNCHER_MAP_FLAGS + 1];
    const char* fend[2 + 2 + LAUNCHER_MAP_FLAGS + 1];
    int n = 0;
    for (const char* p = b; n < (int)(sizeof field / sizeof field[0]);) {
        const char* c = memchr(p, ',', (size_t)(e - p));
        field[n] = p;
        fend[n] = c ? c : e;
        ++n;
        if (!c) break;
        p = c + 1;
    }
    if (n < 4 || n > 3 + LAUNCHER_MAP_FLAGS) return 0;
    copy_field(s->name, sizeof s->name, field[0], fend[0]);
    if (!s->name[0] || !parse_unit(field[1], fend[1], &s->x) || !parse_unit(field[2], fend[2], &s->y)) return 0;
    for (int i = 3; i < n; ++i) {
        const char *fb = field[i], *fe = fend[i];
        trim(&fb, &fe);
        const char* eq = memchr(fb, '=', (size_t)(fe - fb));
        const char* ve = eq ? eq : fe;
        // "byte.bit": decimal digits, a dot, one digit 0-7.
        const char* q = fb;
        unsigned byte = 0, digits = 0;
        while (q < ve && *q >= '0' && *q <= '9' && digits < 3) byte = byte * 10u + (unsigned)(*q++ - '0'), ++digits;
        const char* r = q;
        while (r < ve && (*r == ' ' || *r == '\t')) ++r;
        if (!digits || byte > 255 || r + 2 > ve || r[0] != '.' || r[1] < '0' || r[1] > '7') return 0;
        const unsigned bit = (unsigned)(r[1] - '0');
        for (r += 2; r < ve; ++r) if (*r != ' ' && *r != '\t') return 0;
        const int k = s->flag_count++;
        s->byte[k] = (unsigned char)byte;
        s->bit[k] = (unsigned char)bit;
        if (eq) copy_field(s->part[k], sizeof s->part[k], eq + 1, fe);
    }
    return 1;
}

// "123" or "0x7B": a whole number up to `max`.
static int parse_uint(const char* b, const char* e, unsigned long max, unsigned long* out) {
    char num[24];
    trim(&b, &e);
    const size_t n = (size_t)(e - b);
    if (n == 0 || n >= sizeof num || *b == '-' || *b == '+') return 0;
    memcpy(num, b, n);
    num[n] = '\0';
    char* stop = NULL;
    const unsigned long v = strtoul(num, &stop, 0);
    if (!stop || *stop != '\0' || v > max) return 0;
    *out = v;
    return 1;
}

// Splits "a, b, c" into at most `cap` fields; returns the count.
static int split_fields(const char* b, const char* e, const char** fb, const char** fe, int cap) {
    int n = 0;
    for (const char* p = b; n < cap;) {
        const char* c = memchr(p, ',', (size_t)(e - p));
        fb[n] = p;
        fe[n] = c ? c : e;
        ++n;
        if (!c) return n;
        p = c + 1;
    }
    return cap + 1;   // too many
}

// "file, offset, WxH[, x0, y0, x1, y1]" from field `at` on.
static int disc_picture(const char** fb, const char** fe, int at, int n, LauncherDiscPicture* out) {
    memset(out, 0, sizeof *out);
    if (n - at != 3 && n - at != 7) return 0;
    copy_field(out->file, sizeof out->file, fb[at], fe[at]);
    unsigned long off = 0, v = 0;
    if (!out->file[0] || !parse_uint(fb[at + 1], fe[at + 1], 0xFFFFFFFFul, &off)) return 0;
    out->offset = (unsigned)off;
    const char *sb = fb[at + 2], *se = fe[at + 2];
    trim(&sb, &se);
    const char* x = sb;
    while (x < se && *x != 'x' && *x != 'X') ++x;
    if (x == se || !parse_uint(sb, x, 4096, &v)) return 0;
    out->w = (int)v;
    if (!parse_uint(x + 1, se, 4096, &v)) return 0;
    out->h = (int)v;
    if (out->w <= 0 || out->h <= 0 || out->w % 16 || out->h % 16) return 0;
    if (n - at == 7) {
        for (int i = 0; i < 4; ++i) {
            if (!parse_uint(fb[at + 3 + i], fe[at + 3 + i], 4096, &v)) return 0;
            out->crop[i] = (int)v;
        }
        if (out->crop[0] >= out->crop[2] || out->crop[1] >= out->crop[3] || out->crop[2] > out->w || out->crop[3] > out->h)
            return 0;
    }
    return 1;
}

// "byte.bit" alone.
static int flag_field(const char* b, const char* e, unsigned char* byte, unsigned char* bit) {
    trim(&b, &e);
    const char* dot = memchr(b, '.', (size_t)(e - b));
    unsigned long v = 0;
    if (!dot || !parse_uint(b, dot, 255, &v)) return 0;
    *byte = (unsigned char)v;
    if (!parse_uint(dot + 1, e, 7, &v) || e - dot != 2) return 0;
    *bit = (unsigned char)v;
    return 1;
}

static int map_entry(const char* line, const char* end, LauncherMap* out) {
    const char* eq = memchr(line, '=', (size_t)(end - line));
    if (!eq) return 0;
    const char *kb = line, *ke = eq, *vb = eq + 1, *ve = end;
    trim(&kb, &ke);
    trim(&vb, &ve);
    strip_inline_comment(vb, &ve);
    const size_t klen = (size_t)(ke - kb), vlen = (size_t)(ve - vb);
    if (klen == 5 && strncmp(kb, "image", 5) == 0 && vlen > 0 && vlen < sizeof out->image && shell_path_ok(vb, vlen)) {
        copy_field(out->image, sizeof out->image, vb, ve);
        return 1;
    }
    if (klen == 4 && strncmp(kb, "save", 4) == 0 && vlen > 0 && vlen <= 20) {
        copy_field(out->save, sizeof out->save, vb, ve);
        return 1;
    }
    if (klen == 4 && strncmp(kb, "unit", 4) == 0 && vlen > 0 && vlen < sizeof out->unit) {
        copy_field(out->unit, sizeof out->unit, vb, ve);
        return 1;
    }
    if (klen == 6 && strncmp(kb, "offset", 6) == 0 && vlen > 0 && vlen < 16) {
        char num[16];
        memcpy(num, vb, vlen);
        num[vlen] = '\0';
        char* stop = NULL;
        const long v = strtol(num, &stop, 0);
        if (stop && *stop == '\0' && v >= 0 && v < 8192) { out->offset = (int)v; return 1; }
    }
    const char *fb[9], *fe[9];
    if (klen == 4 && strncmp(kb, "card", 4) == 0 && out->card_count < LAUNCHER_MAP_CARDS) {
        const int n = split_fields(vb, ve, fb, fe, 8);
        LauncherMapCard* c = &out->cards[out->card_count];
        if (n <= 8 && flag_field(fb[0], fe[0], &c->byte, &c->bit) && disc_picture(fb, fe, 1, n, &c->pic)) {
            ++out->card_count;
            return 1;
        }
    }
    if (klen == 10 && strncmp(kb, "disc_image", 10) == 0) {
        const int n = split_fields(vb, ve, fb, fe, 7);
        if (n <= 7 && disc_picture(fb, fe, 0, n, &out->disc_image)) { out->has_disc_image = 1; return 1; }
    }
    if (klen == 8 && strncmp(kb, "disc_pos", 8) == 0) {
        // Matched to a stop by name, so it may come before or after the stop.
        const int n = split_fields(vb, ve, fb, fe, 3);
        char name[24];
        float x = 0, y = 0;
        if (n == 3 && out->pos_count < LAUNCHER_MAP_STOPS && parse_unit(fb[1], fe[1], &x) && parse_unit(fb[2], fe[2], &y)) {
            copy_field(name, sizeof name, fb[0], fe[0]);
            if (name[0]) {
                memcpy(out->pos_name[out->pos_count], name, sizeof name);
                out->pos_x[out->pos_count] = x;
                out->pos_y[out->pos_count] = y;
                ++out->pos_count;
                return 1;
            }
        }
    }
    if (klen == 4 && strncmp(kb, "stop", 4) == 0 && out->stop_count < LAUNCHER_MAP_STOPS &&
        map_stop(vb, ve, &out->stops[out->stop_count])) {
        ++out->stop_count;
        return 1;
    }
    fprintf(stderr, OVERRIDE_WARN_PREFIX "skipped \"%.*s\"\n", (int)(end - line), line);
    return 0;
}

int launcher_map_parse(const char* text, LauncherMap* out) {
    memset(out, 0, sizeof *out);
    int count = 0, in_section = 0;
    for (const char* p = text; p && *p;) {
        const char* nl = strchr(p, '\n');
        const char* end = nl ? nl : p + strlen(p);
        const char *b = p, *e = end;
        trim(&b, &e);
        if (b < e && *b == '[')
            in_section = (size_t)(e - b) == 5 && strncmp(b, "[map]", 5) == 0;
        else if (b < e && *b != ';' && in_section)
            count += map_entry(b, e, out);
        p = nl ? nl + 1 : end;
    }
    for (int k = 0; k < out->pos_count; ++k)
        for (int i = 0; i < out->stop_count; ++i)
            if (strcmp(out->stops[i].name, out->pos_name[k]) == 0) {
                out->has_disc_pos[i] = 1;
                out->disc_x[i] = out->pos_x[k];
                out->disc_y[i] = out->pos_y[k];
            }
    return count;
}

const LauncherMap* launcher_theme_game_map(void) { return &g_game_map; }

void launcher_theme_overrides_apply(const LauncherThemeOverrides* o, LauncherTheme* t) {
    for (int i = 0; i < LAUNCHER_THEME_OVERRIDE_TOKENS; ++i)
        if (o->set_mask & (1u << i))
            *(LngColor*)((char*)t + k_tokens[i].offset) = o->color[i];
}

static char* read_small_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    char* buf = malloc(OVERRIDE_MAX_FILE_BYTES + 1);
    const size_t n = buf ? fread(buf, 1, OVERRIDE_MAX_FILE_BYTES, f) : 0;
    fclose(f);
    if (buf) buf[n] = '\0';
    return buf;
}

int launcher_theme_load_game_overrides(const char* path) {
    char* text = path ? read_small_file(path) : NULL;
    const int count = launcher_theme_overrides_parse(text, &g_game_overrides);
    launcher_ambient_parse(text, &g_game_ambient);
    launcher_sound_parse(text, &g_game_sound);
    launcher_shell_parse(text, &g_game_shell);
    launcher_map_parse(text, &g_game_map);
    free(text);
    g_game_overrides_loaded = 1;
    return count;
}

const LauncherThemeOverrides* launcher_theme_game_overrides(void) { return &g_game_overrides; }

int launcher_theme_game_overrides_loaded(void) { return g_game_overrides_loaded; }

void launcher_theme_apply_game_overrides(LauncherTheme* t) {
    launcher_theme_overrides_apply(&g_game_overrides, t);
}

LauncherTheme launcher_theme_for_game(const char* theme_name) {
    LauncherTheme t = launcher_theme_by_name(theme_name);
    launcher_theme_apply_game_overrides(&t);
    return t;
}
