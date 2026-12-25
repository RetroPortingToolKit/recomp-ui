#include "launcher_file_types.h"
#include <assert.h>

static int split(const char* list, char got[8][32]) {
    int n = 0;
    while (n < 8 && launcher_next_file_pattern(&list, got[n], 32)) ++n;
    return n;
}

int main(void) {
    char got[8][32];
    /* A mod's list written with semicolons used to arrive as one glob that
     * matched nothing, so the picker refused every file. */
    assert(split("*.cue;*.bin;*.iso;*.chd", got) == 4);
    assert(!strcmp(got[0], "*.cue") && !strcmp(got[3], "*.chd"));
    assert(split(" *.z64 , *.v64;;*.n64 ; ", got) == 3);
    assert(!strcmp(got[0], "*.z64") && !strcmp(got[1], "*.v64") && !strcmp(got[2], "*.n64"));
    assert(split("My Game.cue", got) == 1 && !strcmp(got[0], "My Game.cue"));
    assert(split("", got) == 0 && split(NULL, got) == 0 && split(" ; ,", got) == 0);
    char text[768];
    const char* genesis[] = {"*.bin", "*.md", "*.gen", "*.68k", "*.68K"};
    launcher_file_types_text(genesis, 5, text, sizeof(text));
    assert(!strcmp(text, ".bin, .md, .gen, .68k"));
    launcher_file_filter_label("Genesis ROM", genesis, 5, text, sizeof(text));
    assert(!strcmp(text, "Genesis ROM (.bin, .md, .gen, .68k)"));
    const char* disc[] = {"*.cue"};
    launcher_file_types_text(disc, 1, text, sizeof(text));
    assert(!strcmp(text, ".cue"));
    const char* permissive[] = {"*.bin", "*"};
    launcher_file_types_text(permissive, 2, text, sizeof(text));
    assert(!strcmp(text, ".bin (other filenames also shown)"));
    launcher_file_types_text(NULL, 0, text, sizeof(text));
    assert(!strcmp(text, "Any file"));
    char tiny[3] = {'x', 'x', 'x'};
    launcher_file_types_text(genesis, 5, tiny, sizeof(tiny));
    assert(tiny[2] == '\0');
    launcher_file_types_text(genesis, 5, NULL, 0);
    return 0;
}
