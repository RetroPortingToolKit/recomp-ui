// PSX Settings composition. The host provider remains the owner of all values.
//
// The host's player settings arrive as the package psx.runtime.settings: one
// feature per Settings page (general, display and, from hosts that have it,
// pgxp; the feature's group is the page name) and one option per setting. An
// option's group is its heading on that page. A heading equal to the page name,
// or empty from an older host, marks the page's main rows, which keep their
// place in the page's existing cards; every other heading gets a card of its
// own, in the order the host lists it. A controller-device option
// (device_option) is drawn on the Controller page instead.
static const char kPsxSettingsPackage[]="psx.runtime.settings";

static bool psx_feature(LauncherModel* m, const char* package, const char* id,
                        RecompLauncherCModFeature& out) {
    const auto* p = m->mods;
    if (!p || !p->feature_count || !p->feature_get) return false;
    for (int i=0,n=p->feature_count(p->ctx); i<n; ++i)
        if (p->feature_get(p->ctx,i,&out) && !strcmp(out.package_id,package) && !strcmp(out.id,id)) return true;
    return false;
}
static bool psx_has_pgxp_page(LauncherModel* m) {
    RecompLauncherCModFeature f{};
    return psx_feature(m,kPsxSettingsPackage,"pgxp",f);
}
/* Finds one option. A null feature searches every feature of the package, so a
 * setting the host moves to another page keeps its preset entry. */
static bool psx_find_option(LauncherModel* m, const char* package, const char* feature,
                            const char* option, RecompLauncherCModFeature& f,
                            RecompLauncherCModOption& o) {
    const auto* p = m->mods;
    if (!p || !p->feature_count || !p->feature_get || !p->feature_option_get) return false;
    for (int i=0,n=p->feature_count(p->ctx); i<n; ++i) {
        if (!p->feature_get(p->ctx,i,&f) || strcmp(f.package_id,package) || (feature && strcmp(f.id,feature)))
            continue;
        for (int j=0; j<f.option_count; ++j)
            if (p->feature_option_get(p->ctx,f.package_id,f.id,j,&o) && !strcmp(o.id,option)) return true;
    }
    return false;
}
static bool psx_choice_has(LauncherModel* m, const RecompLauncherCModFeature& f,
                           const RecompLauncherCModOption& o, const char* value) {
    if (o.type!=RECOMP_MOD_OPTION_CHOICE) return true;
    const auto* p = m->mods;
    if (!p->feature_choice_get) return false;
    for (int c=0; c<o.choice_count; ++c) {
        RecompLauncherCModChoice choice{};
        if (p->feature_choice_get(p->ctx,f.package_id,f.id,o.id,c,&choice) && !strcmp(choice.value,value)) return true;
    }
    return false;
}

// ---- Picture presets -------------------------------------------------------
struct PsxPresetValue { const char *package, *feature, *option, *faithful, *best; };
static const PsxPresetValue kPsxPreset[] = {
    {kPsxSettingsPackage, nullptr, "video.antialiasing", "false", "true"},
    {kPsxSettingsPackage, nullptr, "video.texture_filtering", "nearest", "bilinear"},
    {kPsxSettingsPackage, nullptr, "video.fmv_filter", "nearest", "bicubic"},
    {kPsxSettingsPackage, nullptr, "video.geometry_correction", "false", "true"},
    {kPsxSettingsPackage, nullptr, "video.perspective_texturing", "false", "true"},
    {kPsxSettingsPackage, nullptr, "video.antialiasing_mode", "off", "fxaa_hq"},
    {kPsxSettingsPackage, nullptr, "video.dithering", "on", "fine"},
    {kPsxSettingsPackage, nullptr, "video.texture_lod", "off", "mipmap"},
    {kPsxSettingsPackage, nullptr, "video.anisotropic_filtering", "1", "16"},
    {kPsxSettingsPackage, nullptr, "video.fmv_chroma_smoothing", "false", "true"},
    {kPsxSettingsPackage, nullptr, "video.accurate_blending", "true", "true"},
    {kPsxSettingsPackage, nullptr, "video.bloom", "0", "0"},
    {kPsxSettingsPackage, nullptr, "video.post_shader", "", ""},
    {kPsxSettingsPackage, nullptr, "video.crt_filter", "raw", "raw"},
    {kPsxSettingsPackage, nullptr, "video.scanlines", "false", "false"},
    {kPsxSettingsPackage, nullptr, "video.supersample", "1", "1"},
};
// The internal resolution when the host has no native resolution list.
static const PsxPresetValue kPsxPresetRuntimeResolution =
    {kPsxSettingsPackage, nullptr, "video.internal_resolution", "1x", "4x"};
