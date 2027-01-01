// launcher_debug.c — LNG_SCRIPT interpreter + framebuffer capture.

#include "launcher_debug.h"
#include "launcher_sdlcompat.h"   // SDL2/SDL3 event-symbol shim + GL header

// A host that already compiles the stb_image_write implementation (e.g.
// gb-recompiled's gb_printer.c) defines RECOMP_UI_HOST_STB_WRITE so this TU
// pulls in the DECLARATIONS only and links against the host's single copy —
// otherwise two implementations collide at link time. Standalone recomp-ui
// (no host stb) leaves it undefined and provides the implementation here.
#ifndef RECOMP_UI_HOST_STB_WRITE
#define STB_IMAGE_WRITE_IMPLEMENTATION
#endif
#include "third_party/stb_image_write.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LNG_MAX_CMDS 64

static char  g_script[2048];
static char* g_cmds[LNG_MAX_CMDS];
static int   g_cmd_count = 0;
static int   g_cmd_index = 0;
static int   g_wait_frames = 0;
static bool  g_active = false;
static bool  g_resume_after_launch = false;
static bool  g_wait_play = false;
static int (*g_play_handler)(LauncherModel*);
static int (*g_netplay_handler)(LauncherModel*, const char*);

void launcher_debug_set_play_handler(int (*handler)(LauncherModel*)) {
    g_play_handler = handler;
}

void launcher_debug_note_launch(void) {
    if (!g_active) return;
    g_wait_play = false;
    g_resume_after_launch = true;
}

void launcher_debug_set_netplay_handler(int (*handler)(LauncherModel*, const char*)) {
    g_netplay_handler = handler;
}

bool launcher_debug_active(void) { return g_active; }

void launcher_debug_init_script(const char* s) {
    g_resume_after_launch = false;
    g_cmd_count = 0;
    g_cmd_index = 0;
    g_wait_frames = 0;
    g_wait_play = false;
    g_active = false;
    if (!s || !s[0]) return;

    snprintf(g_script, sizeof(g_script), "%s", s);
    char* tok = strtok(g_script, ";");
    while (tok && g_cmd_count < LNG_MAX_CMDS) {
        while (*tok == ' ') ++tok;          // trim leading spaces
        if (*tok) g_cmds[g_cmd_count++] = tok;
        tok = strtok(NULL, ";");
    }
    g_active = g_cmd_count > 0;
    if (g_active) fprintf(stderr, "[dbg] script: %d commands\n", g_cmd_count);
}

void launcher_debug_init(void) {
    if (g_resume_after_launch) { g_resume_after_launch = false; return; }
    launcher_debug_init_script(SDL_getenv("LNG_SCRIPT"));
}

bool launcher_capture_png(const char* path, int w, int h) {
    if (w <= 0 || h <= 0) return false;
    unsigned char* px = (unsigned char*)malloc((size_t)w * h * 4);
    if (!px) return false;

#ifdef LNG_CONSOLE_SDL2
    SDL_Rect bounds = {0, 0, w, h};
    if (SDL_RenderReadPixels(launcher_active_renderer(), &bounds, SDL_PIXELFORMAT_RGBA32, px, w * 4)) {
        free(px);
        return false;
    }
#else
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    // RGBA/UNSIGNED_BYTE is portable to GLES default framebuffers; RGB reads
    // can fail with GL_INVALID_OPERATION on ANGLE. Keep the saved PNG RGB.
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
#endif
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        px[i * 3] = px[i * 4];
        px[i * 3 + 1] = px[i * 4 + 1];
        px[i * 3 + 2] = px[i * 4 + 2];
    }

    // GL origin is bottom-left; PNG wants top-down. Flip rows in place.
    const size_t stride = (size_t)w * 3;
#ifndef LNG_CONSOLE_SDL2
    unsigned char* row = (unsigned char*)malloc(stride);
    if (row) {
        for (int y = 0; y < h / 2; ++y) {
            unsigned char* a = px + (size_t)y * stride;
            unsigned char* b = px + (size_t)(h - 1 - y) * stride;
            memcpy(row, a, stride); memcpy(a, b, stride); memcpy(b, row, stride);
        }
        free(row);
    }

#endif
    int ok = stbi_write_png(path, w, h, 3, px, (int)stride);
    free(px);
    if (ok) fprintf(stderr, "[dbg] shot -> %s (%dx%d)\n", path, w, h);
    else    fprintf(stderr, "[dbg] shot FAILED -> %s\n", path);
    return ok != 0;
}

