/* recomp_state_browser.c - the shared full-screen save-state slot browser.
 * See recomp_state_browser.h and docs/STATE_BROWSER.md. Extracted from
 * psxrecomp's runtime/src/psx_savestate_menu.c (panel) and the navigation in
 * its runtime/src/main.cpp; the panel layout and colours are unchanged. */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* localtime_r under strict -std=c99 */
#endif

#include "recomp_state_browser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SSM_W RECOMP_STATE_BROWSER_PANEL_W
#define SSM_H RECOMP_STATE_BROWSER_PANEL_H
#define SSM_ROW_H 108
#define SSM_ROW_GAP 6
#define SSM_ROWS_Y 58
#define SSM_ROWS_X 28
#define SSM_ROWS_W 584
#define SSM_VISIBLE_ROWS 3
#define SSM_THUMB_W 136
#define SSM_THUMB_H 102

#define SSM_BACKGROUND 0xFF0F1118u

/* Public-domain 8x8 ASCII 32..90 subset from font8x8_basic. */
static const uint8_t FONT8[59][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00},
    {0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00}, {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00},
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00},
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00},
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00},
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00},
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00},
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00},
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00},
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00},
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00},
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00},
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06},
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00},
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00},
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00},
    {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00},
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, {0x7F,0x06,0x06,0x3E,0x06,0x06,0x7F,0x00},
    {0x7F,0x06,0x06,0x3E,0x06,0x06,0x06,0x00}, {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00},
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00},
    {0x06,0x06,0x06,0x06,0x06,0x06,0x7F,0x00}, {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00},
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00},
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x06,0x00}, {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00},
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00},
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00},
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00},
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00},
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00},
};

/* Footer hint columns (the PSX layout: SLOT, LOAD, SAVE, BACK, then two more). */
static const int kHintX[RECOMP_STATE_BROWSER_MAX_HINTS] = {32, 132, 230, 328, 426, 524};

typedef struct HintCopy {
    RecompStateBrowserGlyph glyph;
    char key[4];
    char label[16];
    RecompStateBrowserAction action;
} HintCopy;

struct RecompStateBrowser {
    RecompStateBrowserCallbacks cb;
    int slot_count;
    int thumb_w, thumb_h;
    char title[32];
    char footer_text[96];
    HintCopy hints[RECOMP_STATE_BROWSER_MAX_HINTS];
    int hint_count;

    int open;
    int selected;
    int dirty;
    int need_refresh;
    char unavailable[96];
    char status[96];
    char key_label[32];

    /* Navigation (poll/press). */
    int latched_dir;
    int ignore_toggle_release;
    int prev_load, prev_save, prev_cancel, prev_toggle;
    int held_dir;
    uint32_t last_step_ms;

    RecompStateBrowserSlotInfo *info;  /* slot_count */
    int *have_info;                    /* slot_count */
    uint32_t *thumbs;                  /* slot_count * thumb_w * thumb_h */
    int *have_thumb;                   /* slot_count */
    uint32_t *panel;                   /* SSM_W * SSM_H */
};

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    if (!src) src = "";
    snprintf(dst, cap, "%s", src);
}

/* ---- drawing ----------------------------------------------------------- */

static void fill_rect(uint32_t *dst, int x0, int y0, int w, int h, uint32_t col)
{
    int x, y;
    if (x0 < 0) { w += x0; x0 = 0; }
    if (y0 < 0) { h += y0; y0 = 0; }
    if (x0 + w > SSM_W) w = SSM_W - x0;
    if (y0 + h > SSM_H) h = SSM_H - y0;
    if (w <= 0 || h <= 0) return;
    for (y = y0; y < y0 + h; y++)
        for (x = x0; x < x0 + w; x++)
            dst[y * SSM_W + x] = col;
}

static void stroke_rect(uint32_t *dst, int x, int y, int w, int h, uint32_t col)
{
    fill_rect(dst, x, y, w, 1, col);
    fill_rect(dst, x, y + h - 1, w, 1, col);
    fill_rect(dst, x, y, 1, h, col);
    fill_rect(dst, x + w - 1, y, 1, h, col);
}

