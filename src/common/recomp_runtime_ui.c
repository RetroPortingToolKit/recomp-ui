#include "recomp_runtime_ui_internal.h"
#include "launcher_theme.h"
#include "launcher_theme_overrides.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same_text(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    return strcmp(a, b) == 0;
}

/* Window scale is a windowed-output setting (docs/RUNTIME_UI.md): once the
 * menu's fullscreen row reads borderless or exclusive, that row is inert. */
static int fullscreen_active(const RecompRuntimeUi *ui) {
    if (!ui->config.callbacks.get_value) return 0;
    for (size_t i = 0; i < ui->config.item_count; ++i) {
        const RecompRuntimeUiItem *f = &ui->config.items[i];
        int value = 0;
        if (f->key && strcmp(f->key, RECOMP_RUNTIME_UI_KEY_FULLSCREEN) == 0)
            return ui->config.callbacks.get_value(ui->config.callbacks.context, f, &value) &&
                   value != 0;
    }
    return 0;
}

int recomp_runtime_ui_item_enabled(const RecompRuntimeUi *ui,
                                   const RecompRuntimeUiItem *item) {
    if (item && item->key && strcmp(item->key, RECOMP_RUNTIME_UI_KEY_WINDOW_SCALE) == 0 &&
        fullscreen_active(ui))
        return 0;
    if (!ui->config.callbacks.is_enabled) return 1;
    return ui->config.callbacks.is_enabled(ui->config.callbacks.context, item) != 0;
}

size_t recomp_runtime_ui_section_item_count(const RecompRuntimeUi *ui,
                                            size_t section) {
    size_t count = 0;
    if (!ui || section >= ui->section_count) return 0;
    for (size_t i = 0; i < ui->config.item_count; ++i)
        if (same_text(ui->config.items[i].section, ui->sections[section])) ++count;
    return count;
}

const RecompRuntimeUiItem *recomp_runtime_ui_section_item(
    const RecompRuntimeUi *ui, size_t section, size_t row) {
    size_t found = 0;
    if (!ui || section >= ui->section_count) return NULL;
    for (size_t i = 0; i < ui->config.item_count; ++i) {
        if (!same_text(ui->config.items[i].section, ui->sections[section])) continue;
        if (found++ == row) return &ui->config.items[i];
    }
    return NULL;
}

/* Every status write withdraws a pending confirmation: its prompt is gone. */
static void show_status(RecompRuntimeUi *ui, const char *text, unsigned frames) {
    snprintf(ui->status, sizeof(ui->status), "%s", text);
    ui->status_frames = ui->status[0] ? frames : 0;
    ui->status_frame_fraction = 0.0f;
    ui->confirm_item = NULL;
}

/* ---- nested pages -------------------------------------------------------- */

/* An item's page path; NULL for a malformed one (a leading or trailing '/' or
 * an empty component such as "A//B"), which is left out of the menu entirely
 * rather than producing an unnamed or unreachable row. */
static const char *item_path(const RecompRuntimeUiItem *item) {
    const char *path = item->section && *item->section ? item->section : "Settings";
    if (*path == '/') return NULL;
    for (const char *p = path; *p; ++p)
        if (*p == '/' && (p[1] == '/' || p[1] == '\0')) return NULL;
    return path;
}

static size_t first_component_len(const char *path) {
    const char *slash = strchr(path, '/');
    return slash ? (size_t)(slash - path) : strlen(path);
}

/* Full path of the open page: "<section>" or "<section>/<page>". */
static void open_page_path(const RecompRuntimeUi *ui, char *out, size_t size) {
    if (!ui->page[0]) snprintf(out, size, "%s", ui->sections[ui->section_index]);
    else snprintf(out, size, "%s/%s", ui->sections[ui->section_index], ui->page);
}

/* 1: path is the page itself. 2: path is below it (*rest = what follows the
 * page and its '/'). 0: unrelated. */
static int path_relation(const char *path, const char *page, const char **rest) {
    if (!path) return 0;
    const size_t n = strlen(page);
    if (strncmp(path, page, n) != 0) return 0;
    if (path[n] == '\0') return 1;
    if (path[n] == '/' && path[n + 1]) { *rest = path + n + 1; return 2; }
    return 0;
}

/* Walk the open page's rows in order. Returns the row count, or stops at
 * `want` and fills item/folder for it. */
static size_t page_walk(const RecompRuntimeUi *ui, size_t want,
                        const RecompRuntimeUiItem **item_out,
                        const char **folder_out, size_t *folder_len_out) {
    char page[256];
    size_t row = 0;
    if (!ui || ui->section_index >= ui->section_count) return 0;
    open_page_path(ui, page, sizeof(page));
    for (size_t i = 0; i < ui->config.item_count; ++i) {
        const char *rest = NULL;
        const int rel = path_relation(item_path(&ui->config.items[i]), page, &rest);
        if (rel == 0) continue;
        size_t folder_len = 0;
        if (rel == 2) {
            /* One folder row per next component, at its first appearance. */
            folder_len = first_component_len(rest);
            int seen = 0;
            for (size_t j = 0; j < i && !seen; ++j) {
                const char *prev = NULL;
                if (path_relation(item_path(&ui->config.items[j]), page, &prev) == 2 &&
                    first_component_len(prev) == folder_len &&
                    strncmp(prev, rest, folder_len) == 0)
                    seen = 1;
            }
            if (seen) continue;
        }
        if (row == want) {
            if (item_out) *item_out = rel == 1 ? &ui->config.items[i] : NULL;
            if (folder_out) *folder_out = rel == 2 ? rest : NULL;
            if (folder_len_out) *folder_len_out = folder_len;
            return row;
        }
        ++row;
    }
    return row;
}

size_t recomp_runtime_ui_page_entry_count(const RecompRuntimeUi *ui) {
    return page_walk(ui, (size_t)-1, NULL, NULL, NULL);
}

const RecompRuntimeUiItem *recomp_runtime_ui_page_entry(
    const RecompRuntimeUi *ui, size_t row, char *folder_out, size_t folder_size) {
    const RecompRuntimeUiItem *item = NULL;
    const char *folder = NULL;
    size_t folder_len = 0;
    if (folder_out && folder_size) folder_out[0] = '\0';
    if (row >= recomp_runtime_ui_page_entry_count(ui)) return NULL;
    page_walk(ui, row, &item, &folder, &folder_len);
    if (folder && folder_out && folder_size) {
        if (folder_len >= folder_size) folder_len = folder_size - 1;
        memcpy(folder_out, folder, folder_len);
        folder_out[folder_len] = '\0';
    }
    return item;
}

