/* Controller shortcuts for the Hotkeys page: config.ini [PadMap].
 *
 * Included by launcher_binds.c so consumers with explicit source manifests get
 * it through a pin bump, without adding a translation unit. No SDL here: the
 * button names and numbers are SDL's own and are the same in SDL2 and SDL3. */
#include "recomp_launcher.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* Index = SDL game-controller button. */
static const char* const kPadHotkeyButton[] = {
    "a", "b", "x", "y", "back", "guide", "start", "leftstick", "rightstick",
    "leftshoulder", "rightshoulder", "dpup", "dpdown", "dpleft", "dpright",
    "misc1", "paddle1", "paddle2", "paddle3", "paddle4", "touchpad",
    "misc2", "misc3", "misc4", "misc5", "misc6"
};
#define PAD_HOTKEY_BUTTONS ((int)(sizeof kPadHotkeyButton / sizeof kPadHotkeyButton[0]))

static const char* pad_hotkey_token(int bit) {
    if (bit >= 0 && bit < PAD_HOTKEY_BUTTONS) return kPadHotkeyButton[bit];
    if (RECOMP_PAD_HOTKEY_LEFT_TRIGGER == (1u << bit)) return "lefttrigger";
    if (RECOMP_PAD_HOTKEY_RIGHT_TRIGGER == (1u << bit)) return "righttrigger";
    return NULL;
}

static int pad_hotkey_same(const char* text, size_t length, const char* name) {
    if (strlen(name) != length) return 0;
    for (size_t i = 0; i < length; ++i)
        if (tolower((unsigned char)text[i]) != tolower((unsigned char)name[i])) return 0;
    return 1;
}

static const char* pad_hotkey_trim(const char* text, size_t* length) {
    while (*length && isspace((unsigned char)*text)) { ++text; --*length; }
    while (*length && isspace((unsigned char)text[*length - 1])) --*length;
    return text;
}

uint32_t recomp_pad_hotkey_parse(const char* text) {
    uint32_t mask = 0;
    while (text && *text) {
        const char* plus = strchr(text, '+');
        size_t length = plus ? (size_t)(plus - text) : strlen(text);
        const char* token = pad_hotkey_trim(text, &length);
        int bit = 0;
        for (; bit < 32; ++bit) {
            const char* name = pad_hotkey_token(bit);
            if (name && pad_hotkey_same(token, length, name)) break;
        }
        /* One wrong name must not leave a shorter combination behind. */
        if (bit == 32) return 0;
        mask |= (uint32_t)1u << bit;
        if (!plus) break;
        text = plus + 1;
        if (!*text) return 0;
    }
    return mask;
}

void recomp_pad_hotkey_format(uint32_t mask, char* out, size_t capacity) {
    size_t used = 0;
    if (!out || !capacity) return;
    out[0] = 0;
    /* Select first: that is the order the player presses them in. */
    for (int pass = 0; pass < 2; ++pass)
        for (int bit = 0; bit < 32; ++bit) {
            const char* name = pad_hotkey_token(bit);
            if (!name || !(mask & ((uint32_t)1u << bit)) || (bit == 4) != (pass == 0)) continue;
            const int n = snprintf(out + used, capacity - used, "%s%s", used ? "+" : "", name);
            if (n < 0 || (size_t)n >= capacity - used) { out[0] = 0; return; }
            used += (size_t)n;
        }
    if (!used) snprintf(out, capacity, "None");
}

int recomp_pad_hotkeys_load(const char* config_ini, const char* const* actions,
                            uint32_t* masks, int count) {
    char line[512];
    int section = 0, bound = 0, long_line = 0;
    if (!actions || !masks || count <= 0) return 0;
    memset(masks, 0, (size_t)count * sizeof *masks);
    FILE* file = config_ini ? fopen(config_ini, "rb") : NULL;
    if (!file) return 0;
    while (fgets(line, sizeof line, file)) {
        /* A line longer than the buffer is no shortcut; skip all of it. */
        const int complete = strchr(line, '\n') != NULL || feof(file);
        const int skip = long_line;
        long_line = !complete;
        if (skip || !complete) continue;
        size_t length = strcspn(line, "#\r\n");
        const char* text = pad_hotkey_trim(line, &length);
        if (!length) continue;
        if (*text == '[') {
            section = pad_hotkey_same(text, length, "[PadMap]");
            continue;
        }
        const char* equals = section ? memchr(text, '=', length) : NULL;
        if (!equals) continue;
        size_t key_length = (size_t)(equals - text);
        const char* key = pad_hotkey_trim(text, &key_length);
        size_t value_length = length - (size_t)(equals + 1 - text);
        const char* value_text = pad_hotkey_trim(equals + 1, &value_length);
        char value[256];
        if (value_length >= sizeof value) continue;
        memcpy(value, value_text, value_length);
        value[value_length] = 0;
        for (int i = 0; i < count && actions[i]; ++i)
            if (pad_hotkey_same(key, key_length, actions[i]))
                masks[i] = recomp_pad_hotkey_parse(value);
    }
    fclose(file);
    for (int i = 0; i < count; ++i) bound += masks[i] != 0;
    return bound;
}

uint32_t recomp_pad_hotkeys_pressed(const uint32_t* masks, int count,
                                    uint32_t held, uint32_t* previous) {
    uint32_t fired = 0;
    if (!masks || !previous) return 0;
    const uint32_t before = *previous;
    *previous = held;
    if (count > 32) count = 32;
    for (int i = 0; i < count; ++i) {
        const uint32_t mask = masks[i];
        if (!mask || (held & mask) != mask || (before & mask) == mask) continue;
        /* Select+X held as part of Select+X+Y means the longer one. */
        int part = 0;
        for (int j = 0; j < count && !part; ++j)
            part = masks[j] != mask && (masks[j] & mask) == mask && (held & masks[j]) == masks[j];
        if (!part) fired |= (uint32_t)1u << i;
    }
    return fired;
}
