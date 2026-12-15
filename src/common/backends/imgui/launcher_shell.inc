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
 * dashboard into a Play page (logo, headline, a large PLAY, the picture preset
 * and the saves on the first card). Controls and Memory Cards become tabs of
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
    LauncherTexture scene{}, logo{}, icon{};
};
ShellArt g_shell_art;

void shell_load_art() {
    if (g_shell_art.loaded) return;
    g_shell_art.loaded = true;
    const LauncherShell* s = launcher_theme_game_shell();
    if (s->scene[0]) g_shell_art.scene = launcher_texture_load(shell_asset(s->scene).c_str());
    if (s->logo[0]) g_shell_art.logo = launcher_texture_load(shell_asset(s->logo).c_str());
    if (s->icon[0]) g_shell_art.icon = launcher_texture_load(shell_asset(s->icon).c_str());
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

// ---- saves on the cards -------------------------------------------------------
// The Play page lists what is on the player's cards. It keeps its own card
// service instance (RecompCardManager), opens each card file read-only, and
// reads it again only when its path, size or time changes.
struct ShellSave {
    std::string title, game_id;
    unsigned blocks = 0, frames = 0;
    uint32_t icon[3][256] = {};
    int slot = 0;
};
struct ShellCards {
    const RecompCardManager* api = nullptr;
    void* service = nullptr;
    std::string path[2];
    long long stamp[2] = {0, 0};
    bool exists[2] = {false, false};
    std::time_t saved_at[2] = {0, 0};
    double next_check = 0.0;
    std::vector<ShellSave> saves;
};
ShellCards g_shell_cards;

// The card file's size and time folded into one number; false when it is not there.
bool shell_card_stamp(const std::string& path, long long* stamp, std::time_t* when) {
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::u8path(path);
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return false;
    const auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return false;
    const auto now_file = std::filesystem::file_time_type::clock::now();
    const auto sys = std::chrono::system_clock::now() +
        std::chrono::duration_cast<std::chrono::system_clock::duration>(t - now_file);
    *when = std::chrono::system_clock::to_time_t(sys);
    *stamp = (long long)t.time_since_epoch().count() ^ ((long long)size << 40);
    return true;
}

void shell_cards_poll(LauncherModel* m) {
    ShellCards& c = g_shell_cards;
    if (!m->card_manager || m->card_manager->abi_version != RECOMP_CARD_MANAGER_ABI) return;
    const double now = ImGui::GetTime();
    if (now < c.next_check) return;
    c.next_check = now + 1.5;
    if (!c.service) {
        c.api = m->card_manager;
        c.service = c.api->create();
        if (!c.service) { c.next_check = now + 60.0; return; }
    }
    bool changed = false;
    for (int slot = 0; slot < 2; ++slot) {
        const std::string path = m->s.memcard_path[slot];
        std::time_t when = 0;
        long long stamp = 0;
        const bool exists = !path.empty() && shell_card_stamp(path, &stamp, &when);
        if (path == c.path[slot] && exists == c.exists[slot] && stamp == c.stamp[slot]) continue;
        c.path[slot] = path;
        c.exists[slot] = exists;
        c.stamp[slot] = stamp;
        c.saved_at[slot] = when;
        changed = true;
    }
    if (!changed) return;
    c.saves.clear();
    for (int slot = 0; slot < 2; ++slot) {
        if (!c.exists[slot]) continue;
        RecompCardCommand cmd{};
        cmd.op = RECOMP_CARD_OPEN;
        cmd.slot = slot;
        cmd.revision = UINT64_MAX;
        cmd.path = c.path[slot].c_str();
        char err[256] = {};
        if (c.api->command(c.service, &cmd, err, sizeof err) != 1) continue;
        const RecompCardView* v = c.api->view(c.service, slot);
        if (!v || !v->valid || !v->saves) continue;
        for (size_t i = 0; i < v->count && i < 15; ++i) {
            const RecompCardSave& src = v->saves[i];
            ShellSave out;
            out.title = src.title && src.title[0] ? src.title : (src.name ? src.name : "");
            out.game_id = src.game_id ? src.game_id : "";
            out.blocks = src.blocks;
            out.frames = src.icon_frames > 3 ? 3 : src.icon_frames;
            std::memcpy(out.icon, src.icons, sizeof out.icon);
            out.slot = slot;
            c.saves.push_back(std::move(out));
        }
    }
}

// A PS1 save icon, 16x16, animated the way the console's card screen does.
void shell_save_icon(ImDrawList* dl, const ShellSave& s, ImVec2 p, float side) {
    if (!s.frames) return;
    const double dt = s.frames == 2 ? 16.0 / 50.0 : 11.0 / 50.0;
    const unsigned frame = ui_motion::reduced() ? 0u : (unsigned)(ImGui::GetTime() / dt) % s.frames;
    const float cell = side / 16.0f;
    for (int i = 0; i < 256; ++i) {
        const uint32_t c = s.icon[frame][i];
        if (!(c >> 24)) continue;
        const ImVec2 a(p.x + (i % 16) * cell, p.y + (i / 16) * cell);
        dl->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell),
                          IM_COL32(c & 255, (c >> 8) & 255, (c >> 16) & 255, c >> 24));
    }
    if (s.frames > 1 && !ui_motion::reduced()) ui_motion::mark_busy();
}