/* Whether `row` of the open page may take the selection. Folder rows always
 * can; item rows can unless the host opted into skipping disabled ones. */
static int row_selectable(const RecompRuntimeUi *ui, size_t row) {
    if (!(ui->config.navigation_flags & RECOMP_RUNTIME_UI_NAVIGATION_SKIP_DISABLED))
        return 1;
    const RecompRuntimeUiItem *item = recomp_runtime_ui_page_entry(ui, row, NULL, 0);
    return !item || recomp_runtime_ui_item_enabled(ui, item);
}

/* A freshly opened page starts on its first row that can take the selection. */
static void select_first_row(RecompRuntimeUi *ui) {
    const size_t count = recomp_runtime_ui_page_entry_count(ui);
    ui->row_index = 0;
    for (size_t row = 0; row < count; ++row)
        if (row_selectable(ui, row)) { ui->row_index = row; return; }
}

int recomp_runtime_ui_enter_folder(RecompRuntimeUi *ui, size_t row) {
    if (!ui || ui->page_depth >= RECOMP_RUNTIME_UI_MAX_DEPTH) return 0;
    const char *name = NULL;
    size_t name_len = 0;
    page_walk(ui, row, NULL, &name, &name_len);
    if (!name || !name_len) return 0;
    const size_t used = strlen(ui->page);
    const size_t need = name_len + (used ? 1 : 0);
    if (used + need >= sizeof(ui->page)) return 0;
    ui->row_stack[ui->page_depth++] = row;
    size_t at = used;
    if (used) ui->page[at++] = '/';
    memcpy(ui->page + at, name, name_len);
    ui->page[at + name_len] = '\0';
    select_first_row(ui);
    return 1;
}

int recomp_runtime_ui_leave_folder(RecompRuntimeUi *ui) {
    if (!ui || !ui->page[0]) return 0;
    char *slash = strrchr(ui->page, '/');
    if (slash) *slash = '\0';
    else ui->page[0] = '\0';
    ui->row_index = ui->page_depth ? ui->row_stack[--ui->page_depth] : 0;
    return 1;
}

void recomp_runtime_ui_page_title(const RecompRuntimeUi *ui, char *out,
                                  size_t out_size) {
    if (!out || !out_size) return;
    out[0] = '\0';
    if (!ui || ui->section_index >= ui->section_count) return;
    char path[256];
    open_page_path(ui, path, sizeof(path));
    size_t o = 0;
    for (const char *p = path; *p && o + 4 < out_size; ++p) {
        if (*p == '/') { memcpy(out + o, " > ", 3); o += 3; }
        else out[o++] = *p;
    }
    out[o] = '\0';
}

static void reset_page(RecompRuntimeUi *ui) {
    ui->page[0] = '\0';
    ui->page_depth = 0;
}

static void visibility(RecompRuntimeUi *ui, int open) {
    if (!ui || ui->open == open) return;
    ui->pointer_down = 0;
    ui->open = open;
    if (!open) { ui->in_section = 0; reset_page(ui); }
    if (ui->config.callbacks.visibility_changed)
        ui->config.callbacks.visibility_changed(ui->config.callbacks.context, open);
}

RecompRuntimeUi *recomp_runtime_ui_create(const RecompRuntimeUiConfig *config) {
    if (!config || !config->items || config->item_count == 0) return NULL;
    RecompRuntimeUi *ui = (RecompRuntimeUi *)calloc(1, sizeof(*ui));
    if (!ui) return NULL;
    ui->config = *config;
    ui->dim = RECOMP_RUNTIME_UI_DEFAULT_DIM;
    ui->opacity = 1.0f;
    ui->sections = (const char **)calloc(config->item_count, sizeof(*ui->sections));
    if (!ui->sections) {
        free(ui);
        return NULL;
    }
    /* Top-level sections are the first path components, in first-seen order. */
    for (size_t i = 0; i < config->item_count; ++i) {
        const char *path = item_path(&config->items[i]);
        if (!path) continue;
        const size_t len = first_component_len(path);
        int known = 0;
        for (size_t j = 0; j < ui->section_count && !known; ++j)
            if (strlen(ui->sections[j]) == len && strncmp(ui->sections[j], path, len) == 0)
                known = 1;
        if (known) continue;
        char *name = (char *)malloc(len + 1);
        if (!name) continue;
        memcpy(name, path, len);
        name[len] = '\0';
        ui->sections[ui->section_count++] = name;
    }
    return ui;
}

void recomp_runtime_ui_destroy(RecompRuntimeUi *ui) {
    if (!ui) return;
    if (ui->open && ui->config.callbacks.visibility_changed)
        ui->config.callbacks.visibility_changed(ui->config.callbacks.context, 0);
    for (size_t i = 0; i < ui->section_count; ++i) free((void *)ui->sections[i]);
    free(ui->sections);
    free(ui->owned_items);
    free(ui->owned_view_choices);
    free(ui->owned_view_values);
    free(ui->owned_confirm_prompts);
    free(ui);
}

int recomp_runtime_ui_is_open(const RecompRuntimeUi *ui) {
    return ui && ui->open;
}

void recomp_runtime_ui_open(RecompRuntimeUi *ui) {
    if (!ui) return;
    ui->in_section = 0;
    ui->row_index = 0;
    reset_page(ui);
    visibility(ui, 1);
}

void recomp_runtime_ui_close(RecompRuntimeUi *ui) {
    /* Abandon any in-progress edit, so reopening never resumes a stale buffer
     * and wants_text_input cannot stay stuck on with the menu shut. A pending
     * "press again" goes too: reopening must not leave one press from quitting. */
    if (ui) {
        ui->editing_text = 0;
        if (ui->confirm_item) show_status(ui, "", 0);
    }
    visibility(ui, 0);
}

static size_t wrap_index(size_t current, int delta, size_t count) {
    if (count == 0) return 0;
    if (delta < 0) return current == 0 ? count - 1 : current - 1;
    return current + 1 >= count ? 0 : current + 1;
}

int recomp_runtime_ui_current_value(RecompRuntimeUi *ui,
                                    const RecompRuntimeUiItem *item,
                                    int *value) {
    if (!ui->config.callbacks.get_value || !value) return 0;
    return ui->config.callbacks.get_value(ui->config.callbacks.context,
                                          item, value) != 0;
}

