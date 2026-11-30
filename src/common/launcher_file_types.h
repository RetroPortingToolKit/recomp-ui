#ifndef RECOMP_LAUNCHER_FILE_TYPES_H
#define RECOMP_LAUNCHER_FILE_TYPES_H

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* Describe the actual picker filter, including providers that also accept
 * other filenames. Shared by native dialogs and the in-app file controls. */
static inline void launcher_file_types_text(const char* const* patterns,
                                            int count, char* out, size_t cap) {
    int any = !patterns || count <= 0;
    if (!out || !cap) return;
    out[0] = '\0';
    for (int i = 0; patterns && i < count; ++i) {
        const char* p = patterns[i];
        if (!p || !*p) continue;
        if (!strcmp(p, "*") || !strcmp(p, "*.*")) { any = 1; continue; }
        int duplicate = 0;
        for (int j = 0; j < i; ++j) {
            const char* a = p;
            const char* b = patterns[j];
            if (!b) continue;
            while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
            if (!*a && !*b) { duplicate = 1; break; }
        }
        if (duplicate) continue;
        if (p[0] == '*' && p[1] == '.') ++p;
        size_t used = strlen(out);
        snprintf(out + used, cap - used, "%s%s", used ? ", " : "", p);
    }
    size_t used = strlen(out);
    if (!used) snprintf(out, cap, "%s", "Any file");
    else if (any) snprintf(out + used, cap - used, "%s", " (other filenames also shown)");
}

static inline void launcher_file_filter_label(const char* description,
                                              const char* const* patterns,
                                              int count, char* out, size_t cap) {
    char types[512];
    launcher_file_types_text(patterns, count, types, sizeof(types));
    if (!out || !cap) return;
    if (description && *description)
        snprintf(out, cap, "%s (%s)", description, types);
    else
        snprintf(out, cap, "%s", types);
}

#endif