/* A title's [shell] best_resolution replaces Best's 4x: a comma-separated list
 * whose first choice Best sets. Returns the choice at `index`, empty past the end. */
static std::string psx_title_best_resolution(int index) {
    std::string list=launcher_theme_game_shell()->best_resolution;
    for (size_t at=0; at<=list.size() && !list.empty();) {
        const size_t comma=std::min(list.find(',',at),list.size());
        size_t b=at,e=comma;
        while (b<e && list[b]==' ') ++b;
        while (e>b && list[e-1]==' ') --e;
        if (index--==0) return list.substr(b,e-b);
        at=comma+1;
    }
    return {};
}
/* Whether a value is Best's for this entry. The title's other listed
 * resolutions count too, so picking one by hand does not turn Best off. */
static bool psx_preset_is_best(const PsxPresetValue& item, const char* value) {
    if (!strcmp(value,item.best)) return true;
    if (strcmp(item.option,kPsxPresetRuntimeResolution.option)) return false;
    std::string choice;
    for (int i=1; !(choice=psx_title_best_resolution(i)).empty(); ++i)
        if (choice==value) return true;
    return false;
}
// Presets change visual PGXP overrides only. The player's CPU propagation,
// precise culling and title-specific tuning remain untouched.

/* The native resolution list's entry for a preset: native (1) for Faithful,
 * 1080 lines for Best (the list's nearest entry to the resolution package's 4x,
 * 960 lines). -1 when the host's list has no such entry. */
static int psx_native_resolution_index(LauncherModel* m, bool best) {
    const int want = best ? 1080 : 1;
    for (int i=0,n=launcher_model_internal_resolution_count(m); i<n; ++i)
        if (m->internal_resolution_values[i]==want) return i;
    return -1;
}
static bool psx_native_resolution_preset(LauncherModel* m) {
    return launcher_model_internal_resolution_offered(m) &&
           psx_native_resolution_index(m,false)>=0 && psx_native_resolution_index(m,true)>=0;
}
/* An entry the data allows: the option exists, is not overridden, and offers
 * both preset values. Entries the host does not offer are left out, so a
 * preset applies to what this host has instead of being disabled outright. */