static void fill_disc(uint32_t *dst, int cx, int cy, int r, uint32_t col)
{
    int x, y;
    const int rr = r * r;
    for (y = -r; y <= r; y++) {
        for (x = -r; x <= r; x++) {
            if (x * x + y * y > rr) continue;
            fill_rect(dst, cx + x, cy + y, 1, 1, col);
        }
    }
}

static void draw_line(uint32_t *dst, int x0, int y0, int x1, int y1,
                      int thickness, uint32_t col)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int inset = thickness / 2;

    for (;;) {
        fill_rect(dst, x0 - inset, y0 - inset, thickness, thickness, col);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int e2 = err * 2;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
}

static void draw_char(uint32_t *dst, int x0, int y0, char c,
                      uint32_t col, int scale)
{
    int x, y, sx, sy;
    const uint8_t *g;
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c < 32 || c > 90) c = '?';
    g = FONT8[(int)c - 32];
    for (y = 0; y < 8; y++) {
        uint8_t row = g[y];
        for (x = 0; x < 8; x++) {
            if ((row & (1u << x)) == 0) continue;
            for (sy = 0; sy < scale; sy++)
                for (sx = 0; sx < scale; sx++) {
                    int dx = x0 + x * scale + sx;
                    int dy = y0 + y * scale + sy;
                    if ((unsigned)dx < SSM_W && (unsigned)dy < SSM_H)
                        dst[dy * SSM_W + dx] = col;
                }
        }
    }
}

static void draw_text(uint32_t *dst, int x, int y, const char *s,
                      uint32_t col, int scale)
{
    if (!s) return;
    while (*s) {
        draw_char(dst, x, y, *s++, col, scale);
        x += 8 * scale;
    }
}

static void draw_glyph(uint32_t *dst, int x, int y, const HintCopy *hint)
{
    switch (hint->glyph) {
    case RECOMP_STATE_BROWSER_GLYPH_CROSS:
        draw_line(dst, x + 4, y + 4, x + 14, y + 14, 2, 0xFF5FA8FFu);
        draw_line(dst, x + 14, y + 4, x + 4, y + 14, 2, 0xFF5FA8FFu);
        break;
    case RECOMP_STATE_BROWSER_GLYPH_SQUARE:
        stroke_rect(dst, x + 3, y + 3, 13, 13, 0xFFFF7EB6u);
        stroke_rect(dst, x + 4, y + 4, 11, 11, 0xFFFF7EB6u);
        break;
    case RECOMP_STATE_BROWSER_GLYPH_CIRCLE:
        fill_disc(dst, x + 9, y + 9, 8, 0xFFFF6B6Bu);
        fill_disc(dst, x + 9, y + 9, 5, 0xFF171B25u);
        break;
    case RECOMP_STATE_BROWSER_GLYPH_KEY: {
        const int len = (int)strlen(hint->key);
        stroke_rect(dst, x + 1, y + 1, 18, 18, 0xFFD7DCE6u);
        draw_text(dst, x + 10 - 4 * len, y + 6, hint->key, 0xFFD7DCE6u, 1);
        break;
    }
    case RECOMP_STATE_BROWSER_GLYPH_DPAD:
    default:
        fill_rect(dst, x + 7, y + 2, 5, 15, 0xFFD7DCE6u);
        fill_rect(dst, x + 2, y + 7, 15, 5, 0xFFD7DCE6u);
        break;
    }
}

static void blit_thumb(const RecompStateBrowser *b, uint32_t *dst, int x0, int y0,
                       int w, int h, const uint32_t *src)
{
    int x, y;
    for (y = 0; y < h; y++) {
        int sy = y * b->thumb_h / h;
        for (x = 0; x < w; x++) {
            int sx = x * b->thumb_w / w;
            dst[(y0 + y) * SSM_W + (x0 + x)] =
                src[sy * b->thumb_w + sx] | 0xFF000000u;
        }
    }
}