static void accepted_change(RecompRuntimeUi *ui, const char *status) {
    show_status(ui, status ? status : "Applied", 90);
    if (ui->config.callbacks.save)
        ui->config.callbacks.save(ui->config.callbacks.context);
}

static void accepted_action(RecompRuntimeUi *ui) {
    show_status(ui, "Done", 90);
}

/* Items always come from config.items, which are owned_items when the
 * standard builder made the menu. */
static const char *owned_confirm_prompt(const RecompRuntimeUi *ui,
                                        const RecompRuntimeUiItem *item) {
    if (!ui->owned_confirm_prompts) return NULL;
    return ui->owned_confirm_prompts[item - ui->config.items];
}

void recomp_runtime_ui_adjust_current(RecompRuntimeUi *ui, int direction,
                                      int activate, int repeat) {
    char folder[96];
    const RecompRuntimeUiItem *item = recomp_runtime_ui_page_entry(
        ui, ui->row_index, folder, sizeof(folder));
    if (!item) {
        /* A folder row opens on accept; left/right do nothing. */
        if (folder[0] && activate && !repeat)
            recomp_runtime_ui_enter_folder(ui, ui->row_index);
        return;
    }
    if (!recomp_runtime_ui_item_enabled(ui, item)) return;
    if (item->type == RECOMP_RUNTIME_UI_INFO) return;  /* read-only */
    if (item->type == RECOMP_RUNTIME_UI_ACTION) {
        if (!activate || repeat || !ui->config.callbacks.run_action) return;
        const char *prompt = owned_confirm_prompt(ui, item);
        if (prompt && !recomp_runtime_ui_confirm(ui, item, prompt)) return;
        if (ui->config.callbacks.run_action(ui->config.callbacks.context, item))
            accepted_action(ui);
        return;
    }
    if (item->type == RECOMP_RUNTIME_UI_TEXT) {
        /* Activation opens the editor; the backend drives it from there. */
        if (!activate || repeat) return;
        recomp_runtime_ui_current_text(ui, item, ui->edit_buffer,
                                       sizeof(ui->edit_buffer));
        ui->editing_text = 1;
        return;
    }
    if (!ui->config.callbacks.set_value) return;
    int value = 0;
    if (!recomp_runtime_ui_current_value(ui, item, &value)) return;
    int next = value;
    if (item->type == RECOMP_RUNTIME_UI_BOOL) {
        if (repeat) return;
        next = !value;
    } else if (item->type == RECOMP_RUNTIME_UI_CHOICE) {
        int count = item->choice_count ? (int)item->choice_count
                                       : item->maximum - item->minimum + 1;
        if (count <= 0) return;
        int base = value - item->minimum;
        if (item->choice_values) {
            base = 0;
            for (int i = 0; i < count; ++i)
                if (item->choice_values[i] == value) { base = i; break; }
        }
        int delta = direction < 0 ? -1 : 1;
        base = (base + delta + count) % count;
        next = item->choice_values ? item->choice_values[base]
                                   : item->minimum + base;
    } else {
        int step = item->step > 0 ? item->step : 1;
        next = value + (direction < 0 ? -step : step);
        if (next < item->minimum) next = item->minimum;
        if (next > item->maximum) next = item->maximum;
    }
    if (next != value && ui->config.callbacks.set_value(
            ui->config.callbacks.context, item, next))
        accepted_change(ui, "Saved");
}

void recomp_runtime_ui_current_text(RecompRuntimeUi *ui,
                                    const RecompRuntimeUiItem *item, char *buf,
                                    size_t buf_size) {
    if (!buf || buf_size == 0) return;
    buf[0] = '\0';
    if (!ui || !item || !ui->config.callbacks.get_text) return;
    if (!ui->config.callbacks.get_text(ui->config.callbacks.context, item, buf,
                                       buf_size))
        buf[0] = '\0';
    buf[buf_size - 1] = '\0';
}

int recomp_runtime_ui_commit_text(RecompRuntimeUi *ui,
                                  const RecompRuntimeUiItem *item,
                                  const char *value) {
    if (!ui || !item || !value || !ui->config.callbacks.set_text) return 0;
    if (!ui->config.callbacks.set_text(ui->config.callbacks.context, item,
                                       value))
        return 0;
    accepted_change(ui, "Saved");
    return 1;
}

int recomp_runtime_ui_wants_text_input(const RecompRuntimeUi *ui) {
    return (ui && ui->open && ui->editing_text) ? 1 : 0;
}

