/* Render the production Settings drawer into CPU-only ImGui frames. No SDL
 * window, GL context, game, focus or operating-system input is created. */
#include "../src/common/backends/imgui/launcher_imgui.cpp"
#include "../src/third_party/imgui/imgui_internal.h"
#include "player_settings.h"
#include "launcher_profile.h"
#include <set>
#include <cassert>
#include "../src/third_party/stb_image_write.h"
#include <filesystem>
#include <fstream>
static void probe_fail(const char* condition,int line) {
    std::fprintf(stderr,"FAIL Settings drawer line%d: %s\n",line,condition);std::exit(1);
}
#undef assert
#define assert(value) ((value)?(void)0:probe_fail(#value,__LINE__))

static std::set<std::string> visited_general,visited_display,visited_pgxp,visited_packages;
// The provider pages of psx.runtime.settings, as the runtime lists them.
static const char* const page_ids[]={"general","display","pgxp"};
static const char* const page_names[]={"General","Display","PGXP"};
static int page_index(const char* id){for(int i=0;i<3;++i)if(!strcmp(id,page_ids[i]))return i;return -1;}
// The fixture adds 6 General rows and 1 Display row of its own (see option()).
static const int page_own[]={6,1,0};
static const char* packages[]={"psx.enhancement.crt-filter","psx.enhancement.image-filtering",
 "psx.enhancement.internal-resolution","psx.enhancement.pgxp","psx.enhancement.enhanced-audio","psx.feature.rewind"};
static int features(void*) { return 9; }
static int feature(void*,int index,RecompLauncherCModFeature* out) {
    if(index<0 || index>=9)return 0;
    *out={};out->enabled=1;
    if(index<3) {
        std::snprintf(out->package_id,sizeof out->package_id,"psx.runtime.settings");
        std::snprintf(out->id,sizeof out->id,"%s",page_ids[index]);
        std::snprintf(out->group,sizeof out->group,"%s",page_names[index]);
        std::snprintf(out->name,sizeof out->name,"%s preferences",page_names[index]);
        for(const auto& spec:PSXRecompV4::kExtraPlayerSettings)out->option_count+=!strcmp(spec.page,out->group);
        out->option_count+=page_own[index];
    } else {
        std::snprintf(out->package_id,sizeof out->package_id,"%s",packages[index-3]);
        std::snprintf(out->id,sizeof out->id,"feature");
        std::snprintf(out->name,sizeof out->name,"%s",packages[index-3]);out->option_count=1;
    }
    return 1;
}
static int option(void*,const char* package,const char* group,int index,RecompLauncherCModOption* out) {
    *out={};out->type=RECOMP_MOD_OPTION_TEXT;
    if(strcmp(package,"psx.runtime.settings")) {
        if(index)return 0;
        visited_packages.insert(package);
        std::snprintf(out->id,sizeof out->id,"preserved-option");
        std::snprintf(out->label,sizeof out->label,"Preserved graphics/audio preference");
        std::snprintf(out->value,sizeof out->value,"saved-value");return 1;
    }
    const int page_at=page_index(group);
    if(page_at<0)return 0;
    const char* page=page_names[page_at];
    const PSXRecompV4::PlayerSettingSpec* found=nullptr;
    for(const auto& spec:PSXRecompV4::kExtraPlayerSettings)if(!strcmp(spec.page,page) && index--==0)found=&spec;
    std::string id;
    if(found){
        id=PSXRecompV4::player_setting_id(*found);std::snprintf(out->label,sizeof out->label,"%s",found->label);
        // The runtime reports a spec's heading (or its page) as the option's group.
        std::snprintf(out->group,sizeof out->group,"%s",PSXRecompV4::player_setting_heading(*found));
    }
    else {
        static const char* general[]={"video.fast_boot","video.bios_hle","video.low_latency_input","memcard.dir","controller.mouse_sensitivity","controller.mouse_capture"};
        // The loop decremented once for every matching spec.
        if(!strcmp(page,"General")) {const int extra=index;if(extra<0 || extra>=6)return 0;id=general[extra];}
        else if(!strcmp(page,"Display")) {if(index!=0)return 0;id="video.fov_scale";}
        else return 0;
        std::snprintf(out->label,sizeof out->label,"%s",id.c_str());
    }
    std::snprintf(out->id,sizeof out->id,"%s",id.c_str());
    std::snprintf(out->value,sizeof out->value,"saved-value");
    (page_at==0?visited_general:page_at==1?visited_display:visited_pgxp).insert(id);
    return 1;
}
static int enable(void*,const char*,const char*,int){return 1;}
static int set(void*,const char*,const char*,const char*,const char*){return 1;}