void shell_format_day(std::time_t when, char* out, size_t cap) {
    std::tm t{}, today{};
    const std::time_t now = std::time(nullptr);
#if defined(_WIN32)
    localtime_s(&t, &when);
    localtime_s(&today, &now);
#else
    localtime_r(&when, &t);
    localtime_r(&now, &today);
#endif
    if (t.tm_year == today.tm_year && t.tm_yday == today.tm_yday) snprintf(out, cap, "%s", ui_text("today"));
    else if (t.tm_year == today.tm_year && t.tm_yday == today.tm_yday - 1) snprintf(out, cap, "%s", ui_text("yesterday"));
    else std::strftime(out, cap, "%b %d", &t);
}

// The saves that belong to this game: their id ("SLUS-01128") matches the
// disc's serial. Until the disc has been read there is nothing to match, and
// every save is shown, but none is offered as this game's to continue.
std::vector<const ShellSave*> shell_game_saves(const LauncherModel* m, bool* matched) {
    std::vector<const ShellSave*> out;
    const char* serial = m->verify.serial;
    *matched = serial[0] != '\0';
    for (const ShellSave& s : g_shell_cards.saves)
        if (!*matched || s.game_id == serial) out.push_back(&s);
    return out;
}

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

// ---- Play page ----------------------------------------------------------------
// A card: the panel colour a touch translucent so the scene shows through.
void shell_card_rect(ImDrawList* dl, const LauncherTheme& th, ImVec2 a, ImVec2 b) {
    dl->AddRectFilled(a, b, imcol(th.panel, 0.82f), px(14.0f));
    dl->AddRect(a, b, imcol(th.border), px(14.0f), 0, px(1.0f));
}