static bool psx_preset_entry(LauncherModel* m, const PsxPresetValue& item,
                             RecompLauncherCModFeature& f, RecompLauncherCModOption& o) {
    return psx_find_option(m,item.package,item.feature,item.option,f,o) && !o.disabled &&
           psx_choice_has(m,f,o,item.faithful) && psx_choice_has(m,f,o,item.best);
}
template <typename Fn> static int psx_preset_each(LauncherModel* m, Fn&& fn) {
    int count=0;
    RecompLauncherCModFeature f{}; RecompLauncherCModOption o{};
    for (const auto& item:kPsxPreset)
        if (psx_preset_entry(m,item,f,o)) { ++count; if (!fn(item,f,o)) return -1; }
    const std::string title_best=psx_title_best_resolution(0);
    PsxPresetValue resolution=kPsxPresetRuntimeResolution;
    if (!title_best.empty()) resolution.best=title_best.c_str();
    if (!launcher_model_internal_resolution_offered(m) && psx_preset_entry(m,resolution,f,o)) {
        ++count; if (!fn(resolution,f,o)) return -1;
    }
    return count;
}
static bool psx_preset_ready(LauncherModel* m) {
    const auto* p=m->mods;
    return p && p->feature_option_get && p->feature_set_option &&
           launcher_model_can_open_mods(m) && m->has_renderer;
}
static bool psx_preset_available(LauncherModel* m) {
    if (!psx_preset_ready(m)) return false;
    return psx_native_resolution_preset(m) ||
           psx_preset_each(m,[](const PsxPresetValue&,const RecompLauncherCModFeature&,
                                const RecompLauncherCModOption&) { return true; })>0;
}
static int psx_current_preset(LauncherModel* m) {
    if (!psx_preset_available(m)) return -1;
    bool faithful=true,best=true;
    psx_preset_each(m,[&](const PsxPresetValue& item,const RecompLauncherCModFeature&,
                          const RecompLauncherCModOption& o) {
        faithful &= !strcmp(o.value,item.faithful);
        best &= psx_preset_is_best(item,o.value);
        return true;
    });
    if (psx_native_resolution_preset(m)) {
        const int i=launcher_model_internal_resolution_index(m);
        faithful &= i==psx_native_resolution_index(m,false);
        best &= i==psx_native_resolution_index(m,true);
    }
    // Both are 4:3, with original motion and no adaptive widescreen or shader.
    if (m->s.renderer!=1 || m->s.aspect_index || m->s.widescreen ||
        m->s.frame_interp || m->s.frame_generation) return -1;
    return faithful ? 0 : best ? 1 : -1;
}
static bool psx_apply_preset(LauncherModel* m, bool best) {
    if (!psx_preset_available(m)) return false;
    const auto* p=m->mods;
    const int written=psx_preset_each(m,[&](const PsxPresetValue& item,const RecompLauncherCModFeature& f,
                                             const RecompLauncherCModOption& o) {
        return p->feature_set_option(p->ctx,f.package_id,f.id,o.id,best?item.best:item.faithful)!=0;
    });
    if (written<0) { mod_note_error(m); return false; } // Never label a partial/rejected write as a preset.
    if (psx_native_resolution_preset(m))
        launcher_model_set_internal_resolution(m,psx_native_resolution_index(m,best));
    launcher_model_set_renderer(m,1); // PSX ABI: software=0, OpenGL=1.
    m->s.aspect_index=0; m->s.widescreen=0;
    m->s.frame_interp=0; m->s.frame_generation=0;
    if (m->has_bios && m->bios_verify_for_rom_cb) launcher_model_refresh_bios_status(m);
    return true;
}
static void draw_psx_presets(LauncherModel* m) {
    const int selected=psx_current_preset(m);
    ImGui::TextUnformatted(ui_text("Picture preset")); ImGui::SameLine();
    ImGui::TextDisabled("%s",ui_text(selected<0?"Custom":selected?"Best":"Faithful"));
    ImGui::BeginDisabled(!psx_preset_available(m));
    if (ImGui::Button(ui_text("Faithful"))) psx_apply_preset(m,false);
    ImGui::SameLine();
    if (ImGui::Button(ui_text("Best"))) psx_apply_preset(m,true);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::BeginTooltip(); ImGui::PushTextWrapPos(px(360));
        ImGui::TextUnformatted("Faithful: native resolution, 4:3, original geometry, nearest filtering and PS1 dithering.\n"
            "Best: high resolution, corrected geometry/textures and higher-quality filtering. More GPU work; hardware may limit resolution.\n"
            "Both use 4:3 and keep original game timing and motion. A preset sets only the settings this game offers. "
            "Audio, bindings, cards and game-specific tuning are retained. "
            "Applies next launch; explicit command-line and environment overrides still win.");
        ImGui::PopTextWrapPos(); ImGui::EndTooltip();
    }
    ImGui::Spacing();
}

// ---- Rows, cards and headings ----------------------------------------------
// Page rows without a heading of their own keep the existing cards.
static const char* psx_option_group(const char* id) {
    if (!strncmp(id,"audio.",6)) return "Audio";
    if (!strncmp(id,"controller.",11)) return "Input";
    if (!strcmp(id,"video.geometry_correction") || !strcmp(id,"video.perspective_texturing")) return "Picture";
    if (!strncmp(id,"video.pgxp_",11)) return "Display";
    if (!strcmp(id,"video.fast_boot") || !strcmp(id,"video.bios_hle") ||
        !strncmp(id,"runtime.",8) || !strncmp(id,"memcard.",8) || !strcmp(id,"video.low_latency_input")) return "System";
    if (!strcmp(id,"video.fov_scale") || !strcmp(id,"video.texture_lod") ||
        !strcmp(id,"video.anisotropic_filtering") || !strcmp(id,"video.fmv_chroma_smoothing") ||
        !strcmp(id,"video.accurate_blending") || !strcmp(id,"video.dithering")) return "Image";
    return "Effects";
}
static bool psx_option_headed(const RecompLauncherCModFeature& f, const RecompLauncherCModOption& o) {
    return o.group[0] && strcmp(o.group,f.group) && strcmp(o.group,f.name);
}
/* The card an unheaded row belongs in. The PGXP page's own rows, and the PGXP
 * tuning rows of the Display page while a PGXP page exists, go to the PGXP tab. */
