"""The actual controller-label query must use local membership, without a launch read."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--compiler', required=True)
    args = parser.parse_args()
    source = (Path(__file__).resolve().parents[1]/'src/common/backends/imgui/launcher_imgui.cpp').read_text(encoding='utf-8')
    start = source.index('static int np_guess_local_seat(')
    end = source.index('\n}\n', start) + 3
    fixture = r'''
#include <cassert>
#include <cstring>
struct RecompLauncherCNetplayMember {int slot;bool is_local;char display_name[32];};
struct RecompLauncherCNetplayCallbacks {
    void* ctx;
    int (*member_count)(void*);
    int (*member_get)(void*,int,RecompLauncherCNetplayMember*);
    const char* (*player_name)(void*);
    int (*is_host)(void*);
};
struct Settings {const char* netplay_player_name="Player";};
struct LauncherModel {bool netplay_supported=true;const RecompLauncherCNetplayCallbacks* netplay;Settings s;};
static int local_slot=3;
static int count(void*) {return 4;}
static int member(void*,int i,RecompLauncherCNetplayMember* out) {
    *out={i,i==local_slot,"Player"};return 1;
}
'''
    fixture += source[start:end]
    fixture += r'''
int main() {
    RecompLauncherCNetplayCallbacks cb{nullptr,count,member,nullptr,nullptr};
    LauncherModel model;model.netplay=&cb;
    assert(np_guess_local_seat(&model)==3); // a global backend has a null ctx
    local_slot=1;assert(np_guess_local_seat(&model)==1); // duplicate names are harmless
    model.netplay_supported=false;assert(np_guess_local_seat(&model)==0);
    assert(np_guess_local_seat(nullptr)==0);
}
'''
    with tempfile.TemporaryDirectory(prefix='netplay-seat-') as temporary:
        root = Path(temporary)
        cpp, binary = root/'seat.cpp', root/'seat.exe'
        cpp.write_text(fixture, encoding='utf-8')
        if Path(args.compiler).name.lower() in ('cl', 'cl.exe'):
            command = [args.compiler, '/nologo', '/std:c++17', '/EHsc', str(cpp), '/Fe:'+str(binary)]
        else:
            command = [args.compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(binary)]
        subprocess.run(command, check=True, cwd=root)
        subprocess.run([str(binary)], check=True, cwd=root)
    print('Netplay controller label: null context and duplicate names pass without a launch read')


if __name__ == '__main__':
    main()
