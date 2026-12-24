/* The scale the last session really ran at, as the game's engine reports it.
 *
 * A host names a file (RecompLauncherCGameInfo.render_status_path) that its
 * engine writes during and at the end of each session: plain UTF-8
 * "key=value" lines, '#' comments, unknown keys ignored, so any engine can
 * write it and the launcher needs no knowledge of one:
 *
 *   format=1
 *   requested=6          render scale asked for (a multiple of native)
 *   ran_at=1             scale being drawn (at the end: the one it ended at);
 *                        1 is native, 0 not yet known
 *   state=refused        starting | as_requested | reduced | refused | unavailable
 *   reason=the picture's readback timed out
 *   refusals=1           refusals this session
 *   native_seconds=12.1  time those refusals kept the picture at native
 *   session=ended        running | ended
 *
 * The launcher reads it when its window opens (launcher_model.c, which owns
 * the UTF-8 file open) and shows one line by the scale
 * row: nothing when the session ran as asked (or the file is missing, from
 * another format, or unreadable), otherwise what really happened. Header-only
 * so every target that compiles launcher_model.c gets it without new sources.
 */
#ifndef LAUNCHER_RENDER_STATUS_H
#define LAUNCHER_RENDER_STATUS_H

#include <stdio.h>   /* snprintf */
#include <stdlib.h>
#include <string.h>

typedef struct LauncherRenderStatus {
    int format;
    int requested;
    int ran_at;
    char state[24];
    char reason[160];
    int refusals;
    double native_seconds;
    int ended;
} LauncherRenderStatus;

static void lrs_copy(char* dst, size_t cap, const char* src) {
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* Parse the file's text. Returns 1 when it is a format-1 status with a
 * requested scale, else 0 (and *out says nothing). */
static int launcher_render_status_parse(const char* text, LauncherRenderStatus* out) {
    memset(out, 0, sizeof(*out));
    if (!text) return 0;
    const char* p = text;
    while (*p) {
        const char* end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char line[256];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = 0;
        if (len && line[len - 1] == '\r') line[--len] = 0;
        char* eq = strchr(line, '=');
        if (line[0] != '#' && eq) {
            *eq = 0;
            const char* key = line;
            const char* value = eq + 1;
            if (!strcmp(key, "format")) out->format = atoi(value);
            else if (!strcmp(key, "requested")) out->requested = atoi(value);
            else if (!strcmp(key, "ran_at")) out->ran_at = atoi(value);
            else if (!strcmp(key, "state")) lrs_copy(out->state, sizeof(out->state), value);
            else if (!strcmp(key, "reason")) lrs_copy(out->reason, sizeof(out->reason), value);
            else if (!strcmp(key, "refusals")) out->refusals = atoi(value);
            else if (!strcmp(key, "native_seconds")) out->native_seconds = atof(value);
            else if (!strcmp(key, "session")) out->ended = !strcmp(value, "ended");
        }
        if (!end) break;
        p = end + 1;
    }
    if (out->format != 1 || out->requested < 1 || out->requested > 64) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    return 1;
}

static void lrs_scale(char* dst, size_t cap, int scale) {
    if (scale <= 1) snprintf(dst, cap, "native 1x");
    else snprintf(dst, cap, "%dx", scale);
}

/* The line to show, or "" when there is nothing to say. `in_session`: the
 * launcher was opened from the running game ("This session" rather than
 * "Last session"). */
static void launcher_render_status_line(const LauncherRenderStatus* s, int in_session,
                                        char* out, size_t cap) {
    if (!cap) return;
    out[0] = 0;
    if (s->format != 1) return;
    const char* when = in_session ? "This session" : "Last session";
    char ran[24], why[176];
    lrs_scale(ran, sizeof(ran), s->ran_at);
    why[0] = 0;
    if (!strcmp(s->state, "refused") || !strcmp(s->state, "unavailable")) {
        snprintf(why, sizeof(why), " (%s%s%s)", s->state, s->reason[0] ? ": " : "", s->reason);
        snprintf(out, cap, "%s: %dx requested, ran at %s%s", when, s->requested, ran, why);
    } else if (!strcmp(s->state, "reduced")) {
        if (s->reason[0]) snprintf(why, sizeof(why), " (%s)", s->reason);
        snprintf(out, cap, "%s: %dx of %dx requested%s", when, s->ran_at, s->requested, why);
    } else if (!strcmp(s->state, "as_requested") && s->refusals > 0) {
        if (s->reason[0]) snprintf(why, sizeof(why), "; refused: %s", s->reason);
        snprintf(out, cap, "%s: %dx, but %.1f s at native 1x (%d refusal%s%s)", when,
                 s->requested, s->native_seconds, s->refusals, s->refusals == 1 ? "" : "s", why);
    }
    /* as_requested without refusals, starting, or an unknown state: nothing. */
}

#endif
