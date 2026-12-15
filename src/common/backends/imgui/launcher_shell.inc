/* launcher_shell.inc -- an opt-in launcher layout drawn around a title's own art.
 *
 * Included by launcher_imgui.cpp, inside its anonymous namespace, just before
 * draw_ui(). Nothing here runs unless the title's theme_game.ini names a layout:
 *
 *   [shell]
 *   style = expedition
 *
 * Without it every console keeps the stock launcher, byte for byte, and an
 * upstream merge only ever meets the few hooks that call in here.
 *
 * "expedition" replaces the marquee header with a brand, a row of tabs and a
 * status pill; puts the title's scene art behind the page; and turns the
 * dashboard into a Play page (headline, a large PLAY, the picture preset and,
 * with a [map] section, a map of the game's progress read from its own save). Controls and Memory Cards become tabs of
 * their own, holding the dashboard's existing panels; Mods, Settings and the
 * other views are reached from the same tabs and draw as they always have.
 */

// ---- fonts ------------------------------------------------------------------
// Built in apply_scale(), after the body font and its merges. Each is null when
// the title names no such font or the file is missing; every user falls back
// to the body font.
ImFont* g_shell_display = nullptr;    // headline and page titles
ImFont* g_shell_brand = nullptr;      // the brand name and PLAY
ImFont* g_shell_kicker = nullptr;     // the handwritten line over the headline
ImFont* g_shell_kicker_sm = nullptr;  // the handwritten line under the brand
ImFont* g_shell_bold = nullptr;       // tabs and card headings

bool shell_on() {
    return std::strcmp(launcher_theme_game_shell()->style, "expedition") == 0;
}

std::string shell_asset(const char* rel) {
    return asset((std::string("assets/") + rel).c_str());
}

bool shell_file_exists(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

static void shell_add_fonts(float density) {
    g_shell_display = g_shell_brand = g_shell_kicker = g_shell_kicker_sm = g_shell_bold = nullptr;
    if (!shell_on()) return;
    const LauncherShell* s = launcher_theme_game_shell();
    static const ImWchar kShellRanges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0};
    auto add = [density](const std::string& path, float size) -> ImFont* {
        if (path.empty() || !shell_file_exists(path)) return nullptr;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        set_raster_density(cfg, density);
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), size, &cfg, kShellRanges);
    };
    if (s->display_font[0]) {
        const std::string display = shell_asset(s->display_font);
        g_shell_display = add(display, 54.0f);
        g_shell_brand = add(display, 28.0f);
    }
    if (s->kicker_font[0]) {
        const std::string kicker = shell_asset(s->kicker_font);
        g_shell_kicker = add(kicker, 30.0f);
        g_shell_kicker_sm = add(kicker, 20.0f);
    }
    g_shell_bold = add(asset("assets/fonts/LatoLatin-Bold.ttf"), 17.0f);
}

// Draws `text` at `p` in `font` (the current font when null); returns its size.
ImVec2 shell_text(ImDrawList* dl, ImFont* font, ImVec2 p, ImU32 c, const char* text,
                  const char* end = nullptr) {
    ImFont* f = font ? font : ImGui::GetFont();
    const float size = font ? font->FontSize : ImGui::GetFontSize();
    dl->AddText(f, size, p, c, text, end);
    return f->CalcTextSizeA(size, FLT_MAX, 0.0f, text, end);
}

ImVec2 shell_text_size(ImFont* font, const char* text, const char* end = nullptr) {
    ImFont* f = font ? font : ImGui::GetFont();
    const float size = font ? font->FontSize : ImGui::GetFontSize();
    return f->CalcTextSizeA(size, FLT_MAX, 0.0f, text, end);
}

// ---- art ------------------------------------------------------------------
// Loaded on first use, from the draw: the GL context is current there.
struct ShellArt {
    bool loaded = false;
    LauncherTexture scene{}, logo{}, icon{}, map{};
};
ShellArt g_shell_art;

void shell_load_art() {
    if (g_shell_art.loaded) return;
    g_shell_art.loaded = true;
    const LauncherShell* s = launcher_theme_game_shell();
    if (s->scene[0]) g_shell_art.scene = launcher_texture_load(shell_asset(s->scene).c_str());
    if (s->logo[0]) g_shell_art.logo = launcher_texture_load(shell_asset(s->logo).c_str());
    if (s->icon[0]) g_shell_art.icon = launcher_texture_load(shell_asset(s->icon).c_str());
    const LauncherMap* map = launcher_theme_game_map();
    if (map->image[0]) g_shell_art.map = launcher_texture_load(shell_asset(map->image).c_str());
}

// `t` scaled to cover [mn, mx] (cropped, centred), into `dl`.
void shell_image_cover(ImDrawList* dl, const LauncherTexture& t, ImVec2 mn, ImVec2 mx,
                       ImU32 tint = IM_COL32_WHITE, float rounding = 0.0f) {
    if (!t.id || t.w <= 0 || t.h <= 0) return;
    const float bw = mx.x - mn.x, bh = mx.y - mn.y;
    if (bw <= 0 || bh <= 0) return;
    const float box = bw / bh, img = (float)t.w / (float)t.h;
    ImVec2 uv0(0, 0), uv1(1, 1);
    if (img > box) {   // wider than the box: crop the sides
        const float keep = box / img;
        uv0.x = (1.0f - keep) * 0.5f;
        uv1.x = 1.0f - uv0.x;
    } else {           // taller: crop top and bottom
        const float keep = img / box;
        uv0.y = (1.0f - keep) * 0.5f;
        uv1.y = 1.0f - uv0.y;
    }
    if (rounding > 0.0f)
        dl->AddImageRounded(tid(t), mn, mx, uv0, uv1, tint, rounding);
    else
        dl->AddImage(tid(t), mn, mx, uv0, uv1, tint);
}

// `t` scaled to fit inside [mn, mx] (whole image, centred); returns where it went.
void shell_image_fit(ImDrawList* dl, const LauncherTexture& t, ImVec2 mn, ImVec2 mx,
                     ImVec2* out_mn = nullptr, ImVec2* out_mx = nullptr) {
    if (!t.id || t.w <= 0 || t.h <= 0) return;
    const float bw = mx.x - mn.x, bh = mx.y - mn.y;
    const float s = std::min(bw / (float)t.w, bh / (float)t.h);
    const float w = t.w * s, h = t.h * s;
    const ImVec2 a(mn.x + (bw - w) * 0.5f, mn.y + (bh - h) * 0.5f), b(a.x + w, a.y + h);
    dl->AddImage(tid(t), a, b);
    if (out_mn) *out_mn = a;
    if (out_mx) *out_mx = b;
}

// The scene behind the whole window, darkened so text over it stays readable:
// most on the left, where the Play page's words sit, and along both edges.
void shell_draw_scene(const LauncherTheme& th, ImVec2 pos, ImVec2 size) {
    shell_load_art();
    if (!g_shell_art.scene.id) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 mx(pos.x + size.x, pos.y + size.y);
    shell_image_cover(dl, g_shell_art.scene, pos, mx);
    const LngColor& bg = th.background;
    const float mid = pos.x + size.x * 0.62f;
    dl->AddRectFilledMultiColor(pos, ImVec2(mid, mx.y), imcol(bg, 0.94f), imcol(bg, 0.72f),
                                imcol(bg, 0.72f), imcol(bg, 0.94f));
    dl->AddRectFilledMultiColor(ImVec2(mid, pos.y), mx, imcol(bg, 0.72f), imcol(bg, 0.50f),
                                imcol(bg, 0.50f), imcol(bg, 0.72f));
    const float band = size.y * 0.22f;
    dl->AddRectFilledMultiColor(pos, ImVec2(mx.x, pos.y + band), imcol(bg, 0.85f), imcol(bg, 0.85f),
                                imcol(bg, 0.0f), imcol(bg, 0.0f));
    dl->AddRectFilledMultiColor(ImVec2(pos.x, mx.y - band), mx, imcol(bg, 0.0f), imcol(bg, 0.0f),
                                imcol(bg, 0.9f), imcol(bg, 0.9f));
}

// ---- tabs -----------------------------------------------------------------
enum ShellTab {
    SHELL_TAB_PLAY = 0,
    SHELL_TAB_CONTROLS,
    SHELL_TAB_CARDS,
    SHELL_TAB_MODS,
    SHELL_TAB_SETTINGS,
    SHELL_TAB_CONTENT,
    SHELL_TAB_ASSIST,
    SHELL_TAB_NETPLAY,
    SHELL_TAB_CREDITS,
    SHELL_TAB__COUNT,
};

// The dashboard is split three ways: Play, Controls and Memory Cards all draw
// in the dashboard view, and this says which.
int g_shell_dash_tab = SHELL_TAB_PLAY;

int shell_active_tab(const LauncherModel* m) {
    switch (m->view) {
        case LNG_VIEW_DASHBOARD: return g_shell_dash_tab;
        case LNG_VIEW_CONTROLLER: return SHELL_TAB_CONTROLS;
        case LNG_VIEW_MODS: return SHELL_TAB_MODS;
        case LNG_VIEW_SETTINGS: return SHELL_TAB_SETTINGS;
        case LNG_VIEW_CUSTOM_CONTENT: return SHELL_TAB_CONTENT;
        case LNG_VIEW_ASSIST_TOOLS: return SHELL_TAB_ASSIST;
        case LNG_VIEW_CREDITS: return SHELL_TAB_CREDITS;
        case LNG_VIEW_NETPLAY:
        case LNG_VIEW_NETPLAY_MODE:
        case LNG_VIEW_NETPLAY_SIGNIN:
        case LNG_VIEW_LOBBY: return SHELL_TAB_NETPLAY;
        default: return SHELL_TAB_PLAY;
    }
}

bool shell_tab_offered(const LauncherModel* m, int tab) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    switch (tab) {
        case SHELL_TAB_CONTROLS: return prof && find_composed(prof->panels_dashboard, "controller", (LauncherModel*)m);
        case SHELL_TAB_CARDS: return prof && find_composed(prof->panels_dashboard, "save", (LauncherModel*)m);
        case SHELL_TAB_MODS: return m->mods != nullptr;
        case SHELL_TAB_CONTENT: return launcher_model_custom_content_available(m);
        case SHELL_TAB_ASSIST: return m->has_assist_tools;
        case SHELL_TAB_NETPLAY: return m->netplay_supported;
        case SHELL_TAB_CREDITS: return m->credits_text && m->credits_text[0];
        default: return true;
    }
}

const char* shell_tab_label(int tab) {
    switch (tab) {
        case SHELL_TAB_PLAY: return "Play";
        case SHELL_TAB_CONTROLS: return "Controls";
        case SHELL_TAB_CARDS: return "Memory Cards";
        case SHELL_TAB_MODS: return "Mods";
        case SHELL_TAB_SETTINGS: return "Settings";
        case SHELL_TAB_CONTENT: return "Custom Content";
        case SHELL_TAB_ASSIST: return "Assist Tools";
        case SHELL_TAB_NETPLAY: return "Netplay";
        case SHELL_TAB_CREDITS: return "Credits";
        default: return "";
    }
}

