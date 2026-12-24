/* The engine's account of the scale the last session really ran at
 * (GameInfo.render_status_path, launcher_render_status.h).
 *
 * The risks: a session that ran as asked must show nothing (so an earlier
 * refusal never lingers once a clean session has rewritten the file); a
 * missing, foreign or garbled file must show nothing rather than a wrong
 * line; and each real outcome (refused, unavailable, reduced, recovered after
 * refusals) must say what happened, in the launcher's words, from plain keys.
 */
#include "launcher_model.c"

#include <stdio.h>
#include <string.h>

void launcher_binds_set_zapper(int a, int b);
void launcher_binds_set_zapper(int a, int b) { (void)a; (void)b; }

static int fails;
static void ok(int cond, const char* what) {
    printf("  %s  %s\n", cond ? "ok  " : "FAIL", what);
    if (!cond) fails++;
}
static void same(const char* got, const char* want, const char* what) {
    int good = strcmp(got, want) == 0;
    printf("  %s  %s\n", good ? "ok  " : "FAIL", what);
    if (!good) {
        printf("        got:  \"%s\"\n        want: \"%s\"\n", got, want);
        fails++;
    }
}

static const char* line_of(const char* text, int in_session) {
    static char out[256];
    LauncherRenderStatus s;
    out[0] = 0;
    if (launcher_render_status_parse(text, &s)) launcher_render_status_line(&s, in_session, out, sizeof(out));
    return out;
}

int main(void) {
    printf("render status lines:\n");
    same(line_of("# a comment\nformat=1\nrequested=6\nran_at=1\nstate=refused\n"
                 "reason=the picture's readback timed out\nrefusals=1\nnative_seconds=3.0\nsession=ended\n"
                 "updated=1798116623\n", 0),
         "Last session: 6x requested, ran at native 1x (refused: the picture's readback timed out)",
         "refused at the end");
    same(line_of("format=1\r\nrequested=6\r\nran_at=1\r\nstate=refused\r\nreason=forced by a debug control\r\n", 1),
         "This session: 6x requested, ran at native 1x (refused: forced by a debug control)",
         "CRLF lines; opened from the running game");
    same(line_of("format=1\nrequested=6\nran_at=3\nstate=reduced\nreason=GPU memory limits\n", 0),
         "Last session: 3x of 6x requested (GPU memory limits)", "reduced");
    same(line_of("format=1\nrequested=4\nran_at=1\nstate=unavailable\nreason=no GPU renderer drew the upscaled picture\n", 0),
         "Last session: 4x requested, ran at native 1x (unavailable: no GPU renderer drew the upscaled picture)",
         "unavailable");
    same(line_of("format=1\nrequested=6\nran_at=6\nstate=as_requested\nreason=forced by a debug control\n"
                 "refusals=1\nnative_seconds=12.1\nsession=ended\n", 0),
         "Last session: 6x, but 12.1 s at native 1x (1 refusal; refused: forced by a debug control)",
         "recovered after a refusal");
    same(line_of("format=1\nrequested=6\nran_at=6\nstate=as_requested\nreason=\nrefusals=0\nnative_seconds=0.0\n"
                 "session=ended\n", 0), "", "ran as asked: nothing");
    same(line_of("format=1\nrequested=1\nran_at=1\nstate=as_requested\n", 0), "", "native asked: nothing");
    same(line_of("format=1\nrequested=6\nran_at=0\nstate=starting\nsession=running\n", 0), "",
         "never got going: nothing");
    same(line_of("format=2\nrequested=6\nran_at=1\nstate=refused\n", 0), "", "another format: nothing");
    same(line_of("requested=6\nran_at=1\nstate=refused\n", 0), "", "no format line: nothing");
    same(line_of("format=1\nstate=refused\n", 0), "", "no requested scale: nothing");
    same(line_of("\x01\x02garbage without lines", 0), "", "garbage: nothing");
    same(line_of("format=1\nrequested=6\nran_at=1\nstate=dancing\n", 0), "", "unknown state: nothing");

    printf("model:\n");
    static LauncherModel m;
    memset(&m, 0, sizeof(m));
    launcher_model_load_render_status(&m, NULL);
    same(launcher_model_render_status(&m), "", "no path: nothing");
    char path[512];
    const char* tmp = getenv("TEMP");
    if (!tmp) tmp = getenv("TMPDIR");
    if (!tmp) tmp = ".";
    snprintf(path, sizeof(path), "%s/recomp-ui-render-status-test.txt", tmp);
    remove(path);
    launcher_model_load_render_status(&m, path);
    same(launcher_model_render_status(&m), "", "missing file: nothing");
    FILE* f = fopen(path, "wb");
    ok(f != NULL, "scratch file");
    if (f) {
        fputs("format=1\nrequested=8\nran_at=1\nstate=refused\nreason=the picture's resolve timed out\n", f);
        fclose(f);
    }
    launcher_model_load_render_status(&m, path);
    same(launcher_model_render_status(&m),
         "Last session: 8x requested, ran at native 1x (refused: the picture's resolve timed out)",
         "the file's line");
    /* A later clean session rewrites the file; the next launcher says nothing. */
    f = fopen(path, "wb");
    if (f) {
        fputs("format=1\nrequested=8\nran_at=8\nstate=as_requested\nrefusals=0\nsession=ended\n", f);
        fclose(f);
    }
    launcher_model_load_render_status(&m, path);
    same(launcher_model_render_status(&m), "", "a clean session replaces it: nothing");
    remove(path);

    printf(fails ? "FAILED: %d\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
