#include "recomp_runtime_ui.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct TestState {
    int enabled;
    int level;
    int action_count;
    int launcher_count;
    int quit_count;
    int save_count;
    int visible;
    int dim;
    int opacity;
    int pause;
    int slot;
} TestState;

static int get_value(void *context, const RecompRuntimeUiItem *item, int *out) {
    TestState *state = (TestState *)context;
    if (!strcmp(item->key, "enabled")) *out = state->enabled;
    else if (!strcmp(item->key, "level")) *out = state->level;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_VIEW_MODE)) *out = state->level;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_DIM)) *out = state->dim;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY)) *out = state->opacity;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU)) *out = state->pause;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_STATE_SLOT)) *out = state->slot;
    else return 0;
    return 1;
}

static int set_value(void *context, const RecompRuntimeUiItem *item, int value) {
    TestState *state = (TestState *)context;
    if (!strcmp(item->key, "enabled")) state->enabled = value;
    else if (!strcmp(item->key, "level")) state->level = value;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_VIEW_MODE)) state->level = value;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_DIM)) state->dim = value;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_MENU_OPACITY)) state->opacity = value;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_PAUSE_IN_MENU)) state->pause = value;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_STATE_SLOT)) state->slot = value;
    else return 0;
    return 1;
}

static void press(RecompRuntimeUi *ui, RecompRuntimeUiInput input) {
    assert(recomp_runtime_ui_handle_input(ui, input, 1, 0));
}

static int run_action(void *context, const RecompRuntimeUiItem *item) {
    TestState *state = (TestState *)context;
    if (!strcmp(item->key, "reset") || !strcmp(item->key, RECOMP_RUNTIME_UI_KEY_RESET))
        ++state->action_count;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_RETURN_TO_LAUNCHER))
        ++state->launcher_count;
    else if (!strcmp(item->key, RECOMP_RUNTIME_UI_KEY_QUIT)) ++state->quit_count;
    else return 0;
    return 1;
}

/* Nested pages: one int per row key, indexed by the key's first letter. */
static int nested_values[26];
static int nested_get(void *context, const RecompRuntimeUiItem *item, int *out) {
    (void)context;
    *out = nested_values[item->key[0] - 'a'];
    return 1;
}
static int nested_set(void *context, const RecompRuntimeUiItem *item, int value) {
    (void)context;
    nested_values[item->key[0] - 'a'] = value;
    return 1;
}

static void save(void *context) { ++((TestState *)context)->save_count; }
static void visible(void *context, int open) {
    ((TestState *)context)->visible = open;
}