void shell_open_tab(LauncherModel* m, int tab) {
    switch (tab) {
        case SHELL_TAB_PLAY:
        case SHELL_TAB_CONTROLS:
        case SHELL_TAB_CARDS:
            g_shell_dash_tab = tab;
            launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
            break;
        case SHELL_TAB_MODS:
            if (launcher_model_can_open_mods(m)) launcher_model_set_view(m, LNG_VIEW_MODS);
            break;
        case SHELL_TAB_SETTINGS: launcher_model_set_view(m, LNG_VIEW_SETTINGS); break;
        case SHELL_TAB_CONTENT: launcher_model_set_view(m, LNG_VIEW_CUSTOM_CONTENT); break;
        case SHELL_TAB_ASSIST: launcher_model_set_view(m, LNG_VIEW_ASSIST_TOOLS); break;
        case SHELL_TAB_NETPLAY: launcher_model_set_view(m, LNG_VIEW_NETPLAY_MODE); break;
        case SHELL_TAB_CREDITS: launcher_model_set_view(m, LNG_VIEW_CREDITS); break;
        default: break;
    }
}

// A glowing dot, the firefly under the open tab.
void shell_firefly(ImDrawList* dl, ImVec2 c, const LauncherTheme& th, float pulse) {
    const float r = px(3.0f);
    for (int i = 4; i >= 1; --i)
        dl->AddCircleFilled(c, r + px(2.5f) * i, imcol(th.accent2, 0.06f * (5 - i) * pulse), 20);
    dl->AddCircleFilled(c, r, imcol(th.accent2, 0.95f), 16);
}

// ---- header -----------------------------------------------------------------
// Brand on the left, the tabs after it, and the disc and version on the right.
void shell_draw_header(LauncherModel* m, const LauncherTheme& th) {
    shell_load_art();
    const LauncherShell* s = launcher_theme_game_shell();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = px(64.0f);
    const float mid = o.y + h * 0.5f;

    // Brand: icon, name, and the handwritten line under it.
    float x = o.x;
    if (g_shell_art.icon.id) {
        const float side = px(44.0f);
        dl->AddImageRounded(tid(g_shell_art.icon), ImVec2(x, mid - side * 0.5f),
                            ImVec2(x + side, mid + side * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                            IM_COL32_WHITE, px(10.0f));
        x += side + px(12.0f);
    }
    const char* brand = s->brand[0] ? s->brand : (m->game_name ? m->game_name : "");
    const ImVec2 bsz = shell_text_size(g_shell_brand, brand);
    const ImVec2 ksz = s->kicker[0] ? shell_text_size(g_shell_kicker_sm, s->kicker) : ImVec2(0, 0);
    const float block = bsz.y + (s->kicker[0] ? ksz.y - px(4.0f) : 0.0f);
    float y = mid - block * 0.5f;
    shell_text(dl, g_shell_brand, ImVec2(x, y), imcol(th.accent), brand);
    if (s->kicker[0])
        shell_text(dl, g_shell_kicker_sm, ImVec2(x, y + bsz.y - px(4.0f)), imcol(th.text_muted), s->kicker);
    x += std::max(bsz.x, ksz.x) + px(40.0f);

    // Status pill, measured first so the tabs know where to stop.
    const int verdict = m->profile && m->profile->verify.mode == 1 ? m->verify.verdict : -1;
    const char* disc = verdict == 1 ? "Disc verified"
                     : verdict == 2 ? "Disc: check details"
                     : verdict == 3 ? "Disc not verified"
                     : verdict == 0 ? "No disc yet" : nullptr;
    const LngColor& dot = verdict == 1 ? th.good : verdict == 0 ? th.text_muted : th.warn;
    char pill[96];
    const char* ver = recomp_launcher_get_game_version();
    if (disc && ver && ver[0]) snprintf(pill, sizeof pill, "%s  \xC2\xB7  v%s", ui_text(disc), ver);
    else if (disc) snprintf(pill, sizeof pill, "%s", ui_text(disc));
    else if (ver && ver[0]) snprintf(pill, sizeof pill, "v%s", ver);
    else pill[0] = '\0';
    float pill_x = o.x + w;
    if (pill[0]) {
        const ImVec2 psz = ImGui::CalcTextSize(pill);
        const float ph = px(32.0f), pad = px(14.0f), dot_w = disc ? px(14.0f) : 0.0f;
        const float pw = psz.x + pad * 2.0f + dot_w;
        pill_x = o.x + w - pw;
        const ImVec2 a(pill_x, mid - ph * 0.5f), b(o.x + w, mid + ph * 0.5f);
        dl->AddRectFilled(a, b, imcol(th.panel, 0.75f), ph * 0.5f);
        dl->AddRect(a, b, imcol(th.border), ph * 0.5f, 0, px(1.0f));
        if (disc) dl->AddCircleFilled(ImVec2(a.x + pad + px(3.0f), mid), px(3.5f), imcol(dot), 12);
        dl->AddText(ImVec2(a.x + pad + dot_w, mid - psz.y * 0.5f), imcol(th.text_muted), pill);
    }

    // Tabs. Each is a button in the nav order, so a pad or the keyboard walks
    // them like the stock header's buttons.
    const int active = shell_active_tab(m);
    const bool locked = m->view == LNG_VIEW_LOBBY;   // a seat is left from the footer
    const float now = (float)ImGui::GetTime();
    const float pulse = ui_motion::reduced() ? 1.0f : 0.75f + 0.25f * std::sin(now * 2.2f);
    ImFont* tf = g_shell_bold;
    for (int tab = 0; tab < SHELL_TAB__COUNT; ++tab) {
        if (!shell_tab_offered(m, tab)) continue;
        const char* label = ui_text(shell_tab_label(tab));
        const ImVec2 tsz = shell_text_size(tf, label);
        const float pad = px(14.0f);
        const float tw = tsz.x + pad * 2.0f;
        if (x + tw > pill_x - px(16.0f)) break;   // narrow window: the rest are cut
        ImGui::SetCursorScreenPos(ImVec2(x, o.y));
        ImGui::PushID(tab);
        const bool off = (locked && tab != active) || (tab == SHELL_TAB_MODS && !launcher_model_can_open_mods(m));
        ImGui::BeginDisabled(off);
        const bool clicked = ImGui::InvisibleButton("##shell_tab", ImVec2(tw, h), ImGuiButtonFlags_EnableNav);
        const bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused();
        ImGui::EndDisabled();
        ImGui::PopID();
        if (clicked && tab != active) shell_open_tab(m, tab);
        const bool on = tab == active;
        const float lift = ui_motion::fade(ImGui::GetID(label), hov || foc);
        LngColor c = on ? th.text : th.text_muted;
        if (off) c.a *= 0.45f;
        else if (!on) {
            c.r += (th.text.r - c.r) * lift;
            c.g += (th.text.g - c.g) * lift;
            c.b += (th.text.b - c.b) * lift;
        }
        shell_text(dl, tf, ImVec2(x + pad, mid - tsz.y * 0.5f), imcol(c), label);
        if (on) shell_firefly(dl, ImVec2(x + tw * 0.5f, mid + tsz.y * 0.5f + px(9.0f)), th, pulse);
        if (on && !ui_motion::reduced()) ui_motion::mark_busy();
        x += tw;
    }

    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, h));
    // A hairline under it, brightest where the brand sits.
    const ImVec2 u = ImGui::GetCursorScreenPos();
    dl->AddRectFilledMultiColor(u, ImVec2(u.x + w, u.y + px(1.0f)),
                                imcol(th.accent2, 0.55f), imcol(th.border, 0.4f),
                                imcol(th.border, 0.4f), imcol(th.accent2, 0.55f));
    ImGui::Dummy(ImVec2(0, px(18.0f)));
}

// ---- page titles ------------------------------------------------------------
// The handwritten kicker over a big title, for every tab but Play.
void shell_page_title(const LauncherTheme& th, const char* kicker, const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    float y = o.y;
    if (kicker && kicker[0]) y += shell_text(dl, g_shell_kicker_sm, ImVec2(o.x, y), imcol(th.accent), kicker).y - px(2.0f);
    y += shell_text(dl, g_shell_display, ImVec2(o.x, y), imcol(th.text), title).y;
    ImGui::Dummy(ImVec2(1.0f, y - o.y + px(10.0f)));
}

// ---- the shaped PLAY --------------------------------------------------------
// A leaf: big rounding on two opposite corners, small on the others.
void shell_leaf_path(ImDrawList* dl, ImVec2 a, ImVec2 b, float big, float small) {
    const float pi = 3.14159265f;
    const float hh = (b.y - a.y) * 0.5f;
    big = std::min(big, hh);
    small = std::min(small, hh);
    dl->PathArcTo(ImVec2(a.x + big, a.y + big), big, pi, pi * 1.5f, 12);
    dl->PathArcTo(ImVec2(b.x - small, a.y + small), small, pi * 1.5f, pi * 2.0f, 6);
    dl->PathArcTo(ImVec2(b.x - big, b.y - big), big, 0.0f, pi * 0.5f, 12);
    dl->PathArcTo(ImVec2(a.x + small, b.y - small), small, pi * 0.5f, pi, 6);
}