// Synthesize a click at logical window coords: warp the cursor (so backends
// that sample SDL_GetMouseState see it) and push button events (so backends
// that consume the event queue see it). Covers both ImGui and Clay.
/* button 0: the pointer only moves there. */
static void synth_click(LauncherPlatform* p, float x, float y, int button) {
    const bool hidden=(SDL_GetWindowFlags(p->window)&SDL_WINDOW_HIDDEN)!=0;
#if defined(LNG_SDL3)
    if (!hidden) SDL_WarpMouseInWindow(p->window, x, y);
#else
    // SDL2 stores mouse coordinates as integers. Make its existing truncation
    // behavior explicit while preserving SDL3's subpixel coordinates.
    const int event_x = (int)x;
    const int event_y = (int)y;
    if (!hidden) SDL_WarpMouseInWindow(p->window, event_x, event_y);
#endif

    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(p->window);
#if defined(LNG_SDL3)
    e.motion.x = x; e.motion.y = y;
#else
    e.motion.x = event_x; e.motion.y = event_y;
#endif
    SDL_PushEvent(&e);
    if (!button) return;

    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = SDL_GetWindowID(p->window);
    e.button.button = (Uint8)button;
    e.button.clicks = 1;
#if defined(LNG_SDL3)
    e.button.x = x; e.button.y = y;
    e.button.down = true;
#else
    e.button.x = event_x; e.button.y = event_y;
    e.button.state = SDL_PRESSED;
#endif
    SDL_PushEvent(&e);

    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
#if defined(LNG_SDL3)
    e.button.down = false;
#else
    e.button.state = SDL_RELEASED;
#endif
    SDL_PushEvent(&e);
}

static void synth_key(LauncherPlatform* p, SDL_Keycode key) {
    SDL_Scancode sc = SDL_GetScancodeFromKey(key
#if defined(LNG_SDL3)
        , NULL
#endif
        );
    SDL_Event e;
    SDL_zero(e);
    e.key.windowID = SDL_GetWindowID(p->window);
    e.type = SDL_EVENT_KEY_DOWN;
#if defined(LNG_SDL3)
    /* ImGui's SDL3 backend drops key events for no known window. */
    e.key.windowID = p && p->window ? SDL_GetWindowID(p->window) : 0;
    e.key.key = key;
    e.key.scancode = sc;
    e.key.down = true;
#else
    e.key.windowID = p && p->window ? SDL_GetWindowID(p->window) : 0;
    e.key.keysym.sym = key;
    e.key.keysym.scancode = sc;
    e.key.state = SDL_PRESSED;
#endif
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP;
#if defined(LNG_SDL3)
    e.key.down = false;
#else
    e.key.state = SDL_RELEASED;
#endif
    SDL_PushEvent(&e);
}

static void synth_pad_button(int button) {
    if (button < 0 || button >= 32) return;
    SDL_Event e; SDL_zero(e);
    e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    LNG_EVGBTNWHICH(e) = 42; LNG_EVGBTN(e) = (Uint8)button;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_GAMEPAD_BUTTON_UP; SDL_PushEvent(&e);
}
static void synth_pad_axis(int axis, int value) {
    if (axis < 0 || axis > 5 || value < -32768 || value > 32767) return;
    SDL_Event e; SDL_zero(e);
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    LNG_EVGAXISWHICH(e) = 42; LNG_EVGAXIS(e) = (Uint8)axis;
    LNG_EVGAXISVAL(e) = (Sint16)value; SDL_PushEvent(&e);
}

/* A button of a virtual controller, attached at its first use: SDL and the UI's
 * navigation read its state as they read a real one's. */
static void virtual_pad_button(int button, bool down) {
#if defined(LNG_SDL3)
    static SDL_Joystick* stick;
    if (button < 0 || button >= SDL_GAMEPAD_BUTTON_COUNT) return;
    if (!stick) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = 0x1209; desc.product_id = 0x7e57;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT; desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "Launcher script pad";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        stick = id ? SDL_OpenJoystick(id) : NULL;
        if (!stick) { fprintf(stderr, "[dbg] no virtual controller: %s\n", SDL_GetError()); return; }
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
    }
    SDL_SetJoystickVirtualButton(stick, button, down);
#else
    (void)button; (void)down;
    fprintf(stderr, "[dbg] vpad needs SDL3\n");