typedef struct PointerState { TestState values; RecompRuntimeUi *ui; } PointerState;
static int pointer_action(void *context,const RecompRuntimeUiItem *item) {
    PointerState *state=context;
    if(!strcmp(item->key,RECOMP_RUNTIME_UI_KEY_RESUME)) {
        recomp_runtime_ui_close(state->ui);return 1;
    }
    return run_action(&state->values,item);
}
static void tap(RecompRuntimeUi *ui,int w,int h,int x,int y) {
    assert(recomp_runtime_ui_handle_pointer(ui,w,h,x,y,1));
    assert(recomp_runtime_ui_handle_pointer(ui,w,h,x,y,0));
}
static void test_software_pointer(int w,int h) {
    static const RecompRuntimeUiItem items[]={
        {"enabled","Video","Enabled","",RECOMP_RUNTIME_UI_BOOL,0,1,1,NULL,0,NULL},
        {"level","Video","Level","",RECOMP_RUNTIME_UI_INT,0,10,2,NULL,0,NULL},
        {"reset","System","Reset","",RECOMP_RUNTIME_UI_ACTION,0,0,0,NULL,0,NULL},
        {RECOMP_RUNTIME_UI_KEY_RESUME,"System","Resume","",RECOMP_RUNTIME_UI_ACTION,0,0,0,NULL,0,NULL}
    };
    PointerState state={0};RecompRuntimeUiConfig config={0};
    config.title="Touch menu";config.items=items;config.item_count=4;
    config.presentation_flags=RECOMP_RUNTIME_UI_PRESENTATION_TOUCH_FRIENDLY;
    config.callbacks=(RecompRuntimeUiCallbacks){.context=&state,.get_value=get_value,.set_value=set_value,
        .run_action=pointer_action,.save=save,.visibility_changed=visible};
    state.ui=recomp_runtime_ui_create(&config);assert(state.ui);
    RecompRuntimeUi *ui=state.ui;recomp_runtime_ui_open(ui);
    /* Same visible controls at native scale, doubled scale and a wide canvas. */
    int s=h/224,x=(w-244*s)/2;
    uint32_t *pixels=calloc((size_t)w*h,sizeof(*pixels));assert(pixels);
    recomp_runtime_ui_render_argb8888(ui,pixels,w,h,w*4);free(pixels);
    tap(ui,w,h,x+20*s,45*s); /* Video section. */
    assert(!state.values.enabled);
    assert(recomp_runtime_ui_handle_pointer(ui,w,h,x+20*s,45*s,1));
    assert(!state.values.enabled); /* Down never performs an action. */
    assert(recomp_runtime_ui_handle_pointer(ui,w,h,x+20*s,45*s,0));
    assert(state.values.enabled && state.values.save_count==1);
    recomp_runtime_ui_handle_pointer(ui,w,h,x+20*s,45*s,0); /* duplicate release */
    assert(state.values.enabled && state.values.save_count==1);
    tap(ui,w,h,x+225*s,74*s);assert(state.values.level==2 && state.values.save_count==2);
    tap(ui,w,h,x+189*s,74*s);assert(state.values.level==0 && state.values.save_count==3);
    recomp_runtime_ui_handle_pointer(ui,w,h,x+225*s,74*s,1);
    recomp_runtime_ui_handle_pointer(ui,w,h,0,0,0);assert(state.values.level==0); /* drag out */
    recomp_runtime_ui_handle_pointer(ui,w,h,x+225*s,74*s,1);
    recomp_runtime_ui_handle_pointer(ui,w,h,0,0,-1);
    recomp_runtime_ui_handle_pointer(ui,w,h,x+225*s,74*s,0);assert(state.values.level==0);
    tap(ui,w,h,x+35*s,198*s);assert(recomp_runtime_ui_is_open(ui)); /* Back to sections. */
    tap(ui,w,h,x+20*s,74*s);tap(ui,w,h,x+20*s,45*s);
    assert(state.values.action_count==1); /* real host action */
    tap(ui,w,h,x+20*s,74*s);assert(!recomp_runtime_ui_is_open(ui) && !state.values.visible); /* Resume action */
    recomp_runtime_ui_open(ui);tap(ui,w,h,x+20*s,45*s);
    tap(ui,w,h,x+209*s,198*s);assert(!recomp_runtime_ui_is_open(ui)); /* Close inside a section. */
    recomp_runtime_ui_open(ui);recomp_runtime_ui_handle_pointer(ui,w,h,x+20*s,45*s,1);
    press(ui,RECOMP_RUNTIME_UI_INPUT_BACK);assert(!recomp_runtime_ui_is_open(ui));
    recomp_runtime_ui_open(ui);recomp_runtime_ui_handle_pointer(ui,w,h,x+20*s,45*s,0);
    RecompRuntimeUiRowView view;assert(recomp_runtime_ui_view_row(ui,0,&view) && !view.item && !strcmp(view.label,"Video")); /* old press cannot activate after reopen. */
    tap(ui,w,h,x+35*s,198*s);assert(!recomp_runtime_ui_is_open(ui));
    recomp_runtime_ui_destroy(ui);
}

/* A host whose Esc resumes play on its Home page says so on Home's folders. */
static int hint_calls;
static const RecompRuntimeUiItem *hint_item;
static char hint_path[160];
static const char *home_footer_hint(void *context, const RecompRuntimeUiItem *item,
                                    const char *path) {
    (void)context; ++hint_calls; hint_item = item;
    snprintf(hint_path, sizeof hint_path, "%s", path);
    return !item && !strncmp(path, "Home/", 5) ? "RETURN OPEN  ESC PLAY" : NULL;
}