static float clamp01(float v) {
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

void recomp_runtime_ui_set_backdrop(RecompRuntimeUi *ui, float dim, float opacity) {
    if (!ui) return;
    ui->dim = clamp01(dim);
    ui->opacity = clamp01(opacity);
}

void recomp_runtime_ui_set_status(RecompRuntimeUi *ui, const char *text) {
    if (!ui) return;
    show_status(ui, text ? text : "", 180);
}

int recomp_runtime_ui_confirm(RecompRuntimeUi *ui,
                              const RecompRuntimeUiItem *item,
                              const char *prompt) {
    if (!ui || !item) return 0;
    /* The prompt still showing is the window: status_frames runs down only
     * while a presentation draws the open menu. */
    if (ui->confirm_item && ui->status_frames &&
        same_text(ui->confirm_item->key, item->key)) {
        ui->confirm_item = NULL;
        return 1;
    }
    show_status(ui, prompt ? prompt : "Press again to confirm", 180);
    ui->confirm_item = item;
    return 0;
}

void recomp_runtime_ui_set_toast(RecompRuntimeUi *ui, const char *title, const char *body) {
    if (!ui) return;
    snprintf(ui->toast_title, sizeof(ui->toast_title), "%s", title ? title : "");
    snprintf(ui->toast_body, sizeof(ui->toast_body), "%s", body ? body : "");
}

int recomp_runtime_ui_toast_visible(const RecompRuntimeUi *ui) {
    return ui && (ui->toast_title[0] || ui->toast_body[0]);
}

void recomp_runtime_ui_enter_section(RecompRuntimeUi *ui, size_t section) {
    if (!ui || section >= ui->section_count) return;
    ui->section_index = section;
    ui->in_section = 1;
    reset_page(ui);
    select_first_row(ui);
}

int recomp_runtime_ui_open_section(RecompRuntimeUi *ui, const char *section) {
    if (!ui || !section) return 0;
    for (size_t i = 0; i < ui->section_count; ++i) {
        if (!same_text(ui->sections[i], section)) continue;
        recomp_runtime_ui_open(ui);
        recomp_runtime_ui_enter_section(ui, i);
        return 1;
    }
    return 0;
}

void recomp_runtime_ui_leave_section(RecompRuntimeUi *ui) {
    if (!ui) return;
    ui->in_section = 0;
    ui->row_index = 0;
    reset_page(ui);
}

int recomp_runtime_ui_handle_input(RecompRuntimeUi *ui,
                                   RecompRuntimeUiInput input,
                                   int pressed, int repeat) {
    if (!ui) return 0;
    ui->pointer_down = 0;
    if (!ui->open) {
        if (pressed && !repeat && input == RECOMP_RUNTIME_UI_INPUT_TOGGLE) {
            recomp_runtime_ui_open(ui);
            return 1;
        }
        return 0;
    }
    if (!pressed) return 1;
    if (input == RECOMP_RUNTIME_UI_INPUT_TOGGLE) {
        if (!repeat) recomp_runtime_ui_close(ui);
        return 1;
    }
    if (input == RECOMP_RUNTIME_UI_INPUT_BACK) {
        if (!repeat) {
            if (ui->in_section) {
                if (!recomp_runtime_ui_leave_folder(ui))
                    recomp_runtime_ui_leave_section(ui);
            } else {
                recomp_runtime_ui_close(ui);
            }
        }
        return 1;
    }
    if (input == RECOMP_RUNTIME_UI_INPUT_UP ||
        input == RECOMP_RUNTIME_UI_INPUT_DOWN) {
        int delta = input == RECOMP_RUNTIME_UI_INPUT_UP ? -1 : 1;
        if (!ui->in_section) {
            ui->section_index = wrap_index(ui->section_index, delta,
                                           ui->section_count);
            return 1;
        }
        size_t count = recomp_runtime_ui_page_entry_count(ui);
        size_t row = ui->row_index;
        for (size_t step = 0; step < count; ++step) {
            row = wrap_index(row, delta, count);
            if (row_selectable(ui, row)) { ui->row_index = row; break; }
        }
        return 1;
    }
    if (input == RECOMP_RUNTIME_UI_INPUT_ACCEPT) {
        if (!ui->in_section) {
            if (!repeat) {
                recomp_runtime_ui_enter_section(ui, ui->section_index);
            }
        } else {
            recomp_runtime_ui_adjust_current(ui, 1, 1, repeat);
        }
        return 1;
    }
    if (input == RECOMP_RUNTIME_UI_INPUT_LEFT ||
        input == RECOMP_RUNTIME_UI_INPUT_RIGHT) {
        if (ui->in_section)
            recomp_runtime_ui_adjust_current(ui,
                           input == RECOMP_RUNTIME_UI_INPUT_LEFT ? -1 : 1,
                           0, repeat);
        return 1;
    }
    return 1;
}

#define GLYPH(a,b,c,d,e,f,g) \
    ((uint64_t)(a) | ((uint64_t)(b) << 5) | ((uint64_t)(c) << 10) | \
     ((uint64_t)(d) << 15) | ((uint64_t)(e) << 20) | \
     ((uint64_t)(f) << 25) | ((uint64_t)(g) << 30))

static uint64_t glyph_bits(unsigned char c) {
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
    switch (c) {
    case 'A': return GLYPH(14,17,17,31,17,17,17);
    case 'B': return GLYPH(30,17,17,30,17,17,30);
    case 'C': return GLYPH(14,17,16,16,16,17,14);
    case 'D': return GLYPH(30,17,17,17,17,17,30);
    case 'E': return GLYPH(31,16,16,30,16,16,31);
    case 'F': return GLYPH(31,16,16,30,16,16,16);
    case 'G': return GLYPH(14,17,16,23,17,17,15);
    case 'H': return GLYPH(17,17,17,31,17,17,17);
    case 'I': return GLYPH(14,4,4,4,4,4,14);
    case 'J': return GLYPH(7,2,2,2,18,18,12);
    case 'K': return GLYPH(17,18,20,24,20,18,17);
    case 'L': return GLYPH(16,16,16,16,16,16,31);
    case 'M': return GLYPH(17,27,21,21,17,17,17);
    case 'N': return GLYPH(17,25,21,19,17,17,17);
    case 'O': return GLYPH(14,17,17,17,17,17,14);
    case 'P': return GLYPH(30,17,17,30,16,16,16);
    case 'Q': return GLYPH(14,17,17,17,21,18,13);
    case 'R': return GLYPH(30,17,17,30,20,18,17);
    case 'S': return GLYPH(15,16,16,14,1,1,30);
    case 'T': return GLYPH(31,4,4,4,4,4,4);
    case 'U': return GLYPH(17,17,17,17,17,17,14);
    case 'V': return GLYPH(17,17,17,17,17,10,4);
    case 'W': return GLYPH(17,17,17,21,21,21,10);
    case 'X': return GLYPH(17,17,10,4,10,17,17);
    case 'Y': return GLYPH(17,17,10,4,4,4,4);
    case 'Z': return GLYPH(31,1,2,4,8,16,31);
    case '0': return GLYPH(14,17,19,21,25,17,14);
    case '1': return GLYPH(4,12,4,4,4,4,14);
    case '2': return GLYPH(14,17,1,2,4,8,31);
    case '3': return GLYPH(30,1,1,14,1,1,30);
    case '4': return GLYPH(2,6,10,18,31,2,2);
    case '5': return GLYPH(31,16,16,30,1,1,30);
    case '6': return GLYPH(14,16,16,30,17,17,14);
    case '7': return GLYPH(31,1,2,4,8,8,8);
    case '8': return GLYPH(14,17,17,14,17,17,14);
    case '9': return GLYPH(14,17,17,15,1,1,14);
    case '-': return GLYPH(0,0,0,31,0,0,0);
    case '+': return GLYPH(0,4,4,31,4,4,0);
    case '/': return GLYPH(1,2,2,4,8,8,16);
    case ':': return GLYPH(0,4,4,0,4,4,0);
    case '.': return GLYPH(0,0,0,0,0,6,6);
    case ',': return GLYPH(0,0,0,0,6,6,4);
    case '(': return GLYPH(2,4,8,8,8,4,2);
    case ')': return GLYPH(8,4,2,2,2,4,8);
    case '[': return GLYPH(14,8,8,8,8,8,14);
    case ']': return GLYPH(14,2,2,2,2,2,14);
    case '%': return GLYPH(17,2,4,4,8,16,17);
    case '<': return GLYPH(2,4,8,16,8,4,2);
    case '>': return GLYPH(8,4,2,1,2,4,8);
    case '=': return GLYPH(0,0,31,0,31,0,0);
    case '_': return GLYPH(0,0,0,0,0,0,31);
    case '!': return GLYPH(4,4,4,4,4,0,4);
    case '?': return GLYPH(14,17,1,2,4,0,4);
    case '#': return GLYPH(10,31,10,10,31,10,0);
    case '\'': return GLYPH(4,4,2,0,0,0,0);
    case ' ': return 0;
    default: return GLYPH(14,17,2,4,4,0,4);
    }
}

static uint32_t blend_pixel(uint32_t dst, uint32_t src, unsigned alpha) {
    unsigned dr = (dst >> 16) & 255, dg = (dst >> 8) & 255, db = dst & 255;
    unsigned sr = (src >> 16) & 255, sg = (src >> 8) & 255, sb = src & 255;
    unsigned inv = 255 - alpha;
    return 0xff000000u |
           (((sr * alpha + dr * inv) / 255) << 16) |
           (((sg * alpha + dg * inv) / 255) << 8) |
           ((sb * alpha + db * inv) / 255);
}

static void rect(void *pixels, int width, int height, int pitch, int x, int y,
                 int w, int h, uint32_t color, unsigned alpha) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width) w = width - x;
    if (y + h > height) h = height - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; ++yy) {
        uint32_t *row = (uint32_t *)((unsigned char *)pixels + yy * pitch);
        for (int xx = x; xx < x + w; ++xx)
            row[xx] = alpha == 255 ? (0xff000000u | color)
                                   : blend_pixel(row[xx], color, alpha);
    }
}

