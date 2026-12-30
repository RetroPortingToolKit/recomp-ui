// A launcher session owns the camera settings for the selected game.
// No guest input or viewport policy lives here.
namespace camera_zoom {
constexpr int stops[]{50,67,80,100,125,150,200};
constexpr const char* defaults[]{"pad:106,key:46,wheel:up","pad:107,key:45,wheel:down","pad:104,key:39,mouse:2"};
struct State {
    std::string feature;
    std::filesystem::path path;
    std::string bind[3]{defaults[0],defaults[1],defaults[2]};
    int base=0,level=3;
    bool remember=true,invert=false,indicator=true,conflict=false,failed=false;
    int keys[512]{},pads[112]{},mouse[8]{};
    int axes[6]{},held=0,pending=0,source=0;
    bool reset=false,enabled=false;
    uint32_t next=0,changed=0;
    char label[32]{};
};
static State cam;
static bool matches(const char* id) {return !cam.feature.empty() && cam.feature==id;}
static int percent() {return cam.base ? ((cam.level+1)*100+cam.base/2)/cam.base : stops[cam.level];}
static void save() {
    if(cam.path.empty())return;
    std::ofstream out(cam.path);
    out<<cam.remember<<' '<<cam.invert<<' '<<cam.indicator<<' '<<(cam.remember?cam.level:3)<<'\n';
    for(auto& b:cam.bind)out<<b<<'\n';
    out.close();
    cam.failed=!out;
}
static void change(int direction,bool live,int first=0) {
    const int old=cam.level;
    int displayed=std::max(old,first);
    if(direction<0 && displayed==first)return;
    cam.level=direction ? std::clamp(displayed+direction,first,cam.base?7:6) : (cam.base?cam.base-1:3);
    if(live && cam.indicator) {
        std::snprintf(cam.label,sizeof cam.label,"Zoom %d%%",percent());
        cam.changed=SDL_GetTicks();
    }
    if(old!=cam.level&&cam.remember)save();
}
static void resolve(const RecompLauncherCSettings& s) {
    if(cam.feature.empty())return;
    cam.conflict=false;
    std::fill_n(cam.keys,512,0);std::fill_n(cam.pads,112,0);std::fill_n(cam.mouse,8,0);
    auto reserve=[](int key,int pad){
        if(key>0&&key<512)cam.keys[key]=-1;
        if(pad>0&&pad<112)cam.pads[pad]=-1;
        if(pad>=1000)for(int i=0;i<25;++i)if((pad-1000)&(1<<i))cam.pads[i+1]=-1;
    };
    for(int p=0;p<RECOMP_LAUNCHER_MAX_PLAYERS;++p)
        for(int i=0;i<RECOMP_LAUNCHER_MAX_BINDINGS;++i)
            reserve(s.player_key_bind[p][i],p==0?s.player_pad_bind[p][i]:0);
    for(int i=0;i<RECOMP_LAUNCHER_MAX_ASSIST_BINDINGS;++i)
        reserve(s.assist_key_bind[i],s.assist_pad_bind[i]);
    for(int i=0;i<3;++i) {
        std::istringstream tokens(cam.bind[i]);
        std::string t;
        while(std::getline(tokens,t,',')) {
            int* slot=nullptr;
            int n=0;
            if(t=="wheel:up") slot=&cam.mouse[6];
            else if(t=="wheel:down") slot=&cam.mouse[7];
            else if(std::sscanf(t.c_str(),"key:%d",&n)==1&&n>0&&n<512)slot=&cam.keys[n];
            else if(std::sscanf(t.c_str(),"pad:%d",&n)==1&&n>0&&n<112)slot=&cam.pads[n];
            else if(std::sscanf(t.c_str(),"mouse:%d",&n)==1&&n>0&&n<=5)slot=&cam.mouse[n];
            if(!slot)continue;
            if(*slot)cam.conflict=true;
            else *slot=i+1;
        }
    }
}
static void press(int action,int source,bool down) {
    if(!down) {
        if(cam.source==source)cam.held=cam.source=0;
        return;
    }
    if(action<=0||!cam.enabled||cam.held)return;
    cam.source=source;cam.held=action;
    if(action==3)cam.reset=true;
    else cam.pending+=action==1?1:-1;
    cam.next=SDL_GetTicks()+380;
}
// A complete flick can arrive in a single poll. Evaluate the vector just
// before returning to neutral as well as at the end of the frame.
static void sample(int a) {
    const int v=cam.axes[a],other=a<4?std::abs(cam.axes[a^1]):0;
    if(std::max(std::abs(v),other)<9000)press(0,800+a,false);
    else if(std::abs(v)>19000&&std::abs(v)>other+3500)
        press(cam.pads[RECOMP_LAUNCHER_PAD_AXIS(a,v>0)],800+a,true);
}
}
static void camera_pixel_scale(const RecompLauncherCModProvider* mods) {
    using namespace camera_zoom;
    if(!cam.base || !mods || !mods->feature_count || !mods->feature_get || !mods->feature_option_get)return;
    for(int i=0;i<mods->feature_count(mods->ctx);++i) {
        RecompLauncherCModFeature f{};
        if(!mods->feature_get(mods->ctx,i,&f) || !matches(f.id))continue;
        for(int j=0;j<f.option_count;++j) {
            RecompLauncherCModOption opt{};
            if(!mods->feature_option_get(mods->ctx,f.package_id,f.id,j,&opt) || std::strcmp(opt.id,"pixel-zoom"))continue;
            const int base=std::clamp(std::atoi(opt.value),1,8);
            if(cam.level==cam.base-1)cam.level=base-1;
            cam.base=base;
            return;
        }
    }
}
extern "C" void recomp_camera_begin(const RecompLauncherCGameInfo* game) {
    using namespace camera_zoom;
    cam=State{};
    if(!game||!game->camera_zoom_feature)return;
    cam.feature=game->camera_zoom_feature;
    /* No path means config.ini in the working folder, as for every other setting. */
    cam.path=std::filesystem::u8path(game->config_path&&*game->config_path?game->config_path:"config.ini");
    cam.path+=".camera";
    cam.base=std::clamp(game->camera_zoom_pixel_base,0,8);
    cam.level=cam.base?cam.base-1:3;
    camera_pixel_scale(game->mods);
    std::ifstream in(cam.path);
    int level;
    if(in>>cam.remember>>cam.invert>>cam.indicator>>level) {
        if(cam.remember&&level>=0&&level<(cam.base?8:7))cam.level=level;
        std::string tail;std::getline(in,tail);
        for(auto& binding:cam.bind) {
            std::string text;
            if(std::getline(in,text)&&text.size()<100)binding=text;
        }
    }
}
extern "C" void recomp_camera_resolve(const RecompLauncherCSettings* settings) {
    if(settings)camera_zoom::resolve(*settings);
}
extern "C" void recomp_camera_event(const void* event,int device) {
    using namespace camera_zoom;
    if(cam.feature.empty()||!event)return;
    auto& e=*static_cast<const SDL_Event*>(event);
    if(e.type==SDL_EVENT_KEY_DOWN||e.type==SDL_EVENT_KEY_UP) {
        int k=LNG_EVSCAN(e);
        if(k<=0||k>=512||LNG_EVKEYREPEAT(e))return;
        if(e.type==SDL_EVENT_KEY_DOWN) {
#if defined(LNG_SDL3)
            if(LNG_EVMOD(e)&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))return;
            if(k!=SDL_SCANCODE_EQUALS&&(LNG_EVMOD(e)&SDL_KMOD_SHIFT))return;
#else
            if(LNG_EVMOD(e)&(KMOD_CTRL|KMOD_ALT|KMOD_GUI))return;
            if(k!=SDL_SCANCODE_EQUALS&&(LNG_EVMOD(e)&KMOD_SHIFT))return;
#endif
        }
        press(cam.keys[k],k,e.type==SDL_EVENT_KEY_DOWN);
    }else if(e.type==SDL_EVENT_MOUSE_WHEEL && e.wheel.y!=0 && cam.enabled) {
#if defined(LNG_SDL3)
        if(SDL_GetModState()&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_GUI))return;