// Fills the current path with a vertical gradient, keeping the antialiased
// fringe's alpha.
void shell_fill_gradient(ImDrawList* dl, float y0, float y1, const LngColor& top, const LngColor& bot) {
    const int start = dl->VtxBuffer.Size;
    dl->PathFillConvex(IM_COL32_WHITE);
    const float span = std::max(1.0f, y1 - y0);
    for (int i = start; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        float t = (v.pos.y - y0) / span;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        const float r = top.r + (bot.r - top.r) * t, g = top.g + (bot.g - top.g) * t,
                    bl = top.b + (bot.b - top.b) * t, al = top.a + (bot.a - top.a) * t;
        const float fringe = (float)((v.col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
        v.col = IM_COL32((int)(r * 255.0f), (int)(g * 255.0f), (int)(bl * 255.0f),
                         (int)(al * fringe * 255.0f));
    }
}

bool shell_play_cta(const char* id, const char* label, ImVec2 size, bool enabled) {
    const LauncherTheme& th = *g_th;
    if (!enabled) ImGui::BeginDisabled();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clk = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), foc = ImGui::IsItemFocused();
    const ImVec2 mn = p, mx(p.x + size.x, p.y + size.y);
    const float big = px(42.0f), small = px(16.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiID item = ImGui::GetItemID();
    const float lift = ui_motion::fade(item, enabled && (hov || foc));
    const float press = ui_motion::fade(item + 1, enabled && act && hov, 40.0f);
    const bool still = ui_motion::reduced();
    const float now = (float)ImGui::GetTime();
    const float breathe = enabled && !still ? 0.5f + 0.5f * std::sin(now * 1.7f) : 0.0f;
    const ImVec2 centre((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
    if (enabled && (hov || foc)) ui_ambient::launcher_field().attract(centre);

    if (enabled) {   // glow: the leaf, grown and faint, a few times over
        const float glow = 0.55f + 0.45f * lift + 0.15f * breathe * (1.0f - lift);
        for (int i = 6; i >= 1; --i) {
            const float g = px(3.0f) * i;
            shell_leaf_path(dl, ImVec2(mn.x - g, mn.y - g), ImVec2(mx.x + g, mx.y + g), big + g, small + g);
            dl->PathFillConvex(imcol(th.accent, glow * 0.05f * (7 - i) / 6.0f * 2.0f));
        }
        if (!still) ui_motion::mark_busy();
    }
    shell_leaf_path(dl, mn, mx, big, small);
    if (enabled) {
        LngColor top = th.accent, bot = th.accent_dim;
        top.r += (1.0f - top.r) * 0.10f * lift;
        top.g += (1.0f - top.g) * 0.10f * lift;
        top.b += (1.0f - top.b) * 0.10f * lift;
        shell_fill_gradient(dl, mn.y, mx.y, top, bot);
    } else {
        shell_fill_gradient(dl, mn.y, mx.y, th.panel_hovered, th.panel);
    }
    // The gold ring just inside the edge.
    const float in = px(5.0f);
    shell_leaf_path(dl, ImVec2(mn.x + in, mn.y + in), ImVec2(mx.x - in, mx.y - in), big - in, small - in * 0.5f);
    dl->PathStroke(enabled ? imcol(th.accent2, 0.55f + 0.35f * lift) : imcol(th.border), ImDrawFlags_Closed, px(1.5f));
    shell_leaf_path(dl, mn, mx, big, small);
    dl->PathStroke(enabled ? imcol(th.accent, 0.9f) : imcol(th.border), ImDrawFlags_Closed, px(1.0f));
    if (press > 0.0f) {
        shell_leaf_path(dl, mn, mx, big, small);
        dl->PathFillConvex(IM_COL32(0, 0, 0, (int)(50.0f * press)));
    }
    if (clk && enabled) ui_ambient::launcher_field().burst(centre, 36);
#if !defined(IMGUI_HAS_RECOMP_NAV_RECT)
    if (foc) {
        const float g = px(3.0f);
        shell_leaf_path(dl, ImVec2(mn.x - g, mn.y - g), ImVec2(mx.x + g, mx.y + g), big + g, small + g);
        dl->PathStroke(imcol(th.focus_ring), ImDrawFlags_Closed, px(th.focus_ring_width));
    }
#endif

    // "▶ PLAY", the label in the brand face.
    ImFont* f = g_shell_brand;
    const ImVec2 tsz = shell_text_size(f, label);
    const float tri = px(16.0f), gap = px(14.0f);
    const float total = tri + gap + tsz.x;
    const float cx = centre.x - total * 0.5f, cy = centre.y;
    const ImU32 fg = imcol(enabled ? th.accent_text : th.text_muted);
    dl->AddTriangleFilled(ImVec2(cx, cy - tri * 0.6f), ImVec2(cx, cy + tri * 0.6f), ImVec2(cx + tri, cy), fg);
    shell_text(dl, f, ImVec2(cx + tri + gap, cy - tsz.y * 0.5f), fg, label);
    if (!enabled) ImGui::EndDisabled();
    return clk && enabled;
}

// ---- cards and frames ------------------------------------------------------------
// `text` cut to `width` with an ellipsis, in the current font.
std::string shell_fit_text(const char* text, float width) {
    std::string t = text;
    if (ImGui::CalcTextSize(t.c_str()).x <= width) return t;
    while (!t.empty()) {
        size_t at = t.size() - 1;
        while (at && ((unsigned char)t[at] & 0xC0) == 0x80) --at;   // whole UTF-8 characters
        t.resize(at);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (ImGui::CalcTextSize((t + "\xE2\x80\xA6").c_str()).x <= width) break;
    }
    return t + "\xE2\x80\xA6";
}


// A card: the panel colour a touch translucent so the scene shows through.
void shell_card_rect(ImDrawList* dl, const LauncherTheme& th, ImVec2 a, ImVec2 b) {
    dl->AddRectFilled(a, b, imcol(th.panel, 0.82f), px(14.0f));
    dl->AddRect(a, b, imcol(th.border), px(14.0f), 0, px(1.0f));
}


// Gold brackets at the four corners of a frame. They stand a little outside
// it, so a frame flush with the page's edge needs the clip widened sideways to
// match; up and down, the page still clips them.
void shell_corners(ImDrawList* dl, const LauncherTheme& th, ImVec2 a, ImVec2 b) {
    const float l = px(22.0f), t = px(2.5f), o = px(6.0f);
    const ImU32 c = imcol(th.accent2, 0.9f);
    const ImVec2 A(a.x - o, a.y - o), B(b.x + o, b.y + o);
    const ImVec2 cmin = dl->GetClipRectMin(), cmax = dl->GetClipRectMax();
    dl->PushClipRect(ImVec2(cmin.x - o, cmin.y), ImVec2(cmax.x + o, cmax.y));
    dl->AddRectFilled(A, ImVec2(A.x + l, A.y + t), c);
    dl->AddRectFilled(A, ImVec2(A.x + t, A.y + l), c);
    dl->AddRectFilled(ImVec2(B.x - l, A.y), ImVec2(B.x, A.y + t), c);
    dl->AddRectFilled(ImVec2(B.x - t, A.y), ImVec2(B.x, A.y + l), c);
    dl->AddRectFilled(ImVec2(A.x, B.y - t), ImVec2(A.x + l, B.y), c);
    dl->AddRectFilled(ImVec2(A.x, B.y - l), ImVec2(A.x + t, B.y), c);
    dl->AddRectFilled(ImVec2(B.x - l, B.y - t), B, c);
    dl->AddRectFilled(ImVec2(B.x - t, B.y - l), B, c);
    dl->PopClipRect();
}


void shell_draw_picture_card(LauncherModel* m, const LauncherTheme& th, float w) {
    if (!psx_preset_available(m)) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float h = px(92.0f), pad = px(18.0f);
    shell_card_rect(dl, th, o, ImVec2(o.x + w, o.y + h));
    const int cur = psx_current_preset(m);
    shell_text(dl, g_shell_bold, ImVec2(o.x + pad, o.y + pad - px(2.0f)), imcol(th.text), ui_text("Picture"));
    const char* note = cur == 0 ? "Native resolution, as the PlayStation drew it."
                     : cur == 1 ? "High resolution, corrected geometry and filtering."
                                : "Custom: set in Settings.";
    shell_text(dl, nullptr, ImVec2(o.x + pad, o.y + pad + px(22.0f)), imcol(th.text_muted), ui_text(note));
    // Faithful | Best, a segmented control on the right.
    const char* names[2] = {ui_text("Faithful"), ui_text("Best")};
    bool tip = false;
    const float seg_w = px(104.0f), seg_h = px(36.0f);
    const ImVec2 sa(o.x + w - pad - seg_w * 2.0f, o.y + (h - seg_h) * 0.5f);
    dl->AddRectFilled(sa, ImVec2(sa.x + seg_w * 2.0f, sa.y + seg_h), imcol(th.background, 0.6f), seg_h * 0.5f);
    for (int i = 0; i < 2; ++i) {
        const ImVec2 a(sa.x + seg_w * i, sa.y), b(a.x + seg_w, a.y + seg_h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##shell_preset", ImVec2(seg_w, seg_h), ImGuiButtonFlags_EnableNav) && cur != i)
            psx_apply_preset(m, i == 1);
        const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        tip |= ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
        ImGui::PopID();
        if (cur == i) dl->AddRectFilled(ImVec2(a.x + px(3), a.y + px(3)), ImVec2(b.x - px(3), b.y - px(3)),
                                        imcol(th.accent), (seg_h - px(6)) * 0.5f);
        else if (hov) dl->AddRectFilled(ImVec2(a.x + px(3), a.y + px(3)), ImVec2(b.x - px(3), b.y - px(3)),
                                        imcol(th.control_hovered), (seg_h - px(6)) * 0.5f);
        const ImVec2 tsz = ImGui::CalcTextSize(names[i]);
        dl->AddText(ImVec2((a.x + b.x - tsz.x) * 0.5f, (a.y + b.y - tsz.y) * 0.5f),
                    imcol(cur == i ? th.accent_text : th.text), names[i]);
    }
    if (tip)
        ImGui::SetTooltip("%s", ui_text("Applies next launch. Audio, bindings, cards and game tuning are kept."));
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, h));
}


// The disc is not ready: the dashboard's own game panel, where it is chosen.
bool shell_disc_needed(const LauncherModel* m) {
    if (m->profile && m->profile->verify.mode == 1) return m->verify.verdict != 1;
    return !launcher_model_rom_sources_ready(m);
}


// ---- the game's save, read from the card file ---------------------------------
// A PS1 card file is 128 KiB: a directory block of 15 frames, then 15 blocks
// of 8 KiB. The Play page needs one save (the [map] section names it), its
// icon and title, and the bytes the map reads progress from, so it reads the
// file itself, read-only, again only when the file's size or time changes.
struct ShellSave {
    bool found = false;
    int slot = 0;                       // which card: 0 or 1
    std::string title;
    unsigned blocks = 0;
    bool has_icon = false;
    uint32_t icon[256] = {};            // RGBA, low byte red; the first frame
    std::vector<unsigned char> block;   // the save's first block
};
struct ShellCards {
    std::string path[2];
    long long stamp[2] = {0, 0};
    bool exists[2] = {false, false};
    double next_check = 0.0;
    ShellSave save;
};
ShellCards g_shell_cards;

// The card file's size and time folded into one number; false when it is not there.
bool shell_card_stamp(const std::string& path, long long* stamp) {
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::u8path(path);
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return false;
    const auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return false;
    *stamp = (long long)t.time_since_epoch().count() ^ ((long long)size << 40);
    return true;
}

// The title in the save's header is Shift-JIS, usually full-width letters.
// Keeps what reads as Latin text; anything else becomes a space.
std::string shell_card_title(const unsigned char* t, size_t n) {
    std::string out;
    for (size_t i = 0; i < n && t[i];) {
        const unsigned c = t[i];
        if (c < 0x80) { out += (char)c; ++i; continue; }
        if (i + 1 >= n) break;
        const unsigned d = t[i + 1];
        char ch = ' ';
        if (c == 0x82 && d >= 0x4F && d <= 0x58) ch = (char)('0' + d - 0x4F);
        else if (c == 0x82 && d >= 0x60 && d <= 0x79) ch = (char)('A' + d - 0x60);
        else if (c == 0x82 && d >= 0x81 && d <= 0x9A) ch = (char)('a' + d - 0x81);
        else if (c == 0x81) {
            static const struct { unsigned char code; char ch; } kPunct[] = {
                {0x40, ' '}, {0x43, ','}, {0x44, '.'}, {0x46, ':'}, {0x47, ';'}, {0x48, '?'}, {0x49, '!'},
                {0x5E, '/'}, {0x69, '('}, {0x6A, ')'}, {0x7B, '+'}, {0x7C, '-'}, {0x93, '%'}, {0x95, '&'},
                {0x66, '\''}, {0x68, '"'}};
            for (const auto& p : kPunct) if (p.code == d) ch = p.ch;
        }
        out += ch;
        i += 2;
    }
    std::string tidy;   // one space between words, none at the ends
    for (char ch : out) {
        if (ch == ' ' && (tidy.empty() || tidy.back() == ' ')) continue;
        tidy += ch;
    }
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    return tidy;
}

// Finds the save called `name` in a card image; fills `out` when it is there.
bool shell_card_find(const std::vector<unsigned char>& card, const char* name, int slot, ShellSave* out) {
    if (card.size() != 128u * 1024u || card[0] != 'M' || card[1] != 'C' || !name || !name[0]) return false;
    const size_t name_len = std::strlen(name);
    for (int frame = 1; frame <= 15; ++frame) {
        const unsigned char* d = card.data() + frame * 128;
        const uint32_t state = (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
        if (state != 0x51) continue;   // the first block of a file in use
        if (std::strncmp((const char*)d + 0x0A, name, name_len) != 0 || (name_len < 20 && d[0x0A + name_len] != 0)) continue;
        const unsigned char* b = card.data() + frame * 8192;
        if (b[0] != 'S' || b[1] != 'C') continue;
        out->found = true;
        out->slot = slot;
        const uint32_t size = (uint32_t)d[4] | (uint32_t)d[5] << 8 | (uint32_t)d[6] << 16 | (uint32_t)d[7] << 24;
        out->blocks = size / 8192u ? size / 8192u : 1u;
        out->title = shell_card_title(b + 4, 64);
        out->block.assign(b, b + 8192);
        if (b[2] >= 0x11 && b[2] <= 0x13) {   // a 16-colour icon: palette at 0x60, pixels at 0x80
            uint32_t pal[16];
            for (int i = 0; i < 16; ++i) {
                const unsigned v = b[0x60 + 2 * i] | b[0x61 + 2 * i] << 8;
                const unsigned r = (v & 31) << 3, g = ((v >> 5) & 31) << 3, bl = ((v >> 10) & 31) << 3;
                pal[i] = v == 0 ? 0u : (0xFFu << 24 | (bl | bl >> 5) << 16 | (g | g >> 5) << 8 | (r | r >> 5));
            }
            for (int p = 0; p < 256; ++p) {
                const unsigned char px = b[0x80 + p / 2];
                out->icon[p] = pal[(p & 1) ? px >> 4 : px & 15];
            }
            out->has_icon = true;
        }
        return true;
    }
    return false;
}

void shell_cards_poll(LauncherModel* m) {
    ShellCards& c = g_shell_cards;
    const double now = ImGui::GetTime();
    if (now < c.next_check) return;
    c.next_check = now + 1.5;
    bool changed = false;
    for (int slot = 0; slot < 2; ++slot) {
        const std::string path = m->s.memcard_path[slot];
        long long stamp = 0;
        const bool exists = !path.empty() && shell_card_stamp(path, &stamp);
        if (path == c.path[slot] && exists == c.exists[slot] && stamp == c.stamp[slot]) continue;
        c.path[slot] = path;
        c.exists[slot] = exists;
        c.stamp[slot] = stamp;
        changed = true;
    }
    if (!changed) return;
    c.save = ShellSave();
    const LauncherMap* map = launcher_theme_game_map();
    for (int slot = 0; slot < 2 && !c.save.found; ++slot) {
        if (!c.exists[slot]) continue;
        std::ifstream f(std::filesystem::u8path(c.path[slot]), std::ios::binary);
        std::vector<unsigned char> card(128u * 1024u + 1u);
        f.read((char*)card.data(), (std::streamsize)card.size());
        card.resize((size_t)f.gcount());
        shell_card_find(card, map->save, slot, &c.save);
    }
}

// How many of a stop's parts the save marks done.
int shell_stop_done(const LauncherMapStop& stop) {
    const ShellSave& s = g_shell_cards.save;
    const int base = launcher_theme_game_map()->offset;
    int done = 0;
    for (int k = 0; k < stop.flag_count; ++k) {
        const size_t at = (size_t)base + stop.byte[k];
        if (s.found && at < s.block.size() && (s.block[at] >> stop.bit[k] & 1)) ++done;
    }
    return done;
}
bool shell_part_done(const LauncherMapStop& stop, int k) {
    const ShellSave& s = g_shell_cards.save;
    const size_t at = (size_t)launcher_theme_game_map()->offset + stop.byte[k];
    return s.found && at < s.block.size() && (s.block[at] >> stop.bit[k] & 1);
}

// The save's icon, 16x16 pixels drawn as squares.
void shell_save_icon(ImDrawList* dl, ImVec2 p, float side) {
    const ShellSave& s = g_shell_cards.save;
    if (!s.has_icon) return;
    const float cell = side / 16.0f;
    for (int i = 0; i < 256; ++i) {
        const uint32_t c = s.icon[i];
        if (!(c >> 24)) continue;
        const ImVec2 a(p.x + (i % 16) * cell, p.y + (i / 16) * cell);
        dl->AddRectFilled(a, ImVec2(a.x + cell + 0.5f, a.y + cell + 0.5f), c);
    }
}

// ---- pictures from the player's disc -------------------------------------------
// [map] can name pictures that live on the game's disc (a part's postcard, the
// map). They are read from the disc the player chose, once it is verified,
// and kept only as textures: nothing is copied or written anywhere.
struct ShellDiscPic {
    LauncherTexture tex{};
    float aspect = 4.0f / 3.0f;   // as shown, not as stored
};
struct ShellDiscArt {
    std::string disc;   // what they were read from; empty = none
    ShellDiscPic map;
    ShellDiscPic cards[LAUNCHER_MAP_CARDS];
};
ShellDiscArt g_shell_disc_art;

ShellDiscPic shell_disc_picture(PsxDisc* d, const LauncherDiscPicture& p) {
    ShellDiscPic out;
    std::vector<uint8_t> bs(0x40000);   // larger than any still frame
    const size_t n = psx_disc_read_file(d, p.file, p.offset, bs.data(), bs.size());
    std::vector<uint8_t> rgba((size_t)p.w * (size_t)p.h * 4u);
    if (!n || !psx_bs_decode(bs.data(), n, p.w, p.h, rgba.data())) return out;
    const bool cut = p.crop[2] > 0;
    const int x0 = cut ? p.crop[0] : 0, y0 = cut ? p.crop[1] : 0;
    const int cw = (cut ? p.crop[2] : p.w) - x0, ch = (cut ? p.crop[3] : p.h) - y0;
    std::vector<uint8_t> part((size_t)cw * (size_t)ch * 4u);
    for (int y = 0; y < ch; ++y)
        std::memcpy(&part[(size_t)y * cw * 4u], &rgba[((size_t)(y0 + y) * p.w + x0) * 4u], (size_t)cw * 4u);
    out.tex = launcher_texture_from_rgba(part.data(), cw, ch);
    // The frame fills a 4:3 screen, so its pixels are not square.
    out.aspect = (float)cw / (float)ch * ((float)p.h * 4.0f / 3.0f) / (float)p.w;
    return out;
}

void shell_disc_art_poll(LauncherModel* m) {
    ShellDiscArt& a = g_shell_disc_art;
    const std::string disc = shell_disc_needed(m) ? std::string() : std::string(m->rom_full);
    if (disc == a.disc) return;
    launcher_texture_free(&a.map.tex);
    for (ShellDiscPic& c : a.cards) launcher_texture_free(&c.tex);
    a = ShellDiscArt();
    a.disc = disc;
    const LauncherMap* map = launcher_theme_game_map();
    if (disc.empty() || (!map->has_disc_image && !map->card_count)) return;
    PsxDisc* d = psx_disc_open(disc.c_str());
    if (!d) return;
    // The disc's map only when every stop has a place on it.
    bool placed = map->has_disc_image && map->stop_count > 0;
    for (int i = 0; placed && i < map->stop_count; ++i) placed = map->has_disc_pos[i] != 0;
    if (placed) a.map = shell_disc_picture(d, map->disc_image);
    for (int i = 0; i < map->card_count; ++i) a.cards[i] = shell_disc_picture(d, map->cards[i].pic);
    psx_disc_close(d);
}

// The postcard a stop's part `k` earns; null when there is none to show.
const ShellDiscPic* shell_part_card(const LauncherMapStop& stop, int k) {
    const LauncherMap* map = launcher_theme_game_map();
    for (int i = 0; i < map->card_count; ++i)
        if (map->cards[i].byte == stop.byte[k] && map->cards[i].bit == stop.bit[k])
            return g_shell_disc_art.cards[i].tex.id ? &g_shell_disc_art.cards[i] : nullptr;
    return nullptr;
}

// The map's picture: the disc's, when it was read, else the theme's.
const LauncherTexture& shell_map_tex() {
    return g_shell_disc_art.map.tex.id ? g_shell_disc_art.map.tex : g_shell_art.map;
}
float shell_map_aspect() {
    if (g_shell_disc_art.map.tex.id) return g_shell_disc_art.map.aspect;
    return g_shell_art.map.h > 0 ? (float)g_shell_art.map.w / (float)g_shell_art.map.h : 1.0f;
}
// A stop's place on the map shown, 0 to 1 across and down.
ImVec2 shell_stop_xy(const LauncherMap* map, int i) {
    if (g_shell_disc_art.map.tex.id && map->has_disc_pos[i]) return ImVec2(map->disc_x[i], map->disc_y[i]);
    return ImVec2(map->stops[i].x, map->stops[i].y);
}

// ---- the expedition map ---------------------------------------------------------
// Turns the vertices drawn since `start` about `c`: by `angle` radians, and
// scaled by `scale`. For the tilted, landing stamps.
void shell_transform_since(ImDrawList* dl, int start, ImVec2 c, float angle, float scale) {
    const float co = std::cos(angle) * scale, si = std::sin(angle) * scale;
    for (int i = start; i < dl->VtxBuffer.Size; ++i) {
        ImVec2& p = dl->VtxBuffer[i].pos;
        const float dx = p.x - c.x, dy = p.y - c.y;
        p = ImVec2(c.x + dx * co - dy * si, c.y + dx * si + dy * co);
    }
}

// Ink on paper: the text with a soft parchment halo so it reads over the map.
void shell_ink_text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, const char* text, ImU32 ink, ImU32 paper) {
    if (!f) f = ImGui::GetFont();
    const float halo = size * 0.08f;
    static const float kHalo[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, 1}, {-1, 1}, {1, -1}};
    for (const auto& o : kHalo) dl->AddText(f, size, ImVec2(p.x + o[0] * halo, p.y + o[1] * halo), paper, text);
    dl->AddText(f, size, p, ink, text);
}

// The stop that is hovered or focused, on the map or in the chip row. The
// map and the chips draw at different times, so each frame reads what the
// last frame noted and notes the next.
int g_shell_hot_prev = -1, g_shell_hover_next = -1, g_shell_focus_next = -1;
// Notes what an item says this frame. The pointer wins over focus, and focus
// counts only while a pad or the keyboard is steering: a mouse click leaves
// its item focused, and that must not keep it lit while the pointer is on
// another stop.
void shell_note_hot(int i) {
    if (ImGui::IsItemHovered()) g_shell_hover_next = i;
    else if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) g_shell_focus_next = i;
}
// When each stop was first drawn as done in this run, for its landing.
double g_shell_stamped_at[LAUNCHER_MAP_STOPS];
bool g_shell_stamp_seen[LAUNCHER_MAP_STOPS];

const ImU32 kShellInk = IM_COL32(59, 44, 27, 255);
const ImU32 kShellPaper = IM_COL32(239, 227, 196, 235);
const ImU32 kShellStampInk = IM_COL32(168, 54, 14, 240);

void shell_draw_map(LauncherModel* m, const LauncherTheme& th, ImVec2 a, ImVec2 b) {
    const LauncherMap* map = launcher_theme_game_map();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool still = ui_motion::reduced();
    const float now = (float)ImGui::GetTime();
    const float w = b.x - a.x, h = b.y - a.y;

    // The sheet: a shadow under it, the map a shade darker than drawn so it
    // sits in the dusk of the page, and its edges burnt.
    for (int i = 6; i >= 1; --i) {
        const float g = px(3.0f) * i;
        dl->AddRectFilled(ImVec2(a.x - g, a.y - g + px(10)), ImVec2(b.x + g, b.y + g + px(10)),
                          IM_COL32(0, 0, 0, 18), px(6.0f) + g);
    }
    dl->AddImageRounded(tid(shell_map_tex()), a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(232, 226, 214, 255), px(6.0f));
    const float burn = std::min(w, h) * 0.10f;
    const ImU32 edge = IM_COL32(40, 28, 12, 110), clear = IM_COL32(40, 28, 12, 0);
    dl->AddRectFilledMultiColor(a, ImVec2(b.x, a.y + burn), edge, edge, clear, clear);
    dl->AddRectFilledMultiColor(ImVec2(a.x, b.y - burn), b, clear, clear, edge, edge);
    dl->AddRectFilledMultiColor(a, ImVec2(a.x + burn, b.y), edge, clear, clear, edge);
    dl->AddRectFilledMultiColor(ImVec2(b.x - burn, a.y), b, clear, edge, edge, clear);
    shell_corners(dl, th, a, b);

    // Everything on the map grows and shrinks with it: drawn for a map 378 units
    // tall, so a big window does not leave specks on a big sheet, nor a small
    // one a heap.
    const float ms = std::min(std::max(h / px(378.0f), 0.75f), 2.6f);
    auto mp = [ms](float v) { return px(v) * ms; };
    const int n = map->stop_count;
    ImVec2 pos[LAUNCHER_MAP_STOPS];
    int done[LAUNCHER_MAP_STOPS];
    for (int i = 0; i < n; ++i) {
        const ImVec2 xy = shell_stop_xy(map, i);
        pos[i] = ImVec2(a.x + xy.x * w, a.y + xy.y * h);
        done[i] = shell_stop_done(map->stops[i]);
    }
    const float pin_r = mp(8.0f), stamp_r = mp(40.0f);
    auto complete = [&](int i) { return map->stops[i].flag_count > 0 && done[i] == map->stops[i].flag_count; };
    // Earned postcards stand in for the stamp: a stop with any is drawn as its
    // cards pinned to the map, and takes the room a stamp would.
    int cards[LAUNCHER_MAP_STOPS];
    for (int i = 0; i < n; ++i) {
        cards[i] = 0;
        for (int k = 0; k < map->stops[i].flag_count; ++k)
            if (shell_part_card(map->stops[i], k) && shell_part_done(map->stops[i], k)) ++cards[i];
    }
    auto big = [&](int i) { return complete(i) || cards[i] > 0; };
    // Half the room each stop takes; a fanned pair is wider than it is tall.
    const float card_tall = h * 0.112f;
    float ex[LAUNCHER_MAP_STOPS], ey[LAUNCHER_MAP_STOPS];
    for (int i = 0; i < n; ++i) {
        ex[i] = ey[i] = complete(i) ? stamp_r : pin_r + mp(4.0f);
        if (!cards[i]) continue;
        int slots = 0;
        float wide = 0.0f;
        for (int k = 0; k < map->stops[i].flag_count; ++k)
            if (const ShellDiscPic* pc = shell_part_card(map->stops[i], k)) {
                ++slots;
                wide = std::max(wide, card_tall * pc->aspect);
            }
        ex[i] = wide * (0.5f + 0.225f * (slots - 1)) + mp(3.0f);
        ey[i] = card_tall * (0.5f + 0.11f * (slots - 1)) + mp(5.0f);
    }
    // Stamps are bigger than pins: two close places (Belize and Colombia)
    // would overlap. Each pushes the other away until they part, all stay
    // inside the sheet, and a stamp moved off its place keeps a line to it.
    ImVec2 at[LAUNCHER_MAP_STOPS];
    for (int i = 0; i < n; ++i) at[i] = pos[i];
    for (int pass = 0; pass < 24; ++pass) {
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (cards[i] || cards[j]) {
                    // Postcards are boxes: they part the short way, and keep
                    // off a plain pin, which stays where it is.
                    const float bx = at[j].x - at[i].x, by = at[j].y - at[i].y;
                    const float ox = ex[i] + ex[j] + mp(4.0f) - std::fabs(bx), oy = ey[i] + ey[j] + mp(4.0f) - std::fabs(by);
                    if (ox <= 0.0f || oy <= 0.0f) continue;
                    const float mi = !big(i) ? 0.0f : big(j) ? 0.5f : 1.0f, mj = big(j) ? 1.0f - mi : 0.0f;
                    if (ox < oy) {
                        const float s = bx < 0.0f ? -ox : ox;
                        at[i].x -= s * mi; at[j].x += s * mj;
                    } else {
                        const float s = by < 0.0f ? -oy : oy;
                        at[i].y -= s * mi; at[j].y += s * mj;
                    }
                    continue;
                }
                if (!big(i) || !big(j)) continue;
                float dx = at[j].x - at[i].x, dy = at[j].y - at[i].y;
                float d = std::sqrt(dx * dx + dy * dy);
                const float need = stamp_r * 2.0f + mp(4.0f);
                if (d >= need) continue;
                if (d < 0.01f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
                const float push = (need - d) * 0.5f;
                at[i].x -= dx / d * push; at[i].y -= dy / d * push;
                at[j].x += dx / d * push; at[j].y += dy / d * push;
            }
        }
        for (int i = 0; i < n; ++i) {
            const float edge_x = (cards[i] ? ex[i] : stamp_r) + mp(6.0f), edge_y = (cards[i] ? ey[i] : stamp_r) + mp(6.0f);
            at[i].x = std::min(std::max(at[i].x, a.x + edge_x), b.x - edge_x);
            at[i].y = std::min(std::max(at[i].y, a.y + edge_y), b.y - edge_y);
        }
    }

    // Hit areas first, so hovering any stop is known before anything draws.
    int hot = g_shell_hot_prev;
    for (int i = 0; i < n; ++i) {
        const ImVec2 r = cards[i] ? ImVec2(ex[i], ey[i]) : complete(i) ? ImVec2(stamp_r, stamp_r) : ImVec2(mp(16.0f), mp(16.0f));
        if (big(i)) pos[i] = at[i];   // from here on a stamp is where it was pushed to
        ImGui::SetCursorScreenPos(ImVec2(pos[i].x - r.x, pos[i].y - r.y));
        ImGui::PushID(1000 + i);
        ImGui::InvisibleButton("##shell_stop", ImVec2(r.x * 2.0f, r.y * 2.0f), ImGuiButtonFlags_EnableNav);
        shell_note_hot(i);
        if (ImGui::IsItemHovered()) hot = i;   // the pointer shows at once, not a frame late
        ImGui::PopID();
    }
    if (hot >= 0 && hot < n) ui_ambient::launcher_field().attract(pos[hot]);

    // Labels: each tries beside its pin, then the other side, above, below,
    // and further out, and takes the first place clear of every pin, stamp
    // and label already placed. A label set apart from its pin gets a leader.
    struct Box { ImVec2 a, b; };
    std::vector<Box> taken;
    for (int i = 0; i < n; ++i) {
        taken.push_back({ImVec2(pos[i].x - ex[i], pos[i].y - ey[i]), ImVec2(pos[i].x + ex[i], pos[i].y + ey[i])});
    }
    ImFont* lf = ms > 1.2f && g_shell_kicker ? g_shell_kicker : g_shell_kicker_sm;   // the nearer raster, so big names stay sharp
    if (!lf) lf = ImGui::GetFont();
    const float ls = (g_shell_kicker_sm ? g_shell_kicker_sm->FontSize : ImGui::GetFontSize()) * ms;
    for (int i = 0; i < n; ++i) {
        if (complete(i) && !cards[i]) continue;   // a stamp carries its own name
        const char* name = map->stops[i].name;
        const ImVec2 ts = lf->CalcTextSizeA(ls, FLT_MAX, 0.0f, name);
        const float gap = mp(12.0f);
        const ImVec2 p = pos[i];
        // Clear of the pin, or of its postcards.
        const float gx = cards[i] ? ex[i] + mp(1.0f) : gap, gy = cards[i] ? ey[i] + mp(1.0f) : gap;
        const float fx = gx + gap * 1.2f, up = cards[i] ? gy : 0.0f;
        const ImVec2 tries[] = {
            {p.x + gx, p.y - ts.y * 0.5f}, {p.x - gx - ts.x, p.y - ts.y * 0.5f},
            {p.x - ts.x * 0.5f, p.y - gy - ts.y}, {p.x - ts.x * 0.5f, p.y + gy},
            {p.x + fx, p.y - up - ts.y - gap * 0.6f}, {p.x - fx - ts.x, p.y - up - ts.y - gap * 0.6f},
            {p.x + fx, p.y + up + gap * 0.6f}, {p.x - fx - ts.x, p.y + up + gap * 0.6f},
            {p.x - ts.x * 0.5f, p.y - gy - gap * 2.0f - ts.y}, {p.x - ts.x * 0.5f, p.y + gy + gap * 2.0f}};
        int pick = 0;
        float least = FLT_MAX;   // no place is clear: the one that covers least
        for (int t = 0; t < (int)(sizeof tries / sizeof tries[0]); ++t) {
            const Box box{tries[t], ImVec2(tries[t].x + ts.x, tries[t].y + ts.y)};
            bool clear_here = box.a.x >= a.x + mp(4) && box.b.x <= b.x - mp(4) && box.a.y >= a.y + mp(4) && box.b.y <= b.y - mp(4);
            float over = clear_here ? 0.0f : ts.x * ts.y;   // off the sheet is as bad as covered
            for (const Box& q : taken) {
                const float ix = std::min(box.b.x, q.b.x) - std::max(box.a.x, q.a.x), iy = std::min(box.b.y, q.b.y) - std::max(box.a.y, q.a.y);
                if (ix <= 0.0f || iy <= 0.0f) continue;
                clear_here = false;
                over += ix * iy;
            }
            if (clear_here) { pick = t; break; }
            if (over < least) { least = over; pick = t; }
        }
        const ImVec2 at = tries[pick];
        taken.push_back({at, ImVec2(at.x + ts.x, at.y + ts.y)});
        if (pick >= 4) {   // set apart: a short ink leader from the pin to the label
            const ImVec2 to(std::min(std::max(p.x, at.x), at.x + ts.x), std::min(std::max(p.y, at.y + ts.y * 0.5f), at.y + ts.y));
            dl->AddLine(p, to, IM_COL32(59, 44, 27, 150), mp(1.2f));
        }
        const bool lit = i == hot;
        shell_ink_text(dl, lf, ls, at, name, lit ? kShellStampInk : kShellInk, kShellPaper);
    }

    // Pins and stamps.
    bool moving = false;
    for (int i = 0; i < n; ++i) {
        const ImVec2 p = pos[i];
        const LauncherMapStop& stop = map->stops[i];
        const bool lit = i == hot;
        if (cards[i]) {
            // Its postcards, pinned up and fanned: earned ones in full, a
            // faint outline where one is still to come.
            const ImVec2 home(a.x + shell_stop_xy(map, i).x * w, a.y + shell_stop_xy(map, i).y * h);
            const float moved = std::sqrt((p.x - home.x) * (p.x - home.x) + (p.y - home.y) * (p.y - home.y));
            if (moved > mp(6.0f)) {
                dl->AddLine(home, p, IM_COL32(168, 54, 14, 170), mp(1.5f));
                dl->AddCircleFilled(home, mp(3.5f), kShellStampInk, 12);
            }
            const float ch = card_tall * (lit ? 1.12f : 1.0f);
            int slots = 0;
            for (int k = 0; k < stop.flag_count; ++k) slots += shell_part_card(stop, k) ? 1 : 0;
            for (int pass = 0; pass < 2; ++pass)   // outlines first, so they never cover an earned one
            for (int k = 0, slot = -1; k < stop.flag_count; ++k) {
                const ShellDiscPic* pc = shell_part_card(stop, k);
                if (!pc) continue;
                ++slot;
                if (shell_part_done(stop, k) != (pass == 1)) continue;
                const float cw = ch * pc->aspect;
                const float spread = slots > 1 ? (slot - (slots - 1) * 0.5f) : 0.0f;
                const ImVec2 c(p.x + spread * cw * 0.45f, p.y + spread * ch * 0.22f);
                const ImVec2 p0(c.x - cw * 0.5f, c.y - ch * 0.5f), p1(c.x + cw * 0.5f, c.y + ch * 0.5f);
                const int start = dl->VtxBuffer.Size;
                if (shell_part_done(stop, k)) {
                    dl->AddRectFilled(ImVec2(p0.x + mp(2), p0.y + mp(4)), ImVec2(p1.x + mp(2), p1.y + mp(4)), IM_COL32(0, 0, 0, 90), mp(2.0f));
                    dl->AddImage(tid(pc->tex), p0, p1);
                    dl->AddCircleFilled(ImVec2(c.x, p0.y + mp(5.0f)), mp(3.5f), kShellStampInk, 12);   // the pin
                } else {
                    dl->AddRectFilled(p0, p1, IM_COL32(239, 227, 196, 90), mp(2.0f));
                    dl->AddRect(p0, p1, IM_COL32(91, 70, 48, 170), mp(2.0f), 0, mp(1.5f));
                }
                shell_transform_since(dl, start, c, spread * 0.16f - 0.05f, 1.0f);
            }
            continue;
        }
        if (complete(i)) {
            // The stamp lands the first time this run shows it done.
            if (!g_shell_stamp_seen[i]) { g_shell_stamp_seen[i] = true; g_shell_stamped_at[i] = now; }
            const float t = still ? 1.0f : std::min(1.0f, (now - (float)g_shell_stamped_at[i]) / 0.42f);
            const float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            const float scale = 1.0f + (1.0f - ease) * 0.7f + (lit ? 0.06f : 0.0f);
            const float alpha = std::min(1.0f, t * 1.6f);
            if (t < 1.0f) moving = true;
            else if (!still && now - (float)g_shell_stamped_at[i] < 0.5f)
                ui_ambient::launcher_field().burst(p, 18);
            const ImVec2 xy = shell_stop_xy(map, i);
            const ImVec2 home(a.x + xy.x * w, a.y + xy.y * h);
            const float moved = std::sqrt((p.x - home.x) * (p.x - home.x) + (p.y - home.y) * (p.y - home.y));
            if (moved > mp(6.0f) && alpha > 0.5f) {   // its true place: a dot, and a line to the stamp
                dl->AddLine(home, p, IM_COL32(168, 54, 14, 170), mp(1.5f));
                dl->AddCircleFilled(home, mp(3.5f), kShellStampInk, 12);
            }
            const int start = dl->VtxBuffer.Size;
            const ImU32 ink = (kShellStampInk & 0x00FFFFFF) | ((ImU32)(240 * alpha) << 24);
            dl->AddCircleFilled(p, stamp_r, IM_COL32(243, 233, 206, (int)(215 * alpha)), 40);
            dl->AddCircle(p, stamp_r - mp(2.0f), ink, 40, mp(3.5f));
            dl->AddCircle(p, stamp_r - mp(7.5f), ink, 40, mp(1.5f));
            char line2[32];   // a tick is drawn before it: the stamp's faces have no tick glyph
            snprintf(line2, sizeof line2, "%d of %d", done[i], stop.flag_count);
            std::string upper = stop.name;
            for (char& ch : upper) ch = (char)std::toupper((unsigned char)ch);
            ImFont* sf = g_shell_brand ? g_shell_brand : ImGui::GetFont();
            float s1 = mp(17.0f);
            const float s2 = mp(12.5f), inner = (stamp_r - mp(9.0f)) * 2.0f;
            ImVec2 t1 = sf->CalcTextSizeA(s1, FLT_MAX, 0.0f, upper.c_str());
            if (t1.x > inner) {   // a long name shrinks to fit the ring
                s1 *= inner / t1.x;
                t1 = sf->CalcTextSizeA(s1, FLT_MAX, 0.0f, upper.c_str());
            }
            ImFont* bf = g_shell_bold ? g_shell_bold : ImGui::GetFont();
            const ImVec2 t2 = bf->CalcTextSizeA(s2, FLT_MAX, 0.0f, line2);
            dl->AddText(sf, s1, ImVec2(p.x - t1.x * 0.5f, p.y - t1.y + mp(2.0f)), ink, upper.c_str());
            const float tick = mp(9.0f), tx = p.x - (t2.x + tick + mp(4.0f)) * 0.5f, ty = p.y + mp(3.0f) + t2.y * 0.5f;
            dl->PathLineTo(ImVec2(tx, ty));
            dl->PathLineTo(ImVec2(tx + tick * 0.35f, ty + tick * 0.35f));
            dl->PathLineTo(ImVec2(tx + tick, ty - tick * 0.45f));
            dl->PathStroke(ink, 0, mp(2.0f));
            dl->AddText(bf, s2, ImVec2(tx + tick + mp(4.0f), p.y + mp(3.0f)), ink, line2);
            shell_transform_since(dl, start, p, -0.21f, scale);
            continue;
        }
        // Unfinished: a ripple goes out now and then, each pin in its own time.
        if (!still) {
            const float period = 2.8f;
            const float t = std::fmod(now + i * 0.37f * period, period) / period;
            if (t < 0.6f) {
                const float k = t / 0.6f;
                const ImU32 ring = done[i] ? imcol(th.accent_dim, (1.0f - k) * 0.85f) : IM_COL32(91, 70, 48, (int)((1.0f - k) * 190.0f));
                dl->AddCircle(p, pin_r + k * mp(22.0f), ring, 32, mp(2.5f));
            }
            moving = true;
        }
        const float r = pin_r * (lit ? 1.35f : 1.0f);
        if (done[i]) {   // part done: orange, glowing, filled for the share done
            const float glow = still ? 0.6f : 0.45f + 0.25f * std::sin(now * 2.4f + i);
            for (int g = 3; g >= 1; --g) dl->AddCircleFilled(p, r + mp(3.0f) * g, imcol(th.accent, glow * 0.12f * (4 - g)), 24);
            dl->AddCircleFilled(p, r, IM_COL32(239, 227, 196, 235), 24);
            const float pi = 3.14159265f, share = (float)done[i] / (float)stop.flag_count;
            dl->PathLineTo(p);
            dl->PathArcTo(p, r, -pi * 0.5f, -pi * 0.5f + share * 2.0f * pi, 24);
            dl->PathFillConvex(imcol(th.accent_dim));
            dl->AddCircle(p, r, imcol(th.accent_dim), 24, mp(2.5f));
        } else {
            dl->AddCircleFilled(p, r, IM_COL32(239, 227, 196, lit ? 250 : 215), 24);
            dl->AddCircle(p, r, lit ? kShellStampInk : IM_COL32(91, 70, 48, 255), 24, mp(2.5f));
        }
    }

    // The hovered stop's card: its parts, ticked or not.
    if (hot >= 0 && hot < n) {
        const LauncherMapStop& stop = map->stops[hot];
        // Its words never go below their usual size, its pictures follow the map.
        const float hs = std::min(std::max(ms, 1.0f), 1.8f);
        auto hp = [hs](float v) { return px(v) * hs; };
        ImFont* tf = ImGui::GetFont();
        const float tz = ImGui::GetFontSize() * hs;
        ImFont* nf = g_shell_brand ? g_shell_brand : ImGui::GetFont();
        const float ns = hp(20.0f);
        const ImVec2 nsz = nf->CalcTextSizeA(ns, FLT_MAX, 0.0f, stop.name);
        float cw = nsz.x;
        const float line = tz + hp(4.0f);
        for (int k = 0; k < stop.flag_count; ++k)
            cw = std::max(cw, tf->CalcTextSizeA(tz, FLT_MAX, 0.0f, stop.part[k][0] ? stop.part[k] : "Part").x + hp(22.0f));
        const float pad = hp(12.0f);
        // Postcards: one slot per part that has one, the picture once earned.
        const float card_h = h * (ms < 1.0f ? 0.30f : 0.25f), card_gap = hp(10.0f);
        float cards_w = 0.0f;
        int card_slots = 0;
        for (int k = 0; k < stop.flag_count; ++k)
            if (const ShellDiscPic* pc = shell_part_card(stop, k)) {
                cards_w += (card_slots ? card_gap : 0.0f) + card_h * pc->aspect;
                ++card_slots;
            }
        cw = std::max(cw, cards_w);
        const float cards_block = card_slots ? card_h + hp(12.0f) : 0.0f;
        const ImVec2 size(cw + pad * 2.0f, nsz.y + line * stop.flag_count + cards_block + pad * 2.0f);
        const float off = big(hot) ? ex[hot] + hp(8.0f) : hp(18.0f);
        ImVec2 ca(pos[hot].x + off, pos[hot].y - size.y * 0.5f);
        if (ca.x + size.x > b.x - hp(6)) ca.x = pos[hot].x - off - size.x;
        if (card_slots) ca.x = std::max(ca.x, a.x + hp(6));   // a wide card stays on the map
        ca.y = std::min(std::max(ca.y, a.y + hp(6)), b.y - hp(6) - size.y);
        const ImVec2 cb(ca.x + size.x, ca.y + size.y);
        dl->AddRectFilled(ImVec2(ca.x + hp(3), ca.y + hp(5)), ImVec2(cb.x + hp(3), cb.y + hp(5)), IM_COL32(0, 0, 0, 70), hp(8.0f));
        dl->AddRectFilled(ca, cb, IM_COL32(246, 238, 214, 250), hp(8.0f));
        dl->AddRect(ca, cb, IM_COL32(91, 70, 48, 255), hp(8.0f), 0, hp(1.5f));
        dl->AddText(nf, ns, ImVec2(ca.x + pad, ca.y + pad), kShellInk, stop.name);
        float y = ca.y + pad + nsz.y + hp(2.0f);
        for (int k = 0; k < stop.flag_count; ++k) {
            const bool ok = shell_part_done(stop, k);
            const ImVec2 c(ca.x + pad + hp(6.0f), y + line * 0.5f - hp(1.0f));
            if (ok) dl->AddCircleFilled(c, hp(5.0f), kShellStampInk, 16);
            else dl->AddCircle(c, hp(5.0f), IM_COL32(91, 70, 48, 255), 16, hp(1.5f));
            char label[48];
            snprintf(label, sizeof label, "%s", stop.part[k][0] ? stop.part[k] : "Part");
            dl->AddText(tf, tz, ImVec2(ca.x + pad + hp(18.0f), y), ok ? kShellInk : IM_COL32(110, 92, 68, 255), label);
            y += line;
        }
        float x = ca.x + pad + (cw - cards_w) * 0.5f;
        y += hp(10.0f);
        for (int k = 0, shown = 0; k < stop.flag_count; ++k) {
            const ShellDiscPic* pc = shell_part_card(stop, k);
            if (!pc) continue;
            const float cw_k = card_h * pc->aspect;
            const ImVec2 p0(x, y), p1(x + cw_k, y + card_h);
            if (shell_part_done(stop, k)) {   // pinned up, a little askew
                const int start = dl->VtxBuffer.Size;
                dl->AddRectFilled(ImVec2(p0.x + hp(2), p0.y + hp(3)), ImVec2(p1.x + hp(2), p1.y + hp(3)), IM_COL32(0, 0, 0, 80), hp(2.0f));
                dl->AddImage(tid(pc->tex), p0, p1);
                shell_transform_since(dl, start, ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f),
                                      (shown % 2 ? 0.035f : -0.03f), 1.0f);
            } else {                          // an empty space on the board
                dl->AddRectFilled(p0, p1, IM_COL32(222, 204, 168, 255), hp(3.0f));
                dl->AddRect(p0, p1, IM_COL32(150, 124, 88, 200), hp(3.0f), 0, hp(1.2f));
                const char* q = "?";
                const ImVec2 qs = tf->CalcTextSizeA(tz, FLT_MAX, 0.0f, q);
                dl->AddText(tf, tz, ImVec2((p0.x + p1.x - qs.x) * 0.5f, (p0.y + p1.y - qs.y) * 0.5f), IM_COL32(150, 124, 88, 220), q);
            }
            x += cw_k + card_gap;
            ++shown;
        }
    }
    if (moving) ui_motion::mark_busy();
}