static void outline(void *pixels, int width, int height, int pitch, int x, int y,
                    int w, int h, int thickness, uint32_t color) {
    rect(pixels,width,height,pitch,x,y,w,thickness,color,255);
    rect(pixels,width,height,pitch,x,y+h-thickness,w,thickness,color,255);
    rect(pixels,width,height,pitch,x,y,thickness,h,color,255);
    rect(pixels,width,height,pitch,x+w-thickness,y,thickness,h,color,255);
}

static void draw_text(void *pixels, int width, int height, int pitch, int x,
                      int y, int scale, uint32_t color, const char *text,
                      int max_x) {
    if (!text) return;
    int cursor = x;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p >= 0x80) continue;
        if (cursor + 5 * scale > max_x) break;
        uint64_t bits = glyph_bits(*p);
        for (int gy = 0; gy < 7; ++gy) {
            unsigned row = (unsigned)((bits >> (gy * 5)) & 31);
            for (int gx = 0; gx < 5; ++gx)
                if (row & (1u << (4 - gx)))
                    rect(pixels,width,height,pitch,cursor+gx*scale,y+gy*scale,
                         scale,scale,color,255);
        }
        cursor += 6 * scale;
    }
}

static int text_width(const char *text, int scale) {
    int count = 0;
    if (!text) return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if (*p < 0x80) ++count;
    return count * 6 * scale;
}

/* Bytes of `text` that hold its first `glyphs` glyphs, and the last space
 * among them (0 if none). */
static size_t glyph_prefix(const char *text, int glyphs, size_t *space) {
    size_t n = 0;
    *space = 0;
    for (; text[n]; ++n) {
        if ((unsigned char)text[n] >= 0x80) continue;
        if (glyphs-- <= 0) break;
        if (text[n] == ' ') *space = n;
    }
    if (text[n] == ' ') *space = n;
    return n;
}

/* Footer text wraps at spaces over up to `lines` rows, `line_h` apart; a word
 * wider than a row is split. Text that still does not fit ends in "...",
 * after the last word that fits, or mid-word if that word fills the row. */
static void draw_text_wrapped(void *pixels, int width, int height, int pitch,
                              int x, int y, int line_h, int lines, int scale,
                              uint32_t color, const char *text, int max_x) {
    const int fit = (max_x - x + scale) / (6 * scale);
    char line[256];
    for (int l = 0; text && l < lines; ++l, y += line_h) {
        while (*text == ' ') ++text;
        if (text_width(text, 1) / 6 <= fit) {
            draw_text(pixels,width,height,pitch,x,y,scale,color,text,max_x);
            return;
        }
        const int last = l == lines - 1;
        size_t space, n = glyph_prefix(text, last ? fit - 3 : fit, &space);
        if (space) n = space;
        if (n > sizeof line - 4) n = sizeof line - 4;
        while (n && text[n - 1] == ' ') --n;
        memcpy(line, text, n);
        strcpy(line + n, last ? "..." : "");
        draw_text(pixels,width,height,pitch,x,y,scale,color,line,max_x);
        text += n;
    }
}

static void item_value(RecompRuntimeUi *ui, const RecompRuntimeUiItem *item,
                       char *out, size_t out_size) {
    if (item->type == RECOMP_RUNTIME_UI_ACTION) {
        snprintf(out, out_size, "%s",
                 item->flags & RECOMP_RUNTIME_UI_ITEM_NO_CHEVRON ? "" : ">");
        return;
    }
    if (item->type == RECOMP_RUNTIME_UI_TEXT ||
        item->type == RECOMP_RUNTIME_UI_INFO) {
        recomp_runtime_ui_current_text(ui, item, out, out_size);
        return;
    }
    int value = 0;
    if (!recomp_runtime_ui_current_value(ui, item, &value)) {
        snprintf(out, out_size, "?");
    } else if (item->type == RECOMP_RUNTIME_UI_BOOL) {
        snprintf(out, out_size, "%s", value ? "On" : "Off");
    } else if (item->type == RECOMP_RUNTIME_UI_CHOICE && item->choices) {
        size_t index = item->choice_count;
        if (item->choice_values) {
            for (size_t i = 0; i < item->choice_count; ++i)
                if (item->choice_values[i] == value) { index = i; break; }
        } else if (value >= item->minimum &&
                   (size_t)(value - item->minimum) < item->choice_count) {
            index = (size_t)(value - item->minimum);
        }
        if (index < item->choice_count)
            snprintf(out, out_size, "%s", item->choices[index]);
        else
            snprintf(out, out_size, "?");
    } else {
        snprintf(out, out_size, "%d", value);
    }
}

size_t recomp_runtime_ui_view_row_count(const RecompRuntimeUi *ui) {
    if (!ui) return 0;
    return ui->in_section ? recomp_runtime_ui_page_entry_count(ui)
                          : ui->section_count;
}

