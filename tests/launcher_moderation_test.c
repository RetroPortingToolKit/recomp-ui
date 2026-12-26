/* Where the ignore/block list (recomp_moderation.h) is kept: beside the
 * program, or in RECOMPLAUNCHER_DATA when that names a folder. Everything is
 * under a scratch folder of the build tree, with `program` and `data` in it. */
#include "recomp_moderation.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define chdir _chdir
#define SEP "\\"
static void set_data(const char* value) { _putenv_s("RECOMPLAUNCHER_DATA", value); }
#else
#include <unistd.h>
#define SEP "/"
static void set_data(const char* value) {
    if (value[0]) setenv("RECOMPLAUNCHER_DATA", value, 1);
    else unsetenv("RECOMPLAUNCHER_DATA");
}
#endif

static int fails;
static char g_program[1024], g_data[1024], g_beside[1100], g_in_data[1100];

static void expect(int cond, const char* what) {
    if (cond) { printf("ok: %s\n", what); return; }
    fprintf(stderr, "FAIL: %s\n", what);
    ++fails;
}

static int exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* A block with `value` in the variable lands beside the program, and is read
 * back from there. */
static void expect_beside(const char* value, const char* what) {
    remove(g_beside);
    remove(g_in_data);
    set_data(value);
    recomp_moderation_load(g_program);
    recomp_moderation_set("account-1", "Somebody", RECOMP_MOD_BLOCKED);
    recomp_moderation_load(g_program);
    expect(exists(g_beside) && !exists(g_in_data) &&
               recomp_moderation_is_blocked("account-1"),
           what);
}

int main(int argc, char** argv) {
    char missing[1100];

    if (argc != 2 || chdir(argv[1]) != 0) {
        fprintf(stderr, "usage: launcher_moderation_test <scratch-folder>\n");
        return 2;
    }
    snprintf(g_program, sizeof(g_program), "%s" SEP "program", argv[1]);
    snprintf(g_data, sizeof(g_data), "%s" SEP "data", argv[1]);
    snprintf(g_beside, sizeof(g_beside), "%s" SEP "moderation.ini", g_program);
    snprintf(g_in_data, sizeof(g_in_data), "%s" SEP "moderation.ini", g_data);
    snprintf(missing, sizeof(missing), "%s" SEP "not-there", argv[1]);

    expect_beside("", "no variable: beside the program");

    /* The list beside the program stays from the run above. */
    set_data(g_data);
    recomp_moderation_load(g_program);
    expect(recomp_moderation_count() == 0 && !exists(g_in_data),
           "with the variable the list beside the program is not read or copied");
    recomp_moderation_set("account-2", "Another", RECOMP_MOD_IGNORED);
    recomp_moderation_load(g_program);
    expect(exists(g_in_data) && recomp_moderation_is_ignored("account-2"),
           "with the variable: in the data folder");
    set_data("");
    recomp_moderation_load(g_program);
    expect(recomp_moderation_count() == 1 && recomp_moderation_is_blocked("account-1"),
           "and the list beside the program is left as it was");

    /* `data` is there and writable from here: refused for not being absolute. */
    expect_beside("data", "a relative value: beside the program");
    expect_beside("." SEP "data", "a relative value with ./: beside the program");
    expect_beside(missing, "a folder that is not there: beside the program");

    remove(g_beside);
    remove(g_in_data);
    return fails ? 1 : 0;
}