// One chip per stop under the map: the name, and a dot per part.
void shell_draw_stop_chips(LauncherModel* m, const LauncherTheme& th, ImVec2 o, float w) {
    (void)m;
    const LauncherMap* map = launcher_theme_game_map();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int n = map->stop_count;
    if (n <= 0) return;
    const float gap = px(8.0f), h = px(56.0f);
    const float cw = (w - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
        const LauncherMapStop& stop = map->stops[i];
        const int d = shell_stop_done(stop);
        const bool full = stop.flag_count > 0 && d == stop.flag_count;
        const ImVec2 a(o.x + (cw + gap) * i, o.y), b(a.x + cw, a.y + h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(2000 + i);
        ImGui::InvisibleButton("##shell_chip", ImVec2(cw, h), ImGuiButtonFlags_EnableNav);
        shell_note_hot(i);
        ImGui::PopID();
        const bool lit = g_shell_hot_prev == i;
        dl->AddRectFilled(a, b, full ? imcol(th.accent, 0.16f) : imcol(lit ? th.panel_hovered : th.panel, 0.82f), px(10.0f));
        dl->AddRect(a, b, full || lit ? imcol(th.accent, lit ? 1.0f : 0.85f) : imcol(th.border), px(10.0f), 0, px(lit ? 1.5f : 1.0f));
        ImFont* f = g_shell_bold;
        // A name a little too long for its chip is set smaller before it is cut.
        const ImVec2 full_ts = shell_text_size(f, stop.name);
        const float fit = full_ts.x > 0.0f ? std::min(1.0f, (cw - px(8.0f)) / full_ts.x) : 1.0f;
        if (fit >= 0.65f) {
            ImFont* cf = f ? f : ImGui::GetFont();
            const float cs = (f ? f->FontSize : ImGui::GetFontSize()) * fit;
            dl->AddText(cf, cs, ImVec2(a.x + (cw - full_ts.x * fit) * 0.5f, a.y + px(9.0f) + full_ts.y * (1.0f - fit) * 0.5f), imcol(th.text), stop.name);
        } else {
            std::string name = shell_fit_text(stop.name, cw - px(10.0f));
            const ImVec2 ts = shell_text_size(f, name.c_str());
            shell_text(dl, f, ImVec2(a.x + (cw - ts.x) * 0.5f, a.y + px(9.0f)), imcol(th.text), name.c_str());
        }
        const float r = px(4.5f), step = px(14.0f);
        float x = a.x + cw * 0.5f - step * (stop.flag_count - 1) * 0.5f;
        for (int k = 0; k < stop.flag_count; ++k, x += step) {
            const ImVec2 c(x, b.y - px(14.0f));
            if (shell_part_done(stop, k)) dl->AddCircleFilled(c, r, imcol(th.accent), 16);
            else dl->AddCircle(c, r, imcol(th.text_muted), 16, px(1.5f));
        }
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, h));
}

