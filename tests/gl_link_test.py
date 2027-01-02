"""recomp_resolve_gl() links libGL.so.1 where a host has it, and still builds where it does not.

The hosts are small folders with stand-in libraries, so the result does not
depend on what this computer has installed.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

RULE = Path(__file__).resolve().parents[1] / 'cmake/recomp_gl.cmake'
LIBRARIES = {'libGL.so': 'libGL.so.1', 'libOpenGL.so': 'libOpenGL.so.0', 'libGLX.so': 'libGLX.so.0'}
EARLIER = 'find_package(OpenGL REQUIRED)\n'


def host(root, compiler, missing=()):
    (root / 'usr/lib').mkdir(parents=True)
    (root / 'usr/include/GL').mkdir(parents=True)
    for header in ('gl.h', 'glx.h'):
        if header not in missing:
            (root / 'usr/include/GL' / header).write_text('void glClear(unsigned);\n')
    (root / 'gl.c').write_text('void glClear(unsigned mask) { (void)mask; }\n')
    for link, soname in LIBRARIES.items():
        if link not in missing:
            subprocess.run([compiler, '-shared', '-fPIC', f'-Wl,-soname,{soname}', root / 'gl.c',
                            '-o', root / 'usr/lib' / link], check=True)
    return root


def needed(work, name, root, args, before='', defines=()):
    source = work / name
    source.mkdir()
    (source / 'main.c').write_text('void glClear(unsigned);\nint main(int c, char **v) { (void)v; if (c > 5) glClear(0); return 0; }\n')
    (source / 'CMakeLists.txt').write_text(
        'cmake_minimum_required(VERSION 3.16)\nproject(t C)\ncmake_policy(SET CMP0072 NEW)\n' + before +
        f'include("{RULE.as_posix()}")\nrecomp_resolve_gl(GL)\nadd_executable(game main.c)\n'
        'target_link_libraries(game PRIVATE ${GL})\ntarget_link_options(game PRIVATE -Wl,--no-as-needed)\n')
    subprocess.run([args.cmake, '-S', source, '-B', source / 'build', f'-DCMAKE_C_COMPILER={args.compiler}',
                    f'-DCMAKE_FIND_ROOT_PATH={root}', '-DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY',
                    '-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY', *defines], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([args.cmake, '--build', source / 'build'], check=True, stdout=subprocess.DEVNULL)
    report = subprocess.run(['readelf', '-d', source / 'build/game'], check=True, capture_output=True, text=True).stdout
    return sorted(set(re.findall(r'\[(lib(?:GL|OpenGL|GLX)\.so\.\d)\]', report)))


def windows(work, args):
    # The function returns before it looks for anything.
    script = work / 'windows.cmake'
    script.write_text(f'set(WIN32 1)\ninclude("{RULE.as_posix()}")\nrecomp_resolve_gl(GL)\n'
                      'if(NOT GL STREQUAL "opengl32" OR DEFINED OPENGL_gl_LIBRARY)\nmessage(FATAL_ERROR "got ${GL}")\nendif()\n')
    subprocess.run([args.cmake, '-P', script], check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--compiler', default='cc')
    parser.add_argument('--cmake', default='cmake')
    args = parser.parse_args()
    legacy, glvnd = ['libGL.so.1'], ['libGLX.so.0', 'libOpenGL.so.0']
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        windows(work, args)
        desktop = host(work / 'desktop', args.compiler)
        deck = host(work / 'deck', args.compiler, ('libGL.so', 'glx.h'))
        only_link = host(work / 'only-link', args.compiler, ('libGL.so',))
        cases = (('both', desktop, '', (), legacy),
                 ('earlier', desktop, EARLIER, (), legacy),
                 ('chosen', desktop, '', ('-DOpenGL_GL_PREFERENCE=GLVND',), glvnd),
                 ('no-link-no-glx-header', deck, '', (), ['libOpenGL.so.0']),
                 ('no-link-no-glx-header-earlier', deck, EARLIER, (), ['libOpenGL.so.0']),
                 ('no-link', only_link, '', (), glvnd))
        wrong = []
        for name, root, before, defines, expected in cases:
            result = needed(work, name, root, args, before, defines)
            print(f'{name}: {" ".join(result)}')
            if result != expected:
                wrong.append(f'{name}: expected {" ".join(expected)}')
    if wrong:
        raise SystemExit('\n'.join(wrong))


if __name__ == '__main__':
    main()
