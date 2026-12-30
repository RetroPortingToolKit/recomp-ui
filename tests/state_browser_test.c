/* The shared save-state browser (recomp_state_browser.h): configuration,
 * navigation, held-input edges and repeat, request/close, metadata reads and
 * both presentations. */
#include "recomp_state_browser.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SLOTS 12
#define TW 128
#define TH 96

typedef struct {
    int occupied[SLOTS];
    int info_calls, thumb_calls;
    int accept;
    int requests, last_slot, last_op;
    int closes, last_reason;
} Host;

static int slot_info(void *ctx, int slot, RecompStateBrowserSlotInfo *out)
{
    Host *h = (Host *)ctx;
    h->info_calls++;
    out->occupied = h->occupied[slot];
    out->saved_unix = h->occupied[slot] ? 1700000000 : 0;
    if (slot == 1) snprintf(out->detail, sizeof(out->detail), "DISC 2");
    return 1;
}

static int read_thumbnail(void *ctx, int slot, uint32_t *argb, int w, int h)
{
    Host *host = (Host *)ctx;
    int i;
    assert(w == TW && h == TH);
    host->thumb_calls++;
    if (!host->occupied[slot]) return 0;
    for (i = 0; i < w * h; i++) argb[i] = 0x00123456u; /* alpha ignored */
    return 1;
}

static int request(void *ctx, int slot, RecompStateBrowserOp op)
{
    Host *h = (Host *)ctx;
    h->requests++;
    h->last_slot = slot;
    h->last_op = (int)op;
    return h->accept;
}

static void closed(void *ctx, RecompStateBrowserCloseReason reason)
{
    Host *h = (Host *)ctx;
    h->closes++;
    h->last_reason = (int)reason;
}

static const RecompStateBrowserHint kHints[] = {
    {RECOMP_STATE_BROWSER_GLYPH_DPAD, NULL, "SLOT", RECOMP_STATE_BROWSER_ACTION_NONE},
    {RECOMP_STATE_BROWSER_GLYPH_CROSS, NULL, "LOAD", RECOMP_STATE_BROWSER_LOAD},
    {RECOMP_STATE_BROWSER_GLYPH_SQUARE, NULL, "SAVE", RECOMP_STATE_BROWSER_SAVE},
    {RECOMP_STATE_BROWSER_GLYPH_KEY, "B", "BACK", RECOMP_STATE_BROWSER_BACK},
};

static RecompStateBrowserConfig config_for(Host *h)
{
    RecompStateBrowserConfig c;
    memset(&c, 0, sizeof(c));
    c.api_version = RECOMP_STATE_BROWSER_API_VERSION;
    c.slot_count = SLOTS;
    c.thumb_width = TW;
    c.thumb_height = TH;
    c.hints = kHints;
    c.hint_count = sizeof(kHints) / sizeof(kHints[0]);
    c.footer_text = "KEYS: ARROWS SLOT";
    c.callbacks.context = h;
    c.callbacks.slot_info = slot_info;
    c.callbacks.read_thumbnail = read_thumbnail;
    c.callbacks.request = request;
    c.callbacks.closed = closed;
    return c;
}

static void test_config(void)
{
    Host h;
    RecompStateBrowserConfig c;
    memset(&h, 0, sizeof(h));
    c = config_for(&h);
    c.api_version = 0;
    assert(!recomp_state_browser_create(&c));
    c = config_for(&h);
    c.slot_count = 0;
    assert(!recomp_state_browser_create(&c));
    c = config_for(&h);
    c.callbacks.request = NULL;
    assert(!recomp_state_browser_create(&c));
    c = config_for(&h);
    c.callbacks.read_thumbnail = NULL; /* a picture size needs the reader */
    assert(!recomp_state_browser_create(&c));
    c = config_for(&h);
    c.hint_count = RECOMP_STATE_BROWSER_MAX_HINTS + 1;
    assert(!recomp_state_browser_create(&c));
    c = config_for(&h);
    c.thumb_width = c.thumb_height = 0;
    c.callbacks.read_thumbnail = NULL; /* no pictures at all is fine */
    {
        RecompStateBrowser *b = recomp_state_browser_create(&c);
        assert(b);
        recomp_state_browser_destroy(b);
    }
}