static const char* psx_option_card(LauncherModel* m, const RecompLauncherCModFeature& f,
                                   const RecompLauncherCModOption& o) {
    if (!strcmp(f.id,"pgxp")) return "PGXP";
    if (!strncmp(o.id,"video.pgxp_",11) && psx_has_pgxp_page(m)) return "PGXP tuning";
    return psx_option_group(o.id);
}
// ---- Settings sections (the sidebar) ----------------------------------------
enum PsxSection { PSX_SEC_GENERAL, PSX_SEC_DISPLAY, PSX_SEC_PICTURE, PSX_SEC_PGXP, PSX_SEC_AUDIO,
                  PSX_SEC_INPUT, PSX_SEC_REWIND, PSX_SEC_HOTKEYS, PSX_SEC_ADVANCED, PSX_SEC_COUNT };
static const char* const kPsxSectionNames[PSX_SEC_COUNT]={
    "General","Display","Picture","PGXP","Audio","Input","Rewind","Hotkeys","Advanced"};
/* Rows the sidebar files somewhere other than the card the host's grouping
 * gives them: the BIOS kernel switches are expert settings, the input timing
 * switch belongs with the rest of input, and the internal resolution sits on
 * Display beside automatic resolution. -1 keeps a row where it was. */
static int psx_option_override(const char* id) {
    if (!strcmp(id,"video.bios_hle") || !strcmp(id,"runtime.bios_hle_keep_intro")) return PSX_SEC_ADVANCED;
    if (!strcmp(id,"video.low_latency_input")) return PSX_SEC_INPUT;
    if (!strcmp(id,"video.internal_resolution")) return PSX_SEC_DISPLAY;
    return -1;
}
/* A group of rows inside a card: a collapsing header on the old cards, a
 * plain sub-heading in the sidebar's flat column (always open). */
static bool psx_subgroup(const char* label) {
    if (!g_psx_rows_ruled) return ImGui::CollapsingHeader(label,ImGuiTreeNodeFlags_DefaultOpen);
    std::string upper=ui_text(label);
    for (char& c:upper) c=(char)std::toupper((unsigned char)c);
    eyebrow_tracked(upper.c_str());
    return true;
}
/* The section a host heading's rows go to: by name, else the page's own. */
static int psx_heading_section(const char* page, const std::string& heading) {
    if (heading=="Rewind") return PSX_SEC_REWIND;
    if (heading=="Automatic resolution") return PSX_SEC_DISPLAY;
    if (heading=="Image filtering" || heading=="CRT filter") return PSX_SEC_PICTURE;
    if (!strcmp(page,"general")) return PSX_SEC_GENERAL;
    if (!strcmp(page,"pgxp")) return PSX_SEC_PGXP;
    return PSX_SEC_PICTURE;
}
/* Draws (or, with draw false, counts) the rows of one page that belong to a
 * card (heading null) or to one heading. */