// The save, small: its icon and title, which card, and the way to the cards.
void shell_draw_save_card(LauncherModel* m, const LauncherTheme& th, ImVec2 o, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ShellSave& s = g_shell_cards.save;
    shell_card_rect(dl, th, o, ImVec2(o.x + w, o.y + h));
    const float side = px(48.0f), pad = px(18.0f);
    const ImVec2 ip(o.x + pad, o.y + (h - side) * 0.5f);
    dl->AddRectFilled(ip, ImVec2(ip.x + side, ip.y + side), imcol(th.background, 0.8f), px(6.0f));
    if (s.has_icon) shell_save_icon(dl, ip, side);
    else dl->AddRect(ip, ImVec2(ip.x + side, ip.y + side), imcol(th.border), px(6.0f), 0, px(1.0f));
    const float tx = ip.x + side + px(14.0f), tw = o.x + w - pad - tx;
    const float y = o.y + h * 0.5f - ImGui::GetTextLineHeight() - px(1.0f);
    const char* title = s.found ? (s.title.empty() ? "Your save" : s.title.c_str())
                                : (m->s.memcard_path[0][0] || m->s.memcard_path[1][0] ? "No save yet" : "No memory card yet");
    shell_text(dl, g_shell_bold, ImVec2(tx, y), imcol(th.text), shell_fit_text(title, tw).c_str());
    char meta[96];
    if (s.found)
        snprintf(meta, sizeof meta, "%s %d  \xC2\xB7  %u %s", ui_text("Card"), s.slot + 1, s.blocks, ui_text(s.blocks == 1 ? "block" : "blocks"));
    else
        snprintf(meta, sizeof meta, "%s", ui_text("Save in the game and it shows here"));
    const float my = y + ImGui::GetTextLineHeight() + px(4.0f);
    dl->AddText(ImVec2(tx, my), imcol(th.text_muted), meta);
    if (shell_tab_offered(m, SHELL_TAB_CARDS)) {   // "Memory Cards" after the line, as a link
        const char* link = ui_text("Memory Cards");
        const ImVec2 ms = ImGui::CalcTextSize(meta), ls = ImGui::CalcTextSize(link);
        const ImVec2 la(tx + ms.x + px(14.0f), my);
        if (la.x + ls.x <= o.x + w - pad) {
            ImGui::SetCursorScreenPos(la);
            if (ImGui::InvisibleButton("##shell_save_cards", ls, ImGuiButtonFlags_EnableNav)) shell_open_tab(m, SHELL_TAB_CARDS);
            const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            shell_text(dl, g_shell_bold, la, imcol(hov ? th.accent : th.text), link);
        }
    }
}

