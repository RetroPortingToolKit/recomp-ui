/* Racing wheel defaults in the shared pad binding store: a wheel starts on the
 * console's wheel layout, a gamepad never does, and saved edits always win. */
#undef NDEBUG
#include "common/pad_binds.h"
#include "consoles/gba/gba_pad_binds.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char* kWheel = "030000004f0400006eb6000000000000";
static const char* kPad = "030000005e0400008e02000000000000";
static const char* s_path;
static const RuiPadSpec* s_spec = &kRuiGbaPadSpec;

static int is(const char* guid, int b, const char* want) {
    char label[64];
    rui_pad_binds_label(s_spec, s_path, guid, b, label, sizeof label);
    if (strcmp(label, want)) fprintf(stderr, "bind %d is %s, want %s\n", b, label, want);
    return !strcmp(label, want);
}
static void wheel_layout(void) {
    assert(is(kWheel, 2, "dpleft") && is(kWheel, 12, "leftx-") && is(kWheel, 13, "leftx+"));
    assert(is(kWheel, 14, "righttrigger+") && is(kWheel, 15, "lefttrigger+"));
}
static void pad_layout(void) {
    for (int b = 10; b < 20; ++b) assert(is(kPad, b, "(unbound)"));
    assert(rui_pad_binds_deadzone(s_spec, s_path, kPad) != RUI_GBA_WHEEL_DEADZONE);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    s_path = argv[1];
    remove(s_path);
    rui_pad_binds_init(s_spec, s_path);
    assert(is(kWheel, 12, "(unbound)")); /* nobody said it is a wheel yet */
    assert(rui_pad_binds_note_wheel(kWheel) == 1 && rui_pad_binds_note_wheel(kWheel) == 0);
    assert(!rui_pad_binds_note_wheel(NULL) && !rui_pad_binds_note_wheel(""));
    wheel_layout(); pad_layout();
    assert(rui_pad_binds_deadzone(s_spec, s_path, kWheel) == RUI_GBA_WHEEL_DEADZONE);

    /* First selection writes a profile; the player's edits then survive. */
    rui_pad_binds_remember(s_spec, s_path, kWheel, "Wheel", -1);
    rui_pad_binds_remember(s_spec, s_path, kPad, "Pad", -1);
    rui_pad_binds_set(s_spec, s_path, kWheel, 14, 1, 5, 0);
    rui_pad_binds_remember(s_spec, s_path, kWheel, "Wheel", 12);
    rui_pad_binds_init(s_spec, s_path);
    assert(!is(kWheel, 14, "righttrigger+") && is(kWheel, 15, "lefttrigger+"));
    assert(rui_pad_binds_deadzone(s_spec, s_path, kWheel) == 12);
    pad_layout();

    /* Reset returns to the wheel layout, not the gamepad one. */
    rui_pad_binds_reset(s_spec, s_path, kWheel);
    rui_pad_binds_init(s_spec, s_path);
    wheel_layout(); pad_layout();
    remove(s_path);
    puts("pad binds wheel PASS");
    return 0;
}