#else
        if(SDL_GetModState()&(KMOD_CTRL|KMOD_ALT|KMOD_GUI))return;
#endif
        bool up=(e.wheel.y>0)!=(e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED);
        int a=cam.mouse[up?6:7];
        if(a==3)cam.reset=true;
        else if(a>0)cam.pending+=(a==1?1:-1)*std::clamp(int(std::abs(e.wheel.y)),1,8);
    }else if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN||e.type==SDL_EVENT_MOUSE_BUTTON_UP) {
        int n=e.button.button;
        if(n>0&&n<=5)press(cam.mouse[n],600+n,e.type==SDL_EVENT_MOUSE_BUTTON_DOWN);
    }else if((e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN||e.type==SDL_EVENT_GAMEPAD_BUTTON_UP)
             &&int(LNG_EVGBTNWHICH(e))==device) {
        int n=LNG_EVGBTN(e)+1;
        if(n<100)press(cam.pads[n],700+n,e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    }else if(e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION&&int(LNG_EVGAXISWHICH(e))==device) {
        int axis=LNG_EVGAXIS(e);
        if(axis>=0&&axis<6&&cam.enabled) {
            int value=LNG_EVGAXISVAL(e);
            if(std::abs(value)<9000)sample(axis);
            cam.axes[axis]=value;
            if(std::abs(value)<9000&&(axis>=4||std::abs(cam.axes[axis^1])<9000)) {
                sample(axis);
                if(axis<4)sample(axis^1);
            }
        }
    }
}
extern "C" int recomp_camera_update(int active,int base) {
    return recomp_camera_update_bounded(active,base,0);
}
extern "C" int recomp_camera_update_bounded(int active,int base,int min_percent) {
    using namespace camera_zoom;
    if(cam.feature.empty())return base?base:100;
    if(base>0&&base<=8&&base!=cam.base) {
        if(cam.level==cam.base-1)cam.level=base-1;
        cam.base=base;
    }
    int first=0;
    if(!base)while(first<3 && stops[first]<min_percent)++first;
    if(cam.level<first)cam.label[0]=0;
    cam.enabled=active&&SDL_GetKeyboardFocus();
    if(!cam.enabled) {
        cam.held=cam.source=cam.pending=0;cam.reset=false;cam.label[0]=0;
        std::fill_n(cam.axes,6,0);
        return cam.base?cam.level+1:stops[std::max(first,cam.level)];
    }
    // Resolve both components together, after the host drained SDL events.
    for(int a=0;a<6;++a)sample(a);
    uint32_t now=SDL_GetTicks();
    if((cam.held==1||cam.held==2)&&int32_t(now-cam.next)>=0) {
        cam.pending+=cam.held==1?1:-1;cam.next=now+150;
    }
    if(cam.reset)change(0,true);
    else if(cam.pending)change(cam.invert?-cam.pending:cam.pending,true,first);
    cam.pending=0;cam.reset=false;
    return cam.base?cam.level+1:stops[std::max(first,cam.level)];
}
extern "C" const char* recomp_camera_indicator() {
    auto& c=camera_zoom::cam;
    return c.indicator&&c.label[0]&&uint32_t(SDL_GetTicks()-c.changed)<900 ? c.label:nullptr;
}