// The line under the headline: what the save says, in a few words.
std::string shell_progress_line(const LauncherMap* map) {
    std::string complete, partial;
    for (int i = 0; i < map->stop_count; ++i) {
        const LauncherMapStop& stop = map->stops[i];
        const int d = shell_stop_done(stop);
        if (stop.flag_count && d == stop.flag_count) complete += (complete.empty() ? "" : ", ") + std::string(stop.name);
        else if (d > 0 && partial.empty()) {
            char buf[64];
            snprintf(buf, sizeof buf, "%s %d of %d", stop.name, d, stop.flag_count);
            partial = buf;
        }
    }
    std::string out = complete.empty() ? "" : complete + " " + ui_text("complete");
    if (!partial.empty()) out += (out.empty() ? "" : "  \xC2\xB7  ") + partial;
    return out;
}

// A checkbox in the page's own style: a rounded box that fills orange with a
// drawn tick when on, the label beside it. The box and label are one button,
// in the nav order like any other.
bool shell_checkbox(const LauncherTheme& th, const char* label, bool* on) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float box = px(22.0f), gap = px(12.0f);
    const ImVec2 ls = ImGui::CalcTextSize(label);
    const float h = std::max(box, ls.y);
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(box + gap + ls.x, h), ImGuiButtonFlags_EnableNav);
    if (clicked) *on = !*on;
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    const float lift = ui_motion::fade(ImGui::GetItemID(), hov);
    const float fill = ui_motion::fade(ImGui::GetItemID() + 1, *on);
    const ImVec2 a(p.x, p.y + (h - box) * 0.5f), b(a.x + box, a.y + box);
    const float r = px(6.0f);
    dl->AddRectFilled(a, b, imcol(th.control, 0.9f), r);
    if (fill > 0.0f) dl->AddRectFilled(a, b, imcol(th.accent, fill), r);
    dl->AddRect(a, b, *on ? imcol(th.accent) : imcol(th.border, 1.0f), r, 0, px(1.5f));
    if (lift > 0.0f) dl->AddRect(ImVec2(a.x - px(2), a.y - px(2)), ImVec2(b.x + px(2), b.y + px(2)), imcol(th.accent2, 0.45f * lift), r + px(2), 0, px(1.5f));
    if (fill > 0.05f) {   // the tick draws in as the box fills
        const float k = std::min(1.0f, fill * 1.2f);
        const ImVec2 t0(a.x + box * 0.24f, a.y + box * 0.52f), t1(a.x + box * 0.43f, a.y + box * 0.70f), t2(a.x + box * 0.77f, a.y + box * 0.32f);
        const float first = std::min(1.0f, k * 2.0f), second = std::max(0.0f, k * 2.0f - 1.0f);
        dl->PathLineTo(t0);
        dl->PathLineTo(ImVec2(t0.x + (t1.x - t0.x) * first, t0.y + (t1.y - t0.y) * first));
        if (second > 0.0f) dl->PathLineTo(ImVec2(t1.x + (t2.x - t1.x) * second, t1.y + (t2.y - t1.y) * second));
        dl->PathStroke(imcol(th.accent_text), 0, px(2.4f));
    }
    LngColor c = th.text_muted;
    c.r += (th.text.r - c.r) * lift; c.g += (th.text.g - c.g) * lift; c.b += (th.text.b - c.b) * lift;
    dl->AddText(ImVec2(b.x + gap, p.y + (h - ls.y) * 0.5f), imcol(c), label);
    return clicked;
}