// Gold brackets at the four corners of a frame.
void shell_corners(ImDrawList* dl, const LauncherTheme& th, ImVec2 a, ImVec2 b) {
    const float l = px(22.0f), t = px(2.5f), o = px(6.0f);
    const ImU32 c = imcol(th.accent2, 0.9f);
    const ImVec2 A(a.x - o, a.y - o), B(b.x + o, b.y + o);
    dl->AddRectFilled(A, ImVec2(A.x + l, A.y + t), c);
    dl->AddRectFilled(A, ImVec2(A.x + t, A.y + l), c);
    dl->AddRectFilled(ImVec2(B.x - l, A.y), ImVec2(B.x, A.y + t), c);
    dl->AddRectFilled(ImVec2(B.x - t, A.y), ImVec2(B.x, A.y + l), c);
    dl->AddRectFilled(ImVec2(A.x, B.y - t), ImVec2(A.x + l, B.y), c);
    dl->AddRectFilled(ImVec2(A.x, B.y - l), ImVec2(A.x + t, B.y), c);
    dl->AddRectFilled(ImVec2(B.x - l, B.y - t), B, c);
    dl->AddRectFilled(ImVec2(B.x - t, B.y - l), B, c);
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

void shell_draw_saves(LauncherModel* m, const LauncherTheme& th, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    bool matched = false;
    const std::vector<const ShellSave*> saves = shell_game_saves(m, &matched);
    shell_text(dl, g_shell_bold, o, imcol(th.text), ui_text("Your saves"));
    const bool cards_tab = shell_tab_offered(m, SHELL_TAB_CARDS);
    if (cards_tab) {   // "Memory Cards >" on the right of the heading
        const char* link = ui_text("Memory Cards  >");
        const ImVec2 lsz = ImGui::CalcTextSize(link);
        ImGui::SetCursorScreenPos(ImVec2(o.x + w - lsz.x, o.y));
        if (ImGui::InvisibleButton("##shell_cards_link", lsz, ImGuiButtonFlags_EnableNav)) shell_open_tab(m, SHELL_TAB_CARDS);
        const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        dl->AddText(ImVec2(o.x + w - lsz.x, o.y + px(1.0f)), imcol(hov ? th.accent : th.text_muted), link);
    }
    const float top = o.y + px(30.0f);
    const float tile_w = px(264.0f), tile_h = px(64.0f), gap = px(12.0f);
    if (saves.empty()) {
        const char* none = !m->card_manager ? "Saves show here once a memory card is set up."
                         : !g_shell_cards.saves.empty() ? "No saves for this game on your cards yet."
                         : m->s.memcard_path[0][0] || m->s.memcard_path[1][0] ? "No saves on your cards yet."
                                                                              : "No memory card chosen yet.";
        dl->AddText(ImVec2(o.x, top + px(4.0f)), imcol(th.text_muted), ui_text(none));
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, px(30.0f) + ImGui::GetTextLineHeight() + px(8.0f)));
        return;
    }
    const int fit = std::max(1, (int)((w + gap) / (tile_w + gap)));
    const int shown = std::min((int)saves.size(), fit);
    for (int i = 0; i < shown; ++i) {
        const ShellSave& s = *saves[i];
        const ImVec2 a(o.x + (tile_w + gap) * i, top), b(a.x + tile_w, a.y + tile_h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##shell_save", ImVec2(tile_w, tile_h), ImGuiButtonFlags_EnableNav);
        const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImGui::PopID();
        if (clicked && cards_tab) shell_open_tab(m, SHELL_TAB_CARDS);
        dl->AddRectFilled(a, b, imcol(hov ? th.panel_hovered : th.panel, 0.85f), px(12.0f));
        dl->AddRect(a, b, imcol(hov ? th.accent : th.border, hov ? 0.8f : 1.0f), px(12.0f), 0, px(1.0f));
        const float side = px(40.0f);
        const ImVec2 ip(a.x + px(12.0f), a.y + (tile_h - side) * 0.5f);
        dl->AddRectFilled(ip, ImVec2(ip.x + side, ip.y + side), imcol(th.background, 0.7f), px(6.0f));
        shell_save_icon(dl, s, ip, side);
        const float tx = ip.x + side + px(12.0f), tmax = b.x - px(10.0f);
        dl->PushClipRect(ImVec2(tx, a.y), ImVec2(tmax, b.y), true);
        dl->AddText(ImVec2(tx, a.y + px(13.0f)), imcol(th.text), shell_fit_text(s.title.c_str(), tmax - tx).c_str());
        char meta[64];
        snprintf(meta, sizeof meta, "%s %d  \xC2\xB7  %u %s", ui_text("Card"), s.slot + 1, s.blocks,
                 ui_text(s.blocks == 1 ? "block" : "blocks"));
        dl->AddText(ImVec2(tx, a.y + px(34.0f)), imcol(th.text_muted), meta);
        dl->PopClipRect();
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, px(30.0f) + tile_h));
}

// The disc is not ready: the dashboard's own game panel, where it is chosen.
bool shell_disc_needed(const LauncherModel* m) {
    if (m->profile && m->profile->verify.mode == 1) return m->verify.verdict != 1;
    return !launcher_model_rom_sources_ready(m);
}

void rui_play_cta(LauncherModel* m, ImVec2 size, bool shaped);   // launcher_imgui.cpp

