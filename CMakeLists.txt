# recomp-ui â€” console-agnostic Dear ImGui pre-boot launcher, shared across
# recomp ecosystems (SNES, NES, N64, PSX, ...).
#
# This top-level CMakeLists.txt builds ONLY a standalone self-test exe
# (recomp-ui-launcher, from src/proto_main.c) so the repo can verify itself
# in isolation. Real consumers do NOT build this project directly â€” they
# `include(recomp_ui.cmake)` from their own CMake project and call
# `recomp_target_launcher_ui(<their_target>)` (see recomp_ui.cmake and
# README.md).
#
# Build (mingw + ninja):
#   cmake -G Ninja -S . -B build -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
#   cmake --build build

cmake_minimum_required(VERSION 3.24)
project(recomp_ui C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SNESRECOMP_SDL_BACKEND "SDL3" CACHE STRING
    "Standalone launcher SDL backend (SDL3 or SDL2)")
set_property(CACHE SNESRECOMP_SDL_BACKEND PROPERTY STRINGS SDL3 SDL2)
string(TOUPPER "${SNESRECOMP_SDL_BACKEND}" SNESRECOMP_SDL_BACKEND)
if(NINTENDO_SWITCH)
    if(NOT TARGET recomp::platform)
        if(NOT EXISTS "${RECOMP_PLATFORM_ROOT}/CMakeLists.txt")
            message(FATAL_ERROR "Set RECOMP_PLATFORM_ROOT to the shared platform core checkout")
        endif()
        add_subdirectory("${RECOMP_PLATFORM_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/recomp-platform-core")
    endif()
    set(SNESRECOMP_SDL_BACKEND SDL2)
    set(RUI_SDL_TARGET recomp::platform)
    set(RUI_SDL_DEFS SDL_MAIN_HANDLED=1)
elseif(SNESRECOMP_SDL_BACKEND STREQUAL "SDL3")
    find_package(SDL3 CONFIG REQUIRED)
    set(RUI_SDL_TARGET SDL3::SDL3)
    # Any target that compiles a header off the launcher_platform.h chain needs
    # these, or that header falls through to <SDL.h> -- the SDL2 include layout --
    # and SDL_main's WinMain shim can rewrite standalone test entry points.
    # recomp_target_launcher_ui() sets the launcher up; standalone targets that
    # only link RUI_SDL_TARGET must be given the same contract explicitly.
    set(RUI_SDL_DEFS LNG_SDL3=1 SDL_MAIN_HANDLED=1)
    if(TARGET SDL3::SDL3-shared)
        set(RUI_SDL_RUNTIME_TARGET SDL3::SDL3-shared)
    endif()
elseif(SNESRECOMP_SDL_BACKEND STREQUAL "SDL2")
    find_package(SDL2 REQUIRED)
    set(RUI_SDL_TARGET SDL2::SDL2)
    set(RUI_SDL_DEFS SDL_MAIN_HANDLED=1)
    get_target_property(RUI_SDL2_TARGET_TYPE SDL2::SDL2 TYPE)
    if(RUI_SDL2_TARGET_TYPE STREQUAL "SHARED_LIBRARY")
        set(RUI_SDL_RUNTIME_TARGET SDL2::SDL2)
    endif()
else()
    message(FATAL_ERROR "SNESRECOMP_SDL_BACKEND must be SDL3 or SDL2")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/recomp_gl.cmake)
if(NINTENDO_SWITCH)
    set(RUI_GL_LIBS glad)
elseif(WIN32)
    set(RUI_GL_LIBS opengl32)
else()
    recomp_resolve_gl(RUI_GL_TARGET)
    set(RUI_GL_LIBS ${RUI_GL_TARGET} ${CMAKE_DL_LIBS})
endif()

add_executable(recomp-ui-launcher src/proto_main.c)
target_link_libraries(recomp-ui-launcher PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
    add_custom_command(TARGET recomp-ui-launcher POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
            $<TARGET_FILE_DIR:recomp-ui-launcher>)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/recomp_ui.cmake)
recomp_target_launcher_ui(recomp-ui-launcher CONSOLE all)
if(NINTENDO_SWITCH)
    recomp_switch_nro(recomp-ui-launcher "Recomp UI" "RetroPortingToolKit" "1.0.0")
    return()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(recomp-ui-file-types-test tests/launcher_file_types_test.c)
    target_include_directories(recomp-ui-file-types-test PRIVATE src/common)
    add_test(NAME recomp-ui-file-types COMMAND recomp-ui-file-types-test)
    if(WIN32)
        add_executable(recomp-ui-file-filter-test tests/launcher_file_filter_test.c src/common/launcher_files.c)
        target_include_directories(recomp-ui-file-filter-test PRIVATE src/common src)
        add_test(NAME recomp-ui-file-filter COMMAND recomp-ui-file-filter-test)
    endif()
    foreach(_filter_test recomp-ui-file-types-test recomp-ui-file-filter-test)
        if(TARGET ${_filter_test})
            if(MSVC)
                target_compile_options(${_filter_test} PRIVATE /UNDEBUG)
            else()
                target_compile_options(${_filter_test} PRIVATE -UNDEBUG)
            endif()
        endif()
    endforeach()
