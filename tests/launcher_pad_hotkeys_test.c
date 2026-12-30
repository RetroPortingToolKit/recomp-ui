/* Controller shortcuts: reading [PadMap], noticing a finished combination, and
 * capturing one in the launcher. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/common/recomp_pad_hotkeys.inc"
#include "common/launcher_model.h"

#include <assert.h>

/* launcher_model.c names it; this test never reaches it. */
void launcher_binds_set_zapper(int mouse_enabled, int crosshair) {
    (void)mouse_enabled;
    (void)crosshair;
}

enum { A = 1u << 0, X = 1u << 2, SELECT = 1u << 4, GUIDE = 1u << 5, START = 1u << 6 };

static void text(void) {
    char out[256];
    assert(recomp_pad_hotkey_parse("back+start") == (SELECT | START));
    assert(recomp_pad_hotkey_parse(" Start + BACK ") == (SELECT | START));
    assert(recomp_pad_hotkey_parse("lefttrigger+a") == (RECOMP_PAD_HOTKEY_LEFT_TRIGGER | A));
    /* A misspelt part must not leave a lone button bound. */
    assert(!recomp_pad_hotkey_parse("a+bogus") && !recomp_pad_hotkey_parse("a+"));
    assert(!recomp_pad_hotkey_parse("None") && !recomp_pad_hotkey_parse("") && !recomp_pad_hotkey_parse(NULL));
    recomp_pad_hotkey_format(A | SELECT, out, sizeof out);
    assert(!strcmp(out, "back+a"));
    recomp_pad_hotkey_format(0, out, sizeof out);
    assert(!strcmp(out, "None"));
    recomp_pad_hotkey_format(0xffffffffu, out, sizeof out);
    assert(recomp_pad_hotkey_parse(out) ==
           (((1u << PAD_HOTKEY_BUTTONS) - 1u) | RECOMP_PAD_HOTKEY_LEFT_TRIGGER | RECOMP_PAD_HOTKEY_RIGHT_TRIGGER));
    char small[6];
    recomp_pad_hotkey_format(A | SELECT | START, small, sizeof small);
    assert(!small[0]);
}

static void load(const char* path) {
    static const char* const actions[] = {"Fullscreen", "QuickSave", "QuickLoad", NULL};
    uint32_t masks[3] = {7, 7, 7};
    assert(!recomp_pad_hotkeys_load("no-such-folder/config.ini", actions, masks, 3));
    assert(!masks[0] && !masks[1] && !masks[2]);
    FILE* file = fopen(path, "wb");
    assert(file);
    fputs("[KeyMap]\r\nFullscreen = a\r\nQuickSave = F5\r\n# ", file);
    for (int i = 0; i < 700; ++i) fputc('x', file);
    fputs("\r\n[PadMap]\r\nfullscreen = back+start   # note\r\nQuickLoad = None\r\n"
          "[Other]\r\nQuickSave = a\r\n", file);
    fclose(file);
    assert(recomp_pad_hotkeys_load(path, actions, masks, 3) == 1);
    assert(masks[0] == (SELECT | START) && !masks[1] && !masks[2]);
    remove(path);
}

static void pressed(void) {
    const uint32_t masks[] = {SELECT | A, 0, SELECT | A | X, GUIDE};
    uint32_t was = 0;
    assert(!recomp_pad_hotkeys_pressed(masks, 4, A, &was));            /* game button alone */
    assert(recomp_pad_hotkeys_pressed(masks, 4, SELECT | A, &was) == 1);
    assert(!recomp_pad_hotkeys_pressed(masks, 4, SELECT | A, &was));   /* once per press */
    assert(!recomp_pad_hotkeys_pressed(masks, 4, SELECT, &was));
    assert(recomp_pad_hotkeys_pressed(masks, 4, SELECT | A | START, &was) == 1);
    assert(!recomp_pad_hotkeys_pressed(masks, 4, 0, &was));
    assert(recomp_pad_hotkeys_pressed(masks, 4, SELECT | A | X, &was) == 4); /* the longer one */
    assert(!recomp_pad_hotkeys_pressed(masks, 4, SELECT | A, &was));   /* letting go is no press */
    assert(recomp_pad_hotkeys_pressed(masks, 4, GUIDE, &was) == 8);
}

static uint32_t capture(LauncherModel* m, const int* steps) {
    uint32_t done = 0;
    launcher_model_begin_hk_pad_capture(m, LNG_HK_FULLSCREEN);
    assert(m->hk_capturing && m->hk_capture_pad);
    for (; *steps; ++steps)
        if (launcher_model_hk_pad_button(m, 1, 1u << ((*steps > 0 ? *steps : -*steps) - 1), *steps > 0, &done))
            return done;
    return 0;
}

static void captured(void) {
    static LauncherModel m;
    m.hotkey_pad_mask = 1u << LNG_HK_FULLSCREEN;
    launcher_model_begin_hk_pad_capture(&m, LNG_HK_QUICK_SAVE);        /* not offered */
    assert(!m.hk_capturing);
    /* n = button n-1 pressed, -n = released. */
    assert(capture(&m, (const int[]){5, 7, -7, 0}) == (SELECT | START));
    assert(capture(&m, (const int[]){-1, 5, 1, -5, 0}) == (SELECT | A)); /* the opening press */
    assert(capture(&m, (const int[]){1, -1, 0}) == (SELECT | A));      /* lone game button */
    assert(capture(&m, (const int[]){6, -6, 0}) == GUIDE);
    assert(!capture(&m, (const int[]){5, -5, 0}) && m.hk_capturing);   /* Select alone waits */
    uint32_t done = 0;
    assert(!launcher_model_hk_pad_button(&m, 1, A, true, &done));
    assert(!launcher_model_hk_pad_button(&m, 2, START, true, &done));  /* another pad */
    assert(launcher_model_hk_pad_button(&m, 1, A, false, &done) && done == (SELECT | A));
    launcher_model_cancel_hk_capture(&m);
    assert(!m.hk_capturing && !m.hk_capture_pad);
    launcher_model_begin_hk_capture(&m, LNG_HK_FULLSCREEN);
    assert(m.hk_capturing && !m.hk_capture_pad);
}

int main(int argc, char** argv) {
    text();
    load(argc > 1 ? argv[1] : "pad-hotkeys-test.ini");
    pressed();
    captured();
    puts("PASS: controller shortcuts read, fired once per press, and captured");
    return 0;
}