// ---- Play page ----------------------------------------------------------------
void rui_play_cta(LauncherModel* m, ImVec2 size, bool shaped);   // launcher_imgui.cpp

// The cover in a bracketed frame: the right column of a title with no [map].
void shell_draw_cover_frame(ImDrawList* dl, const LauncherTheme& th, ImVec2 fa, ImVec2 fb) {
    dl->AddRectFilled(fa, fb, imcol(th.background, 0.9f), px(12.0f));
    if (g_shell_art.scene.id) shell_image_cover(dl, g_shell_art.scene, fa, fb, IM_COL32(255, 255, 255, 90), px(12.0f));
    if (g_boxart.id) {
        const float in = px(22.0f);
        ImVec2 cmn, cmx;
        shell_image_fit(dl, g_boxart, ImVec2(fa.x + in, fa.y + in), ImVec2(fb.x - in, fb.y - in), &cmn, &cmx);
        dl->AddRect(cmn, cmx, imcol(th.border), 0.0f, 0, px(1.0f));
    }
    dl->AddRect(fa, fb, imcol(th.border), px(12.0f), 0, px(1.0f));
    shell_corners(dl, th, fa, fb);
}

void shell_draw_play(LauncherModel* m, const LauncherTheme& th) {
    shell_load_art();
    shell_cards_poll(m);
    shell_disc_art_poll(m);
    g_shell_hot_prev = g_shell_hover_next >= 0 ? g_shell_hover_next : g_shell_focus_next;
    g_shell_hover_next = g_shell_focus_next = -1;
    const LauncherShell* s = launcher_theme_game_shell();
    const LauncherMap* map = launcher_theme_game_map();
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    const ShellSave& save = g_shell_cards.save;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = px(44.0f);
    const float left_w = std::min(px(470.0f), avail.x * 0.36f);
    const float right_x = o.x + left_w + gap, right_w = o.x + avail.x - right_x;
    const float bottom_h = px(92.0f), bottom_y = o.y + avail.y - bottom_h;
    const bool has_map = shell_map_tex().id && map->stop_count > 0;
    const bool disc_panel = shell_disc_needed(m) && prof;

    // Left: kicker, headline, what the save says, PLAY. The logo stands in
    // for the cover only while the right column shows neither a map nor a
    // cover (the disc is still to choose), so the page never shows its mark twice.
    const bool show_logo = g_shell_art.logo.id && (disc_panel || (!has_map && !g_boxart.id));
    int total = 0, done_total = 0;
    for (int i = 0; i < map->stop_count; ++i) {
        total += map->stops[i].flag_count;
        done_total += shell_stop_done(map->stops[i]);
    }
    const char* unit = map->unit[0] ? map->unit : "parts";
    char kicker[96];
    if (m->in_session) snprintf(kicker, sizeof kicker, "%s", ui_text("Paused"));
    else if (has_map && save.found) snprintf(kicker, sizeof kicker, "%s  \xC2\xB7  %d %s %d %s", ui_text("Continue"), done_total, ui_text("of"), total, unit);
    else snprintf(kicker, sizeof kicker, "%s", ui_text("Ready when you are"));
    const std::string progress = has_map && save.found ? shell_progress_line(map) : std::string();
    const char* head = s->headline[0] ? s->headline : (m->game_name ? m->game_name : "");
    const float play_h = px(84.0f);
    auto column = [&](float y, bool draw) -> float {   // laid out twice: to measure, then to draw centred
        auto put = [&](ImFont* f, float at, ImU32 c, const char* t, const char* e = nullptr) {
            return draw ? shell_text(dl, f, ImVec2(o.x, at), c, t, e) : shell_text_size(f, t, e);
        };
        if (show_logo) {
            const float lw = std::min(left_w, px(360.0f)), lh = px(150.0f);
            const float k = std::min(lw / g_shell_art.logo.w, lh / g_shell_art.logo.h);
            if (draw) dl->AddImage(tid(g_shell_art.logo), ImVec2(o.x, y), ImVec2(o.x + g_shell_art.logo.w * k, y + g_shell_art.logo.h * k));
            y += g_shell_art.logo.h * k + px(14.0f);
        }
        y += put(g_shell_kicker, y, imcol(th.accent), kicker).y - px(4.0f);
        for (const char* line = head; line && *line;) {   // | breaks the headline
            const char* bar = std::strchr(line, '|');
            const char* end = bar ? bar : line + std::strlen(line);
            while (line < end && *line == ' ') ++line;
            const char* trim = end;
            while (trim > line && trim[-1] == ' ') --trim;
            y += put(g_shell_display, y, imcol(th.text), line, trim).y - px(6.0f);
            line = bar ? bar + 1 : nullptr;
        }
        y += px(10.0f);
        if (!progress.empty()) {
            if (draw) dl->AddText(ImVec2(o.x, y), imcol(th.text_muted), shell_fit_text(progress.c_str(), left_w).c_str());
            y += ImGui::GetTextLineHeight();
        }
        y += px(30.0f);
        if (draw) {
            ImGui::SetCursorScreenPos(ImVec2(o.x, y));
            rui_play_cta(m, ImVec2(std::min(px(340.0f), left_w), play_h), true);
        }
        y += play_h + px(18.0f);
        return y + ImGui::GetFrameHeight();
    };
    const float room = bottom_y - o.y - px(24.0f);
    const float tall = column(0.0f, false);
    float y = o.y + std::max(0.0f, (room - tall) * 0.5f);   // centred, level with the map beside it
    y = column(y, true) - ImGui::GetFrameHeight();
    // PLAY was pressed: the launch is queued, and nothing after it may call
    // into the model, the mods or the card service this frame (draw_ui's rule
    // for the footer PLAY, which used to draw after everything else).
    if (launch_commit_pending()) {
        ImGui::Dummy(ImVec2(1.0f, 1.0f));
        return;
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x + px(4.0f), y));
    if (!is_ps2_host(m) && (!s_host_controls || !s_host_controls->hide_skip_launcher)) {
        bool skip = m->s.skip_launcher != 0;
        if (shell_checkbox(th, ui_text("Skip the launcher next time"), &skip)) launcher_model_request_skip_toggle(m);
    }
    if (launcher_model_record_replay_available(m)) {
        ImGui::SameLine(0, px(24.0f));
        bool rec = m->s.record_replay != 0;
        if (shell_checkbox(th, ui_text("Record replay"), &rec)) launcher_model_toggle_record_replay(m);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            const char* host = launcher_model_record_replay_tooltip(m);
            ImGui::SetTooltip("%s", host ? host : ui_text(LAUNCHER_RECORD_REPLAY_TOOLTIP_DEFAULT));
        }
    }

    // Right: the disc while it still needs choosing; else the map (or, for a
    // title without one, the cover), the line under it, and the chips.
    const float right_top = o.y + px(8.0f), right_bottom = bottom_y - px(24.0f);
    if (disc_panel) {
        if (const LauncherPanel* game_p = find_composed(prof->panels_dashboard, "game", m)) {
            ImGui::SetCursorScreenPos(ImVec2(right_x, o.y));
            g_game_fill_h = false;
            begin_container("shell_disc", ImVec2(right_w, std::max(px(200.0f), right_bottom - o.y)));
            game_p->draw(m, &th);
            end_container();
        }
    } else if (has_map) {
        const float chips_h = px(56.0f), caption_h = px(30.0f), gaps = px(14.0f) + px(10.0f);
        const float aspect = shell_map_aspect();
        float mh = right_bottom - right_top - chips_h - caption_h - gaps;
        float mw = std::min(right_w, mh * aspect);
        mh = mw / aspect;
        // Narrower than tall: the map is as wide as the column, and the block
        // (map, line, chips) sits in the middle of the height it was given.
        const float block = mh + chips_h + caption_h + gaps;
        const float drop = std::max(0.0f, (right_bottom - right_top - block) * 0.5f);
        const ImVec2 ma(o.x + avail.x - mw, right_top + drop), mb(ma.x + mw, ma.y + mh);
        shell_draw_map(m, th, ma, mb);
        const float cy = mb.y + px(14.0f);
        shell_text(dl, g_shell_kicker_sm, ImVec2(ma.x, cy), imcol(th.accent), ui_text("Your expedition"));
        char note[128];
        if (save.found) snprintf(note, sizeof note, "%s %d  \xC2\xB7  %s %s", ui_text("Read from your save on Card"), save.slot + 1, ui_text("each dot is one of the"), unit);
        else snprintf(note, sizeof note, "%s", ui_text("Each place is stamped as your save finishes it"));
        // A narrow map has no room for both: the line keeps its first half, or goes.
        const float note_w = mw - shell_text_size(g_shell_kicker_sm, ui_text("Your expedition")).x - px(16.0f);
        if (save.found && ImGui::CalcTextSize(note).x > note_w)
            snprintf(note, sizeof note, "%s %d", ui_text("Read from your save on Card"), save.slot + 1);
        const ImVec2 ns = ImGui::CalcTextSize(note);
        if (ns.x <= note_w) dl->AddText(ImVec2(mb.x - ns.x, cy + px(6.0f)), imcol(th.text_muted), note);
        shell_draw_stop_chips(m, th, ImVec2(ma.x, cy + caption_h), mw);
    } else {
        const float frame_h = std::min(right_w * 0.62f, right_bottom - right_top);
        shell_draw_cover_frame(dl, th, ImVec2(right_x + px(6.0f), right_top), ImVec2(o.x + avail.x - px(6.0f), right_top + frame_h));
    }

    // Along the bottom: the save, and the picture preset beside it.
    shell_draw_save_card(m, th, ImVec2(o.x, bottom_y), left_w, bottom_h);
    if (psx_preset_available(m)) {
        ImGui::SetCursorScreenPos(ImVec2(right_x, bottom_y));
        shell_draw_picture_card(m, th, right_w);
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x, bottom_y));
    ImGui::Dummy(ImVec2(avail.x, bottom_h));
}

