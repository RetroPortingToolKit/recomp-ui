#include "launcher_file_types.h"
#include <assert.h>

int main(void) {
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
