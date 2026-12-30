/* Actual hotkey writer and reload path, independent of a visible launcher. */
#include "../src/common/launcher_binds.c"

#include <assert.h>

int main(int argc, char **argv) {
    LauncherModel model;
    assert(argc == 2);
    remove(argv[1]);
    FILE *file = fopen(argv[1], "wb");
    assert(file);
    fputs("[Other]\nKeep = 17\n", file);
    fclose(file);
    g_launcher_config_path = argv[1];
    memset(&model, 0, sizeof model);
    reload_hotkey_display(&model);
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_SAVE], "F5"));
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_LOAD], "Shift+F5"));
    launcher_binds_set_hotkey(&model, LNG_HK_QUICK_SAVE, SDLK_F3, SDL_KMOD_CTRL);
    launcher_binds_set_hotkey(&model, LNG_HK_QUICK_LOAD, SDLK_F4, 0);
    memset(&model, 0, sizeof model);
    reload_hotkey_display(&model);
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_SAVE], "Ctrl+F3"));
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_LOAD], "F4"));
    long size;
    char *text = read_whole(argv[1], &size);
    assert(text && strstr(text, "Keep = 17") && strstr(text, "QuickSave") && strstr(text, "QuickLoad"));
    free(text);
    /* A conflict remains visible to the player; rebinding does not silently
     * erase the other action. The runtime refuses ambiguous quick actions. */
    launcher_binds_set_hotkey(&model, LNG_HK_QUICK_LOAD, SDLK_F3, SDL_KMOD_CTRL);
    reload_hotkey_display(&model);
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_SAVE], model.hotkeys[LNG_HK_QUICK_LOAD]));
    launcher_binds_set_hotkey(&model, LNG_HK_QUICK_SAVE, 0, 0);
    launcher_binds_set_hotkey(&model, LNG_HK_QUICK_LOAD, 0, 0);
    reload_hotkey_display(&model);
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_SAVE], "(unbound)"));
    assert(!strcmp(model.hotkeys[LNG_HK_QUICK_LOAD], "(unbound)"));
    /* Controller shortcuts: only for actions the host names, never bound by
     * default, kept beside the keyboard lines. */
    static const char* const actions[] = {"Fullscreen", "QuickSave", NULL};
    assert(!model.hotkey_pad_mask);
    launcher_binds_set_hotkey_pad(&model, LNG_HK_FULLSCREEN, 1u << 4 | 1u << 6);
    assert(!model.hotkey_pad[LNG_HK_FULLSCREEN]);
    model.pad_hotkey_actions = actions;
    reload_hotkey_display(&model);
    assert(model.hotkey_pad_mask == (1u << LNG_HK_FULLSCREEN | 1u << LNG_HK_QUICK_SAVE));
    for (int h = 0; h < LNG_HK_COUNT; ++h) assert(!model.hotkey_pad[h]);
    launcher_binds_set_hotkey_pad(&model, LNG_HK_FULLSCREEN, 1u << 4 | 1u << 6);
    launcher_binds_set_hotkey_pad(&model, LNG_HK_QUICK_SAVE, 1u << 4 | RECOMP_PAD_HOTKEY_RIGHT_TRIGGER);
    launcher_binds_set_hotkey_pad(&model, LNG_HK_QUICK_LOAD, 1u << 5);
    launcher_binds_set_hotkey(&model, LNG_HK_FULLSCREEN, SDLK_F11, 0);
    memset(model.hotkey_pad, 0, sizeof model.hotkey_pad);
    reload_hotkey_display(&model);
    assert(model.hotkey_pad[LNG_HK_FULLSCREEN] == (1u << 4 | 1u << 6));
    assert(model.hotkey_pad[LNG_HK_QUICK_SAVE] == (1u << 4 | RECOMP_PAD_HOTKEY_RIGHT_TRIGGER));
    assert(!model.hotkey_pad[LNG_HK_QUICK_LOAD]);
    assert(!strcmp(model.hotkeys[LNG_HK_FULLSCREEN], "F11"));
    text = read_whole(argv[1], &size);
    assert(text && strstr(text, "[PadMap]\nFullscreen = back+start\n") && strstr(text, "Keep = 17"));
    free(text);
    /* The names written are SDL's own on this backend. */
    for (int b = 0; b < PAD_HOTKEY_BUTTONS; ++b) {
        const char* name = SDL_GetGamepadStringForButton((LNG_GamepadButton)b);
        assert(!name || !*name || !strcmp(name, kPadHotkeyButton[b]));
    }
    launcher_binds_set_hotkey_pad(&model, LNG_HK_FULLSCREEN, 0);
    reload_hotkey_display(&model);
    assert(!model.hotkey_pad[LNG_HK_FULLSCREEN]);
    remove(argv[1]);
    puts("PASS: quick hotkey defaults, persistence, conflict retention and unbind; controller shortcuts saved apart");
    return 0;
}