// Controls and Memory Cards: the dashboard's own panels under a page title.
void shell_draw_dash_tab(LauncherModel* m, const LauncherTheme& th, int tab) {
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    if (!prof) return;
    const float gap = px(th.spacing_md);
    if (tab == SHELL_TAB_CONTROLS) {
        shell_page_title(th, ui_text("Who's playing"), ui_text("Controls"));
        if (const LauncherPanel* p = find_composed(prof->panels_dashboard, "controller", m)) p->draw(m, &th);
        if (const LauncherPanel* p = find_composed(prof->panels_dashboard, "tpak", m)) {
            ImGui::Dummy(ImVec2(0, gap));
            p->draw(m, &th);
        }
        if (const LauncherPanel* p = find_composed(prof->panels_dashboard, "identity", m)) {
            ImGui::Dummy(ImVec2(0, gap));
            p->draw(m, &th);
        }
    } else {
        shell_page_title(th, ui_text("Where the game keeps your progress"), ui_text("Memory Cards"));
        if (const LauncherPanel* p = find_composed(prof->panels_dashboard, "save", m)) {
            g_save_fill_h = false;
            p->draw(m, &th);
        }
    }
}

// What the body shows for the open tab.
void shell_draw_body(LauncherModel* m, const LauncherTheme& th, int logical_w) {
    (void)logical_w;
    switch (m->view) {
        case LNG_VIEW_DASHBOARD:
            if (g_shell_dash_tab == SHELL_TAB_PLAY || !shell_tab_offered(m, g_shell_dash_tab)) shell_draw_play(m, th);
            else shell_draw_dash_tab(m, th, g_shell_dash_tab);
            return;
        case LNG_VIEW_MODS:
            shell_page_title(th, ui_text("Change how it plays"), ui_text("Mods"));
            draw_mods(m, th);
            return;
        default: break;   // the caller draws the rest as it always has
    }
}

// True when the body is the Play page, which carries its own PLAY: no footer.
bool shell_play_page(const LauncherModel* m) {
    return shell_on() && m->view == LNG_VIEW_DASHBOARD &&
           (g_shell_dash_tab == SHELL_TAB_PLAY || !shell_tab_offered(m, g_shell_dash_tab));
}
