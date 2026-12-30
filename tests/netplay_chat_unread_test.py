"""Exercise the production unread predicate, including room stream resets."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser=argparse.ArgumentParser()
parser.add_argument('--compiler',required=True)
args=parser.parse_args()
source=(Path(__file__).resolve().parents[1]/'src/common/backends/imgui/launcher_imgui.cpp').read_text(encoding='utf-8')
start=source.index('static bool np_lobby_chat_unread(')
end=source.index('\n}\n',start)+3
model=(Path(__file__).resolve().parents[1]/'src/common/launcher_model.c').read_text(encoding='utf-8')
view_start=model.index('void launcher_model_set_view(')
view_end=model.index('\n}\n',view_start)+3
available_start=model.index('bool launcher_model_custom_content_available(')
available_end=model.index('\n}\n',available_start)+3
fixture=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
struct RecompLauncherCNetplayChatMessage {uint32_t seq;int is_local,is_system;char account[32];};
struct RecompLauncherCNetplayCallbacks {
    void* ctx;int (*chat_count)(void*);int (*chat_get)(void*,int,RecompLauncherCNetplayChatMessage*);
    int (*in_lobby)(void*);
};
enum LngView { LNG_VIEW_DASHBOARD, LNG_VIEW_SETTINGS, LNG_VIEW_NETPLAY_MODE,
    LNG_VIEW_NETPLAY_SIGNIN, LNG_VIEW_NETPLAY, LNG_VIEW_LOBBY,
    LNG_VIEW_CUSTOM_CONTENT, LNG_VIEW__COUNT };
struct Library {int tabbed_room=1;};
struct CustomContent {bool entry_count=false,entry_get=false;};
struct LauncherModel {
    uint32_t netplay_chat_seen_seq=0,netplay_chat_latest_seq=0;
    int netplay_room_tab=0;Library* cartridge_library=nullptr;
    CustomContent* custom_content=nullptr;
    RecompLauncherCNetplayCallbacks* netplay=nullptr;
    bool netplay_supported=true,netplay_policy_active=false,netplay_list_fresh=false;
    void (*netplay_mode_changed)(int)=nullptr;LngView view=LNG_VIEW_DASHBOARD;
};
static bool seated=true;
static int in_lobby(void*) {return seated;}
static std::vector<RecompLauncherCNetplayChatMessage> messages;
static int count(void*) {return int(messages.size());}
static int get(void*,int index,RecompLauncherCNetplayChatMessage* out) {*out=messages[index];return 1;}
static bool recomp_moderation_is_ignored(const char* account) {return !std::strcmp(account,"ignored");}
'''+source[start:end]+model[available_start:available_end]+model[view_start:view_end]+r'''
int main() {
    LauncherModel model;
    RecompLauncherCNetplayCallbacks cb{nullptr,count,get,in_lobby};
    Library library;model.cartridge_library=&library;model.netplay=&cb;
    assert(model.netplay_room_tab==0);
    model.netplay_room_tab=1;
    launcher_model_set_view(&model,LNG_VIEW_SETTINGS);
    launcher_model_set_view(&model,LNG_VIEW_LOBBY);
    assert(model.netplay_room_tab==1); // Settings does not select another tab
    seated=false;launcher_model_set_view(&model,LNG_VIEW_NETPLAY);
    assert(model.netplay_room_tab==0); // a new room defaults to Cartridges
    seated=true;
    assert(!np_lobby_chat_unread(&model,&cb));
    messages={{1,1,0,"self"},{2,0,1,"system"},{3,0,0,"ignored"}};
    assert(!np_lobby_chat_unread(&model,&cb));
    messages.push_back({4,0,0,"guest"});
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=4; // the visible chat log acknowledges its newest line
    assert(!np_lobby_chat_unread(&model,&cb));
    messages={{70,0,0,"guest"}}; // a full ring can evict old messages
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=70;
    messages.clear();
    assert(!np_lobby_chat_unread(&model,&cb) && model.netplay_chat_seen_seq==0);
    messages={{1,0,0,"guest"}}; // first line after rematch
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=model.netplay_chat_latest_seq=80;
    messages={{1,0,0,"guest"}}; // room changed between two draws
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=model.netplay_chat_latest_seq=0xfffffffeu;
    messages={{0xffffffffu,0,0,"guest"}};
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=0xffffffffu;
    messages={{0,0,0,"guest"}};
    assert(np_lobby_chat_unread(&model,&cb));
    model.netplay_chat_seen_seq=0;
    assert(!np_lobby_chat_unread(&model,&cb));
}
'''
with tempfile.TemporaryDirectory(prefix='netplay-unread-') as temporary:
    root=Path(temporary)
    cpp,binary=root/'unread.cpp',root/'unread.exe'
    cpp.write_text(fixture,encoding='utf-8')
    if Path(args.compiler).name.lower() in ('cl','cl.exe'):
        command=[args.compiler,'/nologo','/std:c++17','/EHsc',str(cpp),'/Fe:'+str(binary)]
    else:
        command=[args.compiler,'-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(binary)]
    subprocess.run(command,cwd=root,check=True)
    subprocess.run([str(binary)],cwd=root,check=True)
print('Unread chat: incoming, seen, own/system/ignored, ring eviction, reset and wrap pass')
