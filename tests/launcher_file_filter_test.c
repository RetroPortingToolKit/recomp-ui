#include "launcher_files.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char selection[256], description[768], message[768];
static int dialogs;
static void set(const char* name, const char* value) {
#ifdef _WIN32
    static char text[2][64]; static int i; i ^= 1;
    snprintf(text[i], sizeof(text[i]), "%s=%s", name, value); _putenv(text[i]);
#else
    if (*value) setenv(name, value, 1); else unsetenv(name);
#endif
}
char* tinyfd_openFileDialog(const char* title, const char* start, int n,
                            const char* const* patterns, const char* desc, int multi) {
    (void)title; (void)start; (void)n; (void)patterns; (void)multi; ++dialogs;
    snprintf(description, sizeof(description), "%s", desc ? desc : "");
    return selection[0] ? selection : NULL;
}
char* tinyfd_saveFileDialog(const char* t, const char* s, int n,
                            const char* const* p, const char* d) {
    (void)t; (void)s; (void)n; (void)p; (void)d; ++dialogs; return NULL;
}
char* tinyfd_selectFolderDialog(const char* t, const char* s) {
    (void)t; (void)s; ++dialogs; return NULL;
}
int tinyfd_messageBox(const char* t, const char* m, const char* d, const char* i, int b) {
    (void)t; (void)d; (void)i; (void)b; ++dialogs;
    snprintf(message, sizeof(message), "%s", m); return 1;
}
int main(void) {
    const char* patterns[] = {"*.bin", "*.md", "*.gen", "*.68k"};
    char path[256];
    strcpy(selection, "Sonic 3 & Knuckles.GEN");
    assert(launcher_try_pick_file("Combined game", patterns, 4, "Genesis ROM", path, sizeof(path)) == 1);
    assert(!strcmp(path, selection));
    assert(!strcmp(description, "Genesis ROM (.bin, .md, .gen, .68k)"));
    assert(!message[0]);
    strcpy(selection, "Sonic 3 & Knuckles.zip");
    assert(launcher_try_pick_file("Combined game", patterns, 4, "Genesis ROM", path, sizeof(path)) == 0);
    assert(!path[0]);
    assert(strstr(message, ".bin, .md, .gen, .68k"));
    assert(!strstr(message, "PlayStation"));
    const char* disc[] = {"*.cue"};
    strcpy(selection, "track.bin");
    assert(launcher_try_pick_file("Disc", disc, 1, "Disc sheet", path, sizeof(path)) == 0);
    assert(strstr(message, ".cue"));
    assert(!strstr(message, ".gen"));
    selection[0] = '\0';
    assert(launcher_try_pick_file("Combined game", patterns, 4, NULL, path, sizeof(path)) == 0);

    /* A hidden scripted run: no dialog of the system, and the caller browses in-app. */
    strcpy(selection, "Sonic 3 & Knuckles.zip"); dialogs = 0;
    set("LNG_TEST_HIDDEN", "1"); assert(launcher_native_file_picker_available());
    set("LNG_SCRIPT", "wait:1;quit"); assert(!launcher_native_file_picker_available());
    assert(launcher_try_pick_file("Combined game", patterns, 4, NULL, path, sizeof(path)) == -1);
    assert(launcher_try_pick_folder("Folder", path, sizeof(path)) == -1);
    assert(launcher_try_pick_save_file("Save", patterns, 4, NULL, path, sizeof(path)) == -1);
    assert(!launcher_pick_rom(path, sizeof(path)) && !path[0] && !dialogs);
    set("LNG_TEST_HIDDEN", ""); assert(launcher_try_pick_folder("Folder", path, sizeof(path)) == 0 && dialogs == 1);
    set("LNG_SCRIPT", "");
    return 0;
}