/* TEXT rows must reach both native renderers, including disabled readouts. */
static const char *display_text = "1x (target 4x)";
static int text_reads;
static int read_display_text(void *context, const RecompRuntimeUiItem *item,
                             char *out, size_t size) {
    (void)context; (void)item; ++text_reads;
    snprintf(out, size, "%s", display_text);
    return 1;
}
static int readonly_display_text(void *context, const RecompRuntimeUiItem *item) {
    (void)context; (void)item; return 0;
}

/* The software footer wraps long help onto the status row and marks text it
 * still cannot fit with "...". At 256x224 the footer holds 38 glyphs a line:
 * help on y 193-199, the status row on y 206-212, x 14-241. */
#define FOOTER_W 256
#define FOOTER_H 224
static uint32_t footer_frames[2][FOOTER_W * FOOTER_H];

static void render_footer(const char *description, const char *status,
                          uint32_t *frame) {
    const RecompRuntimeUiItem row = { "row", "Footer", "Row", description,
        RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL };
    RecompRuntimeUiConfig config = {0};
    config.items = &row; config.item_count = 1;
    RecompRuntimeUi *ui = recomp_runtime_ui_create(&config);
    assert(ui && recomp_runtime_ui_open_section(ui, "Footer"));
    if (status) recomp_runtime_ui_set_status(ui, status);
    memset(frame, 0, sizeof(footer_frames[0]));
    recomp_runtime_ui_render_argb8888(ui, frame, FOOTER_W, FOOTER_H, FOOTER_W * 4);
    recomp_runtime_ui_destroy(ui);
}

/* Footer line `la` of frame a against line `lb` of frame b. */
static int footer_line_equal(const uint32_t *a, int la, const uint32_t *b, int lb) {
    for (int y = 0; y < 7; ++y)
        for (int x = 14; x < 242; ++x)
            if (a[(193 + 13 * la + y) * FOOTER_W + x] !=
                b[(193 + 13 * lb + y) * FOOTER_W + x]) return 0;
    return 1;
}

static void test_software_footer_wrap(void) {
    uint32_t *got = footer_frames[0], *want = footer_frames[1];
    /* The built-in hint (47 glyphs) splits between words, not at 38. */
    render_footer(NULL, NULL, got);
    render_footer("UP/DOWN SELECT  LEFT/RIGHT CHANGE", NULL, want);
    assert(footer_line_equal(got, 0, want, 0));
    render_footer("ENTER ACCEPT", NULL, want);
    assert(footer_line_equal(got, 1, want, 0));

    /* A description too long for two lines ends with "..." at a space. */
    char x[31], y[31], z[31], text[96], line2[40];
    memset(x, 'X', 30); memset(y, 'Y', 30); memset(z, 'Z', 30);
    x[30] = y[30] = z[30] = '\0';
    snprintf(text, sizeof text, "%s %s %s", x, y, z);
    snprintf(line2, sizeof line2, "%s...", y);
    render_footer(text, NULL, got);
    render_footer(x, NULL, want);
    assert(footer_line_equal(got, 0, want, 0));
    render_footer(line2, NULL, want);
    assert(footer_line_equal(got, 1, want, 0));

    /* While a status is up it keeps its row; the help gets one line. */
    render_footer(NULL, "Saved", got);
    render_footer("UP/DOWN SELECT  LEFT/RIGHT CHANGE...", NULL, want);
    assert(footer_line_equal(got, 0, want, 0));
    render_footer("OK", "Saved", want);
    assert(footer_line_equal(got, 1, want, 1));
}