#endif
}

static bool launcher_debug_step_impl(LauncherPlatform* p, LauncherModel* m) {
    if (!g_active) return false;

    // Never clobber an action the UI already set this frame (e.g. PLAY -> LAUNCH);
    // otherwise a script that clicks PLAY and then ends would overwrite LAUNCH
    // with the script-exhausted QUIT below.
    if (m && m->action != LNG_ACTION_NONE) return false;

    /* PLAY is deferred by the normal UI and may own a preparation worker.
     * Do not let script EOF/quit cancel it before the launch result arrives. */
    if (g_wait_play) {
        if (!m || launcher_model_launch_announced(m)) return false;
        g_wait_play = false;
        fprintf(stderr, "[dbg] Play preparation refused: %s\n", m->mod_status);
        return true;
    }

    if (g_wait_frames > 0) { --g_wait_frames; return false; }

    if (g_cmd_index >= g_cmd_count) {   // script exhausted -> exit
        return true;
    }

    const char* c = g_cmds[g_cmd_index];
    /* No model pointer is available on this path. Defer model operations,
     * including unknown future commands, until exclusive provider work ends. */
    if (!m && strncmp(c, "size:", 5) && strncmp(c, "click:", 6) &&
        strncmp(c, "hover:", 6) && strncmp(c, "vpad:", 5) && strncmp(c, "key:", 4) && strncmp(c, "text:", 5) &&
        strncmp(c, "wait:", 5) && strncmp(c, "shot:", 5) && strcmp(c, "quit"))
        return false;
    g_cmd_index++;

    if(strncmp(c,"media-key:",10)==0) {
        launcher_model_set_system_media_key_path(m,c+10);
    } else if(strncmp(c,"media-options:",14)==0) {
        if(m->system_media_advanced_set)m->system_media_advanced_set(atoi(c+14)!=0);
    } else if(strncmp(c,"dlcs:",5)==0) {
        /* Owned SDL command paths use | as a separator, not a shell. */
        char* copy=(char*)malloc(strlen(c+5)+1);
        if(copy) {
            strcpy(copy,c+5);size_t count=1;for(const char* p=copy;*p;++p)if(*p=='|')++count;
            const char** paths=(const char**)calloc(count,sizeof(*paths));
            if(paths) {
                size_t at=0;paths[at++]=copy;
                for(char* p=copy;*p;++p)if(*p=='|'){*p=0;paths[at++]=p+1;}
                launcher_model_import_dlcs(m,paths,at);free(paths);
            }
            free(copy);
        }
    } else if (strncmp(c, "media:", 6) == 0) {
        /* Script an owned import without opening a desktop file picker. */
        if(m->system_media_title)launcher_model_start_prepare_disc(m,c+6);
    } else if (strncmp(c, "peripheral:", 11) == 0) {
        int slot=-1,kind=-1,ro=-1,offset=0;
        if(sscanf(c+11,"%d,%d,%d,%n",&slot,&kind,&ro,&offset)==3 && offset>0 &&
           slot>=0 && slot<m->num_peripherals && m->peripherals) {
            RecompLauncherCPeripheralConfig config={0};
            const char* path=c+11+offset;
            if(strlen(path)<sizeof config.image_path && (ro==0 || ro==1)) {
                config.kind=kind;config.read_only=ro;strcpy(config.image_path,path);
                if(!launcher_model_set_peripheral(m,slot,&config))
                    fprintf(stderr,"[dbg] peripheral: %s\n",m->peripherals[slot].error);
            }
        }
    } else if (strncmp(c, "dlc:", 4) == 0) {
        launcher_model_import_dlc(m, c + 4);
    } else if (strncmp(c, "view:", 5) == 0) {
        const char* v = c + 5;
        if      (strcmp(v, "dashboard")  == 0) launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
        else if (strcmp(v, "settings")   == 0) launcher_model_set_view(m, LNG_VIEW_SETTINGS);
        else if (strcmp(v, "mods")       == 0) launcher_model_set_view(m, LNG_VIEW_MODS);
        else if (strcmp(v, "custom_content") == 0)
            launcher_model_set_view(m, LNG_VIEW_CUSTOM_CONTENT);
        else if (strcmp(v, "controller") == 0) launcher_model_set_view(m, LNG_VIEW_CONTROLLER);
        else if (strcmp(v, "assist_tools") == 0) launcher_model_set_view(m, LNG_VIEW_ASSIST_TOOLS);
        else if (strcmp(v, "credits") == 0) launcher_model_set_view(m, LNG_VIEW_CREDITS);
        else if (strcmp(v, "mods") == 0) launcher_model_set_view(m, LNG_VIEW_MODS);
        /* The LAN-vs-online fork. Reachable only by clicking NETPLAY on the
         * dashboard, which made it the one netplay page a screenshot script
         * could not open. */
        else if (strcmp(v, "netplay_mode") == 0)
            launcher_model_set_view(m, LNG_VIEW_NETPLAY_MODE);
        else if (strcmp(v, "netplay") == 0) {
            m->netplay_list_fresh = false;
            launcher_model_set_view(m, LNG_VIEW_NETPLAY);
        }
        else if (strcmp(v, "lobby") == 0) launcher_model_set_view(m, LNG_VIEW_LOBBY);
    } else if (strcmp(c, "play") == 0) {
        if (!g_play_handler || !g_play_handler(m)) {
            fprintf(stderr, "[dbg] Play refused by the normal launch gate\n");
            return true;
        }
        g_wait_play = m->action != LNG_ACTION_LAUNCH;
        fprintf(stderr, "[dbg] Play requested through the normal button action\n");
    } else if (strncmp(c, "netplay:", 8) == 0) {
        const int result = g_netplay_handler ? g_netplay_handler(m, c + 8) : -1;
        if (result == 0) --g_cmd_index; /* membership/RTT, never a wall cutoff */
        else if (result < 0) {
            fprintf(stderr, "[dbg] netplay command refused: %s\n", c + 8);
            return true;
        }
    } else if (strncmp(c, "mod-select:", 11) == 0) {
        m->mod_selected = atoi(c + 11);
    } else if (strncmp(c, "mod-install:", 12) == 0) {
        const int done = m->mods && m->mods->install_archive && m->mods->install_archive(m->mods->ctx, c + 12);
        fprintf(stderr, "[dbg] mod %s\n", done ? "installed" : m->mods && m->mods->last_error ? m->mods->last_error(m->mods->ctx) : "not installed");
    } else if (strcmp(c, "mods") == 0) {
        RecompLauncherCModFeature feature;
        for (int i = 0; m->mods && m->mods->feature_get && m->mods->feature_get(m->mods->ctx, i, &feature); i++)
            fprintf(stderr, "[dbg] mod %d %s/%s %s \"%s\" %s\n", i, feature.package_id, feature.id, feature.enabled ? "on" : "off", feature.name, feature.status);
        if (m->mod_status[0]) fprintf(stderr, "[dbg] mods: %s\n", m->mod_status);
    } else if (strncmp(c, "mod-enable:", 11) == 0) {
        RecompLauncherCModFeature feature;
        if (m->mods && m->mods->feature_get && m->mods->feature_enable &&
            m->mods->feature_get(m->mods->ctx, m->mod_selected, &feature)) {
            RecompLauncherCModDiagnostic said;
            if (!m->mods->feature_enable(m->mods->ctx, feature.package_id, feature.id, atoi(c + 11)))
                fprintf(stderr, "Launcher script: mod refused: %s\n", m->mods->last_error ? m->mods->last_error(m->mods->ctx) : "");
            for (int i = 0; m->mods->diagnostic_get && m->mods->diagnostic_get(m->mods->ctx, feature.package_id, feature.id, i, &said); i++)
                fprintf(stderr, "[dbg] %s/%s: %s (%s)\n", feature.package_id, feature.id, said.message, said.resource);
        }
    } else if (strncmp(c, "mod-option:", 11) == 0) {
        char option[RECOMP_LAUNCHER_MOD_ID_MAX];
        const char* value = strchr(c + 11, ':');
        RecompLauncherCModFeature feature;
        if (value && (size_t)(value - (c + 11)) < sizeof option && m->mods &&
            m->mods->feature_get && m->mods->feature_set_option &&
            m->mods->feature_get(m->mods->ctx, m->mod_selected, &feature)) {
            memcpy(option, c + 11, (size_t)(value - (c + 11)));
            option[value - (c + 11)] = 0;
            if (!m->mods->feature_set_option(m->mods->ctx, feature.package_id,
                                              feature.id, option, value + 1))
                fprintf(stderr, "Launcher script: mod option rejected: %s\n", option);
        }
    } else if (strncmp(c, "resource-import:", 16) == 0) {
        char resource[RECOMP_LAUNCHER_MOD_ID_MAX];
        const char* path = strchr(c + 16, ':');
        RecompLauncherCModFeature feature;
        if (path && (size_t)(path - (c + 16)) < sizeof resource && m->mods &&
            m->mods->feature_get && m->mods->feature_get(m->mods->ctx, m->mod_selected, &feature)) {
            memcpy(resource, c + 16, (size_t)(path - (c + 16)));
            resource[path - (c + 16)] = 0;
            launcher_model_import_mod_resource(m, feature.package_id, feature.id, resource, path + 1);
        }
    } else if (strncmp(c, "rom:", 4) == 0) {
        /* The Home ROM picker's pick, without a file dialog. */
        launcher_model_set_rom(m, c + 4);
    } else if (strncmp(c, "system-file:", 12) == 0) {
        char id[64];
        const char* path = strchr(c + 12, '|');
        if (!path || path == c + 12 || (size_t)(path - (c + 12)) >= sizeof id) {
            fprintf(stderr, "[dbg] Invalid system-file selection\n");
        } else {
            memcpy(id, c + 12, (size_t)(path - (c + 12)));
            id[path - (c + 12)] = 0;
            if (!launcher_model_set_system_file(m, id, path + 1))
                fprintf(stderr, "[dbg] System file refused: %s\n", id);
        }
    } else if (strncmp(c, "home-file:", 10) == 0) {
        /* A Browse button of Home and its pick: refused for a file that Home
         * has no row for, also when Settings has one. */
        char id[64];
        const char* path = strchr(c + 10, '|');
        if (!path || path == c + 10 || (size_t)(path - (c + 10)) >= sizeof id) {
            fprintf(stderr, "[dbg] Invalid home-file selection\n");
        } else {
            memcpy(id, c + 10, (size_t)(path - (c + 10)));
            id[path - (c + 10)] = 0;
            if (!launcher_model_pick_home_file(m, id, path + 1))
                fprintf(stderr, "[dbg] Home file refused: %s\n", id);
        }
    } else if (strncmp(c, "companion-file:", 15) == 0) {
        LngFileRow row;
        if (!launcher_model_companion_row(m, &row)) fprintf(stderr, "[dbg] Nothing is asked for\n");
        else launcher_model_set_system_file(m, row.id, c + 15);
    } else if (strcmp(c, "companion-cancel") == 0) {
        launcher_model_companion_cancel(m);
    } else if (strcmp(c, "home-files") == 0) {
        /* What Home shows for each file, and why Play is off. */
        static const char* const states[] = { "missing", "refused", "verified" };
        char why[2048];
        LngFileRow row;
        if (launcher_model_companion_row(m, &row))
            fprintf(stderr, "[dbg] asks for %s: %s%s%s\n", row.id, row.state == LNG_FILE_REFUSED ? row.status : "",
                    row.state == LNG_FILE_REFUSED ? " | " : "", m->companion_ask);
        for (int i = 0; launcher_model_home_file_get(m, i, &row); ++i)
            fprintf(stderr, "[dbg] home file %d %s %s | %s | %s | %s | [%s]\n", i, row.id,
                    states[row.state], row.headline, row.detail, row.name, row.noun);
        if (launcher_model_can_launch(m)) fprintf(stderr, "[dbg] play: ready\n");
        else if (!launcher_model_home_files_blocker(m, why, sizeof why))
            fprintf(stderr, "[dbg] play: blocked\n");
        else {
            for (char* q = why; *q; ++q) if (*q == '\n') *q = ' ';
            fprintf(stderr, "[dbg] play: blocked: %s\n", why);
        }
    } else if (strncmp(c, "import-save:", 12) == 0) {
        // The selected game's real preview action, without a file dialog.
        if (m->save_imports) {
            launcher_model_save_import_preview(m, m->rom_source_selected, c + 12);
            if (!m->save_import_request) fprintf(stderr, "[dbg] Save preview refused\n");
        } else launcher_model_import_sram(m, c + 12);
        if (!m->save_imports) fprintf(stderr, "[dbg] save: %s\n", m->sram_status);
    } else if (strncmp(c, "import-save-source:", 19) == 0) {
        const int source = atoi(c + 19);
        if (source >= 0 && source < launcher_model_rom_source_count(m) && !m->save_import_confirm_open)
            m->rom_source_selected = source;
        else fprintf(stderr, "[dbg] Save source selection refused\n");
    } else if (strncmp(c, "import-save-file:", 17) == 0) {
        if (!launcher_model_save_import_select_file(m, m->rom_source_selected, atoi(c + 17)))
            fprintf(stderr, "[dbg] Save file selection refused\n");
    } else if (strcmp(c, "import-save-review") == 0) {
        if (!launcher_model_save_import_request_confirm(m, m->rom_source_selected))
            fprintf(stderr, "[dbg] Save import review refused\n");
    } else if (strcmp(c, "import-save-confirm") == 0) {
        if (!launcher_model_save_import_request_confirm(m, m->rom_source_selected) || !launcher_model_save_import_confirm(m, m->rom_source_selected))
            fprintf(stderr, "[dbg] Save import confirmation refused\n");
    } else if (strcmp(c, "import-save-cancel") == 0) {
        launcher_model_save_import_cancel(m);
    } else if (strcmp(c, "wait-ready") == 0) {
        if (m->setup_preparing || launcher_model_custom_content_busy(m)) --g_cmd_index;
    } else if (strncmp(c, "player:", 7) == 0) {
        // Select which player the Controller view configures. Clamp to the
        // launcher's real player range (N64 profiles run up to 4) instead of
        // the old 0/1-only test hook, so scripted screenshots can reach P3/P4.
        int pl = atoi(c + 7);
        if (pl < 0) pl = 0;
        if (pl > LNG_MAX_PLAYERS - 1) pl = LNG_MAX_PLAYERS - 1;
        m->cfg_player = pl;
    } else if (strncmp(c, "tab:", 4) == 0) {
        // Open a player's tab on the dashboard (0-based), as a click on it does.
        launcher_model_set_player_tab(m, atoi(c + 4));
    } else if (strncmp(c, "start:", 6) == 0) {
        // Choose a "Start from" entry by its place in the list; -1 is Power on.
        launcher_model_select_start(m, atoi(c + 6));
    } else if (strncmp(c, "disc:", 5) == 0) {
        // Choose the disc to boot of a multi-disc title (0-based).
        launcher_model_select_disc(m, atoi(c + 5));
    } else if (strncmp(c, "cardtab:", 8) == 0) {
        // Open a memory card's tab on the dashboard (0-based).
        launcher_model_set_card_tab(m, atoi(c + 8));
    } else if (strncmp(c, "capbtn:", 7) == 0) {
        launcher_model_begin_capture(m, atoi(c + 7));   // rebind a player button (generic spec index)
    } else if (strncmp(c, "cappad:", 7) == 0) {
        int button = 0, slot = 0;
        if (sscanf(c + 7, "%d,%d", &button, &slot) >= 1) {
            launcher_model_begin_pad_capture(m, button);
            m->capture_slot = slot == 1 ? 1 : 0;
        }
    } else if (strncmp(c, "padbutton:", 10) == 0) {
        synth_pad_button(atoi(c + 10));
    } else if (strncmp(c, "padaxis:", 8) == 0) {
        int axis, value;
        if (sscanf(c + 8, "%d,%d", &axis, &value) == 2) synth_pad_axis(axis, value);
    } else if (strncmp(c, "caphk:", 6) == 0) {
        launcher_model_begin_hk_capture(m, (LngHotkey)atoi(c + 6)); // rebind a hotkey
    } else if (strncmp(c, "caphkpad:", 9) == 0) {
        launcher_model_begin_hk_pad_capture(m, (LngHotkey)atoi(c + 9)); // its controller shortcut
    } else if (strncmp(c, "capassist:", 10) == 0) {
        int action = 0, pad = 0;
        if (sscanf(c + 10, "%d,%d", &action, &pad) == 2)
            launcher_model_begin_assist_capture(m, action, pad != 0);
    } else if (strncmp(c, "padbutton:", 10) == 0) {
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        LNG_EVGBTN(event) = (Uint8)atoi(c + 10);
        LNG_EVGBTNWHICH(event) = 1;
        SDL_PushEvent(&event);
        event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
        SDL_PushEvent(&event);
    } else if (strncmp(c, "padaxis:", 8) == 0) {
        int axis = 0, value = 0;
        if (sscanf(c + 8, "%d,%d", &axis, &value) == 2) {
            SDL_Event event;
            SDL_zero(event);
            event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
            LNG_EVGAXIS(event) = (Uint8)axis;
            LNG_EVGAXISVAL(event) = (Sint16)value;
            LNG_EVGAXISWHICH(event) = 1;
            SDL_PushEvent(&event);
        }
    } else if (strncmp(c, "size:", 5) == 0) {
        int w = 0, h = 0;
        if (!p->borrowed_window && sscanf(c + 5, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
            SDL_SetWindowSize(p->window, w, h);
            launcher_platform_refresh_metrics(p);
        }
    } else if (strncmp(c, "click:", 6) == 0) {
        float x = 0, y = 0;
        int button = SDL_BUTTON_LEFT;
        if (sscanf(c + 6, "%f,%f,%d", &x, &y, &button) >= 2 &&
            button >= SDL_BUTTON_LEFT && button <= SDL_BUTTON_X2)
            synth_click(p, x, y, button);
    } else if (strncmp(c, "vpad:", 5) == 0) {
        int button = -1, down = 0;
        if (sscanf(c + 5, "%d,%d", &button, &down) == 2) virtual_pad_button(button, down != 0);
    } else if (strncmp(c, "hover:", 6) == 0) {
        float x = 0, y = 0;
        if (sscanf(c + 6, "%f,%f", &x, &y) == 2) synth_click(p, x, y, 0);
    } else if (strncmp(c, "key:", 4) == 0) {
        if (strcmp(c + 4, "escape") == 0) synth_key(p, SDLK_ESCAPE);
        else {
            SDL_Keycode k = SDL_GetKeyFromName(c + 4);
            if (k != SDLK_UNKNOWN) synth_key(p, k);
            else fprintf(stderr, "[dbg] unknown key: %s\n", c + 4);
        }
    } else if (strncmp(c, "text:", 5) == 0) {
        /* Type UTF-8 into the focused widget, as an OS text-input event. */
        static char s_text[256];
        SDL_Event e;
        snprintf(s_text, sizeof(s_text), "%s", c + 5);
        SDL_zero(e);
        e.type = SDL_EVENT_TEXT_INPUT;
#if defined(LNG_SDL3)
        e.text.text = s_text;
        e.text.windowID = SDL_GetWindowID(p->window);
#else
        e.text.windowID = p && p->window ? SDL_GetWindowID(p->window) : 0;
        snprintf(e.text.text, sizeof(e.text.text), "%s", s_text);
#endif
        SDL_PushEvent(&e);
    } else if (strncmp(c, "content-import:", 15) == 0 && m) {
        /* Host test interface: bypass native pickers during importer QA. */
        char args[1400];
        snprintf(args, sizeof(args), "%s", c + 15);
        char* path = strchr(args, '|');
        char* title = path ? strchr(path + 1, '|') : NULL;
        if (path && title) {
            *path++ = 0; *title++ = 0;
            launcher_model_set_view(m, LNG_VIEW_CUSTOM_CONTENT);
            launcher_model_custom_content_import(m, args, path, title);
        }
    } else if (strcmp(c, "content-submit") == 0 && m) {
        launcher_model_custom_content_review_submit(m);
    } else if (strcmp(c, "content-cancel") == 0 && m) {
        launcher_model_custom_content_review_cancel(m);
    } else if (strncmp(c, "wait:", 5) == 0) {
        g_wait_frames = atoi(c + 5);
    } else if (strncmp(c, "shot:", 5) == 0) {
        launcher_capture_png(c + 5, p->pixel_w, p->pixel_h);
    } else if (strcmp(c, "quit") == 0) {
        return true;
    } else {
        fprintf(stderr, "[dbg] unknown command: %s\n", c);
    }
    return false;
}

void launcher_debug_step(LauncherPlatform* p, LauncherModel* m) {
    if (launcher_debug_step_impl(p, m)) m->action = LNG_ACTION_QUIT;
    /* Complete only the awaited event, whether LAUNCH arrived before this
     * step or synchronously inside netplay:play. Never execute the next
     * command over a successful launch; a returned launcher may do that. */
    if (g_active && m->action == LNG_ACTION_LAUNCH && g_cmd_index < g_cmd_count &&
        strcmp(g_cmds[g_cmd_index], "netplay:wait-start") == 0)
        ++g_cmd_index;
    if (m->action == LNG_ACTION_LAUNCH) launcher_debug_note_launch();
}

bool launcher_debug_step_pending(LauncherPlatform* p) {
    return launcher_debug_step_impl(p, NULL);
}