static void test_navigation_and_requests(void)
{
    Host h;
    RecompStateBrowserConfig c;
    RecompStateBrowser *b;
    memset(&h, 0, sizeof(h));
    c = config_for(&h);
    b = recomp_state_browser_create(&c);
    assert(b);
    assert(!recomp_state_browser_is_open(b));
    assert(!recomp_state_browser_press(b, RECOMP_STATE_BROWSER_LOAD)); /* closed */
    assert(h.requests == 0);

    recomp_state_browser_open(b);
    assert(recomp_state_browser_is_open(b));
    assert(recomp_state_browser_selected_slot(b) == 0);

    /* A tap is applied by the next poll; wraps backwards. */
    recomp_state_browser_press(b, RECOMP_STATE_BROWSER_PREV);
    assert(recomp_state_browser_selected_slot(b) == 0);
    recomp_state_browser_poll(b, 0, 1000);
    assert(recomp_state_browser_selected_slot(b) == SLOTS - 1);

    /* A held direction: one step, then one per repeat interval. A tap merged
     * with the same held key does not step twice. */
    recomp_state_browser_press(b, RECOMP_STATE_BROWSER_NEXT);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_NEXT, 2000);
    assert(recomp_state_browser_selected_slot(b) == 0);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_NEXT, 2000 + 100);
    assert(recomp_state_browser_selected_slot(b) == 0);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_NEXT,
                              2000 + RECOMP_STATE_BROWSER_REPEAT_MS);
    assert(recomp_state_browser_selected_slot(b) == 1);
    recomp_state_browser_poll(b, 0, 3000);

    assert(recomp_state_browser_select_slot(b, 4));
    assert(!recomp_state_browser_select_slot(b, SLOTS));
    assert(recomp_state_browser_selected_slot(b) == 4);

    /* A refused request keeps it open. */
    h.accept = 0;
    recomp_state_browser_press(b, RECOMP_STATE_BROWSER_LOAD);
    assert(h.requests == 1 && h.last_slot == 4 && h.last_op == RECOMP_STATE_BROWSER_OP_LOAD);
    assert(recomp_state_browser_is_open(b) && h.closes == 0);

    /* Held buttons act on the press edge only. */
    h.accept = 0;
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_SAVE, 4000);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_SAVE, 4100);
    assert(h.requests == 2 && h.last_op == RECOMP_STATE_BROWSER_OP_SAVE);

    /* An accepted request closes it with REQUESTED. */
    h.accept = 1;
    recomp_state_browser_poll(b, 0, 4200);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_SAVE, 4300);
    assert(h.requests == 3);
    assert(!recomp_state_browser_is_open(b));
    assert(h.closes == 1 && h.last_reason == RECOMP_STATE_BROWSER_CLOSED_REQUESTED);
    assert(!recomp_state_browser_image(b, NULL, NULL));

    /* The toggle held at open is ignored until released; then it closes. */
    recomp_state_browser_open(b);
    assert(recomp_state_browser_selected_slot(b) == 4); /* kept */
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_TOGGLE, 5000);
    assert(recomp_state_browser_is_open(b));
    recomp_state_browser_poll(b, 0, 5100);
    recomp_state_browser_poll(b, RECOMP_STATE_BROWSER_HELD_TOGGLE, 5200);
    assert(!recomp_state_browser_is_open(b));
    assert(h.closes == 2 && h.last_reason == RECOMP_STATE_BROWSER_CLOSED_BACK);

    recomp_state_browser_open(b);
    recomp_state_browser_press(b, RECOMP_STATE_BROWSER_BACK);
    assert(h.last_reason == RECOMP_STATE_BROWSER_CLOSED_BACK && h.closes == 3);
    recomp_state_browser_open(b);
    recomp_state_browser_close(b);
    assert(h.last_reason == RECOMP_STATE_BROWSER_CLOSED_HOST && h.closes == 4);
    recomp_state_browser_close(b); /* already closed: no callback */
    assert(h.closes == 4);
    recomp_state_browser_destroy(b);
}

static void test_presentation(void)
{
    Host h;
    RecompStateBrowserConfig c;
    RecompStateBrowser *b;
    const uint32_t *panel;
    static uint32_t frame[200 * 100];
    int w = 0, hgt = 0, info_before, x, y;
    memset(&h, 0, sizeof(h));
    h.occupied[0] = 1;
    c = config_for(&h);
    b = recomp_state_browser_create(&c);
    assert(b);
    recomp_state_browser_open(b);
    panel = recomp_state_browser_image(b, &w, &hgt);
    assert(panel && w == RECOMP_STATE_BROWSER_PANEL_W && hgt == RECOMP_STATE_BROWSER_PANEL_H);
    assert(h.info_calls == SLOTS && h.thumb_calls == SLOTS);
    /* Slot 1's thumbnail is drawn opaque inside its box (row 0: y 58+3). */
    assert(panel[(61 + 10) * w + (28 + 118 + 10)] == 0xFF123456u);
    for (x = 0; x < w * hgt; x++)
        assert((panel[x] >> 24) == 0xFFu);

    /* Moving re-draws without re-reading the slots; invalidate re-reads. */
    info_before = h.info_calls;
    recomp_state_browser_select_slot(b, 2);
    (void)recomp_state_browser_image(b, NULL, NULL);
    assert(h.info_calls == info_before);
    recomp_state_browser_invalidate(b);
    (void)recomp_state_browser_image(b, NULL, NULL);
    assert(h.info_calls == info_before + SLOTS);

    recomp_state_browser_set_unavailable(b, "ONLY THE HOST CAN SAVE OR LOAD");
    assert(recomp_state_browser_unavailable(b));
    recomp_state_browser_set_unavailable(b, NULL);
    assert(!recomp_state_browser_unavailable(b));
    recomp_state_browser_set_status(b, "SAVING...");
    recomp_state_browser_set_open_key_label(b, "F7");
    (void)recomp_state_browser_image(b, NULL, NULL);

    /* 200x100 frame: the 4:3 panel is 133x100, centred; the sides take the
     * panel background. */
    memset(frame, 0, sizeof(frame));
    recomp_state_browser_render_argb8888(b, frame, 200, 100, 200 * 4);
    for (y = 0; y < 100; y++) {
        assert(frame[y * 200 + 0] == 0xFF0F1118u);
        assert(frame[y * 200 + 199] == 0xFF0F1118u);
        for (x = 0; x < 200; x++)
            assert((frame[y * 200 + x] >> 24) == 0xFFu);
    }
    recomp_state_browser_close(b);
    memset(frame, 0, sizeof(frame));
    recomp_state_browser_render_argb8888(b, frame, 200, 100, 200 * 4);
    assert(frame[0] == 0); /* closed: nothing drawn */
    recomp_state_browser_destroy(b);
}

int main(void)
{
    test_config();
    test_navigation_and_requests();
    test_presentation();
    printf("state browser: ok\n");
    return 0;
}