static float probe_width=1280,probe_height=720;
static void frame(LauncherModel& model,const LauncherTheme& theme,bool draw=true) {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0,0));ImGui::SetNextWindowSize(ImVec2(probe_width,probe_height));
    ImGui::Begin("settings-probe",nullptr,ImGuiWindowFlags_NoSavedSettings);
    if(draw)draw_settings(&model,theme);
    ImGui::End();ImGui::Render();
}
// Rasterize the actual ImGui draw lists into an SDL software surface. No SDL
// window, OS input, OpenGL context or desktop capture exists in this path.
static void capture(const std::filesystem::path& path,float dpi) {
    auto* data=ImGui::GetDrawData();
    SDL_Surface* surface=SDL_CreateSurface((int)(probe_width*dpi),(int)(probe_height*dpi),SDL_PIXELFORMAT_RGBA32);
    assert(surface); SDL_Renderer* renderer=SDL_CreateSoftwareRenderer(surface); assert(renderer);
    unsigned char* atlas; int w,h; ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&atlas,&w,&h);
    SDL_Surface* font_surface=SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_RGBA32,atlas,w*4);
    SDL_Texture* texture=SDL_CreateTextureFromSurface(renderer,font_surface); assert(texture);
    SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
    SDL_SetRenderScale(renderer,dpi,dpi);
    SDL_SetRenderDrawColor(renderer,10,13,20,255); SDL_RenderClear(renderer);
    for (int n=0;n<data->CmdListsCount;++n) {
        const auto* list=data->CmdLists[n]; std::vector<SDL_Vertex> vertices;
        for (const auto& v:list->VtxBuffer) {
            const auto c=ImGui::ColorConvertU32ToFloat4(v.col);
            vertices.push_back({{v.pos.x,v.pos.y},{c.x,c.y,c.z,c.w},{v.uv.x,v.uv.y}});
        }
        for (const auto& cmd:list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            SDL_Rect clip{(int)cmd.ClipRect.x,(int)cmd.ClipRect.y,(int)(cmd.ClipRect.z-cmd.ClipRect.x),(int)(cmd.ClipRect.w-cmd.ClipRect.y)};
            SDL_SetRenderClipRect(renderer,&clip);
            std::vector<int> indices;
            for (unsigned i=0;i<cmd.ElemCount;++i) indices.push_back(list->IdxBuffer[cmd.IdxOffset+i]+cmd.VtxOffset);
            assert(SDL_RenderGeometry(renderer,texture,vertices.data(),(int)vertices.size(),indices.data(),(int)indices.size()));
        }
    }
    SDL_RenderPresent(renderer);
    assert(stbi_write_png(path.u8string().c_str(),surface->w,surface->h,4,surface->pixels,surface->pitch));
    SDL_DestroyTexture(texture); SDL_DestroySurface(font_surface); SDL_DestroyRenderer(renderer); SDL_DestroySurface(surface);
}
static void geometry(std::ofstream& out,const char* page,int width,float dpi) {
    int cards=0;
    for (auto* w:ImGui::GetCurrentContext()->Windows) {
        if (!w->Active || !(w->Flags&ImGuiWindowFlags_ChildWindow)) continue;
        const std::string name=w->Name;
        if (name.find("settings-matrix/")!=0) continue;
        if (name.find("hotkeys")!=std::string::npos) {
            assert(w->ScrollMax.x==0);
            assert(w->ContentSize.x<=w->Size.x-2*w->WindowPadding.x+1);
            continue;
        }
        ++cards;
        out<<page<<','<<width<<','<<dpi<<','<<name<<','<<w->Pos.x<<','<<w->Pos.y<<','<<w->Size.x<<','<<w->Size.y<<','<<w->ContentSize.x<<','<<w->ContentSize.y<<'\n';
        assert(w->ContentSize.x<=w->Size.x-2*w->WindowPadding.x+1);
        assert(w->ScrollMax.x==0);
        assert(w->Pos.x>=0 && w->Pos.x+w->Size.x<=width+1);
        if (name.find("Audio_")!=std::string::npos || name.find("/Audio")!=std::string::npos)
            assert(w->Size.y<=w->ContentSize.y+2*w->WindowPadding.y+3);
    }
    assert(cards>=3); // A wrong window-name filter must not silently test zero cards.
}
static void render_matrix(LauncherModel& model,const LauncherTheme& theme,const char* folder) {
    std::filesystem::create_directories(folder);
    std::ofstream out(std::filesystem::path(folder)/"geometry.csv");
    out<<"page,width,dpi,window,x,y,w,h,content_w,content_h\n";
    std::snprintf(model.s.bios_path,sizeof(model.s.bios_path),"D:/Games/PlayStation/a-title-with-a-long-name/windows-x64/inputs/a-very-long-bios-folder/another-long-folder/one-more-long-folder/console-bios.bin");
    for (int width:{640,960,1280,1920}) for (float dpi:{1.f,1.5f,2.f}) {
        probe_width=(float)width;probe_height=800;
        auto& io=ImGui::GetIO();io.DisplaySize=ImVec2(probe_width,probe_height);io.DisplayFramebufferScale=ImVec2(dpi,dpi);
        for (int page=0;page<2;++page) {
            for (int i=0;i<4;++i) {
                ImGui::NewFrame(); ImGui::SetNextWindowPos(ImVec2(0,0)); ImGui::SetNextWindowSize(ImVec2(probe_width,probe_height));
                ImGui::Begin("settings-matrix",nullptr,ImGuiWindowFlags_NoSavedSettings);
                draw_psx_settings_page(&model,theme,page==1);
                ImGui::End(); ImGui::Render();
            }
            geometry(out,page?"Display":"General",width,dpi);
            char file[96];std::snprintf(file,sizeof file,"%s-%d-%.0f.png",page?"display":"general",width,dpi*100);
            capture(std::filesystem::path(folder)/file,dpi);
            auto* root=ImGui::FindWindowByName("settings-matrix");assert(root);
            // Scroll the actual owning window and prove the bottom remains reachable.
            for (int i=0;i<3;++i) {
                ImGui::NewFrame();ImGui::SetNextWindowSize(ImVec2(probe_width,probe_height));
                ImGui::Begin("settings-matrix",nullptr,ImGuiWindowFlags_NoSavedSettings);
                ImGui::SetScrollY(root->ScrollMax.y);draw_psx_settings_page(&model,theme,page==1);
                ImGui::End();ImGui::Render();
            }
            assert(root->ScrollMax.y==0 || root->Scroll.y>0);
            std::snprintf(file,sizeof file,"%s-%d-%.0f-bottom.png",page?"display":"general",width,dpi*100);
            capture(std::filesystem::path(folder)/file,dpi);
            ImGui::NewFrame();ImGui::Begin("settings-matrix");ImGui::SetScrollY(0);ImGui::End();ImGui::Render();
        }
    }
}
// Every page's rows: one per runtime player setting on it, plus the fixture's own.
static size_t provider_controls() {
    size_t n=0;
    for(int i=0;i<3;++i) {
        n+=page_own[i];
        for(const auto& spec:PSXRecompV4::kExtraPlayerSettings)n+=!strcmp(spec.page,page_names[i]);
    }
    return n;
}
static bool window_named(const char* part) {
    for(auto* w:ImGui::GetCurrentContext()->Windows)
        if(w->Active && std::string(w->Name).find(part)!=std::string::npos) return true;
    return false;
}
static void click_tab(LauncherModel& model,const LauncherTheme& theme,ImGuiTabBar* bar,int tab) {
    auto& io=ImGui::GetIO();
    const auto& item=bar->Tabs[tab];
    const ImGuiID id=item.ID;
    const ImVec2 click(bar->BarRect.Min.x+item.Offset+item.Width/2,bar->BarRect.Min.y+bar->BarRect.GetHeight()/2);
    io.AddMousePosEvent(click.x,click.y);frame(model,theme);
    io.AddMouseButtonEvent(0,true);frame(model,theme);
    io.AddMouseButtonEvent(0,false);frame(model,theme);frame(model,theme);
    assert(bar->SelectedTabId==id);
}
int main() {
    RecompLauncherCModProvider provider{};
    provider.feature_count=features;provider.feature_get=feature;provider.feature_option_get=option;
    provider.feature_enable=enable;provider.feature_set_option=set;
    RecompLauncherCGameInfo game{};launcher_profile_apply("psx",&game);
    game.name="settings fixture";game.mods=&provider;game.has_bios=1;
    game.has_frame_interp=1;game.aspect_mask=7;game.has_render_pipeline=1;
    game.frame_generation_hidden=0; // The paired runtime offers this supported control.
    RecompLauncherCSettings settings{};settings.renderer=1;settings.frame_interp=1;settings.frame_interp_fps=120;
    settings.render_thread=1;settings.present_thread=1;settings.frame_generation=1;settings.vsync=RECOMP_LAUNCHER_VSYNC_VRR;
    LauncherModel model{};launcher_model_init(&model,&settings,&game,nullptr);
    const auto before=model.s;
    IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.DisplaySize=ImVec2(1280,720);io.DeltaTime=1.0f/60.0f;
    const auto theme=launcher_theme_psx();g_th=&theme;apply_theme_style(theme);
    ImFontConfig font; font.SizePixels=theme.font_body;
    if (const char* path=std::getenv("RUI_LAYOUT_FONT")) io.Fonts->AddFontFromFileTTF(path,theme.font_body,&font);
    else io.Fonts->AddFontDefault(&font);
    unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    frame(model,theme);frame(model,theme);
    assert(!visited_general.empty() && visited_display.empty());
    auto* window=ImGui::FindWindowByName("settings-probe");assert(window);
    ImGuiTabBar* bar=ImGui::GetCurrentContext()->TabBars.GetByKey(window->GetID("Settings tabs"));
    // General, Display, the host's PGXP page and Hotkeys.
    assert(bar && bar->Tabs.Size==4);
    click_tab(model,theme,bar,1);
    // Rows under a heading of their own get a card titled with it.
    assert(window_named("Automatic resolution"));
    click_tab(model,theme,bar,2);
    std::fprintf(stderr,"Settings drawer general=%zu display=%zu pgxp=%zu\n",
        visited_general.size(),visited_display.size(),visited_pgxp.size());
    assert(visited_general.size()+visited_display.size()+visited_pgxp.size()==provider_controls());
    assert(visited_packages.size()==6);
    assert(visited_general.count("video.fast_boot") && visited_general.count("audio.buffer_ms"));
    assert(visited_display.count("video.pgxp_tolerance") && visited_display.count("video.fov_scale"));
    assert(visited_display.count("video.dynamic_resolution") && visited_display.count("video.supersample_disable_at_lines"));
    assert(visited_pgxp.count("video.geometry_correction") && visited_pgxp.count("video.perspective_texturing"));
    // A preset finds a setting on whichever page the host lists it.
    {RecompLauncherCModFeature f{};RecompLauncherCModOption o{};
     assert(psx_find_option(&model,"psx.runtime.settings",nullptr,"video.geometry_correction",f,o) && !strcmp(f.id,"pgxp"));
     assert(psx_preset_entry(&model,kPsxPreset[3],f,o));}
    // The real Display drawer also emits all six previously gated controls.
    ImGui::NewFrame();ImGui::Begin("display-rows");ImGui::LogToBuffer();draw_display_controls(&model,theme);
    const std::string log=ImGui::GetCurrentContext()->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
    for(const char* label:{"Render thread","Present thread","Smooth motion","Frame interpolation","Presentation target","Aspect ratio"}) {
        if (log.find(label)==std::string::npos)
            std::fprintf(stderr,"Missing display label: %s\nActual log:\n%s\n",label,log.c_str());
        assert(log.find(label)!=std::string::npos);
    }
    for(const char* package:packages)assert(launcher_settings_group(package));
    assert(!launcher_settings_group("third.party.game-plugin"));
    assert(!memcmp(&before,&model.s,sizeof before));
    frame(model,theme,false);frame(model,theme); // ImGui queues programmatic tab selection for the next frame.
    visited_general.clear();visited_display.clear();visited_pgxp.clear();frame(model,theme);
    assert(!visited_general.empty() && visited_display.empty() && visited_pgxp.empty());
    // A host that lists its own resolutions gets the native row, not the package.
    {
        static const char* labels[]={"Native","720p","1080p","Match display"};
        static const int values[]={1,720,1080,-1};
        const bool had_supersampling=model.has_supersampling;
        model.internal_resolution_labels=labels;model.internal_resolution_values=values;
        model.num_internal_resolutions=4;model.has_supersampling=true;
        visited_packages.clear();
        g_psx_compact_settings=true;
        ImGui::NewFrame();ImGui::Begin("native-resolution");ImGui::LogToBuffer();draw_display_controls(&model,theme);
        const std::string rows=ImGui::GetCurrentContext()->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
        g_psx_compact_settings=false;
        assert(rows.find("Internal resolution")!=std::string::npos);
        assert(!visited_packages.count("psx.enhancement.internal-resolution"));
        assert(psx_native_resolution_preset(&model));
        assert(psx_native_resolution_index(&model,false)==0 && psx_native_resolution_index(&model,true)==2);
        model.internal_resolution_labels=nullptr;model.internal_resolution_values=nullptr;
        model.num_internal_resolutions=0;model.has_supersampling=had_supersampling;
    }
    // The Hotkeys page: a Controller button beside the key, once Player 1 has a pad.
    {
        static const char* const names[]={"Rewind","Save states","Fast-forward","Fast-forward toggle"};
        static const char* const pad_actions[]={"Fullscreen","QuickSave",nullptr};
        const auto saved=model.s;
        model.assist_binding_count=4;model.assist_binding_labels=names;
        model.hotkey_pad_mask=1u<<LNG_HK_FULLSCREEN|1u<<LNG_HK_QUICK_SAVE;model.pad_hotkey_actions=pad_actions;
        auto hotkeys=[&]{
            ImGui::NewFrame();ImGui::SetNextWindowSize(ImVec2(900,700));ImGui::Begin("hotkeys-rows");
            ImGui::LogToBuffer();draw_hotkeys_controls(&model,theme);
            std::string text=ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();ImGui::End();ImGui::Render();return text;
        };
        model.s.player_src[0]=1;
        std::string rows=hotkeys();
        assert(rows.find("set Player 1's input source to a gamepad")!=std::string::npos);
        assert(rows.find("Choose Controller")==std::string::npos);
        g_pad_count=1;g_pads[0]={};g_pads[0].id=7;std::snprintf(g_pads[0].guid,sizeof g_pads[0].guid,"fixture");
        model.s.player_src[0]=2;std::snprintf(model.s.player_gamepad_guid[0],sizeof model.s.player_gamepad_guid[0],"fixture");
        model.s.assist_pad_bind[3]=RECOMP_LAUNCHER_PAD_BUTTON_COMBO(1<<4|1<<6);
        model.hotkey_pad[LNG_HK_FULLSCREEN]=1u<<4|RECOMP_PAD_HOTKEY_RIGHT_TRIGGER;
        rows=hotkeys();
        if(std::getenv("RUI_LAYOUT_CAPTURE_DIR"))std::fprintf(stderr,"%s\n",rows.c_str());
        assert(rows.find("Choose Controller")!=std::string::npos);
        assert(rows.find("select + start")!=std::string::npos && rows.find("select + r2")!=std::string::npos);
        // Fast-forward toggle is one binding, whichever page edits it.
        assert(launcher_binds_hotkey_assist_index(&model,LNG_HK_TURBO_TOGGLE)==3);
        assert(hotkey_pad_buttons(&model,LNG_HK_TURBO_TOGGLE)==(1u<<4|1u<<6));
        launcher_model_begin_hk_pad_capture(&model,LNG_HK_QUICK_SAVE);
        rows=hotkeys();
        assert(rows.find("[ press... ]")!=std::string::npos && rows.find("Listening")!=std::string::npos);
        launcher_model_cancel_hk_capture(&model);
        // A host without controller shortcuts keeps the keyboard grid.
        model.assist_binding_count=0;model.hotkey_pad_mask=0;
        rows=hotkeys();
        assert(rows.find("Controller")==std::string::npos);
        g_pad_count=0;model.s=saved;
    }
    if (const char* folder=std::getenv("RUI_LAYOUT_CAPTURE_DIR")) render_matrix(model,theme,folder);
    ImGui::DestroyContext();
    puts("PASS: production Settings drawer General default/reentry,Display selection,every provider control on three pages+6 real widgets,preserved values,built-in grouping,plugin boundary;CPU-only");
    return 0;
}