size_t recomp_runtime_ui_view_selected_row(const RecompRuntimeUi *ui) {
    if (!ui) return 0;
    return ui->in_section ? ui->row_index : ui->section_index;
}

int recomp_runtime_ui_view_row(RecompRuntimeUi *ui, size_t row,
                               RecompRuntimeUiRowView *out) {
    if (!ui || !out || row >= recomp_runtime_ui_view_row_count(ui)) return 0;
    memset(out, 0, sizeof(*out));
    out->enabled = 1;
    if (!ui->in_section) {
        snprintf(out->label, sizeof(out->label), "%s", ui->sections[row]);
        return 1;
    }
    const RecompRuntimeUiItem *item = recomp_runtime_ui_page_entry(
        ui, row, out->label, sizeof(out->label));
    if (!item) return 1;  /* a folder row: its name is already the label */
    out->item = item;
    snprintf(out->label, sizeof(out->label), "%s", item->label ? item->label : "");
    out->enabled = recomp_runtime_ui_item_enabled(ui, item);
    if (item->type == RECOMP_RUNTIME_UI_TEXT)
        recomp_runtime_ui_current_text(ui, item, out->value, sizeof(out->value));
    else
        item_value(ui, item, out->value, sizeof(out->value));
    return 1;
}

/* Drawing and pointer input share these exact software-presentation rectangles.
 * The host maps its letterboxed/scaled output into this frame once. */
typedef struct RuntimeRect { int x, y, w, h; } RuntimeRect;
typedef struct RuntimeLayout {
    int scale, pad, touch, header_extra, list_y, footer_y, row_h, visible;
    RuntimeRect panel, footer[4];
    size_t count, first;
} RuntimeLayout;

static RuntimeLayout runtime_layout(const RecompRuntimeUi *ui, int width, int height) {
    RuntimeLayout l = {0};
    l.scale = height / 224; if (l.scale < 1) l.scale = 1;
    const int s = l.scale, margin = 6*s;
    l.pad = 8*s;
    l.touch = !!(ui->config.presentation_flags & RECOMP_RUNTIME_UI_PRESENTATION_TOUCH_FRIENDLY);
    l.panel.w = 244*s;
    if (l.panel.w > width-2*margin) l.panel.w = width-2*margin;
    if (l.panel.w < 1) l.panel.w = 1;
    l.panel.x = (width-l.panel.w)/2; l.panel.y = margin;
    l.panel.h = height-2*margin;
    const char *title = ui->config.title ? ui->config.title : "Settings";
    const char *subtitle = ui->config.subtitle;
    char breadcrumb[256];
    if (ui->in_section && ui->page[0]) {
        recomp_runtime_ui_page_title(ui,breadcrumb,sizeof breadcrumb); subtitle=breadcrumb;
    }
    if (subtitle && subtitle[0] && text_width(title,s)+text_width(subtitle,s)+4*s > l.panel.w-2*l.pad)
        l.header_extra = 10*s;
    l.list_y = l.panel.y+32*s+l.header_extra;
    l.footer_y = l.panel.y+l.panel.h-(l.touch ? 32 : 28)*s;
    l.row_h = (l.touch ? 26 : 15)*s;
    l.visible = (l.footer_y-l.list_y)/l.row_h;
    if (l.visible < 1) l.visible = 1;
    l.count = ui->in_section ? recomp_runtime_ui_page_entry_count(ui) : ui->section_count;
    const size_t selection = ui->in_section ? ui->row_index : ui->section_index;
    if (selection >= (size_t)l.visible) l.first = selection-(size_t)l.visible+1;
    const int gap=4*s, bw=(l.panel.w-2*l.pad-3*gap)/4;
    for(int i=0;i<4;++i)l.footer[i]=(RuntimeRect){l.panel.x+l.pad+i*(bw+gap),l.footer_y+s,bw,22*s};
    return l;
}

static RuntimeRect runtime_row_rect(RuntimeLayout l, int line) {
    return (RuntimeRect){l.panel.x+l.pad/2,l.list_y+line*l.row_h-3*l.scale,l.panel.w-l.pad,l.row_h};
}

static void runtime_value_buttons(RecompRuntimeUi *ui, const RecompRuntimeUiItem *item,
                                  RuntimeLayout l, int line, RuntimeRect *minus, RuntimeRect *plus) {
    char value[96]; item_value(ui,item,value,sizeof value);
    const int s=l.scale, size=22*s;
    *plus=(RuntimeRect){l.panel.x+l.panel.w-l.pad-size,l.list_y+line*l.row_h-s,size,size};
    *minus=(RuntimeRect){plus->x-8*s-text_width(value,s)-size,plus->y,size,size};
}

static int inside(RuntimeRect r,int x,int y) {
    return r.w>0 && r.h>0 && x>=r.x && y>=r.y && x-r.x<r.w && y-r.y<r.h;
}

enum { POINTER_NONE, POINTER_ROW, POINTER_MINUS, POINTER_PLUS,
       POINTER_BACK, POINTER_UP, POINTER_DOWN, POINTER_CLOSE };

static int runtime_pointer_hit(RecompRuntimeUi *ui,RuntimeLayout l,int x,int y,size_t *row) {
    if(!inside(l.panel,x,y))return POINTER_NONE;
    if(l.touch)for(int i=0;i<4;++i)if(inside(l.footer[i],x,y))return POINTER_BACK+i;
    for(int line=0;line<l.visible && l.first+(size_t)line<l.count;++line) {
        if(!inside(runtime_row_rect(l,line),x,y))continue;
        *row=l.first+(size_t)line;
        if(ui->in_section && !row_selectable(ui,*row))return POINTER_NONE;
        const RecompRuntimeUiItem *item=ui->in_section?recomp_runtime_ui_page_entry(ui,*row,NULL,0):NULL;
        if(l.touch && item && item->type<=RECOMP_RUNTIME_UI_CHOICE) {
            RuntimeRect minus,plus;runtime_value_buttons(ui,item,l,line,&minus,&plus);
            if(inside(minus,x,y))return POINTER_MINUS;
            if(inside(plus,x,y))return POINTER_PLUS;
        }
        return POINTER_ROW;
    }
    return POINTER_NONE;
}