endif()
add_executable(recomp-ui-input-report tools/input_report.c src/common/launcher_input_report.c)
target_include_directories(recomp-ui-input-report PRIVATE src src/common)
target_compile_definitions(recomp-ui-input-report PRIVATE ${RUI_SDL_DEFS})
target_link_libraries(recomp-ui-input-report PRIVATE ${RUI_SDL_TARGET})
if(BUILD_TESTING)
    add_executable(recomp-ui-input-report-test tests/launcher_input_report_test.c src/common/launcher_input_report.c)
    target_include_directories(recomp-ui-input-report-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-input-report-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-input-report-test PRIVATE ${RUI_SDL_TARGET})
    if(MSVC)
        target_compile_options(recomp-ui-input-report-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-input-report-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-input-report COMMAND recomp-ui-input-report-test
        "${CMAKE_CURRENT_BINARY_DIR}/input-report-test.jsonl")
    # Home's file rows through the real drawer. The test includes the drawer and
    # answers for the system's file dialogs, so neither is linked in.
    add_executable(recomp-ui-snes-home-files tests/snes_home_files_draw_test.cpp)
    target_link_libraries(recomp-ui-snes-home-files PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    recomp_target_launcher_ui(recomp-ui-snes-home-files CONSOLE snes)
    get_target_property(_home_sources recomp-ui-snes-home-files SOURCES)
    list(FILTER _home_sources EXCLUDE REGEX "common/(backends/imgui/launcher_imgui.cpp|launcher_files.c)$")
    set_property(TARGET recomp-ui-snes-home-files PROPERTY SOURCES "${_home_sources}")
    if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
        add_custom_command(TARGET recomp-ui-snes-home-files POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
                $<TARGET_FILE_DIR:recomp-ui-snes-home-files>)
    endif()
    add_test(NAME recomp-ui-snes-home-files COMMAND recomp-ui-snes-home-files)
    # The Wii U pages, in the same way.
    add_executable(recomp-ui-wiiu-page-draw tests/wiiu_page_draw_test.cpp)
    target_link_libraries(recomp-ui-wiiu-page-draw PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    recomp_target_launcher_ui(recomp-ui-wiiu-page-draw CONSOLE wiiu)
    get_target_property(_wiiu_sources recomp-ui-wiiu-page-draw SOURCES)
    list(FILTER _wiiu_sources EXCLUDE REGEX "common/(backends/imgui/launcher_imgui.cpp|launcher_files.c)$")
    set_property(TARGET recomp-ui-wiiu-page-draw PROPERTY SOURCES "${_wiiu_sources}")
    if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
        add_custom_command(TARGET recomp-ui-wiiu-page-draw POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
                $<TARGET_FILE_DIR:recomp-ui-wiiu-page-draw>)
    endif()
    add_test(NAME recomp-ui-wiiu-page-draw COMMAND recomp-ui-wiiu-page-draw)
    # The PSP Settings page, in the same way.
    add_executable(recomp-ui-psp-settings-draw tests/psp_settings_draw_test.cpp)
    target_link_libraries(recomp-ui-psp-settings-draw PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    recomp_target_launcher_ui(recomp-ui-psp-settings-draw CONSOLE all)
    get_target_property(_psp_sources recomp-ui-psp-settings-draw SOURCES)
    list(FILTER _psp_sources EXCLUDE REGEX "common/(backends/imgui/launcher_imgui.cpp|launcher_files.c)$")
    set_property(TARGET recomp-ui-psp-settings-draw PROPERTY SOURCES "${_psp_sources}")
    if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
        add_custom_command(TARGET recomp-ui-psp-settings-draw POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
                $<TARGET_FILE_DIR:recomp-ui-psp-settings-draw>)
    endif()
    add_test(NAME recomp-ui-psp-settings-draw COMMAND recomp-ui-psp-settings-draw)
    add_executable(recomp-ui-unmapped-pad-test tests/launcher_unmapped_pad_test.c
        src/common/launcher_input.c src/common/sha256.c)
    target_include_directories(recomp-ui-unmapped-pad-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-unmapped-pad-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-unmapped-pad-test PRIVATE ${RUI_SDL_TARGET})
    if(MSVC)
        target_compile_options(recomp-ui-unmapped-pad-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-unmapped-pad-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-unmapped-pad COMMAND recomp-ui-unmapped-pad-test)
    # Its own folder: the test writes gamecontrollerdb.txt beside itself.
    add_executable(recomp-ui-controller-db-test tests/launcher_controller_db_test.c src/common/launcher_controller_db.c)
    set_target_properties(recomp-ui-controller-db-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/controller-db-test")
    target_include_directories(recomp-ui-controller-db-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-controller-db-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-controller-db-test PRIVATE ${RUI_SDL_TARGET})
    if(MSVC)
        target_compile_options(recomp-ui-controller-db-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-controller-db-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-controller-db COMMAND recomp-ui-controller-db-test)
    if(WIN32)
        set_tests_properties(recomp-ui-controller-db PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:${RUI_SDL_TARGET}>")
    endif()
    if(EXISTS "${RECOMP_UI_PSXRECOMP_ROOT}/recompiler/src/player_settings.h")
        add_executable(recomp-ui-psx-settings-draw tests/psx_settings_draw_test.cpp)
        target_link_libraries(recomp-ui-psx-settings-draw PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
        # The drawer reads the fixture provider, which a build without mods drops.
        set(_rui_saved_mods ${RECOMP_UI_ENABLE_MODS})
        set(RECOMP_UI_ENABLE_MODS ON)
        recomp_target_launcher_ui(recomp-ui-psx-settings-draw CONSOLE psx)
        set(RECOMP_UI_ENABLE_MODS ${_rui_saved_mods})
        get_target_property(_settings_sources recomp-ui-psx-settings-draw SOURCES)
        list(FILTER _settings_sources EXCLUDE REGEX "common/backends/imgui/launcher_imgui.cpp$")
        set_property(TARGET recomp-ui-psx-settings-draw PROPERTY SOURCES "${_settings_sources}")
        if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
            add_custom_command(TARGET recomp-ui-psx-settings-draw POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
                    $<TARGET_FILE_DIR:recomp-ui-psx-settings-draw>)
        endif()
        target_include_directories(recomp-ui-psx-settings-draw PRIVATE "${RECOMP_UI_PSXRECOMP_ROOT}/recompiler/src")
        target_compile_options(recomp-ui-psx-settings-draw PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-UNDEBUG>)
        add_test(NAME recomp-ui-psx-settings-draw COMMAND recomp-ui-psx-settings-draw)
    endif()
    # Assertion-based checks must execute in Release builds too.
    if(MSVC)
        add_compile_options(/UNDEBUG)
    else()
        add_compile_options(-UNDEBUG)
    endif()
    add_executable(recomp-ui-skip-window-test tests/launcher_skip_window_test.c)
    target_link_libraries(recomp-ui-skip-window-test PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    recomp_target_launcher_ui(recomp-ui-skip-window-test CONSOLE snes)
    add_test(NAME recomp-ui-skip-window COMMAND recomp-ui-skip-window-test)
    if(WIN32)
        set_tests_properties(recomp-ui-skip-window PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:${RUI_SDL_TARGET}>")
    endif()
    if(SNESRECOMP_SDL_BACKEND STREQUAL "SDL2")
        add_executable(recomp-ui-launcher-android-metrics-test
            tests/launcher_android_metrics_test.c)
        target_include_directories(recomp-ui-launcher-android-metrics-test PRIVATE src/common)
        target_compile_definitions(recomp-ui-launcher-android-metrics-test PRIVATE ${RUI_SDL_DEFS})
        target_link_libraries(recomp-ui-launcher-android-metrics-test PRIVATE ${RUI_SDL_TARGET})
        add_test(NAME recomp-ui-launcher-android-metrics
            COMMAND recomp-ui-launcher-android-metrics-test)
    endif()
    add_executable(recomp-ui-launcher-audio-buffer-test tests/launcher_audio_buffer_test.c)
    target_include_directories(recomp-ui-launcher-audio-buffer-test PRIVATE src/common)
    add_test(NAME recomp-ui-launcher-audio-buffer COMMAND recomp-ui-launcher-audio-buffer-test)
    find_package(Threads REQUIRED)
    add_executable(recomp-ui-launcher-mod-commit-job-test
        tests/launcher_mod_commit_job_test.cpp)
    target_include_directories(recomp-ui-launcher-mod-commit-job-test PRIVATE src/common)
    target_link_libraries(recomp-ui-launcher-mod-commit-job-test PRIVATE Threads::Threads)
    add_test(NAME recomp-ui-launcher-mod-commit-job
        COMMAND $<TARGET_FILE:recomp-ui-launcher-mod-commit-job-test>)

    add_executable(recomp-ui-launcher-mod-preparation-test
        tests/launcher_mod_preparation_test.cpp)
    target_include_directories(recomp-ui-launcher-mod-preparation-test PRIVATE src/common)
    target_link_libraries(recomp-ui-launcher-mod-preparation-test PRIVATE Threads::Threads)
    add_test(NAME recomp-ui-launcher-mod-preparation
        COMMAND $<TARGET_FILE:recomp-ui-launcher-mod-preparation-test>)

    add_executable(recomp-ui-launcher-debug-pending-test
        tests/launcher_debug_pending_test.c src/common/launcher_debug.c)
    target_include_directories(recomp-ui-launcher-debug-pending-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-launcher-debug-pending-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-launcher-debug-pending-test PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    foreach(_rui_pending_case wait model launch netplay netplay-refused netplay-unavailable netplay-launched netplay-sync-launch)
        add_test(NAME recomp-ui-launcher-debug-pending-${_rui_pending_case}
            COMMAND $<TARGET_FILE:recomp-ui-launcher-debug-pending-test> ${_rui_pending_case})
    endforeach()

    find_package(Python3 COMPONENTS Interpreter QUIET)
    add_executable(recomp-ui-launcher-tab-strip-test
        tests/launcher_player_tabs_strip_test.cpp
        src/third_party/imgui/imgui.cpp src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-ui-launcher-tab-strip-test PRIVATE
        src/common/backends/imgui src/third_party/imgui)
    target_compile_features(recomp-ui-launcher-tab-strip-test PRIVATE cxx_std_17)
    add_test(NAME recomp-ui-launcher-tab-strip
        COMMAND $<TARGET_FILE:recomp-ui-launcher-tab-strip-test>)
    if(Python3_Interpreter_FOUND)
        add_test(NAME recomp-ui-netplay-start
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/netplay_start_test.py
                --compiler ${CMAKE_CXX_COMPILER})
        add_test(NAME recomp-ui-netplay-local-seat
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/netplay_local_seat_test.py
                --compiler ${CMAKE_CXX_COMPILER})
        add_test(NAME recomp-ui-netplay-chat-unread
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/netplay_chat_unread_test.py
                --compiler ${CMAKE_CXX_COMPILER})
    endif()

    # Real desktop/backend evidence is opt-in, not a headless CI requirement.
    add_executable(recomp-ui-worker-commit-probe EXCLUDE_FROM_ALL
        tests/launcher_worker_commit_probe.cpp)
    target_link_libraries(recomp-ui-worker-commit-probe PRIVATE ${RUI_SDL_TARGET} ${RUI_GL_LIBS})
    set(_rui_saved_mods ${RECOMP_UI_ENABLE_MODS})
    set(RECOMP_UI_ENABLE_MODS ON)
    recomp_target_launcher_ui(recomp-ui-worker-commit-probe CONSOLE all)
    set(RECOMP_UI_ENABLE_MODS ${_rui_saved_mods})
    if(WIN32 AND RUI_SDL_RUNTIME_TARGET)
        add_custom_command(TARGET recomp-ui-worker-commit-probe POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${RUI_SDL_RUNTIME_TARGET}>
                $<TARGET_FILE_DIR:recomp-ui-worker-commit-probe>)
    endif()

    add_executable(recomp-ui-directory-url-test tests/launcher_directory_url_test.cpp)
    target_include_directories(recomp-ui-directory-url-test PRIVATE src/common)
    add_test(NAME recomp-ui-directory-url COMMAND $<TARGET_FILE:recomp-ui-directory-url-test>)
    add_executable(recomp-ui-mod-import-test
        tests/launcher_mod_import_test.c
        src/common/crc32.c src/common/sha1.c src/common/sha256.c
        src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-mod-import-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-mod-import-test PRIVATE Threads::Threads)
    add_test(NAME recomp-ui-mod-import COMMAND $<TARGET_FILE:recomp-ui-mod-import-test>)
    add_executable(recomp-ui-ips-patch-test
        tests/ips_patch_test.c
        src/common/ips_patch.c
        src/common/crc32.c)
    target_include_directories(recomp-ui-ips-patch-test PRIVATE src/common)
    add_test(NAME recomp-ui-ips-patch COMMAND $<TARGET_FILE:recomp-ui-ips-patch-test>)
    add_executable(recomp-ui-theme-overrides-test
        tests/launcher_theme_overrides_test.c
        src/common/launcher_theme_overrides.c)
    target_include_directories(recomp-ui-theme-overrides-test PRIVATE src src/common)
    target_link_libraries(recomp-ui-theme-overrides-test PRIVATE m)
    add_test(NAME recomp-ui-theme-overrides COMMAND $<TARGET_FILE:recomp-ui-theme-overrides-test>)

    # The photosensitivity flash guard. Pure arithmetic on two ARGB frames --
    # no SDL, no window, no ROM -- so it runs anywhere the rest of these do.
    add_executable(recomp-ui-flash-guard-test
        tests/flash_guard_test.c
        src/common/recomp_flash_guard.c)
    target_include_directories(recomp-ui-flash-guard-test PRIVATE src)
    add_test(NAME recomp-ui-flash-guard
             COMMAND $<TARGET_FILE:recomp-ui-flash-guard-test>)

    # What the Linux native file picker hands to the zenity/kdialog it spawns,
    # and how it reads that backend's exit code. Uses stub backends on a
    # private PATH -- no display, no GTK, no real zenity -- so it runs
    # wherever the others do. Guards the AppImage bug where the bundle's
    # LD_LIBRARY_PATH leaked into the host zenity and its failure exit was
    # read back as "the user cancelled".
    add_executable(recomp-ui-launcher-files-spawn-test
        tests/launcher_files_spawn_test.c
        src/common/launcher_files.c
        src/third_party/tinyfiledialogs.c)
    target_include_directories(recomp-ui-launcher-files-spawn-test PRIVATE
        src src/common)
    add_test(
        NAME recomp-ui-launcher-files-spawn
        COMMAND $<TARGET_FILE:recomp-ui-launcher-files-spawn-test>
                "${CMAKE_CURRENT_BINARY_DIR}")

    # Compile the Android picker contract on the host too. The tri-state
    # unavailable result must reach the in-app browser, never desktop helpers.
    add_executable(recomp-ui-launcher-files-android-test
        tests/launcher_files_android_test.c
        src/common/launcher_files.c
        src/third_party/tinyfiledialogs.c)
    target_compile_definitions(recomp-ui-launcher-files-android-test PRIVATE __ANDROID__)
    target_include_directories(recomp-ui-launcher-files-android-test PRIVATE src src/common)
    add_test(NAME recomp-ui-launcher-files-android COMMAND recomp-ui-launcher-files-android-test)

    # The blocking launcher_pick_* wrappers must not come back into a UI
    # backend: they hide "no usable native picker" as "user cancelled", which
    # is how 14 Browse buttons shipped dead on Linux. ui_pick() is the only
    # sanctioned entry point; this keeps a regression loud instead of silent.
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(
            NAME recomp-ui-no-raw-pickers
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_no_raw_pickers.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        # OpenBIOS is offered only in a build that holds it: every "Use
        # OpenBIOS" button behind the model's answer, and the accepted words
        # for a build that needs the player's own BIOS.
        add_test(
            NAME recomp-ui-bios-step-words
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_bios_step_words.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
        # The disc panel's "Disc image" row: only for a file setup refused,
        # with the accepted words and a red cross.
        add_test(
            NAME recomp-ui-disc-image-row
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_disc_image_row.py"
                "${CMAKE_CURRENT_SOURCE_DIR}")
    else()
        message(WARNING
            "Python3 not found: recomp-ui-no-raw-pickers picker-API guard is "
            "NOT registered. A UI backend could reintroduce a silent dead "
            "Browse button without failing the suite.")
    endif()

    add_executable(recomp-ui-rom-patch-tool
        tools/rom_patch_tool.c
        src/common/ips_patch.c
        src/common/crc32.c
        src/common/sha1.c)
    target_include_directories(recomp-ui-rom-patch-tool PRIVATE src/common)

    add_test(
        NAME recomp-ui-asset-manifests
        COMMAND ${CMAKE_COMMAND}
            "-DRECOMP_UI_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/asset_manifest_test.cmake)

    add_executable(recomp-ui-psx-asset-stage-probe
        tests/asset_stage_probe.c)
    set_target_properties(
        recomp-ui-psx-asset-stage-probe
        PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY
            "${CMAKE_CURRENT_BINARY_DIR}/asset-stage-psx")
    add_custom_command(TARGET recomp-ui-psx-asset-stage-probe PRE_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:recomp-ui-psx-asset-stage-probe>/assets/img"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RUI_ASSETS}/consoles/n64/img/cart_red.tga"
                "$<TARGET_FILE_DIR:recomp-ui-psx-asset-stage-probe>/assets/img/"
        VERBATIM)
    _recomp_ui_stage_assets(recomp-ui-psx-asset-stage-probe psx)
    add_test(
        NAME recomp-ui-psx-asset-staging
        COMMAND ${CMAKE_COMMAND}
            "-DASSET_DIR=$<TARGET_FILE_DIR:recomp-ui-psx-asset-stage-probe>/assets"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/asset_staging_test.cmake)

    # Compile the exact SDL_Renderer2 adapter through its public integration
    # helper. Calling the helper twice also guards its no-duplicate contract.
    find_package(SDL2 QUIET)
    if(TARGET SDL2::SDL2)
        add_library(recomp-runtime-ui-sdlrenderer2-check OBJECT)
        recomp_target_runtime_ui_sdlrenderer2(
            recomp-runtime-ui-sdlrenderer2-check)
        recomp_target_runtime_ui_sdlrenderer2(
            recomp-runtime-ui-sdlrenderer2-check)
        target_link_libraries(recomp-runtime-ui-sdlrenderer2-check PRIVATE
            SDL2::SDL2)
    endif()

    add_executable(recomp-runtime-ui-test
        tests/runtime_ui_test.c
        src/common/recomp_runtime_ui.c
        src/common/launcher_theme_overrides.c
        src/common/recomp_runtime_settings.c)
    target_include_directories(recomp-runtime-ui-test PRIVATE src)
    add_test(NAME recomp-runtime-ui COMMAND $<TARGET_FILE:recomp-runtime-ui-test>)

    add_executable(recomp-runtime-ui-window-scale-test
        tests/runtime_ui_window_scale_test.c
        src/common/recomp_runtime_ui.c
        src/common/recomp_runtime_settings.c
        src/common/launcher_theme_overrides.c)
    target_include_directories(recomp-runtime-ui-window-scale-test PRIVATE src)
    if(MSVC)
        target_compile_options(recomp-runtime-ui-window-scale-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-runtime-ui-window-scale-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-runtime-ui-window-scale
             COMMAND $<TARGET_FILE:recomp-runtime-ui-window-scale-test>)

    add_executable(recomp-runtime-ui-view-test
        tests/runtime_ui_view_test.c
        src/common/recomp_runtime_ui.c
        src/common/launcher_theme_overrides.c)
    target_include_directories(recomp-runtime-ui-view-test PRIVATE src)
    add_test(NAME recomp-runtime-ui-view
             COMMAND $<TARGET_FILE:recomp-runtime-ui-view-test>)

    # The shared save-state browser, through its own CMake helper.
    add_executable(recomp-state-browser-test tests/state_browser_test.c)
    recomp_target_state_browser(recomp-state-browser-test)
    recomp_target_state_browser(recomp-state-browser-test) # adds the source once
    if(MSVC)
        target_compile_options(recomp-state-browser-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-state-browser-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-state-browser
             COMMAND $<TARGET_FILE:recomp-state-browser-test>)

    # psxrecomp in-game menu provider (src/consoles/psx/psx_menu_provider.cpp)
    # against a fake host. Needs the psxrecomp runtime include dir for
    # psx_menu_host.h (the contract is psxrecomp's): -DRECOMP_UI_PSXRECOMP_ROOT=
    # <psxrecomp checkout>, or a psxrecomp checkout next to this repo.
    set(RECOMP_UI_PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../psxrecomp"
        CACHE PATH "psxrecomp checkout for the PSX menu provider test")
    if(EXISTS "${RECOMP_UI_PSXRECOMP_ROOT}/runtime/include/psx_menu_host.h")
        add_executable(recomp-ui-psx-menu-provider-test
            tests/psx_menu_provider_test.cpp
            src/consoles/psx/psx_menu_provider.cpp
            src/common/recomp_runtime_ui.c
            src/common/launcher_theme_overrides.c
            src/common/recomp_runtime_settings.c
            "${RECOMP_UI_PSXRECOMP_ROOT}/runtime/src/host_overlay.c")
        target_include_directories(recomp-ui-psx-menu-provider-test PRIVATE
            src "${RECOMP_UI_PSXRECOMP_ROOT}/runtime/include")
        set_target_properties(recomp-ui-psx-menu-provider-test PROPERTIES CXX_STANDARD 17)
        if(WIN32)
            target_link_libraries(recomp-ui-psx-menu-provider-test PRIVATE shell32)
        endif()
        add_test(NAME recomp-ui-psx-menu-provider
                 COMMAND $<TARGET_FILE:recomp-ui-psx-menu-provider-test>)
    else()
        message(STATUS "recomp-ui: psx menu provider test skipped "
                       "(no psxrecomp at RECOMP_UI_PSXRECOMP_ROOT)")
    endif()

    # N64 controller page: the 3-column reading order the page is drawn from,
    # and the per-GUID gamepad store behind its bind chips.
    add_executable(recomp-ui-n64-pad-binds-test
        tests/n64_pad_binds_test.c
        src/consoles/n64/n64_pad_binds.c
        src/common/pad_binds.c)
    target_include_directories(recomp-ui-n64-pad-binds-test PRIVATE
        src src/common src/consoles/n64)
    target_link_libraries(recomp-ui-n64-pad-binds-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-n64-pad-binds-test PRIVATE ${RUI_SDL_DEFS})
    add_test(
        NAME recomp-ui-n64-pad-binds
        COMMAND $<TARGET_FILE:recomp-ui-n64-pad-binds-test>
                "${CMAKE_CURRENT_BINARY_DIR}")

    add_executable(recomp-ui-psx-binds-test
        tests/psx_binds_test.c
        src/consoles/psx/psx_binds.c)
    target_include_directories(recomp-ui-psx-binds-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-psx-binds-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-psx-binds-test PRIVATE ${RUI_SDL_DEFS})
    add_test(
        NAME recomp-ui-psx-binds
        COMMAND $<TARGET_FILE:recomp-ui-psx-binds-test>
                "${CMAKE_CURRENT_BINARY_DIR}/psx-binds-test.ini")

    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(recomp-ui-hotkey-store-test tests/launcher_hotkey_store_test.c
            src/common/keybinds.c)
        target_include_directories(recomp-ui-hotkey-store-test PRIVATE src src/common)
        target_compile_definitions(recomp-ui-hotkey-store-test PRIVATE ${RUI_SDL_DEFS})
        target_compile_options(recomp-ui-hotkey-store-test PRIVATE
            -UNDEBUG -ffunction-sections -fdata-sections)
        if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
            target_compile_options(recomp-ui-hotkey-store-test PRIVATE -flto)
            target_link_options(recomp-ui-hotkey-store-test PRIVATE -flto)
        endif()
        target_link_libraries(recomp-ui-hotkey-store-test PRIVATE ${RUI_SDL_TARGET})
        target_link_options(recomp-ui-hotkey-store-test PRIVATE
            $<IF:$<PLATFORM_ID:Darwin>,-Wl$<COMMA>-dead_strip,-Wl$<COMMA>--gc-sections>)
        add_test(NAME recomp-ui-hotkey-store COMMAND recomp-ui-hotkey-store-test
            "${CMAKE_CURRENT_BINARY_DIR}/hotkey-store-test.ini")
    endif()

    # Named keyboard profiles (common/kb_profiles.c through the PSX adapter):
    # save as, load, rename, delete, the list, the built-in Default that none
    # of them may change, host-supplied defaults, atomic writes and the cache of
    # the profile in use. Its folder is a scratch folder of the build tree,
    # never the user's.
    add_executable(recomp-ui-psx-kb-profiles-test
        tests/psx_kb_profiles_test.c
        src/common/kb_profiles.c
        src/consoles/psx/psx_kb_profiles.c
        src/consoles/psx/psx_binds.c)
    target_include_directories(recomp-ui-psx-kb-profiles-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-psx-kb-profiles-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-psx-kb-profiles-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/psx-kb-profiles-test")
    add_test(
        NAME recomp-ui-psx-kb-profiles
        COMMAND $<TARGET_FILE:recomp-ui-psx-kb-profiles-test>
                "${CMAKE_CURRENT_BINARY_DIR}/psx-kb-profiles-test")

    # The ignore/block list (common/recomp_moderation.c): beside the program, or
    # in RecompLauncher's data folder when that is named.
    add_executable(recomp-ui-launcher-moderation-test
        tests/launcher_moderation_test.c
        src/common/recomp_moderation.c
        src/common/kb_profiles.c)
    target_include_directories(recomp-ui-launcher-moderation-test PRIVATE src src/common)
    target_link_libraries(recomp-ui-launcher-moderation-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-moderation-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/moderation-test/program"
                        "${CMAKE_CURRENT_BINARY_DIR}/moderation-test/data")
    add_test(
        NAME recomp-ui-launcher-moderation
        COMMAND $<TARGET_FILE:recomp-ui-launcher-moderation-test>
                "${CMAKE_CURRENT_BINARY_DIR}/moderation-test")

    # Multi-disc roster: sibling autofill + per-slot binding. Includes
    # launcher_model.c (not links it) to reach the static path rewriter, so the
    # model's own deps are compiled in alongside.
    add_executable(recomp-ui-launcher-discs-test
        tests/launcher_discs_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-discs-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-discs-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-discs
        COMMAND $<TARGET_FILE:recomp-ui-launcher-discs-test>
                "${CMAKE_CURRENT_BINARY_DIR}")

    add_executable(recomp-ui-launcher-mod-gate-test
        tests/launcher_mod_gate_test.c src/common/crc32.c src/common/sha1.c
        src/common/launcher_mod_visibility.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-mod-gate-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-mod-gate-test PRIVATE ${RUI_SDL_TARGET})
    # Keep assertions active in Release, matching the intended policy fixture.
    if(MSVC)
        target_compile_options(recomp-ui-launcher-mod-gate-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-launcher-mod-gate-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-launcher-mod-gate COMMAND recomp-ui-launcher-mod-gate-test)

    add_executable(recomp-ui-launcher-mod-button-test
        tests/launcher_mod_button_test.cpp
        src/third_party/imgui/imgui.cpp src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-ui-launcher-mod-button-test PRIVATE
        src/common src/third_party/imgui)
    if(MSVC)
        target_compile_options(recomp-ui-launcher-mod-button-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-launcher-mod-button-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-launcher-mod-button COMMAND recomp-ui-launcher-mod-button-test)

    add_executable(recomp-ui-launcher-backdrop-test
        tests/launcher_backdrop_test.cpp
        src/third_party/imgui/imgui.cpp src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-ui-launcher-backdrop-test PRIVATE
        src src/common src/third_party/imgui)
    if(MSVC)
        target_compile_options(recomp-ui-launcher-backdrop-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-launcher-backdrop-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-launcher-backdrop COMMAND recomp-ui-launcher-backdrop-test)

    add_executable(recomp-ui-launcher-option-extensions-test
        tests/launcher_option_extensions_test.cpp
        src/common/launcher_launch_options.c src/common/launcher_mod_text_path.c
        src/third_party/imgui/imgui.cpp src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-ui-launcher-option-extensions-test PRIVATE
        src src/common src/third_party/imgui)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/option-extension-fixtures")
    add_test(NAME recomp-ui-launcher-option-extensions
        COMMAND $<TARGET_FILE:recomp-ui-launcher-option-extensions-test>
                "${CMAKE_CURRENT_BINARY_DIR}/option-extension-fixtures")

    # Cover folders: per-serial folders, relocation, Unicode paths, missing and
    # unsafe serials, ordering and aspect fit. Writes only under the test dir.
    add_executable(recomp-ui-launcher-artwork-folder-test tests/launcher_artwork_folder_test.cpp)
    target_include_directories(recomp-ui-launcher-artwork-folder-test PRIVATE src/common)
    target_compile_features(recomp-ui-launcher-artwork-folder-test PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(recomp-ui-launcher-artwork-folder-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-launcher-artwork-folder-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-launcher-artwork-folder
        COMMAND recomp-ui-launcher-artwork-folder-test
                "${CMAKE_CURRENT_BINARY_DIR}/artwork-folder-test-$<CONFIG>")
    # The disc panel's Serial row and the reason line under it: a tick only
    # for a serial the build lists. Same include-the-TU shape as the discs
    # test above.
    add_executable(recomp-ui-launcher-disc-serial-test
        tests/launcher_disc_serial_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-disc-serial-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-disc-serial-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-disc-serial
        COMMAND $<TARGET_FILE:recomp-ui-launcher-disc-serial-test>)

    # Renderer / VSync as enumerable lists rather than cycle buttons. Same
    # include-the-TU shape as the discs test above.
    add_executable(recomp-ui-launcher-video-pick-test
        tests/launcher_video_pick_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-video-pick-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-video-pick-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-video-pick
        COMMAND $<TARGET_FILE:recomp-ui-launcher-video-pick-test>)

    # Internal resolution as a host-supplied list (PSX presets), with the
    # legacy Supersampling cycle untouched when no vocabulary is supplied.
    add_executable(recomp-ui-launcher-internal-resolution-test
        tests/launcher_internal_resolution_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-internal-resolution-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-internal-resolution-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-internal-resolution
        COMMAND $<TARGET_FILE:recomp-ui-launcher-internal-resolution-test>)

    # Rendering pipeline rows (Render thread / Present thread / Frame
    # generation): host-gated, OpenGL only, children need Render thread.
    add_executable(recomp-ui-launcher-render-pipeline-test
        tests/launcher_render_pipeline_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-render-pipeline-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-render-pipeline-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-render-pipeline
        COMMAND $<TARGET_FILE:recomp-ui-launcher-render-pipeline-test>)

    # VSync row overridden by an enabled mod that forces vsync off
    # (RecompLauncherCModFeature.forces_vsync_off).
    add_executable(recomp-ui-launcher-vsync-override-test
        tests/launcher_vsync_override_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-vsync-override-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-vsync-override-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-vsync-override
        COMMAND $<TARGET_FILE:recomp-ui-launcher-vsync-override-test>)

    # Every label a cycle-button Settings row can show, so the row sizes to the
    # widest (docs/SETTINGS_STANDARD.md: controls sized to their labels).
    add_executable(recomp-ui-launcher-cycle-labels-test
        tests/launcher_cycle_labels_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-cycle-labels-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-cycle-labels-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-cycle-labels
        COMMAND $<TARGET_FILE:recomp-ui-launcher-cycle-labels-test>)

    add_executable(recomp-ui-launcher-peripherals-test
        tests/launcher_peripherals_test.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-peripherals-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-peripherals-test PRIVATE ${RUI_SDL_TARGET})
    add_test(NAME recomp-ui-launcher-peripherals
        COMMAND $<TARGET_FILE:recomp-ui-launcher-peripherals-test>)

    add_executable(recomp-ui-launcher-dlc-import-test
        tests/launcher_dlc_import_test.cpp src/common/launcher_model.c
        src/common/crc32.c src/common/sha1.c src/common/sha256.c
        src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-dlc-import-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-dlc-import-test PRIVATE Threads::Threads)
    add_test(NAME recomp-ui-launcher-dlc-import
        COMMAND $<TARGET_FILE:recomp-ui-launcher-dlc-import-test>
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/launcher_dlc_import_test.cpp"
                "${CMAKE_CURRENT_SOURCE_DIR}/src/common/launcher_model.c")

    add_executable(recomp-ui-launcher-presets-test
        tests/launcher_presets_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-presets-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-presets-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-presets
        COMMAND $<TARGET_FILE:recomp-ui-launcher-presets-test>)

    add_executable(recomp-ui-launcher-custom-content-test
        tests/launcher_custom_content_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-custom-content-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-custom-content-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-custom-content
        COMMAND $<TARGET_FILE:recomp-ui-launcher-custom-content-test>)

    # First-run wizard: staging a retail BIOS that has no linked backend.
    # Same include-the-TU shape as the discs test above.
    add_executable(recomp-ui-launcher-setup-bios-test
        tests/launcher_setup_bios_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-setup-bios-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-setup-bios-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-setup-bios
        COMMAND $<TARGET_FILE:recomp-ui-launcher-setup-bios-test>
                "${CMAKE_CURRENT_BINARY_DIR}")

    # First-run wizard: Confirm disc / Continue records the pick immediately
    # (sidecars + host persist_setup), so the next start does not ask again.
    # Same include-the-TU shape as the setup-bios test above.
    add_executable(recomp-ui-launcher-setup-confirm-test
        tests/launcher_setup_confirm_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-setup-confirm-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-setup-confirm-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-setup-confirm
        COMMAND $<TARGET_FILE:recomp-ui-launcher-setup-confirm-test>
                "${CMAKE_CURRENT_BINARY_DIR}/setup-confirm-test")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/setup-confirm-test")

    # The BIOS step of a build that holds no BIOS of its own: the model's
    # answer to "is OpenBIOS offered" and "must Generate wait for a BIOS".
    # Same include-the-TU shape.
    add_executable(recomp-ui-launcher-bios-step-test
        tests/launcher_bios_step_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-bios-step-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-bios-step-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-bios-step
        COMMAND $<TARGET_FILE:recomp-ui-launcher-bios-step-test>)

    # Setup window: the disc panel follows a file that setup refused. After a
    # failed prepare the disc check runs again, so "Disc verified" does not
    # stand above setup's refusal of the same file. Same include-the-TU shape.
    add_executable(recomp-ui-launcher-setup-refusal-verdict-test
        tests/launcher_setup_refusal_verdict_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-setup-refusal-verdict-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-setup-refusal-verdict-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-setup-refusal-verdict
        COMMAND $<TARGET_FILE:recomp-ui-launcher-setup-refusal-verdict-test>
                "${CMAKE_CURRENT_BINARY_DIR}/setup-refusal-verdict-test")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/setup-refusal-verdict-test")

    # Per-seat pad_mode resolution: a locked mode (game.toml lock_mode) must
    # survive the keyboard-has-no-sticks presentation default, because the
    # selector that could undo it is hidden. Same include-the-TU shape as the
    # two tests above.
    add_executable(recomp-ui-launcher-pad-mode-test
        tests/launcher_pad_mode_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-pad-mode-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-pad-mode-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-pad-mode
        COMMAND $<TARGET_FILE:recomp-ui-launcher-pad-mode-test>)

    # Genesis seat ceiling: six logical players for party titles,
    # two for every two-port title, never more than the bind store routes.
    add_executable(recomp-ui-genesis-seats-test
        tests/genesis_seats_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-genesis-seats-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-genesis-seats-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-genesis-seats
        COMMAND $<TARGET_FILE:recomp-ui-genesis-seats-test>)

    # Netplay room seat ceiling (backend create_max_slots) is independent of
    # the local controller cards: a GBA link title seats four online, two on
    # LAN, and still draws one card. Plus dense bus positions from sparse
    # lobby seats (recomp_launcher_netplay_dense_position).
    add_executable(recomp-ui-netplay-seat-cap-test
        tests/netplay_seat_cap_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-netplay-seat-cap-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-netplay-seat-cap-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-netplay-seat-cap
        COMMAND $<TARGET_FILE:recomp-ui-netplay-seat-cap-test>)

    # Dashboard player tabs: the tab count per declared player number and
    # Multitap state, and the open tab. Same shape.
    add_executable(recomp-ui-launcher-player-tabs-test
        tests/launcher_player_tabs_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-player-tabs-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-player-tabs-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-player-tabs
        COMMAND $<TARGET_FILE:recomp-ui-launcher-player-tabs-test>)
    # The "Record replay" footer checkbox: gated on the host's
    # has_record_replay, handed back on PLAY, kept by Restore Defaults.
    add_executable(recomp-ui-launcher-record-replay-test
        tests/launcher_record_replay_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-record-replay-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-record-replay-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-record-replay
        COMMAND $<TARGET_FILE:recomp-ui-launcher-record-replay-test>)

    # The cover button's model side: serial and address, the check of what
    # came back, the replace rule and the worker job, with fake fetchers. No
    # network.
    add_executable(recomp-ui-launcher-cover-test
        tests/launcher_cover_test.c
        src/common/launcher_cover.c)
    target_include_directories(recomp-ui-launcher-cover-test PRIVATE src src/common)
    if(UNIX)
        find_package(Threads REQUIRED)
        target_link_libraries(recomp-ui-launcher-cover-test PRIVATE Threads::Threads)
    endif()
    add_test(
        NAME recomp-ui-launcher-cover
        COMMAND $<TARGET_FILE:recomp-ui-launcher-cover-test>
                ${CMAKE_CURRENT_BINARY_DIR})

    if(UNIX AND NOT APPLE AND NOT ANDROID)
        add_executable(recomp-ui-launcher-cover-api24-test tests/launcher_cover_test.c)
        target_include_directories(recomp-ui-launcher-cover-api24-test PRIVATE src src/common)
        target_compile_definitions(recomp-ui-launcher-cover-api24-test PRIVATE
            LAUNCHER_COVER_TEST_API24=1 __ANDROID__=1 __ANDROID_API__=24)
        target_link_libraries(recomp-ui-launcher-cover-api24-test PRIVATE Threads::Threads)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/cover-api24")
        add_test(NAME recomp-ui-launcher-cover-api24
            COMMAND $<TARGET_FILE:recomp-ui-launcher-cover-api24-test>
                    "${CMAKE_CURRENT_BINARY_DIR}/cover-api24")
    endif()

    # The title's own folder and the cover template as the model holds them.
    add_executable(recomp-ui-launcher-user-dir-test
        tests/launcher_user_dir_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-user-dir-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-user-dir-test PRIVATE ${RUI_SDL_TARGET})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/user-dir-test")
    add_test(NAME recomp-ui-launcher-user-dir
             COMMAND $<TARGET_FILE:recomp-ui-launcher-user-dir-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/user-dir-test")

    add_executable(recomp-ui-launcher-mouse-source-test
        tests/launcher_mouse_source_test.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-mouse-source-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-mouse-source-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-mouse-source-test PRIVATE ${RUI_SDL_DEFS})
    add_test(NAME recomp-ui-launcher-mouse-source COMMAND recomp-ui-launcher-mouse-source-test)

    add_executable(recomp-ui-launcher-negcon-mode-test
        tests/launcher_negcon_mode_test.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-negcon-mode-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-negcon-mode-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-negcon-mode-test PRIVATE ${RUI_SDL_DEFS})
    add_test(NAME recomp-ui-launcher-negcon-mode COMMAND recomp-ui-launcher-negcon-mode-test)

    # Controller card: Type (emulated device) vs Input (physical device), and
    # how seats saved before the split load into them.
    add_executable(recomp-ui-launcher-port-type-test
        tests/launcher_port_type_test.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-port-type-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-port-type-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-port-type-test PRIVATE ${RUI_SDL_DEFS})
    add_test(NAME recomp-ui-launcher-port-type COMMAND recomp-ui-launcher-port-type-test)

    # "Start from" on the dashboard: the list the model holds, the choice,
    # what it does to the disc to boot, and what PLAY hands to the host.
    add_executable(recomp-ui-launcher-start-from-test
        tests/launcher_start_from_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-start-from-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-start-from-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-start-from
        COMMAND $<TARGET_FILE:recomp-ui-launcher-start-from-test>)

    # The PlayStation lister of "Start from": the save states it finds in a
    # product folder the test builds itself, their build marks, and the
    # start-up variable that carries the choice to the host.
    add_executable(recomp-ui-psx-start-from-test
        tests/psx_start_from_test.cpp
        src/consoles/psx/psx_start_from.cpp
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-psx-start-from-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-psx-start-from-test PRIVATE
        ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-psx-start-from
        COMMAND $<TARGET_FILE:recomp-ui-psx-start-from-test>
                ${CMAKE_CURRENT_BINARY_DIR})

    add_executable(recomp-ui-launcher-pak-kind-test
        tests/launcher_pak_kind_test.c
        src/common/crc32.c src/common/sha1.c src/common/sha256.c
        src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-pak-kind-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-pak-kind-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-pak-kind-test PRIVATE ${RUI_SDL_DEFS})
    add_test(NAME recomp-ui-launcher-pak-kind
             COMMAND $<TARGET_FILE:recomp-ui-launcher-pak-kind-test>)

    # Memory-card slot facts the Save panel paints: block-usage source order
    # (real inspect beats placeholder; a wired inspector never shows a made-up
    # pattern) and the tri-state enabled flag. Includes launcher_model.c like
    # the discs test to reach the static inspect helper.
    add_executable(recomp-ui-launcher-memcard-test
        tests/launcher_memcard_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-memcard-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-memcard-test PRIVATE ${RUI_SDL_TARGET})
    add_test(
        NAME recomp-ui-launcher-memcard
        COMMAND $<TARGET_FILE:recomp-ui-launcher-memcard-test>)

    # Host-managed memory cards (SAVE_HOST_MEMCARD): a host without the
    # optional Enabled switch / inspector keeps the earlier model; with them,
    # the PlayStation meaning of enabled/disabled/empty and the launch check.
    add_executable(recomp-ui-launcher-host-card-test
        tests/launcher_host_card_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-host-card-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-host-card-test PRIVATE ${RUI_SDL_TARGET})
    set_target_properties(recomp-ui-launcher-host-card-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-host-card-test")
    add_test(NAME recomp-ui-launcher-host-card
             COMMAND $<TARGET_FILE:recomp-ui-launcher-host-card-test>)
    set_tests_properties(recomp-ui-launcher-host-card PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-host-card-test")

    # SNES first-launch input defaults: a gamepad slot with no GUID binds the
    # live pad (so the Input source box names it instead of reading "Gamepad"),
    # and a pad with no saved profile takes the console default deadzone.
    # Includes launcher_binds.c and links the model for the real set_source.
    add_executable(recomp-ui-snes-pad-defaults-test
        tests/snes_pad_defaults_test.c
        src/common/pad_binds.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-snes-pad-defaults-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-snes-pad-defaults-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-snes-pad-defaults-test PRIVATE ${RUI_SDL_DEFS})
    add_test(
        NAME recomp-ui-snes-pad-defaults
        COMMAND $<TARGET_FILE:recomp-ui-snes-pad-defaults-test>
                "${CMAKE_CURRENT_BINARY_DIR}")

    add_executable(recomp-ui-psx-profile-test
        tests/psx_profile_test.c)
    target_include_directories(recomp-ui-psx-profile-test PRIVATE
        src src/common src/consoles/psx)
    add_test(
        NAME recomp-ui-psx-profile
        COMMAND $<TARGET_FILE:recomp-ui-psx-profile-test>)

    add_executable(recomp-ui-cdi-profile-test tests/cdi_profile_test.c)
    target_include_directories(recomp-ui-cdi-profile-test PRIVATE src src/common)
    if(MSVC)
        target_compile_options(recomp-ui-cdi-profile-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-cdi-profile-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-cdi-profile COMMAND recomp-ui-cdi-profile-test)

    add_executable(recomp-ui-3ds-profile-test tests/3ds_profile_test.c)
    target_include_directories(recomp-ui-3ds-profile-test PRIVATE src src/common)
    if(MSVC)
        target_compile_options(recomp-ui-3ds-profile-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-3ds-profile-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-3ds-profile COMMAND recomp-ui-3ds-profile-test)

    add_executable(recomp-ui-nds-profile-test
        tests/nds_profile_test.c)
    target_include_directories(recomp-ui-nds-profile-test PRIVATE
        src src/common src/consoles/nds)
    add_test(
        NAME recomp-ui-nds-profile
        COMMAND $<TARGET_FILE:recomp-ui-nds-profile-test>)

    add_executable(recomp-ui-wii-profile-test tests/wii_profile_test.c)
    target_include_directories(recomp-ui-wii-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-wii-profile
        COMMAND $<TARGET_FILE:recomp-ui-wii-profile-test>)

    add_executable(recomp-ui-wiiu-profile-test tests/wiiu_profile_test.c
        src/common/launcher_model.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-wiiu-profile-test PRIVATE src src/common src/consoles/psx)
    add_test(NAME recomp-ui-wiiu-profile
        COMMAND $<TARGET_FILE:recomp-ui-wiiu-profile-test>)

    add_executable(recomp-ui-switch-profile-test tests/switch_profile_test.c
        src/common/launcher_model.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-switch-profile-test PRIVATE src src/common src/consoles/psx)
    add_test(NAME recomp-ui-switch-profile COMMAND recomp-ui-switch-profile-test
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

    # Same include-the-TU shape as the other model tests.
    add_executable(recomp-ui-snes-profile-test tests/snes_profile_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-snes-profile-test PRIVATE src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-snes-profile-test PRIVATE ${RUI_SDL_TARGET})
    add_test(NAME recomp-ui-snes-profile COMMAND $<TARGET_FILE:recomp-ui-snes-profile-test>)

    add_executable(recomp-ui-gb-profile-test tests/gb_profile_test.c)
    target_include_directories(recomp-ui-gb-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-gb-profile COMMAND $<TARGET_FILE:recomp-ui-gb-profile-test>)

    add_executable(recomp-ui-smsgg-profile-test tests/smsgg_profile_test.c)
    target_include_directories(recomp-ui-smsgg-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-smsgg-profile COMMAND $<TARGET_FILE:recomp-ui-smsgg-profile-test>)

    add_executable(recomp-ui-3do-profile-test tests/3do_profile_test.c)
    target_include_directories(recomp-ui-3do-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-3do-profile COMMAND $<TARGET_FILE:recomp-ui-3do-profile-test>)
    set_tests_properties(recomp-ui-3do-profile PROPERTIES TIMEOUT 0)
    add_executable(recomp-ui-dreamcast-profile-test tests/dreamcast_profile_test.c)
    target_include_directories(recomp-ui-dreamcast-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-dreamcast-profile COMMAND $<TARGET_FILE:recomp-ui-dreamcast-profile-test>)

    add_executable(recomp-ui-ps3-profile-test tests/ps3_profile_test.c)
    target_include_directories(recomp-ui-ps3-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-ps3-profile COMMAND $<TARGET_FILE:recomp-ui-ps3-profile-test>)

    add_executable(recomp-ui-psp-profile-test tests/psp_profile_test.c)
    target_include_directories(recomp-ui-psp-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-psp-profile COMMAND $<TARGET_FILE:recomp-ui-psp-profile-test>)

    add_executable(recomp-ui-xbox360-profile-test tests/xbox360_profile_test.c)
    target_include_directories(recomp-ui-xbox360-profile-test PRIVATE src src/common)
    add_test(NAME recomp-ui-xbox360-profile COMMAND $<TARGET_FILE:recomp-ui-xbox360-profile-test>)

    add_executable(recomp-ui-pad-binds-clear-test
        tests/pad_binds_explicit_clear_test.c src/common/launcher_input.c
        src/common/pad_binds.c src/common/sha256.c)
    target_include_directories(recomp-ui-pad-binds-clear-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-pad-binds-clear-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-pad-binds-clear-test PRIVATE ${RUI_SDL_TARGET})
    add_test(NAME recomp-ui-pad-binds-clear
             COMMAND $<TARGET_FILE:recomp-ui-pad-binds-clear-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/pad-binds-clear-input.ini")
    set_tests_properties(recomp-ui-pad-binds-clear PROPERTIES ENVIRONMENT
        "SDL_JOYSTICK_HIDAPI=0;SDL_JOYSTICK_RAWINPUT=0;SDL_JOYSTICK_WGI=0;SDL_XINPUT_ENABLED=0;SDL_DIRECTINPUT_ENABLED=0")

    add_executable(recomp-ui-pad-binds-wheel-test
        tests/pad_binds_wheel_test.c src/common/pad_binds.c)
    target_include_directories(recomp-ui-pad-binds-wheel-test PRIVATE src src/common)
    target_compile_definitions(recomp-ui-pad-binds-wheel-test PRIVATE ${RUI_SDL_DEFS})
    target_link_libraries(recomp-ui-pad-binds-wheel-test PRIVATE ${RUI_SDL_TARGET})
    add_test(NAME recomp-ui-pad-binds-wheel
             COMMAND $<TARGET_FILE:recomp-ui-pad-binds-wheel-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/pad-binds-wheel-input.ini")

    add_executable(recomp-ui-pad-hotkeys-test
        tests/launcher_pad_hotkeys_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-pad-hotkeys-test PRIVATE
        src src/common src/consoles/psx)
    add_test(NAME recomp-ui-pad-hotkeys
             COMMAND $<TARGET_FILE:recomp-ui-pad-hotkeys-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/pad-hotkeys-test.ini")

    add_executable(recomp-ui-assist-pad-capture-test
        tests/launcher_assist_pad_capture_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-assist-pad-capture-test PRIVATE
        src src/common src/consoles/psx)
    add_test(NAME recomp-ui-assist-pad-capture
             COMMAND $<TARGET_FILE:recomp-ui-assist-pad-capture-test>)

    # The shared presentation blend, including the holding variant a host with
    # a decoupled presentation clock needs. Pure arithmetic on two buffers, so
    # no SDL and no window.
    add_executable(recomp-ui-frame-blend-test
        tests/frame_blend_test.c
        src/common/recomp_frame_blend.c)
    target_include_directories(recomp-ui-frame-blend-test PRIVATE
        src src/common)
    add_test(NAME recomp-ui-frame-blend
             COMMAND $<TARGET_FILE:recomp-ui-frame-blend-test>)

    # Backspace in a launcher text field must not steal the focus ring: the
    # footer's Back/Start "re-home to PLAY" shortcut fired while an InputText
    # was active. Real ImGui frames, headless, same shape as the runtime-ui
    # test below.
    add_executable(recomp-ui-launcher-nav-backspace-test
        tests/launcher_nav_backspace_test.cpp
        src/third_party/imgui/imgui.cpp
        src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp
        src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-ui-launcher-nav-backspace-test PRIVATE
        src src/common src/third_party/imgui)
    add_test(NAME recomp-ui-launcher-nav-backspace
             COMMAND $<TARGET_FILE:recomp-ui-launcher-nav-backspace-test>)

    # Hidden mod features: the default rule (listed while enabled) and the
    # title opt-in hide_hidden_features (never presented, package omitted).
    # Pure logic over a fake provider -- no SDL, no ImGui.
    add_executable(recomp-ui-launcher-mod-visibility-test
        tests/launcher_mod_visibility_test.c
        src/common/launcher_mod_visibility.c)
    target_include_directories(recomp-ui-launcher-mod-visibility-test PRIVATE
        src src/common)
    add_test(NAME recomp-ui-launcher-mod-visibility
             COMMAND $<TARGET_FILE:recomp-ui-launcher-mod-visibility-test>)

    add_executable(recomp-ui-launcher-model-cache-test
        tests/launcher_model_cache_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    add_executable(recomp-ui-netplay-view-test
        tests/netplay_view_test.c src/common/launcher_model.c
        src/common/crc32.c src/common/sha1.c src/common/sha256.c
        src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-netplay-view-test PRIVATE src src/common src/consoles/psx)
    add_test(NAME recomp-ui-netplay-view COMMAND $<TARGET_FILE:recomp-ui-netplay-view-test>)
    add_executable(recomp-ui-netplay-delay-test tests/netplay_delay_test.c)
    target_include_directories(recomp-ui-netplay-delay-test PRIVATE src/common)
    add_test(NAME recomp-ui-netplay-delay COMMAND $<TARGET_FILE:recomp-ui-netplay-delay-test>)
    add_executable(recomp-ui-sram-import-test tests/launcher_sram_import_test.c
        src/common/launcher_model.c src/common/crc32.c src/common/sha1.c
        src/common/sha256.c src/common/ips_patch.c src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-sram-import-test PRIVATE src src/common src/consoles/psx)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/sram-import-fixtures")
    add_test(NAME recomp-ui-sram-import COMMAND recomp-ui-sram-import-test
        "${CMAKE_CURRENT_BINARY_DIR}/sram-import-fixtures")
    target_include_directories(recomp-ui-launcher-model-cache-test PRIVATE
        src src/common src/consoles/psx)
    # Readers also probe beside their executable. Keep them out of the setup
    # tests' executable directory, where those tests intentionally write caches.
    set_target_properties(recomp-ui-launcher-model-cache-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-model-cache-test")
    add_test(
        NAME recomp-ui-launcher-model-cache
        COMMAND $<TARGET_FILE:recomp-ui-launcher-model-cache-test>
                "${CMAKE_CURRENT_BINARY_DIR}/launcher-model-cache-test")

    add_executable(recomp-ui-launcher-rom-persistence-test
        tests/launcher_rom_persistence_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-rom-persistence-test PRIVATE
        src src/common src/consoles/psx)
    set_target_properties(recomp-ui-launcher-rom-persistence-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-persistence-test")
    add_test(NAME recomp-ui-launcher-rom-persistence
             COMMAND $<TARGET_FILE:recomp-ui-launcher-rom-persistence-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-persistence-test")
    set_tests_properties(recomp-ui-launcher-rom-persistence PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-persistence-test")

    add_executable(recomp-ui-launcher-assets-dir-test
        tests/launcher_assets_dir_test.c
        src/common/launcher_assets_dir.c)
    target_include_directories(recomp-ui-launcher-assets-dir-test PRIVATE src/common)
    if(MSVC)
        target_compile_options(recomp-ui-launcher-assets-dir-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(recomp-ui-launcher-assets-dir-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME recomp-ui-launcher-assets-dir
        COMMAND recomp-ui-launcher-assets-dir-test
                "${CMAKE_CURRENT_BINARY_DIR}/assets-dir-test-$<CONFIG>")

    add_executable(recomp-ui-launcher-rom-identity-test        tests/launcher_rom_identity_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-rom-identity-test PRIVATE
        src src/common src/consoles/psx)
    set_target_properties(recomp-ui-launcher-rom-identity-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-identity-test")
    add_test(NAME recomp-ui-launcher-rom-identity
             COMMAND $<TARGET_FILE:recomp-ui-launcher-rom-identity-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-identity-test")
    set_tests_properties(recomp-ui-launcher-rom-identity PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-rom-identity-test")

    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_executable(recomp-ui-screenshot-hotkey-test tests/launcher_screenshot_hotkey_test.c
            src/common/keybinds.c)
        target_include_directories(recomp-ui-screenshot-hotkey-test PRIVATE src src/common)
        target_compile_definitions(recomp-ui-screenshot-hotkey-test PRIVATE ${RUI_SDL_DEFS})
        target_compile_options(recomp-ui-screenshot-hotkey-test PRIVATE
            -UNDEBUG -ffunction-sections -fdata-sections)
        if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
            target_compile_options(recomp-ui-screenshot-hotkey-test PRIVATE -flto)
            target_link_options(recomp-ui-screenshot-hotkey-test PRIVATE -flto)
        endif()
        target_link_libraries(recomp-ui-screenshot-hotkey-test PRIVATE ${RUI_SDL_TARGET})
        target_link_options(recomp-ui-screenshot-hotkey-test PRIVATE
            $<IF:$<PLATFORM_ID:Darwin>,-Wl$<COMMA>-dead_strip,-Wl$<COMMA>--gc-sections>)
        add_test(NAME recomp-ui-screenshot-hotkey COMMAND recomp-ui-screenshot-hotkey-test
            "${CMAKE_CURRENT_BINARY_DIR}/screenshot-hotkey-test.ini")
    endif()

    add_executable(recomp-ui-launcher-in-session-test
        tests/launcher_in_session_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-in-session-test PRIVATE
        src src/common src/consoles/psx)
    set_target_properties(recomp-ui-launcher-in-session-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-in-session-test")
    add_test(NAME recomp-ui-launcher-in-session
             COMMAND $<TARGET_FILE:recomp-ui-launcher-in-session-test>)
    set_tests_properties(recomp-ui-launcher-in-session PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-in-session-test")

    # The setup wizard's error text holds a host's whole sentence. Includes
    # launcher_model.c (not links it) to run the prepare job's own code.
    add_executable(recomp-ui-launcher-setup-error-room-test
        tests/launcher_setup_error_room_test.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-setup-error-room-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-setup-error-room-test PRIVATE ${RUI_SDL_TARGET})
    add_test(NAME recomp-ui-launcher-setup-error-room
             COMMAND $<TARGET_FILE:recomp-ui-launcher-setup-error-room-test>
                     "${CMAKE_CURRENT_BINARY_DIR}/setup-error-room-test")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/setup-error-room-test")

    # The PLAY press: asked in one frame, shown as "Launching..." in the next,
    # done in the one after that.
    add_executable(recomp-ui-launcher-play-launching-test
        tests/launcher_play_launching_test.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-play-launching-test PRIVATE
        src src/common src/consoles/psx)
    set_target_properties(recomp-ui-launcher-play-launching-test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-play-launching-test")
    add_test(NAME recomp-ui-launcher-play-launching
             COMMAND $<TARGET_FILE:recomp-ui-launcher-play-launching-test>)
    set_tests_properties(recomp-ui-launcher-play-launching PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-play-launching-test")

    add_executable(recomp-ui-launcher-settings-test
        tests/launcher_settings_test.c
        src/common/launcher_ng_capi.c
        src/consoles/psx/psx_start_from.cpp
        src/common/launcher_theme_overrides.c
        src/common/launcher_assets_dir.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-settings-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-settings-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-settings-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/settings-fixtures")
    add_test(NAME recomp-ui-launcher-settings
        COMMAND $<TARGET_FILE:recomp-ui-launcher-settings-test>
                "${CMAKE_CURRENT_BINARY_DIR}/settings-fixtures")

    # RECOMP_NETPLAY_LAUNCH: a match the Retro hub negotiated, handed to the
    # game's ingest_launch without opening the window.
    add_executable(recomp-ui-launcher-netplay-handoff-test
        tests/launcher_netplay_handoff_test.c
        src/common/launcher_ng_capi.c
        src/consoles/psx/psx_start_from.cpp
        src/common/launcher_theme_overrides.c
        src/common/launcher_assets_dir.c
        src/common/launcher_model.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c
        src/consoles/psx/memcard_format.c)
    target_include_directories(recomp-ui-launcher-netplay-handoff-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-netplay-handoff-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-netplay-handoff-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/netplay-handoff")
    add_test(NAME recomp-ui-launcher-netplay-handoff
        COMMAND $<TARGET_FILE:recomp-ui-launcher-netplay-handoff-test>
                "${CMAKE_CURRENT_BINARY_DIR}/netplay-handoff")

    # A host-owned binding store under the NES profile leaves the runner's
    # keybinds.ini alone (launcher_binds.c nes_native_store).
    add_executable(recomp-ui-nes-host-bindings-test
        tests/nes_host_bindings_test.c
        src/common/launcher_model.c
        src/common/launcher_binds.c
        src/common/keybinds.c
        src/common/pad_binds.c
        src/consoles/nes/nes_binds.c
        src/consoles/psx/psx_binds.c
        src/common/kb_profiles.c
        src/consoles/psx/psx_kb_profiles.c
        src/consoles/psx/psx_pad_binds.c
        src/consoles/snes/snes_pad_binds.c
        src/consoles/n64/n64_binds.c
        src/consoles/n64/n64_pad_binds.c
        src/consoles/genesis/genesis_binds.c
        src/consoles/gb/gb_binds.c
        src/consoles/psx/memcard_format.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c)
    target_include_directories(recomp-ui-nes-host-bindings-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-nes-host-bindings-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-nes-host-bindings-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/nes-host-bindings")
    add_test(NAME recomp-ui-nes-host-bindings
        COMMAND $<TARGET_FILE:recomp-ui-nes-host-bindings-test>
                "${CMAKE_CURRENT_BINARY_DIR}/nes-host-bindings")

    # The launcher's side of the named keyboard profiles: the folder it reads
    # per console, the key labels of the Controls page after a load, and the
    # profiles of every console with a keyboard bind card (PSX, PS2, NES,
    # Genesis, GB/GBC, N64, SNES, GBA, 3DO) but not a host-owned
    # store. Links the real stores, as the test above.
    add_executable(recomp-ui-launcher-kb-profiles-test
        tests/launcher_kb_profiles_test.c
        src/common/launcher_model.c
        src/common/launcher_binds.c
        src/common/keybinds.c
        src/common/pad_binds.c
        src/consoles/nes/nes_binds.c
        src/consoles/psx/psx_binds.c
        src/common/kb_profiles.c
        src/consoles/psx/psx_kb_profiles.c
        src/consoles/psx/psx_pad_binds.c
        src/consoles/snes/snes_pad_binds.c
        src/consoles/n64/n64_binds.c
        src/consoles/n64/n64_pad_binds.c
        src/consoles/genesis/genesis_binds.c
        src/consoles/gb/gb_binds.c
        src/consoles/psx/memcard_format.c
        src/common/crc32.c
        src/common/sha1.c
        src/common/sha256.c
        src/common/ips_patch.c)
    target_include_directories(recomp-ui-launcher-kb-profiles-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-launcher-kb-profiles-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-launcher-kb-profiles-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/launcher-kb-profiles-test")
    add_test(NAME recomp-ui-launcher-kb-profiles
        COMMAND $<TARGET_FILE:recomp-ui-launcher-kb-profiles-test>
                "${CMAKE_CURRENT_BINARY_DIR}/launcher-kb-profiles-test")

    # Exercise the same public bind bridge the Genesis Controller page uses.
    get_target_property(_rui_bind_sources recomp-ui-nes-host-bindings-test SOURCES)
    list(REMOVE_ITEM _rui_bind_sources tests/nes_host_bindings_test.c)
    add_executable(recomp-ui-genesis-bindings-test
        tests/genesis_bindings_test.c ${_rui_bind_sources})
    target_include_directories(recomp-ui-genesis-bindings-test PRIVATE
        src src/common src/consoles/psx)
    target_link_libraries(recomp-ui-genesis-bindings-test PRIVATE ${RUI_SDL_TARGET})
    target_compile_definitions(recomp-ui-genesis-bindings-test PRIVATE ${RUI_SDL_DEFS})
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/genesis-bindings")
    add_test(NAME recomp-ui-genesis-bindings
        COMMAND $<TARGET_FILE:recomp-ui-genesis-bindings-test>
                "${CMAKE_CURRENT_BINARY_DIR}/genesis-bindings")

    add_executable(recomp-runtime-ui-imgui-test
        tests/runtime_ui_imgui_test.cpp
        src/common/recomp_runtime_ui.c
        src/common/launcher_theme_overrides.c
        src/common/recomp_runtime_settings.c
        src/third_party/imgui/imgui.cpp
        src/third_party/imgui/imgui_draw.cpp
        src/third_party/imgui/imgui_tables.cpp
        src/third_party/imgui/imgui_widgets.cpp)
    target_include_directories(recomp-runtime-ui-imgui-test PRIVATE
        src src/common src/third_party/imgui)
    add_test(NAME recomp-runtime-ui-imgui COMMAND $<TARGET_FILE:recomp-runtime-ui-imgui-test>)

    # The optional netplay backend (recomp_target_launcher_netplay). Built and
    # tested only when a recomp-net checkout is named; recomp-ui itself never
    # needs one.
    #   cmake -DRECOMP_UI_RECOMP_NET_DIR=<path-to-recomp-net> ...
    set(RECOMP_UI_RECOMP_NET_DIR "" CACHE PATH
        "recomp-net checkout for the optional netplay backend's test")
    if(RECOMP_UI_RECOMP_NET_DIR AND NOT WIN32)
        set(RNET_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(RNET_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        add_subdirectory("${RECOMP_UI_RECOMP_NET_DIR}"
                         "${CMAKE_BINARY_DIR}/recomp-net-build" EXCLUDE_FROM_ALL)
        add_executable(recomp-ui-netplay-host-test tests/netplay_host_test.c)
        target_include_directories(recomp-ui-netplay-host-test PRIVATE src)
        find_package(Threads REQUIRED)
        target_link_libraries(recomp-ui-netplay-host-test PRIVATE recomp_net
                              Threads::Threads)
        target_compile_definitions(recomp-ui-netplay-host-test PRIVATE
            _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
        add_test(NAME recomp-ui-netplay-host
                 COMMAND $<TARGET_FILE:recomp-ui-netplay-host-test>)
    endif()
endif()
