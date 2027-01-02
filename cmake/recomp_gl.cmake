# System OpenGL discovery for recomp-ui consumers.
#
# Why this is not just `find_package(OpenGL REQUIRED)` + `OpenGL::GL`:
#
# CMake's FindOpenGL defines the legacy `OpenGL::GL` target only when EITHER a
# legacy libGL was found (`OPENGL_gl_LIBRARY`), OR BOTH GLVND targets exist —
# and `OpenGL::GLX` itself needs `OPENGL_glx_LIBRARY` AND a `GL/glx.h` include
# dir. A GLVND host that ships libOpenGL.so but no legacy libGL.so link and/or
# no glx.h therefore reports OpenGL as *found* while `OpenGL::GL` is never
# created, so a hardcoded link to it dies at generate time with
#
#   Target "psx-runtime" links to: OpenGL::GL but the target was not found.
#
# That is exactly the Steam Deck / SteamOS failure (`Found OpenGL:
# /usr/lib/libOpenGL.so`, no OpenGL::GL). REQUIRED does not catch it, because
# the package genuinely was found.
#
# On Linux, link libGL.so.1 when the build host has its dev link, not GLVND's
# libOpenGL.so.0, which CMake prefers. SDL creates the context and modern entry
# points come from SDL_GL_GetProcAddress, so either one resolves the few core
# GL symbols we link. But a program is also packaged for other computers: every
# desktop has libGL.so.1, some lack libOpenGL.so.0, and a package cannot bring
# that one because it must match the system's own libGLdispatch. libOpenGL stays
# the fallback for a build on a host without the libGL link; such a build is
# for that computer. Only then fail, with a message that says what to install
# rather than "target was not found".
#
# To choose GLVND anyway, pass -DOpenGL_GL_PREFERENCE=GLVND. A plain variable
# does not count: an earlier find_package(OpenGL) leaves CMake's default there.
#
# Keep this file free of project()/enable_language() calls; it is included from
# both recomp_ui.cmake and the standalone CMakeLists.txt.

# Included from recomp_ui.cmake, the standalone CMakeLists.txt and psxrecomp's
# runtime.cmake — all three can appear in one tree, so guard the definition.
include_guard(GLOBAL)

function(recomp_resolve_gl out_var)
    if(WIN32)
        set(${out_var} opengl32 PARENT_SCOPE)
        return()
    endif()

    if(NOT APPLE AND NOT DEFINED CACHE{OpenGL_GL_PREFERENCE})
        # An earlier GLVND search leaves this empty, which would stop the search.
        unset(OPENGL_gl_LIBRARY)
        find_library(OPENGL_gl_LIBRARY NAMES GL MesaGL PATH_SUFFIXES libglvnd)
        # Newer CMake finds nothing at all with LEGACY and no libGL link.
        if(OPENGL_gl_LIBRARY)
            set(OpenGL_GL_PREFERENCE LEGACY)
        else()
            set(OpenGL_GL_PREFERENCE GLVND)
        endif()
    endif()
    find_package(OpenGL REQUIRED)

    # Targets that an earlier search made stay as they were, on libOpenGL.
    set(_rui_gl_earlier "")
    if(TARGET OpenGL::GL AND NOT APPLE AND OpenGL_GL_PREFERENCE STREQUAL "LEGACY" AND OPENGL_gl_LIBRARY)
        get_target_property(_rui_gl_earlier OpenGL::GL INTERFACE_LINK_LIBRARIES)
    endif()
    if(_rui_gl_earlier MATCHES "OpenGL::OpenGL")
        set(${out_var} "${OPENGL_gl_LIBRARY}" PARENT_SCOPE)
    elseif(TARGET OpenGL::GL)
        set(${out_var} OpenGL::GL PARENT_SCOPE)
    elseif(TARGET OpenGL::OpenGL)
        message(STATUS
            "recomp-ui: OpenGL::GL unavailable (GLVND host without legacy libGL/glx.h)"
            " — linking OpenGL::OpenGL")
        set(${out_var} OpenGL::OpenGL PARENT_SCOPE)
    elseif(OPENGL_gl_LIBRARY)
        message(STATUS "recomp-ui: no OpenGL:: imported target — linking ${OPENGL_gl_LIBRARY}")
        set(${out_var} "${OPENGL_gl_LIBRARY}" PARENT_SCOPE)
    elseif(OPENGL_opengl_LIBRARY)
        message(STATUS "recomp-ui: no OpenGL:: imported target — linking ${OPENGL_opengl_LIBRARY}")
        set(${out_var} "${OPENGL_opengl_LIBRARY}" PARENT_SCOPE)
    else()
        message(FATAL_ERROR
            "recomp-ui: OpenGL was found but no usable GL library resolved.\n"
            "  OPENGL_gl_LIBRARY     = ${OPENGL_gl_LIBRARY}\n"
            "  OPENGL_opengl_LIBRARY = ${OPENGL_opengl_LIBRARY}\n"
            "  OPENGL_glx_LIBRARY    = ${OPENGL_glx_LIBRARY}\n"
            "  OPENGL_INCLUDE_DIR    = ${OPENGL_INCLUDE_DIR}\n"
            "Install the GL development files (Debian/Ubuntu: libgl-dev or "
            "libglvnd-dev; Arch/SteamOS: libglvnd), or point CMAKE_PREFIX_PATH "
            "at a sysroot that has them.")
    endif()
endfunction()