int recomp_runtime_ui_handle_pointer(RecompRuntimeUi *ui,int width,int height,int x,int y,int pressed) {
    if(!ui)return 0;
    if(pressed<0 || !ui->open) {ui->pointer_down=0;return ui->open;}
    if(width<=0 || height<=0) {ui->pointer_down=0;return 1;}
    RuntimeLayout l=runtime_layout(ui,width,height);size_t row=0;
    const int target=runtime_pointer_hit(ui,l,x,y,&row);
    if(pressed) {
        if(!ui->pointer_down) {ui->pointer_down=1;ui->pointer_target=target;ui->pointer_row=row;}
        return 1;
    }
    const int activate=ui->pointer_down && target!=POINTER_NONE && target==ui->pointer_target && row==ui->pointer_row;
    ui->pointer_down=0;
    if(!activate)return 1;
    if(target>=POINTER_BACK) {
        if(target==POINTER_CLOSE)recomp_runtime_ui_close(ui);
        else recomp_runtime_ui_handle_input(ui,target==POINTER_BACK?RECOMP_RUNTIME_UI_INPUT_BACK:
            target==POINTER_UP?RECOMP_RUNTIME_UI_INPUT_UP:RECOMP_RUNTIME_UI_INPUT_DOWN,1,0);
    } else if(!ui->in_section)recomp_runtime_ui_enter_section(ui,row);
    else {
        ui->row_index=row;
        const RecompRuntimeUiItem *item=recomp_runtime_ui_page_entry(ui,row,NULL,0);
        if(!item)recomp_runtime_ui_enter_folder(ui,row);
        else if(target==POINTER_MINUS || target==POINTER_PLUS)
            recomp_runtime_ui_adjust_current(ui,target==POINTER_MINUS?-1:1,0,0);
        else if(item->type==RECOMP_RUNTIME_UI_BOOL || item->type==RECOMP_RUNTIME_UI_ACTION)
            recomp_runtime_ui_adjust_current(ui,1,1,0);
    }
    return 1;
}

static void runtime_button(void *pixels,int width,int height,int pitch,RuntimeRect r,
                           int scale,uint32_t border,uint32_t color,const char *label) {
    outline(pixels,width,height,pitch,r.x,r.y,r.w,r.h,scale,border);
    draw_text(pixels,width,height,pitch,r.x+(r.w-text_width(label,scale))/2,
              r.y+(r.h-7*scale)/2,scale,color,label,r.x+r.w);
}

/* The toast in the frame's top rows: a panel sized to its longest line. */
static void render_toast_argb(RecompRuntimeUi *ui, void *pixels, int width,
                              int height, int pitch, int scale) {
    LauncherTheme theme = launcher_theme_for_game(ui->config.theme);
    #define RGB8(c) (((uint32_t)((c).r * 255.0f) << 16) | \
                     ((uint32_t)((c).g * 255.0f) << 8) | \
                     (uint32_t)((c).b * 255.0f))
    const char *lines[8];
    int line_count = 0;
    char body[sizeof(ui->toast_body)];
    snprintf(body, sizeof(body), "%s", ui->toast_body);
    if (ui->toast_title[0]) lines[line_count++] = ui->toast_title;
    for (char *p = body; *p && line_count < 8;) {
        lines[line_count++] = p;
        char *nl = strchr(p, '\n');
        if (!nl) break;
        *nl = 0;
        p = nl + 1;
    }
    int widest = 0;
    for (int i = 0; i < line_count; ++i) {
        int w = text_width(lines[i], scale);
        if (w > widest) widest = w;
    }
    const int pad = 4 * scale, row = 9 * scale;
    int panel_w = widest + pad * 2;
    if (panel_w > width - 2 * scale) panel_w = width - 2 * scale;
    const int panel_h = line_count * row + pad * 2 - 2 * scale;
    const int x = (width - panel_w) / 2, y = 4 * scale;
    rect(pixels,width,height,pitch,x,y,panel_w,panel_h,RGB8(theme.panel),
         (unsigned)(230.0f * ui->opacity));
    outline(pixels,width,height,pitch,x,y,panel_w,panel_h,scale > 1 ? scale / 2 : 1,
            RGB8(theme.accent2));
    for (int i = 0; i < line_count; ++i)
        draw_text(pixels,width,height,pitch,x+pad,y+pad+i*row,scale,
                  i == 0 && ui->toast_title[0] ? RGB8(theme.accent2) : RGB8(theme.text),
                  lines[i],x+panel_w-pad);
    #undef RGB8
}