static int psx_runtime_rows(LauncherModel* m, const char* page, const char* card,
                            const char* heading, bool draw=true) {
    const auto* p=m->mods; RecompLauncherCModFeature f{};
    if (!p || !p->feature_option_get || !psx_feature(m,kPsxSettingsPackage,page,f)) return 0;
    int count=0;
    if (draw) { ImGui::PushID(f.package_id); ImGui::PushID(f.id); ImGui::BeginDisabled(!launcher_model_can_open_mods(m)); }
    for (int i=0;i<f.option_count;++i) {
        RecompLauncherCModOption o{};
        if (!p->feature_option_get(p->ctx,f.package_id,f.id,i,&o) || o.device_option) continue;
        const bool headed=psx_option_headed(f,o);
        // The sidebar draws a moved row in its new section only.
        if (g_psx_rows_ruled && psx_option_override(o.id)>=0) continue;
        if (heading ? !headed || strcmp(o.group,heading) : headed || strcmp(psx_option_card(m,f,o),card)) continue;
        ++count;
        if (draw) draw_mod_feature_option(m,f,o);
    }
    if (draw) { ImGui::EndDisabled(); ImGui::PopID(); ImGui::PopID(); }
    return count;
}
static void psx_runtime_group(LauncherModel* m,const char* page,const char* group) {
    psx_runtime_rows(m,page,group,nullptr);
}
// The page's own headings, in the order the host lists their first row.
static std::vector<std::string> psx_page_headings(LauncherModel* m, const char* page) {
    std::vector<std::string> out;
    const auto* p=m->mods; RecompLauncherCModFeature f{};
    if (!p || !p->feature_option_get || !psx_feature(m,kPsxSettingsPackage,page,f)) return out;
    for (int i=0;i<f.option_count;++i) {
        RecompLauncherCModOption o{};
        if (p->feature_option_get(p->ctx,f.package_id,f.id,i,&o) && !o.device_option && psx_option_headed(f,o) &&
            std::find(out.begin(),out.end(),o.group)==out.end()) out.push_back(o.group);
    }
    return out;
}
static void psx_package_group(LauncherModel* m,const char* package) {
    const auto* p=m->mods;
    if (!p || !p->feature_count || !p->feature_get || !p->feature_option_get) return;
    for (int i=0,n=p->feature_count(p->ctx);i<n;++i) {
        RecompLauncherCModFeature f{};
        if (!p->feature_get(p->ctx,i,&f) || strcmp(package,f.package_id)) continue;
        ImGui::PushID(f.package_id); ImGui::PushID(f.id);
        if (ImGui::CollapsingHeader(ui_text(f.name),ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(!launcher_model_can_open_mods(m));
            bool enabled=f.enabled!=0;
            const bool pgxp=!strcmp(package,"psx.enhancement.pgxp");
            row_label_right(pgxp?"CPU/culling add-on":"Enabled",*g_th,ImGui::GetFrameHeight());
            if (ImGui::Checkbox("##enabled",&enabled)) change_mod_feature(m,f,enabled);
            if (pgxp && ImGui::IsItemHovered()) ImGui::SetTooltip("The visual vertex and texture corrections work independently. This add-on also enables its saved CPU propagation and precise-culling options. Precise culling can change game math.");
            ImGui::BeginDisabled(!f.enabled);
            for (int j=0;j<f.option_count;++j) {
                RecompLauncherCModOption o{};
                if (p->feature_option_get(p->ctx,f.package_id,f.id,j,&o) && !o.device_option) draw_mod_feature_option(m,f,o);
            }
            ImGui::EndDisabled(); ImGui::EndDisabled();
            if (f.status[0] && ImGui::IsItemHovered()) ImGui::SetTooltip("%s",f.status);
        }
        ImGui::PopID(); ImGui::PopID();
    }
}
/* The picture rows inside the Display card. A host that lists its own
 * resolutions gets a native Internal resolution row there instead of the
 * resolution package; a host with a PGXP page has the PGXP rows on that page. */
static void draw_psx_picture_controls(LauncherModel* m) {
    if (!launcher_model_internal_resolution_offered(m)) psx_package_group(m,"psx.enhancement.internal-resolution");
    psx_runtime_group(m,"display","Picture");
    if (!psx_has_pgxp_page(m)) psx_package_group(m,"psx.enhancement.pgxp");
}
static bool psx_package_present(LauncherModel* m,const char* package);
/* The rows the settings cards used to hold, without the card around them:
 * the same building blocks, in the same order, so every row still appears. */
static void psx_card_body(LauncherModel* m,const LauncherTheme& th,const char* group) {
    if (!strcmp(group,"Display")) {
        draw_display_controls(m,th);
        if (psx_runtime_rows(m,"display",group,nullptr,false) &&
            psx_subgroup("PGXP tuning")) psx_runtime_group(m,"display",group);
    } else if (!strcmp(group,"Image")) {
        eyebrow("IMAGE QUALITY");
        psx_package_group(m,"psx.enhancement.image-filtering");
        psx_runtime_group(m,"display",group);
    } else if (!strcmp(group,"Effects")) {
        eyebrow("EFFECTS AND PRESENTATION");
        psx_runtime_group(m,"display",group);
        psx_package_group(m,"psx.enhancement.crt-filter");
    } else if (!strcmp(group,"PGXP")) {
        eyebrow("PGXP");
        psx_runtime_group(m,"pgxp",group);
        if (psx_runtime_rows(m,"display","PGXP tuning",nullptr,false) &&
            psx_subgroup("PGXP tuning")) psx_runtime_group(m,"display","PGXP tuning");
    } else if (!strcmp(group,"PGXP CPU")) {
        // Only an older host still ships this add-on; no heading over nothing.
        if (psx_package_present(m,"psx.enhancement.pgxp")) {
            eyebrow("PGXP CPU AND CULLING");
            psx_package_group(m,"psx.enhancement.pgxp");
        }
    } else {
        if (!strcmp(group,"System")) draw_system_controls(m,th);
        if (!strcmp(group,"Audio")) draw_audio_controls(m,th);
        if (!strcmp(group,"Input")) draw_input_controls(m,th);
        psx_runtime_group(m,"general",group);
        if (!strcmp(group,"Audio")) psx_package_group(m,"psx.enhancement.enhanced-audio");
    }
}
static bool psx_package_present(LauncherModel* m,const char* package) {
    const auto* p=m->mods;
    if (!p || !p->feature_count || !p->feature_get) return false;
    for (int i=0,n=p->feature_count(p->ctx);i<n;++i) {
        RecompLauncherCModFeature f{};
        if (p->feature_get(p->ctx,i,&f) && !strcmp(package,f.package_id)) return true;
    }
    return false;
}
/* Draws (or counts) the moved rows that belong to one section. */
static int psx_override_rows(LauncherModel* m,int section,bool draw=true) {
    const auto* p=m->mods;
    if (!p || !p->feature_count || !p->feature_get || !p->feature_option_get) return 0;
    int count=0;
    for (int i=0,n=p->feature_count(p->ctx);i<n;++i) {
        RecompLauncherCModFeature f{};
        if (!p->feature_get(p->ctx,i,&f) || strcmp(f.package_id,kPsxSettingsPackage)) continue;
        for (int j=0;j<f.option_count;++j) {
            RecompLauncherCModOption o{};
            if (!p->feature_option_get(p->ctx,f.package_id,f.id,j,&o) || psx_option_override(o.id)!=section) continue;
            ++count;
            if (!draw) continue;
            ImGui::PushID(f.id);
            ImGui::BeginDisabled(!launcher_model_can_open_mods(m));
            draw_mod_feature_option(m,f,o);
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    }
    return count;
}
/* Headings Picture draws beside the rows they belong with, rather than after
 * everything else: filtering next to image quality, the CRT filter next to
 * the other effects. */
static bool psx_heading_inline(const std::string& heading) {
    return heading=="Image filtering" || heading=="CRT filter";
}
/* The host's headings that land in one section, each under its own eyebrow
 * (left out when it only repeats the section title). With `only`, just that
 * heading; without it, every heading Picture does not place inline. */
static int psx_section_headings(LauncherModel* m,int section,bool draw=true,const char* only=nullptr) {
    static const char* const kPages[]={"general","display","pgxp"};
    int count=0;
    for (const char* page:kPages)
        for (const auto& heading:psx_page_headings(m,page)) {
            if (psx_heading_section(page,heading)!=section) continue;
            if (only ? heading!=only : draw && psx_heading_inline(heading)) continue;
            ++count;
            if (!draw) continue;
            ImGui::PushID(page); ImGui::PushID(heading.c_str());
            std::string upper=ui_text(heading.c_str());
            for (char& c:upper) c=(char)std::toupper((unsigned char)c);
            eyebrow_tracked(upper.c_str());
            psx_runtime_rows(m,page,nullptr,heading.c_str());
            ImGui::PopID(); ImGui::PopID();
        }
    return count;
}
static bool psx_section_shown(LauncherModel* m,int section) {
    RecompLauncherCModFeature f{};
    switch (section) {
    case PSX_SEC_PGXP: return psx_has_pgxp_page(m);
    case PSX_SEC_PICTURE:
        return psx_feature(m,kPsxSettingsPackage,"display",f) ||
               psx_package_present(m,"psx.enhancement.image-filtering") ||
               psx_package_present(m,"psx.enhancement.crt-filter");
    case PSX_SEC_REWIND:
        return psx_section_headings(m,section,false)>0 || psx_package_present(m,"psx.feature.rewind");
    case PSX_SEC_ADVANCED:
        return psx_override_rows(m,section,false)>0 || psx_section_headings(m,section,false)>0;
    default: return true;
    }
}
static void psx_section_body(LauncherModel* m,const LauncherTheme& th,int section) {
    switch (section) {
    case PSX_SEC_GENERAL: psx_card_body(m,th,"System"); break;
    case PSX_SEC_DISPLAY: draw_psx_presets(m); psx_card_body(m,th,"Display"); break;
    case PSX_SEC_PICTURE:
        psx_card_body(m,th,"Image");
        psx_section_headings(m,section,true,"Image filtering");
        psx_card_body(m,th,"Effects");
        psx_section_headings(m,section,true,"CRT filter");
        break;
    case PSX_SEC_PGXP: psx_card_body(m,th,"PGXP"); psx_card_body(m,th,"PGXP CPU"); break;
    case PSX_SEC_AUDIO: psx_card_body(m,th,"Audio"); break;
    case PSX_SEC_INPUT: psx_card_body(m,th,"Input"); break;
    case PSX_SEC_REWIND: psx_package_group(m,"psx.feature.rewind"); break;
    case PSX_SEC_HOTKEYS: draw_hotkeys_controls(m,th); break;
    default: break;
    }
    // Moved rows first, so they sit with the section's own rows and above
    // its headed groups (Internal resolution above Automatic resolution).
    psx_override_rows(m,section);
    psx_section_headings(m,section);
}
/* One sidebar entry: the whole row is the button; the selected one is filled
 * and carries the accent tick the section eyebrows use. */
/* One sidebar entry. The chosen entry's fill and accent tick are not drawn
 * here: the sidebar draws one pill that slides to whichever entry is chosen.
 * Here: a hover fill that fades in and out, and a label that brightens. */
static bool psx_nav_item(const char* label,bool selected,const LauncherTheme& th) {
    const float h=px(38.0f);
    const ImVec2 p=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x;
    ImGui::PushID(label);
    const bool clicked=ImGui::InvisibleButton("##section",ImVec2(w,h));
    const bool hovered=ImGui::IsItemHovered();
    const float hover=ui_motion::fade(ImGui::GetItemID(),hovered&&!selected);
    const float lit=ui_motion::fade(ImGui::GetItemID()+1,selected||hovered);
    ImDrawList* dl=ImGui::GetWindowDrawList();
    const ImVec2 q(p.x+w,p.y+h);
    if (hover>0.0f) dl->AddRectFilled(p,q,imcol(th.control_hovered,0.6f*hover),px(th.radius_sm));
    const ImVec4 a=col(th.text_muted),b=col(th.text);
    const ImVec4 c(a.x+(b.x-a.x)*lit,a.y+(b.y-a.y)*lit,a.z+(b.z-a.z)*lit,a.w+(b.w-a.w)*lit);
    const char* text=ui_text(label);
    dl->AddText(ImVec2(p.x+px(16.0f),p.y+(h-ImGui::GetTextLineHeight())*0.5f),
                ImGui::GetColorU32(c),text);
    ImGui::PopID();
    return clicked;
}
/* Settings: a list of sections on the left, one column of rows on the right.
 * Every visit opens on General, as the first tab did. */
static void draw_psx_settings_sidebar(LauncherModel* m,const LauncherTheme& th) {
    static int section=PSX_SEC_GENERAL;
    static int last_frame=-2;
    const int frame=ImGui::GetFrameCount();
    // Settings just opened: start at General, and put the pill straight there.
    const bool appeared=frame!=last_frame+1;
    if (appeared) section=PSX_SEC_GENERAL;
    last_frame=frame;
    bool shown[PSX_SEC_COUNT];
    for (int i=0;i<PSX_SEC_COUNT;++i) shown[i]=psx_section_shown(m,i);
    if (!shown[section]) section=PSX_SEC_GENERAL;

    ImGui::PushStyleColor(ImGuiCol_ChildBg,ImVec4(0,0,0,0));
    ImGui::BeginChild("psx_settings_nav",ImVec2(px(190.0f),0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(ImGui::GetStyle().ItemSpacing.x,px(3.0f)));
    {
        // The entries draw on the upper channel; the sliding pill goes under
        // them once this frame's chosen entry is known.
        ImDrawList* nav_dl=ImGui::GetWindowDrawList();
        nav_dl->ChannelsSplit(2);
        nav_dl->ChannelsSetCurrent(1);
        const int was=section;
        float sel_y=-1.0f,sel_h=0.0f,item_w=0.0f;
        for (int i=0;i<PSX_SEC_COUNT;++i) {
            if (!shown[i]) continue;
            const bool clicked=psx_nav_item(kPsxSectionNames[i],i==was,th);
            if (i==was) {
                sel_y=ImGui::GetItemRectMin().y-ImGui::GetWindowPos().y;
                sel_h=ImGui::GetItemRectSize().y;
                item_w=ImGui::GetItemRectSize().x;
            }
            if (clicked) section=i;
        }
        nav_dl->ChannelsSetCurrent(0);
        if (sel_y>=0.0f) {
            const float y=ui_motion::glide(ImGui::GetID("##psx-nav-pill"),sel_y,appeared);
            const ImVec2 wp=ImGui::GetWindowPos();
            const float x=ImGui::GetCursorScreenPos().x;
            const ImVec2 p(x,wp.y+y),q(x+item_w,wp.y+y+sel_h);
            nav_dl->AddRectFilled(p,q,imcol(th.control),px(th.radius_sm));
            nav_dl->AddRectFilled(ImVec2(p.x,p.y+sel_h*0.24f),ImVec2(p.x+px(3.0f),p.y+sel_h*0.76f),
                                  imcol(th.accent),px(1.5f));
        }
        nav_dl->ChannelsMerge();
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SameLine(0,px(th.spacing_lg));
    // A thin rule between the list and the rows.
    {
        const ImVec2 p=ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x-px(th.spacing_lg)*0.5f,p.y),
            ImVec2(p.x-px(th.spacing_lg)*0.5f,p.y+ImGui::GetContentRegionAvail().y),imcol(th.border,0.7f),1.0f);
    }
    ImGui::BeginChild("psx_settings_body",ImVec2(0,0));
    // One scroll for every section: a new section starts at its top.
    static int shown_section=-1;
    if (shown_section!=section) { if (shown_section>=0) ImGui::SetScrollY(0.0f); shown_section=section; }
    // The new section's rows fade up into place.
    const float section_in=ui_motion::ease_out(ui_motion::intro(ImGui::GetID("##psx-section-intro"),(ImGuiID)section));
    if (section_in<1.0f) ImGui::SetCursorPosY(ImGui::GetCursorPosY()+(1.0f-section_in)*px(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,ImGui::GetStyle().Alpha*(0.2f+0.8f*section_in));
    ImGui::PushID(section);
    // One column, never so wide that a label drifts far from its control.
    const float column_w=std::min(ImGui::GetContentRegionAvail().x-ImGui::GetStyle().ScrollbarSize,px(760.0f));
    ImGui::BeginChild("psx_settings_column",ImVec2(column_w,0),ImGuiChildFlags_AutoResizeY);
    g_psx_compact_settings=true;
    g_psx_rows_ruled=true;
    g_psx_row_rule_next=false;
    g_psx_section_has_content=false;
    g_psx_section_title=nullptr;
    std::string title=ui_text(kPsxSectionNames[section]);
    for (char& c:title) c=(char)std::toupper((unsigned char)c);
    eyebrow_tracked(title.c_str());
    g_psx_section_title=kPsxSectionNames[section];
    g_psx_section_has_content=false;
    psx_section_body(m,th,section);
    psx_row_close(ImGui::GetCursorPosY()-ImGui::GetStyle().ItemSpacing.y);
    g_psx_section_title=nullptr;
    g_psx_rows_ruled=false;
    g_psx_compact_settings=false;
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