void shell_draw_play(LauncherModel* m, const LauncherTheme& th) {
    shell_load_art();
    shell_cards_poll(m);
    const LauncherShell* s = launcher_theme_game_shell();
    const SystemProfile* prof = (const SystemProfile*)m->profile;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = px(40.0f);
    const float left_w = std::min(px(560.0f), (avail.x - gap) * 0.5f);
    const float right_x = o.x + left_w + gap, right_w = o.x + avail.x - right_x;
    const float saves_h = px(30.0f) + px(64.0f);

    // Left: logo, kicker, headline, when it was saved, PLAY. The logo stands
    // in for the cover: shown only while the right column has no cover in it
    // (the disc is still to choose, or the title ships no box art), so the
    // page never shows the same mark twice.
    const bool disc_panel = shell_disc_needed(m) && prof;
    const bool show_logo = g_shell_art.logo.id && (disc_panel || !g_boxart.id);
    bool matched = false;
    const std::vector<const ShellSave*> mine = shell_game_saves(m, &matched);
    // A PS1 save has no date of its own. The card file does: the runtime
    // writes it only when a game saves, so its time is when this card was
    // last saved to. With one save on it, that is the save; with several,
    // the card is all that can honestly be named.
    char kicker[96], meta[200] = "";
    if (m->in_session) snprintf(kicker, sizeof kicker, "%s", ui_text("Paused"));
    else if (matched && !mine.empty()) snprintf(kicker, sizeof kicker, "%s  \xC2\xB7  %s %d", ui_text("Continue"), ui_text("Card"), mine[0]->slot + 1);
    else snprintf(kicker, sizeof kicker, "%s", ui_text("Ready when you are"));
    if (matched && !mine.empty()) {
        const int slot = mine[0]->slot;
        int on_card = 0;
        for (const ShellSave* sv : mine) on_card += sv->slot == slot;
        char day[32];
        shell_format_day(g_shell_cards.saved_at[slot], day, sizeof day);
        if (on_card == 1) snprintf(meta, sizeof meta, "%s %s  \xC2\xB7  %s", ui_text("Saved"), day, mine[0]->title.c_str());
        else snprintf(meta, sizeof meta, "%s %d %s %s", ui_text("Card"), slot + 1, ui_text("last saved"), day);
    }
    const char* head = s->headline[0] ? s->headline : (m->game_name ? m->game_name : "");
    const float play_h = px(84.0f);
    // The column is laid out twice: once to measure it, once to draw it
    // centred in the height above the saves.
    auto column = [&](float y, bool draw) -> float {
        auto put = [&](ImFont* f, float at, ImU32 c, const char* t, const char* e = nullptr) {
            return draw ? shell_text(dl, f, ImVec2(o.x, at), c, t, e) : shell_text_size(f, t, e);
        };
        if (show_logo) {
            const float lw = std::min(left_w, px(360.0f)), lh = px(150.0f);
            const float k = std::min(lw / g_shell_art.logo.w, lh / g_shell_art.logo.h);
            if (draw) dl->AddImage(tid(g_shell_art.logo), ImVec2(o.x, y),
                                   ImVec2(o.x + g_shell_art.logo.w * k, y + g_shell_art.logo.h * k));
            y += g_shell_art.logo.h * k + px(14.0f);
        }
        y += put(g_shell_kicker, y, imcol(th.accent), kicker).y - px(4.0f);
        // Headline: | breaks a line; without one, the game's name.
        for (const char* line = head; line && *line;) {
            const char* bar = std::strchr(line, '|');
            const char* end = bar ? bar : line + std::strlen(line);
            while (line < end && *line == ' ') ++line;
            const char* trim = end;
            while (trim > line && trim[-1] == ' ') --trim;
            y += put(g_shell_display, y, imcol(th.text), line, trim).y - px(6.0f);
            line = bar ? bar + 1 : nullptr;
        }
        y += px(10.0f);
        if (meta[0]) {
            if (draw) {
                const std::string fitted = shell_fit_text(meta, left_w);
                dl->AddText(ImVec2(o.x, y), imcol(th.text_muted), fitted.c_str());
            }
            y += ImGui::GetTextLineHeight();
        }
        y += px(26.0f);
        if (draw) {
            ImGui::SetCursorScreenPos(ImVec2(o.x, y));
            rui_play_cta(m, ImVec2(px(340.0f), play_h), true);
        }
        y += play_h + px(18.0f);
        return y + ImGui::GetFrameHeight();
    };
    const float room = avail.y - saves_h - px(28.0f);
    const float tall = column(0.0f, false);
    float y = o.y + std::max(0.0f, (room - tall) * 0.42f);
    y = column(y, true) - ImGui::GetFrameHeight();
    // PLAY was pressed: the launch is queued, and nothing after it may call
    // into the model, the mods or the card service this frame (draw_ui's rule
    // for the footer PLAY, which used to draw after everything else).
    if (launch_commit_pending()) {
        ImGui::Dummy(ImVec2(1.0f, 1.0f));
        return;
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x + px(6.0f), y));
    if (!is_ps2_host(m) && (!s_host_controls || !s_host_controls->hide_skip_launcher)) {
        bool skip = m->s.skip_launcher != 0;
        if (ImGui::Checkbox(ui_text("Skip the launcher next time"), &skip))
            launcher_model_request_skip_toggle(m);
    }
    if (launcher_model_record_replay_available(m)) {
        ImGui::SameLine(0, px(18.0f));
        bool rec = m->s.record_replay != 0;
        if (ImGui::Checkbox(ui_text("Record replay"), &rec)) launcher_model_toggle_record_replay(m);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            const char* host = launcher_model_record_replay_tooltip(m);
            ImGui::SetTooltip("%s", host ? host : ui_text(LAUNCHER_RECORD_REPLAY_TOOLTIP_DEFAULT));
        }
    }

    // Right: the disc while it still needs choosing; else the cover in a
    // bracketed frame, and the picture preset under it.
    const float right_h = avail.y - saves_h - px(28.0f);
    if (disc_panel) {
        if (const LauncherPanel* game_p = find_composed(prof->panels_dashboard, "game", m)) {
            ImGui::SetCursorScreenPos(ImVec2(right_x, o.y));
            g_game_fill_h = false;
            begin_container("shell_disc", ImVec2(right_w, std::max(px(200.0f), right_h)));
            game_p->draw(m, &th);
            end_container();
        }
    } else {
        const bool preset = psx_preset_available(m);
        const float card_h = preset ? px(92.0f) + px(20.0f) : 0.0f;
        const float frame_h = std::min(right_w * 0.62f, std::max(px(180.0f), right_h - card_h - px(8.0f)));
        const ImVec2 fa(right_x + px(6.0f), o.y + px(6.0f)), fb(o.x + avail.x - px(6.0f), fa.y + frame_h);
        dl->AddRectFilled(fa, fb, imcol(th.background, 0.9f), px(12.0f));
        if (g_shell_art.scene.id)   // the scene, dim, behind the cover
            shell_image_cover(dl, g_shell_art.scene, fa, fb, IM_COL32(255, 255, 255, 90), px(12.0f));
        const float in = px(22.0f);
        ImVec2 cmn, cmx;
        if (g_boxart.id) {
            shell_image_fit(dl, g_boxart, ImVec2(fa.x + in, fa.y + in), ImVec2(fb.x - in, fb.y - in), &cmn, &cmx);
            dl->AddRect(cmn, cmx, imcol(th.border), 0.0f, 0, px(1.0f));
        }
        dl->AddRect(fa, fb, imcol(th.border), px(12.0f), 0, px(1.0f));
        shell_corners(dl, th, fa, fb);
        if (preset) {
            ImGui::SetCursorScreenPos(ImVec2(right_x, fb.y + px(20.0f)));
            shell_draw_picture_card(m, th, right_w);
        }
    }

    // Along the bottom, the saves.
    const float saves_y = std::max(y + px(48.0f), o.y + avail.y - saves_h);
    ImGui::SetCursorScreenPos(ImVec2(o.x, saves_y));
    shell_draw_saves(m, th, avail.x);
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
