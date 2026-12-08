# recomp_state_browser.cmake -- the shared save-state browser on its own.
#
#     include(${RECOMP_UI_ROOT}/cmake/recomp_state_browser.cmake)
#     recomp_target_state_browser(<target>)
#
# Adds src/common/recomp_state_browser.c (pure C: no SDL, ImGui or GL) and the
# src include directory, so <target> can include "recomp_state_browser.h".
# recomp_target_launcher_ui() already does this; an engine that does not use
# the launcher target (a headless or oracle build) calls it directly. Calling
# it more than once for a target adds the source once.
include_guard(GLOBAL)

function(recomp_target_state_browser TGT)
    get_target_property(_done ${TGT} RECOMP_UI_STATE_BROWSER)
    if(_done)
        return()
    endif()
    get_filename_component(_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    target_sources(${TGT} PRIVATE "${_root}/src/common/recomp_state_browser.c")
    target_include_directories(${TGT} PRIVATE "${_root}/src")
    set_target_properties(${TGT} PROPERTIES RECOMP_UI_STATE_BROWSER TRUE)
endfunction()