static void format_slot_status(const RecompStateBrowserSlotInfo *info, int have,
                               char *out, size_t cap)
{
    time_t mt;
    struct tm tmv;
    if (!have || !info->occupied) {
        snprintf(out, cap, "NEW SLOT");
        return;
    }
    if (info->saved_unix <= 0) {
        snprintf(out, cap, "SAVED");
        return;
    }
    mt = (time_t)info->saved_unix;
#ifdef _WIN32
    if (localtime_s(&tmv, &mt) != 0) {
#else
    if (!localtime_r(&mt, &tmv)) {
#endif
        snprintf(out, cap, "SAVED");
        return;
    }
    strftime(out, cap, "%Y-%m-%d %H:%M", &tmv);
}

static void refresh_slots(RecompStateBrowser *b)
{
    int i;
    for (i = 0; i < b->slot_count; i++) {
        memset(&b->info[i], 0, sizeof(b->info[i]));
        b->have_info[i] = b->cb.slot_info(b->cb.context, i, &b->info[i]) ? 1 : 0;
        b->info[i].label[sizeof(b->info[i].label) - 1] = '\0';
        b->info[i].detail[sizeof(b->info[i].detail) - 1] = '\0';
        b->have_thumb[i] = 0;
        if (b->cb.read_thumbnail && b->thumbs) {
            uint32_t *px = b->thumbs + (size_t)i * (size_t)b->thumb_w * (size_t)b->thumb_h;
            b->have_thumb[i] =
                b->cb.read_thumbnail(b->cb.context, i, px, b->thumb_w, b->thumb_h) ? 1 : 0;
        }
    }
    b->need_refresh = 0;
}

static void rasterize_panel(RecompStateBrowser *b)
{
    int i, first, visible_rows;
    char buf[96];
    uint32_t *panel = b->panel;
    const int unavailable = b->unavailable[0] != '\0';

    if (b->need_refresh)
        refresh_slots(b);

    for (i = 0; i < SSM_W * SSM_H; i++)
        panel[i] = SSM_BACKGROUND;

    fill_rect(panel, 0, 0, SSM_W, 46, 0xFF171B25u);
    draw_text(panel, 24, 14, b->title, 0xFFFFD24Du, 2);
    snprintf(buf, sizeof(buf), "%s MENU",
             b->key_label[0] ? b->key_label : RECOMP_STATE_BROWSER_DEFAULT_KEY);
    draw_text(panel, 432, 18, buf, 0xFFB8BDC8u, 1);

    visible_rows = b->slot_count < SSM_VISIBLE_ROWS ? b->slot_count : SSM_VISIBLE_ROWS;
    first = b->selected - 1;
    if (first > b->slot_count - visible_rows)
        first = b->slot_count - visible_rows;
    if (first < 0) first = 0;
    snprintf(buf, sizeof(buf), "%02d-%02d / %02d",
             first + 1, first + visible_rows, b->slot_count);
    draw_text(panel, 24, 42, buf, 0xFF7F8796u, 1);

    for (i = first; i < first + visible_rows; i++) {
        const RecompStateBrowserSlotInfo *info = &b->info[i];
        int visible = i - first;
        int y = SSM_ROWS_Y + visible * (SSM_ROW_H + SSM_ROW_GAP);
        int sel = (i == b->selected);
        uint32_t bg = sel ? 0xFF2B2830u : 0xFF191D27u;
        uint32_t fg = sel ? 0xFFFFD24Du : 0xFFE2E5EBu;
        uint32_t sub = sel ? 0xFFFFFFFFu : 0xFFB2B8C2u;
        fill_rect(panel, SSM_ROWS_X, y, SSM_ROWS_W, SSM_ROW_H, bg);
        stroke_rect(panel, SSM_ROWS_X, y, SSM_ROWS_W, SSM_ROW_H,
                    sel ? 0xFFFFD24Du : 0xFF303746u);
        if (b->have_info[i] && info->label[0])
            snprintf(buf, sizeof(buf), "%s", info->label);
        else
            snprintf(buf, sizeof(buf), "SLOT %02d", i + 1);
        draw_text(panel, SSM_ROWS_X + 18, y + 18, buf, fg, 1);
        if (b->have_thumb[i]) {
            blit_thumb(b, panel, SSM_ROWS_X + 118, y + 3, SSM_THUMB_W, SSM_THUMB_H,
                       b->thumbs + (size_t)i * (size_t)b->thumb_w * (size_t)b->thumb_h);
        } else {
            const int occupied = b->have_info[i] && info->occupied;
            fill_rect(panel, SSM_ROWS_X + 118, y + 3,
                      SSM_THUMB_W, SSM_THUMB_H, 0xFF242A35u);
            stroke_rect(panel, SSM_ROWS_X + 118, y + 3,
                        SSM_THUMB_W, SSM_THUMB_H, 0xFF3A4352u);
            /* An empty slot reads NEW; a state without a picture says so. */
            draw_text(panel, SSM_ROWS_X + (occupied ? 154 : 169), y + 46,
                      occupied ? "NO IMAGE" : "NEW", 0xFF707887u, 1);
        }
        format_slot_status(info, b->have_info[i], buf, sizeof(buf));
        draw_text(panel, SSM_ROWS_X + 278, y + 42, buf, sub, 1);
        if (b->have_info[i] && info->detail[0])
            draw_text(panel, SSM_ROWS_X + 278, y + 62, info->detail, sub, 1);
        if (sel)
            draw_text(panel, SSM_ROWS_X + SSM_ROWS_W - 88, y + 82,
                      "SELECT", 0xFFFFD24Du, 1);
    }

    fill_rect(panel, 0, 410, SSM_W, 70, 0xFF171B25u);
    for (i = 0; i < b->hint_count; i++) {
        const HintCopy *hint = &b->hints[i];
        const int greyed = unavailable &&
            (hint->action == RECOMP_STATE_BROWSER_LOAD ||
             hint->action == RECOMP_STATE_BROWSER_SAVE);
        draw_glyph(panel, kHintX[i], 424, hint);
        draw_text(panel, kHintX[i] + 24, 428, hint->label,
                  greyed ? 0xFF707887u : 0xFFE2E5EBu, 1);
    }
    if (unavailable)
        draw_text(panel, 32, 454, b->unavailable, 0xFFFFD24Du, 1);
    else if (b->status[0])
        draw_text(panel, 32, 454, b->status, 0xFFE2E5EBu, 1);
    else if (b->footer_text[0])
        draw_text(panel, 32, 454, b->footer_text, 0xFFB8BDC8u, 1);
    b->dirty = 0;
}

/* ---- model ------------------------------------------------------------- */

RecompStateBrowser *recomp_state_browser_create(const RecompStateBrowserConfig *config)
{
    RecompStateBrowser *b;
    size_t i;
    if (!config || config->api_version != RECOMP_STATE_BROWSER_API_VERSION)
        return NULL;
    if (config->slot_count < 1 || config->slot_count > RECOMP_STATE_BROWSER_MAX_SLOTS)
        return NULL;
    if (!config->callbacks.slot_info || !config->callbacks.request)
        return NULL;
    if (config->thumb_width < 0 || config->thumb_height < 0 ||
        config->thumb_width > 1024 || config->thumb_height > 1024)
        return NULL;
    if ((config->thumb_width > 0) != (config->thumb_height > 0))
        return NULL;
    if (config->thumb_width > 0 && !config->callbacks.read_thumbnail)
        return NULL;
    if (config->hint_count > RECOMP_STATE_BROWSER_MAX_HINTS ||
        (config->hint_count && !config->hints))
        return NULL;

    b = (RecompStateBrowser *)calloc(1, sizeof(*b));
    if (!b) return NULL;
    b->cb = config->callbacks;
    b->slot_count = config->slot_count;
    if (config->callbacks.read_thumbnail && config->thumb_width > 0) {
        b->thumb_w = config->thumb_width;
        b->thumb_h = config->thumb_height;
    } else {
        b->cb.read_thumbnail = NULL;
    }
    copy_text(b->title, sizeof(b->title), config->title ? config->title : "SAVE STATES");
    copy_text(b->footer_text, sizeof(b->footer_text), config->footer_text);
    for (i = 0; i < config->hint_count; i++) {
        HintCopy *h = &b->hints[i];
        h->glyph = config->hints[i].glyph;
        copy_text(h->key, sizeof(h->key), config->hints[i].key);
        copy_text(h->label, sizeof(h->label), config->hints[i].label);
        h->action = config->hints[i].action;
    }
    b->hint_count = (int)config->hint_count;

    b->info = (RecompStateBrowserSlotInfo *)calloc((size_t)b->slot_count, sizeof(*b->info));
    b->have_info = (int *)calloc((size_t)b->slot_count, sizeof(int));
    b->have_thumb = (int *)calloc((size_t)b->slot_count, sizeof(int));
    b->panel = (uint32_t *)malloc(sizeof(uint32_t) * SSM_W * SSM_H);
    if (b->thumb_w > 0)
        b->thumbs = (uint32_t *)calloc((size_t)b->slot_count * (size_t)b->thumb_w *
                                       (size_t)b->thumb_h, sizeof(uint32_t));
    if (!b->info || !b->have_info || !b->have_thumb || !b->panel ||
        (b->thumb_w > 0 && !b->thumbs)) {
        recomp_state_browser_destroy(b);
        return NULL;
    }
    b->dirty = 1;
    b->need_refresh = 1;
    return b;
}

void recomp_state_browser_destroy(RecompStateBrowser *b)
{
    if (!b) return;
    free(b->info);
    free(b->have_info);
    free(b->have_thumb);
    free(b->thumbs);
    free(b->panel);
    free(b);
}

static void close_with(RecompStateBrowser *b, RecompStateBrowserCloseReason reason)
{
    if (!b->open) return;
    b->open = 0;
    b->latched_dir = 0;
    b->dirty = 1;
    if (b->cb.closed)
        b->cb.closed(b->cb.context, reason);
}

void recomp_state_browser_open(RecompStateBrowser *b)
{
    if (!b || b->open) return;
    b->open = 1;
    b->ignore_toggle_release = 1;
    b->need_refresh = 1;
    b->dirty = 1;
}

void recomp_state_browser_close(RecompStateBrowser *b)
{
    if (b) close_with(b, RECOMP_STATE_BROWSER_CLOSED_HOST);
}

int recomp_state_browser_is_open(const RecompStateBrowser *b)
{
    return b && b->open;
}

int recomp_state_browser_selected_slot(const RecompStateBrowser *b)
{
    return b ? b->selected : 0;
}

static void move_selection(RecompStateBrowser *b, int delta)
{
    b->selected += delta;
    while (b->selected < 0)
        b->selected += b->slot_count;
    while (b->selected >= b->slot_count)
        b->selected -= b->slot_count;
    b->dirty = 1;
}

static int submit(RecompStateBrowser *b, RecompStateBrowserOp op)
{
    if (!b->open) return 0;
    if (!b->cb.request(b->cb.context, b->selected, op))
        return 0;
    close_with(b, RECOMP_STATE_BROWSER_CLOSED_REQUESTED);
    return 1;
}

int recomp_state_browser_press(RecompStateBrowser *b, RecompStateBrowserAction action)
{
    if (!b || !b->open) return 0;
    switch (action) {
    case RECOMP_STATE_BROWSER_PREV: b->latched_dir = -1; return 1;
    case RECOMP_STATE_BROWSER_NEXT: b->latched_dir = +1; return 1;
    case RECOMP_STATE_BROWSER_LOAD: submit(b, RECOMP_STATE_BROWSER_OP_LOAD); return 1;
    case RECOMP_STATE_BROWSER_SAVE: submit(b, RECOMP_STATE_BROWSER_OP_SAVE); return 1;
    case RECOMP_STATE_BROWSER_BACK: close_with(b, RECOMP_STATE_BROWSER_CLOSED_BACK); return 1;
    default: return 0;
    }
}

int recomp_state_browser_select_slot(RecompStateBrowser *b, int slot)
{
    if (!b || !b->open || slot < 0 || slot >= b->slot_count) return 0;
    if (b->selected != slot) {
        b->selected = slot;
        b->dirty = 1;
    }
    return 1;
}

void recomp_state_browser_poll(RecompStateBrowser *b, unsigned held, uint32_t now_ms)
{
    int prev, next, load, save, cancel, toggle, dir;
    if (!b || !b->open) return;

    /* Merge latched taps with held directions before stepping, so a tap and
     * the same key held do not step twice. */
    prev = b->latched_dir < 0 || (held & RECOMP_STATE_BROWSER_HELD_PREV);
    next = b->latched_dir > 0 || (held & RECOMP_STATE_BROWSER_HELD_NEXT);
    b->latched_dir = 0;
    load = (held & RECOMP_STATE_BROWSER_HELD_LOAD) != 0;
    save = (held & RECOMP_STATE_BROWSER_HELD_SAVE) != 0;
    cancel = (held & RECOMP_STATE_BROWSER_HELD_BACK) != 0;

    /* The binding that opened the browser may still be down: wait for its
     * release before a press of it means close. */
    toggle = (held & RECOMP_STATE_BROWSER_HELD_TOGGLE) != 0;
    if (b->ignore_toggle_release) {
        if (!toggle)
            b->ignore_toggle_release = 0;
    } else if (toggle && !b->prev_toggle) {
        cancel = 1;
    }
    b->prev_toggle = toggle;

    if (load && !b->prev_load)
        submit(b, RECOMP_STATE_BROWSER_OP_LOAD);
    if (save && !b->prev_save)
        submit(b, RECOMP_STATE_BROWSER_OP_SAVE);
    if (cancel && !b->prev_cancel)
        close_with(b, RECOMP_STATE_BROWSER_CLOSED_BACK);
    b->prev_load = load;
    b->prev_save = save;
    b->prev_cancel = cancel;

    if (!b->open)
        return;

    dir = next ? +1 : prev ? -1 : 0;
    if (!dir) {
        b->held_dir = 0;
        return;
    }
    if (dir != b->held_dir ||
        (int32_t)(now_ms - b->last_step_ms) >= RECOMP_STATE_BROWSER_REPEAT_MS) {
        move_selection(b, dir);
        b->held_dir = dir;
        b->last_step_ms = now_ms;
    }
}

void recomp_state_browser_set_unavailable(RecompStateBrowser *b, const char *reason)
{
    const char *text = reason ? reason : "";
    if (!b || !strcmp(b->unavailable, text)) return;
    copy_text(b->unavailable, sizeof(b->unavailable), text);
    b->dirty = 1;
}

const char *recomp_state_browser_unavailable(const RecompStateBrowser *b)
{
    return b && b->unavailable[0] ? b->unavailable : NULL;
}

void recomp_state_browser_set_status(RecompStateBrowser *b, const char *text)
{
    if (!text) text = "";
    if (!b || !strcmp(b->status, text)) return;
    copy_text(b->status, sizeof(b->status), text);
    b->dirty = 1;
}

void recomp_state_browser_set_open_key_label(RecompStateBrowser *b, const char *label)
{
    if (!label) label = "";
    if (!b || !strcmp(b->key_label, label)) return;
    copy_text(b->key_label, sizeof(b->key_label), label);
    b->dirty = 1;
}

void recomp_state_browser_invalidate(RecompStateBrowser *b)
{
    if (!b) return;
    b->need_refresh = 1;
    b->dirty = 1;
}

const uint32_t *recomp_state_browser_image(RecompStateBrowser *b, int *width, int *height)
{
    if (!b || !b->open) {
        if (width) *width = 0;
        if (height) *height = 0;
        return NULL;
    }
    if (b->dirty)
        rasterize_panel(b);
    if (width) *width = SSM_W;
    if (height) *height = SSM_H;
    return b->panel;
}

void recomp_state_browser_render_argb8888(RecompStateBrowser *b, void *pixels,
                                          int width, int height, int pitch_bytes)
{
    const uint32_t *panel;
    int dw, dh, ox, oy, x, y;
    if (!pixels || width <= 0 || height <= 0 || pitch_bytes < width * 4)
        return;
    panel = recomp_state_browser_image(b, NULL, NULL);
    if (!panel)
        return;
    dw = width;
    dh = (int)((long long)width * SSM_H / SSM_W);
    if (dh > height) {
        dh = height;
        dw = (int)((long long)height * SSM_W / SSM_H);
    }
    if (dw <= 0 || dh <= 0)
        return;
    ox = (width - dw) / 2;
    oy = (height - dh) / 2;
    for (y = 0; y < height; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)pixels + (size_t)y * (size_t)pitch_bytes);
        const int inside_y = y >= oy && y < oy + dh;
        const uint32_t *src_row =
            inside_y ? panel + (size_t)((long long)(y - oy) * SSM_H / dh) * SSM_W : NULL;
        for (x = 0; x < width; x++) {
            if (src_row && x >= ox && x < ox + dw)
                row[x] = src_row[(long long)(x - ox) * SSM_W / dw];
            else
                row[x] = SSM_BACKGROUND;
        }
    }
}