void recomp_runtime_ui_render_argb8888(RecompRuntimeUi *ui, void *pixels,
                                       int width, int height, int pitch) {
    if (!ui || !pixels || width <= 0 || height <= 0 || pitch < width * 4) return;
    if (recomp_runtime_ui_toast_visible(ui) && !ui->open) {
        int toast_scale = height / 224;
        render_toast_argb(ui, pixels, width, height, pitch, toast_scale < 1 ? 1 : toast_scale);
    }
    if (!ui->open) return;
    LauncherTheme theme = launcher_theme_for_game(ui->config.theme);
    const RuntimeLayout layout=runtime_layout(ui,width,height);
    const int scale=layout.scale,pad=layout.pad;
    const int panel_w=layout.panel.w,panel_h=layout.panel.h;
    const int panel_x=layout.panel.x,panel_y=layout.panel.y;
    #define RGB8(c) (((uint32_t)((c).r * 255.0f) << 16) | \
                     ((uint32_t)((c).g * 255.0f) << 8) | \
                     (uint32_t)((c).b * 255.0f))
    const uint32_t white = RGB8(theme.text), muted = RGB8(theme.text_muted);
    const uint32_t accent = RGB8(theme.accent2), panel = RGB8(theme.panel);
    const uint32_t selected = RGB8(theme.control_hovered);
    const uint32_t disabled = RGB8(theme.text_muted);
    const uint32_t border = RGB8(theme.border);

    /* This presentation's own default dim is 130/255. */
    const float dim = 130.0f * ui->dim / RECOMP_RUNTIME_UI_DEFAULT_DIM;
    rect(pixels,width,height,pitch,0,0,width,height,0x000000,
         (unsigned)(dim > 255.0f ? 255.0f : dim));
    rect(pixels,width,height,pitch,panel_x,panel_y,panel_w,panel_h,panel,
         (unsigned)(238.0f * ui->opacity));
    outline(pixels,width,height,pitch,panel_x,panel_y,panel_w,panel_h,
            scale,accent);
    const char *title = ui->config.title ? ui->config.title : "Settings";
    const char *subtitle = ui->config.subtitle;
    char breadcrumb[256];
    if (ui->in_section && ui->page[0]) {
        /* Inside a sub-page the breadcrumb is more useful than the subtitle. */
        recomp_runtime_ui_page_title(ui, breadcrumb, sizeof(breadcrumb));
        subtitle = breadcrumb;
    }
    const int subtitle_w = text_width(subtitle, scale);
    const int stacked_header = layout.header_extra != 0;
    draw_text(pixels,width,height,pitch,panel_x+pad,panel_y+pad,scale,accent,
              title,panel_x+panel_w-pad);
    if (subtitle && subtitle[0]) {
        const int subtitle_y = panel_y + pad +
            (stacked_header ? 10 * scale : 0);
        int subtitle_x = panel_x + panel_w - pad - subtitle_w;
        if (subtitle_x < panel_x + pad) subtitle_x = panel_x + pad;
        draw_text(pixels,width,height,pitch,subtitle_x,
                  subtitle_y,scale,muted,subtitle,panel_x+panel_w-pad);
    }
    const int header_extra = layout.header_extra;
    rect(pixels,width,height,pitch,panel_x+pad,
         panel_y+24*scale+header_extra,
         panel_w-pad*2,scale,border,255);

    const int list_y=layout.list_y,footer_y=layout.footer_y,row_h=layout.row_h;
    const int visible=layout.visible;
    const size_t count=layout.count;
    size_t selection = ui->in_section ? ui->row_index : ui->section_index;
    const size_t first=layout.first;
    for (int line = 0; line < visible && first + (size_t)line < count; ++line) {
        size_t index = first + (size_t)line;
        int y = list_y + line * row_h;
        if (index == selection) {
            RuntimeRect r=runtime_row_rect(layout,line);
            rect(pixels,width,height,pitch,r.x,r.y,r.w,r.h,selected,255);
        }
        char folder[96] = "";
        const RecompRuntimeUiItem *item = ui->in_section
            ? recomp_runtime_ui_page_entry(ui, index, folder, sizeof(folder))
            : NULL;
        if (!ui->in_section || !item) {
            /* Section on the top level, or a folder row inside a page. */
            const char *name = ui->in_section ? folder : ui->sections[index];
            draw_text(pixels,width,height,pitch,panel_x+pad,y,scale,
                      index == selection ? white : muted,name,
                      panel_x+panel_w-pad-12*scale);
            draw_text(pixels,width,height,pitch,panel_x+panel_w-pad-5*scale,y,
                      scale,index == selection ? accent : muted,">",
                      panel_x+panel_w-pad);
        } else {
            int enabled = recomp_runtime_ui_item_enabled(ui, item);
            uint32_t color = enabled ? (index == selection ? white : muted)
                                     : disabled;
            char value[96];
            item_value(ui, item, value, sizeof(value));
            int value_w = text_width(value, scale);
            if(layout.touch && item->type<=RECOMP_RUNTIME_UI_CHOICE) {
                RuntimeRect minus,plus;runtime_value_buttons(ui,item,layout,line,&minus,&plus);
                draw_text(pixels,width,height,pitch,panel_x+pad,y,scale,color,item->label,minus.x-4*scale);
                draw_text(pixels,width,height,pitch,minus.x+minus.w+4*scale,y,scale,color,value,plus.x-4*scale);
                runtime_button(pixels,width,height,pitch,minus,scale,border,color,"-");
                runtime_button(pixels,width,height,pitch,plus,scale,border,color,"+");
                continue;
            }
            draw_text(pixels,width,height,pitch,panel_x+pad,y,scale,color,
                      item->label,panel_x+panel_w-pad-(value_w ? value_w+8*scale : 0));
            draw_text(pixels,width,height,pitch,panel_x+panel_w-pad-value_w,y,
                      scale,index == selection && enabled ? accent : color,
                      value,panel_x+panel_w-pad);
        }
    }

    const char *help = "UP/DOWN SELECT  LEFT/RIGHT CHANGE  ENTER ACCEPT";
    const RecompRuntimeUiItem *help_item = NULL;
    /* The hook gets the row's full path, built from the model (never from a
     * display buffer); a path that does not fit is not passed at all. */
    char help_path[512] = "";
    int help_path_len = -1;
    if (ui->in_section) {
        char page[256];
        const char *folder = NULL;
        size_t folder_len = 0;
        page_walk(ui, ui->row_index, &help_item, &folder, &folder_len);
        open_page_path(ui, page, sizeof(page));
        if (help_item && help_item->description && *help_item->description) help = help_item->description;
        else if (!help_item && folder_len) help = "ENTER OPEN  ESC BACK";
        if (help_item) help_path_len = snprintf(help_path, sizeof(help_path), "%s", page);
        else if (folder_len)
            help_path_len = snprintf(help_path, sizeof(help_path), "%s/%.*s", page,
                                     (int)folder_len, folder);
    } else if (ui->section_index < ui->section_count) {
        help_path_len = snprintf(help_path, sizeof(help_path), "%s", ui->sections[ui->section_index]);
    }
    if (ui->config.callbacks.footer_hint && help_path_len > 0 &&
        (size_t)help_path_len < sizeof(help_path) && !layout.touch) {
        const char *hint = ui->config.callbacks.footer_hint(
            ui->config.callbacks.context, help_item, help_path);
        if (hint) help = hint;
    }
    rect(pixels,width,height,pitch,panel_x+pad,footer_y-4*scale,
         panel_w-pad*2,scale,border,255);
    if(layout.touch) {
        static const char *labels[]={"Back","Up","Down","Close"};
        for(int i=0;i<4;++i)runtime_button(pixels,width,height,pitch,layout.footer[i],scale,border,white,labels[i]);
    } else {
        /* A second line uses the status row while no status is up. */
        const int help_y = footer_y+3*scale, status_y = panel_y+panel_h-12*scale;
        draw_text_wrapped(pixels,width,height,pitch,panel_x+pad,help_y,
                          status_y-help_y,ui->status_frames ? 1 : 2,scale,muted,
                          help,panel_x+panel_w-pad);
    }
    if (ui->status_frames) {
        int status_w = text_width(ui->status, scale);
        draw_text(pixels,width,height,pitch,panel_x+panel_w-pad-status_w,
                  layout.touch?footer_y+24*scale:panel_y+panel_h-12*scale,scale,accent,ui->status,
                  panel_x+panel_w-pad);
        --ui->status_frames;
    }
    #undef RGB8
    if (recomp_runtime_ui_toast_visible(ui))
        render_toast_argb(ui, pixels, width, height, pitch, scale);
}