int main(void) {
    test_software_footer_wrap();
    test_software_pointer(320,224);test_software_pointer(640,448);test_software_pointer(720,224);
    static const RecompRuntimeUiItem items[] = {
        { "enabled", "Video", "Enabled", "Toggle the feature.",
          RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
        { "level", "Video", "Level", "Adjust the level.",
          RECOMP_RUNTIME_UI_INT, 0, 10, 2, NULL, 0, NULL },
        { "reset", "System", "Reset", "Run the action.",
          RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
    };
    TestState state = { 0 };
    RecompRuntimeUiConfig config = {0};
    config.title = "Runtime UI";
    config.subtitle = "TEST";
    config.items = items;
    config.item_count = sizeof(items) / sizeof(items[0]);
    config.callbacks = (RecompRuntimeUiCallbacks){
        &state, get_value, set_value, run_action, NULL, save, visible
    };
    config.theme = "n64";
    RecompRuntimeUi *ui = recomp_runtime_ui_create(&config);
    assert(ui != NULL);
    assert(!recomp_runtime_ui_is_open(ui));

    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_TOGGLE, 1, 0));
    assert(recomp_runtime_ui_is_open(ui) && state.visible);
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0));
    assert(state.enabled == 1 && state.save_count == 1);
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_DOWN, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_RIGHT, 1, 0));
    assert(state.level == 2 && state.save_count == 2);

    uint32_t frame[256 * 224];
    memset(frame, 0x7f, sizeof(frame));
    uint32_t before = frame[0];
    recomp_runtime_ui_render_argb8888(ui, frame, 256, 224, 256 * 4);
    assert(frame[0] != before);
    assert(frame[112 * 256 + 128] != 0x7f7f7f7fU);

    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_BACK, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_DOWN, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        ui, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0));
    /* Actions own any persistence they need; value persistence is not rerun. */
    assert(state.action_count == 1 && state.save_count == 2);
    recomp_runtime_ui_close(ui);
    assert(!state.visible);
    recomp_runtime_ui_destroy(ui);

    /* Sparse universal view modes retain their semantic values (0 -> 2). */
    state.level = RECOMP_RUNTIME_UI_VIEW_NATIVE;
    RecompRuntimeUiStandardConfig standard = {0};
    standard.menu.title = "Standard settings";
    standard.menu.theme = "gba";
    standard.menu.callbacks = config.callbacks;
    standard.features = RECOMP_RUNTIME_UI_STANDARD_VIEW_MODE;
    standard.view_modes = RECOMP_RUNTIME_UI_VIEW_MODE_NATIVE |
                          RECOMP_RUNTIME_UI_VIEW_MODE_ADAPTIVE;
    RecompRuntimeUi *standard_ui = recomp_runtime_ui_create_standard(&standard);
    assert(standard_ui != NULL);
    recomp_runtime_ui_open(standard_ui);
    assert(recomp_runtime_ui_handle_input(
        standard_ui, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0));
    assert(recomp_runtime_ui_handle_input(
        standard_ui, RECOMP_RUNTIME_UI_INPUT_RIGHT, 1, 0));
    assert(state.level == RECOMP_RUNTIME_UI_VIEW_ADAPTIVE);
    recomp_runtime_ui_destroy(standard_ui);

    /* recomp_runtime_ui_confirm: a second press on the same row while its
     * prompt is up. Another row, another status, the prompt running out, or
     * closing the menu all withdraw it. */
    {
        RecompRuntimeUi *c = recomp_runtime_ui_create(&config);
        const RecompRuntimeUiItem *reset = &items[2], *level = &items[1];
        static uint32_t pic[256 * 224];
        recomp_runtime_ui_open(c);
        assert(!recomp_runtime_ui_confirm(c, reset, "Press again to reset"));
        assert(recomp_runtime_ui_confirm(c, reset, "Press again to reset"));
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));   /* starts over */
        assert(!recomp_runtime_ui_confirm(c, level, NULL));   /* another row */
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));
        recomp_runtime_ui_set_status(c, "Slot 2 is empty");
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));   /* replaced */
        for (int i = 0; i < 179; ++i)
            recomp_runtime_ui_render_argb8888(c, pic, 256, 224, 256 * 4);
        assert(recomp_runtime_ui_confirm(c, reset, NULL));    /* last frame */
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));
        for (int i = 0; i < 180; ++i)
            recomp_runtime_ui_render_argb8888(c, pic, 256, 224, 256 * 4);
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));   /* ran out */
        recomp_runtime_ui_close(c);
        recomp_runtime_ui_open(c);
        assert(!recomp_runtime_ui_confirm(c, reset, NULL));   /* closed */
        assert(recomp_runtime_ui_confirm(c, reset, NULL));
        recomp_runtime_ui_destroy(c);
    }

    /* The standard exits ask for the second press themselves: run_action only
     * hears the confirmed one, and a held button never confirms. Reset keeps
     * its single press. */
    {
        RecompRuntimeUiStandardConfig exits = {0};
        exits.menu.title = "Exits";
        exits.menu.callbacks = config.callbacks;
        exits.features = RECOMP_RUNTIME_UI_STANDARD_RESET |
                         RECOMP_RUNTIME_UI_STANDARD_RETURN_TO_LAUNCHER |
                         RECOMP_RUNTIME_UI_STANDARD_QUIT;
        RecompRuntimeUi *e = recomp_runtime_ui_create_standard(&exits);
        assert(e != NULL);
        state.action_count = 0;
        recomp_runtime_ui_open(e);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        assert(state.action_count == 1);                       /* Reset */
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_DOWN, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 1);
        assert(state.launcher_count == 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        assert(state.launcher_count == 1);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_DOWN, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_UP, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_DOWN, 1, 0);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        assert(state.quit_count == 0 && state.launcher_count == 1);
        recomp_runtime_ui_handle_input(e, RECOMP_RUNTIME_UI_INPUT_ACCEPT, 1, 0);
        assert(state.quit_count == 1 && state.launcher_count == 1);
        /* None of them opens a page, so none shows ">". */
        RecompRuntimeUiRowView row;
        assert(recomp_runtime_ui_view_row_count(e) == 3);
        for (size_t r = 0; r < 3; ++r)
            assert(recomp_runtime_ui_view_row(e, r, &row) && row.item &&
                   row.item->type == RECOMP_RUNTIME_UI_ACTION && !row.value[0]);
        recomp_runtime_ui_destroy(e);
    }

    /* The standard backdrop, state slot and pause rows read and write the
     * host's values within the host's slot count. The backdrop is two rows
     * from one bit, and extras still follow them. */
    {
        static const RecompRuntimeUiItem extra[] = {
            { "level", "Extra", "Level", "After the standard rows.",
              RECOMP_RUNTIME_UI_INT, 0, 10, 2, NULL, 0, NULL },
        };
        RecompRuntimeUiStandardConfig rows = {0};
        rows.menu.title = "Menu settings";
        rows.menu.callbacks = config.callbacks;
        rows.features = RECOMP_RUNTIME_UI_STANDARD_MENU_BACKDROP |
                        RECOMP_RUNTIME_UI_STANDARD_STATE_SLOT |
                        RECOMP_RUNTIME_UI_STANDARD_PAUSE_IN_MENU;
        rows.state_slot_count = 3;
        rows.extra_items = extra;
        rows.extra_item_count = 1;
        RecompRuntimeUi *m = recomp_runtime_ui_create_standard(&rows);
        assert(m != NULL);
        state.dim = RECOMP_RUNTIME_UI_DEFAULT_DIM_PERCENT;
        state.opacity = 100;
        state.pause = 1;
        state.slot = 1;
        state.level = 0;
        recomp_runtime_ui_open(m);
        press(m, RECOMP_RUNTIME_UI_INPUT_ACCEPT);                /* Display */
        press(m, RECOMP_RUNTIME_UI_INPUT_RIGHT);
        assert(state.dim == 70);
        press(m, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(m, RECOMP_RUNTIME_UI_INPUT_RIGHT);
        assert(state.opacity == 100);                            /* top */
        press(m, RECOMP_RUNTIME_UI_INPUT_LEFT);
        assert(state.opacity == 90);
        press(m, RECOMP_RUNTIME_UI_INPUT_BACK);
        press(m, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(m, RECOMP_RUNTIME_UI_INPUT_ACCEPT);                /* System */
        for (int i = 0; i < 4; ++i) press(m, RECOMP_RUNTIME_UI_INPUT_RIGHT);
        assert(state.slot == 3);
        press(m, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(m, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        assert(state.pause == 0);
        press(m, RECOMP_RUNTIME_UI_INPUT_BACK);
        press(m, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(m, RECOMP_RUNTIME_UI_INPUT_ACCEPT);                /* Extra */
        press(m, RECOMP_RUNTIME_UI_INPUT_RIGHT);
        assert(state.level == 2);
        recomp_runtime_ui_destroy(m);
    }

    /* Toasts: drawn with the menu closed, only in the frame's top rows, and
     * nothing at all once cleared. The model keeps no clock of its own. */
    {
        RecompRuntimeUi *t = recomp_runtime_ui_create(&config);
        static uint32_t pic[256 * 240], ref[256 * 240];
        for (int i = 0; i < 256 * 240; ++i) pic[i] = ref[i] = 0xff102030u + (uint32_t)(i % 7);
        assert(!recomp_runtime_ui_toast_visible(t));
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        assert(!memcmp(pic, ref, sizeof(pic)));             /* closed, no toast: untouched */
        recomp_runtime_ui_set_toast(t, "DISK 1 SIDE A", "MOTOR OFF\nD AGAIN: DISK 1 SIDE B");
        assert(recomp_runtime_ui_toast_visible(t) && !recomp_runtime_ui_is_open(t));
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        int changed = 0, lowest = 0;
        for (int y = 0; y < 240; ++y)
            for (int x = 0; x < 256; ++x)
                if (pic[y * 256 + x] != ref[y * 256 + x]) { ++changed; lowest = y; }
        assert(changed > 0 && lowest < 48);                  /* three lines, near the top */
        /* the widest line decides the panel: a wider body widens it */
        memcpy(pic, ref, sizeof(pic));
        recomp_runtime_ui_set_toast(t, "A", "B");
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        int narrow = 0;
        for (int x = 0; x < 256; ++x) narrow += pic[10 * 256 + x] != ref[10 * 256 + x];
        assert(narrow > 0 && narrow < changed);
        /* NULLs clear it; an overlong text is clipped, never overrun */
        recomp_runtime_ui_set_toast(t, NULL, NULL);
        assert(!recomp_runtime_ui_toast_visible(t));
        memcpy(pic, ref, sizeof(pic));
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        assert(!memcmp(pic, ref, sizeof(pic)));
        char big[2000];
        memset(big, 'W', sizeof(big) - 1);
        big[sizeof(big) - 1] = 0;
        recomp_runtime_ui_set_toast(t, big, big);
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        /* over an open menu it still draws */
        recomp_runtime_ui_set_toast(t, "DISK 1 SIDE B", NULL);
        recomp_runtime_ui_open(t);
        memcpy(pic, ref, sizeof(pic));
        recomp_runtime_ui_render_argb8888(t, pic, 256, 240, 256 * 4);
        assert(memcmp(pic, ref, sizeof(pic)));
        recomp_runtime_ui_destroy(t);
    }
    /* Nested pages: a '/'-separated section is a path. Its first component is
     * the top-level section; deeper components become folder rows, placed at
     * their first item. Accept opens a folder, Back climbs one level and puts
     * the cursor back on the folder, left/right on a folder do nothing, and a
     * flat section is unchanged. */
    {
        static const RecompRuntimeUiItem tree[] = {
            { "a", "Mods/One", "A", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "b", "Mods/One/Deep", "B", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "c", "Mods/Two", "C", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "d", "Mods/One", "D", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "flat", "Video", "Flat", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            /* Malformed paths are left out: no extra rows, sections or folders. */
            { "x", "Mods/One/", "X", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "y", "Mods//Y", "Y", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "z", "/Z", "Z", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
        };
        static uint32_t pic[256 * 224];
        RecompRuntimeUiConfig nested = {0};
        nested.title = "Nested";
        nested.items = tree;
        nested.item_count = sizeof(tree) / sizeof(tree[0]);
        nested.callbacks.get_value = nested_get;
        nested.callbacks.set_value = nested_set;
        RecompRuntimeUi *n = recomp_runtime_ui_create(&nested);
        assert(n != NULL);
        recomp_runtime_ui_open(n);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* Mods: folders One, Two */
        press(n, RECOMP_RUNTIME_UI_INPUT_RIGHT);    /* on a folder: no effect */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* One: A, Deep, D */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* A */
        assert(nested_values['a' - 'a'] == 1);
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* into Deep */
        recomp_runtime_ui_render_argb8888(n, pic, 256, 224, 256 * 4);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* B */
        assert(nested_values['b' - 'a'] == 1);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* back on the Deep row */
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* D */
        assert(nested_values['d' - 'a'] == 1);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* back on the One row */
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* into Two */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* C */
        assert(nested_values['c' - 'a'] == 1);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* Mods */
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* top level */
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* Video, a flat section */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        assert(nested_values['f' - 'a'] == 1);
        assert(nested_values['b' - 'a'] == 1 && nested_values['c' - 'a'] == 1);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* section list, on Video */
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);     /* only Mods and Video exist, */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* so this wraps to Mods */
        press(n, RECOMP_RUNTIME_UI_INPUT_UP);       /* rows One, Two: wraps to Two */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* (no third, unnamed folder) */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* C */
        assert(nested_values['c' - 'a'] == 0);
        assert(nested_values['x' - 'a'] == 0 && nested_values['y' - 'a'] == 0 &&
               nested_values['z' - 'a'] == 0);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* Mods */
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* section list */
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);     /* closes the menu */
        assert(!recomp_runtime_ui_is_open(n));
        /* Reopening returns to the section list (the selected section is
         * remembered, as before), never into a sub-page left open. */
        recomp_runtime_ui_open(n);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* Mods (remembered): One, Two */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* One */
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);   /* A, the first row */
        assert(nested_values['a' - 'a'] == 0);
        recomp_runtime_ui_destroy(n);
    }

    /* Display truncation must not change a folder's path identity, including
     * two siblings whose first 95 characters are identical. */
    {
        char first[102] = "Mods/", second[102] = "Mods/";
        memset(first + 5, 'X', 96);
        memset(second + 5, 'X', 96);
        first[100] = 'A'; second[100] = 'B';
        first[101] = '\0'; second[101] = '\0';
        RecompRuntimeUiItem rows[] = {
            { "g", first, "First", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
            { "h", second, "Second", NULL, RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
        };
        RecompRuntimeUiConfig long_names = {0};
        long_names.items = rows;
        long_names.item_count = 2;
        long_names.callbacks.get_value = nested_get;
        long_names.callbacks.set_value = nested_set;
        RecompRuntimeUi *n = recomp_runtime_ui_create(&long_names);
        assert(n != NULL);
        recomp_runtime_ui_open(n);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        assert(nested_values['g' - 'a'] == 1 && nested_values['h' - 'a'] == 0);
        press(n, RECOMP_RUNTIME_UI_INPUT_BACK);
        press(n, RECOMP_RUNTIME_UI_INPUT_DOWN);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        press(n, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        assert(nested_values['g' - 'a'] == 1 && nested_values['h' - 'a'] == 1);
        recomp_runtime_ui_destroy(n);
    }
    {
        static const RecompRuntimeUiItem text_row = {
            "quality.now", "Graphics", "Resolution now", "Actual quality.",
            RECOMP_RUNTIME_UI_TEXT, 0, 0, 0, NULL, 0, NULL };
        RecompRuntimeUiConfig readout = {0};
        readout.items = &text_row; readout.item_count = 1;
        readout.callbacks.get_text = read_display_text;
        readout.callbacks.is_enabled = readonly_display_text;
        RecompRuntimeUi *t = recomp_runtime_ui_create(&readout);
        static uint32_t first[256 * 192], second[256 * 192];
        assert(t != NULL);
        recomp_runtime_ui_open(t);
        press(t, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        text_reads = 0;
        display_text = "1x (target 4x)";
        recomp_runtime_ui_render_argb8888(t, first, 256, 192, 256 * 4);
        if (text_reads != 1) return 91;
        display_text = "4x (target 4x)";
        recomp_runtime_ui_render_argb8888(t, second, 256, 192, 256 * 4);
        assert(text_reads == 2 && memcmp(first, second, sizeof(first)) != 0);
        RecompRuntimeUiRowView row;
        assert(recomp_runtime_ui_view_row(t, 0, &row));
        assert(!strcmp(row.value, display_text) && !row.enabled);
        press(t, RECOMP_RUNTIME_UI_INPUT_ACCEPT);
        assert(!recomp_runtime_ui_wants_text_input(t));
        recomp_runtime_ui_destroy(t);
    }

    {
        /* footer_hint replaces the software footer's text for the focused
         * row; NULL keeps the built-in text. Footer text is on y 193-199,
         * x 14-241 at 256x224. */
        static const RecompRuntimeUiItem rows[] = {
            { "home.play", "Home", "Play", NULL,
              RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
            { "home.credits", "Home/Credits", "Credits", NULL,
              RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
            { "home.hinted", "Home", "Hinted", "RETURN OPEN  ESC PLAY",
              RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
        };
        static uint32_t got[256 * 224], want[256 * 224], plain[256 * 224];
        RecompRuntimeUiConfig hinted = {0};
        hinted.items = rows; hinted.item_count = 3;
        hinted.callbacks.footer_hint = home_footer_hint;
        RecompRuntimeUi *h = recomp_runtime_ui_create(&hinted);
        RecompRuntimeUiConfig builtin = hinted;
        builtin.callbacks.footer_hint = NULL;
        RecompRuntimeUi *b = recomp_runtime_ui_create(&builtin);
        assert(h && b);
        assert(recomp_runtime_ui_open_section(h, "Home"));
        assert(recomp_runtime_ui_open_section(b, "Home"));
        press(h, RECOMP_RUNTIME_UI_INPUT_DOWN);           /* the Credits folder row */
        press(b, RECOMP_RUNTIME_UI_INPUT_DOWN);
        hint_calls = 0;
        recomp_runtime_ui_render_argb8888(h, got, 256, 224, 256 * 4);
        assert(hint_calls == 1 && hint_item == NULL);
        assert(!strcmp(hint_path, "Home/Credits"));
        press(b, RECOMP_RUNTIME_UI_INPUT_DOWN);           /* the row whose description is the hint */
        recomp_runtime_ui_render_argb8888(b, want, 256, 224, 256 * 4);
        int same = 1;
        for (int y = 193; y < 200; ++y)
            for (int x = 14; x < 242; ++x)
                if (got[y * 256 + x] != want[y * 256 + x]) same = 0;
        assert(same);
        /* NULL keeps the built-in text: the item row looks as without a hook. */
        press(h, RECOMP_RUNTIME_UI_INPUT_UP);             /* Play */
        press(b, RECOMP_RUNTIME_UI_INPUT_UP);
        press(b, RECOMP_RUNTIME_UI_INPUT_UP);
        memset(got, 0, sizeof(got));
        recomp_runtime_ui_render_argb8888(h, got, 256, 224, 256 * 4);
        recomp_runtime_ui_render_argb8888(b, plain, 256, 224, 256 * 4);
        assert(hint_item == &rows[0] && !strcmp(hint_path, "Home"));
        assert(!memcmp(got, plain, sizeof(got)));
        recomp_runtime_ui_destroy(h);
        recomp_runtime_ui_destroy(b);
    }
    {
        /* The hook sees a folder row's full path, even when the folder name is
         * longer than the menu's display buffer: two siblings whose first 95
         * characters match reach it as two different paths. */
        char first[102] = "Home/", second[102] = "Home/";
        memset(first + 5, 'X', 96);
        memset(second + 5, 'X', 96);
        first[100] = 'A'; second[100] = 'B';
        first[101] = '\0'; second[101] = '\0';
        RecompRuntimeUiItem rows[] = {
            { "home.a", first, "A", NULL, RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
            { "home.b", second, "B", NULL, RECOMP_RUNTIME_UI_ACTION, 0, 0, 0, NULL, 0, NULL },
        };
        static uint32_t px[256 * 224];
        RecompRuntimeUiConfig long_names = {0};
        long_names.items = rows; long_names.item_count = 2;
        long_names.callbacks.footer_hint = home_footer_hint;
        RecompRuntimeUi *l = recomp_runtime_ui_create(&long_names);
        assert(l && recomp_runtime_ui_open_section(l, "Home"));
        hint_calls = 0;
        recomp_runtime_ui_render_argb8888(l, px, 256, 224, 256 * 4);
        assert(hint_calls == 1 && hint_item == NULL && !strcmp(hint_path, first));
        press(l, RECOMP_RUNTIME_UI_INPUT_DOWN);
        recomp_runtime_ui_render_argb8888(l, px, 256, 224, 256 * 4);
        assert(hint_calls == 2 && hint_item == NULL && !strcmp(hint_path, second));
        recomp_runtime_ui_destroy(l);
    }

    puts("runtime UI tests passed");
    return 0;
}
