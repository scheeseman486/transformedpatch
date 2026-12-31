cmake_minimum_required(VERSION 3.25)
project(TransformedPatch VERSION 0.7.5 LANGUAGES C CXX)

if(NOT WIN32)
  message(FATAL_ERROR "This is a Windows program. Configure with a preset: cmake --preset release")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Transformed Patch is 32-bit only, like the game.")
endif()
# Reading Windows' event log is there for GitHub issue 6 only, and goes before the next major release.
if(PROJECT_VERSION VERSION_GREATER_EQUAL 0.8)
  message(FATAL_ERROR "Delete the event log reading before this release: src/platform/event_log.*, src/core/event_note.*, "
                      "tests/test_event_note.cpp, windowsNotes() in src/ui/app.cpp and src/app/report.cpp, their lines here, and this check.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)  # no C++ modules here

if(MINGW)
  # One static exe with only system DLL imports.
  add_link_options(-static -static-libgcc -static-libstdc++)
  # Size: drop unused code and data, strip symbols (MinSizeRel adds -Os).
  add_compile_options($<$<CONFIG:MinSizeRel>:-ffunction-sections> $<$<CONFIG:MinSizeRel>:-fdata-sections>)
  # -Os makes GCC call merged "C4" constructors, but the prebuilt libstdc++ only has
  # C1/C2, so std::string's move constructor fails to link. Keep them separate.
  add_compile_options($<$<AND:$<CONFIG:MinSizeRel>,$<COMPILE_LANGUAGE:CXX>>:-fno-declone-ctor-dtor>)
  add_link_options($<$<CONFIG:MinSizeRel>:-Wl,--gc-sections> $<$<CONFIG:MinSizeRel>:-s>)
endif()
# No exceptions anywhere: nothing here throws, and the unwind tables cost space (see
# src/support/nothrow.cpp). Function-local statics hold plain values, so they skip the
# guard locks that would link in winpthreads.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions> $<$<COMPILE_LANGUAGE:CXX>:-fno-threadsafe-statics>)
if(MINGW)
  # printf and scanf from the UCRT, which is C99-conformant, instead of mingw-w64's own
  # copies (about 50 KB). libstdc++ turns them back on in every C++ file, so stdio.h is
  # included first, while the choice is still ours.
  add_compile_definitions(__USE_MINGW_ANSI_STDIO=0)
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include stdio.h>" "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include wchar.h>")
endif()

# Vendored libraries.
add_library(tinyxml2 STATIC third_party/tinyxml2/tinyxml2.cpp)
target_include_directories(tinyxml2 SYSTEM PUBLIC third_party/tinyxml2)

# Core: config files, first-run profile. No UI, no Win32.
add_library(tl_core STATIC
  src/core/guid.cpp
  src/core/game_settings.cpp
  src/core/controller_config.cpp
  src/core/first_run.cpp
  src/core/xml_text.cpp
  src/core/ini.cpp
  src/core/prefs.cpp
  src/core/patch_settings.cpp
  src/core/quality.cpp
  src/core/cmdline.cpp
  src/core/options.cpp
  src/core/gamepad_db.cpp
  src/core/pad_slots.cpp
  src/core/binder.cpp
  src/core/pad_identity.cpp
  src/core/players.cpp
  src/core/steam_layout.cpp
  src/core/tilt.cpp
  src/core/launch_check.cpp
  src/core/event_note.cpp
  src/core/upscaler_trial.cpp
  src/core/compatibility.cpp)
target_include_directories(tl_core PUBLIC src)
target_link_libraries(tl_core PRIVATE tinyxml2)
target_compile_options(tl_core PRIVATE -Wall -Wextra -Wshadow -Wconversion)

# The character grid plugin for the Avatar and Mii racers (gridext.asi), built into the exe and
# written to TransformedPatch\ while they are on. The runtime patch's loader loads it.
add_library(gridext SHARED src/gridext/gridext.cpp)
set_target_properties(gridext PROPERTIES PREFIX "" SUFFIX ".asi")
target_compile_options(gridext PRIVATE -Wall -msse2 -mfpmath=sse -mstackrealign $<$<CONFIG:Debug>:-O2>)
target_link_options(gridext PRIVATE -s)

# Transformed Fix, the runtime patch: the loader (built as d3d9.dll, installed as TransformedPatch.dll), which the launcher
# adds to the game as it starts it, and TransformedFix.asi, the patch itself. The exe carries both and installs them.
# DXVK comes only in the release zip: the launcher never writes or removes it.
# They're built in fix/, away from Launcher.exe, which must never load the loader, and with -O2
# and no LTO in every configuration, as tested.
set(fx "${CMAKE_SOURCE_DIR}/src/fix")
add_library(fix_loader SHARED src/fix/loader.cpp src/fix/loader.def)
set_target_properties(fix_loader PROPERTIES OUTPUT_NAME d3d9)
# The launcher's own pad recognition goes into the fix too, so both see a pad the same way.
add_library(fix SHARED src/fix/fix.cpp src/fix/frame.cpp src/fix/motion.cpp src/fix/motion_shaders.cpp src/fix/particles.cpp src/fix/water.cpp src/fix/temporal.cpp src/fix/wheels.cpp src/fix/scaled.cpp src/fix/contact.cpp src/fix/overlay.cpp src/fix/upscale.cpp src/fix/trial_note.cpp src/fix/hdr.cpp src/fix/display_page.cpp src/fix/intro.cpp src/fix/online_play.cpp src/fix/content_id.cpp src/fix/table_changes.cpp src/fix/data_folder.cpp src/fix/pads.cpp src/fix/controls.cpp src/fix/pad_icons.cpp src/fix/icon_sheet.cpp
  src/core/guid.cpp src/core/pad_identity.cpp src/core/pad_slots.cpp src/core/patch_settings.cpp src/core/ini.cpp src/core/upscaler_trial.cpp src/platform/steam_pads.cpp src/platform/xinput_slots.cpp src/core/steam_layout.cpp src/core/tilt.cpp src/platform/steam_input.cpp src/platform/picture_file.cpp src/support/nothrow.cpp
  "${CMAKE_BINARY_DIR}/generated/shaders.h")
set_target_properties(fix PROPERTIES OUTPUT_NAME TransformedFix SUFFIX ".asi")
# FSR and DLSS (docs/TEMPORAL.md). TL_UPSCALER_SDKS is a folder with include/vulkan, fsr/ (AMD's Kits/FidelityFX) and dlss/
# (Nvidia's SDK). Without it the fix is built without them, and so is the helper that runs them.
set(TL_UPSCALER_SDKS "" CACHE PATH "Vulkan headers, FSR and DLSS SDKs")
if(TL_UPSCALER_SDKS)
  target_sources(fix PRIVATE src/upscaler/vk.cpp)
  target_compile_definitions(fix PRIVATE TP_UPSCALERS)
  target_include_directories(fix SYSTEM PRIVATE "${TL_UPSCALER_SDKS}/include")
  include(cmake/upscaler.cmake)
endif()
target_include_directories(fix PRIVATE src "${CMAKE_BINARY_DIR}/generated")
target_compile_options(fix PRIVATE -mstackrealign)
target_link_options(fix PRIVATE -Wl,--exclude-all-symbols)  # nothing calls in by name; ld would export everything
set_source_files_properties(src/fix/icon_sheet.cpp PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/fix/pad_icons.bin"
  COMPILE_OPTIONS "-Wa,-I,${CMAKE_SOURCE_DIR}/assets/fix")
foreach(t fix_loader fix)
  set_target_properties(${t} PROPERTIES PREFIX "" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/fix"
    INTERPROCEDURAL_OPTIMIZATION OFF)
  # Per-object sections (the release size flags) would put the patch's zeroed buffers in the file.
  target_compile_options(${t} PRIVATE -O2 -Wall -msse2 -mfpmath=sse -fno-function-sections -fno-data-sections)
  target_link_options(${t} PRIVATE -s -Wl,--kill-at -Wl,--enable-stdcall-fixup)
endforeach()

# The fix's pixel shaders, compiled to ps_3_0 bytecode by Direct3D's own compiler: under Wine
# when cross-compiling (its own prefix in the build folder, no window), else directly.
add_executable(compile_shader tools/shaders/compile-shader.cpp)
target_link_libraries(compile_shader PRIVATE d3dcompiler_47)
if(CMAKE_CROSSCOMPILING)
  find_program(TL_WINE wine REQUIRED)
  set(tl_run ${CMAKE_COMMAND} -E env --unset=WAYLAND_DISPLAY "WINEPREFIX=${CMAKE_BINARY_DIR}/wine-shaders"
    WINEDEBUG=-all "WINEDLLOVERRIDES=mscoree,mshtml=" DISPLAY= ${TL_WINE})
else()
  set(tl_run)
endif()
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/generated/shaders.h"
  COMMAND ${tl_run} "$<TARGET_FILE:compile_shader>" generated/shaders.tmp
    kBoxShader "${fx}/box.hlsl" 0 kShadowPlain "${fx}/shadow.hlsl" 0 kShadowBlend "${fx}/shadow.hlsl" 1
    kShadowLast "${fx}/shadow.hlsl" 2 kShadowWater "${fx}/shadow.hlsl" 3 kAoBlur "${fx}/aoblur.hlsl" 0
    kView "${fx}/view.hlsl" 0 kExposure "${fx}/exposure.hlsl" 0 kMotionView "${fx}/motion_view.hlsl" 0
    kTemporal "${fx}/temporal.hlsl" 0 kTemporalLight "${fx}/temporal_light.hlsl" 0 kTemporalGlow "${fx}/temporal_light.hlsl" 1 kCopy "${fx}/copy.hlsl" 0 kWas "${fx}/was.hlsl" 0 kMovers "${fx}/was.hlsl" 1 kDepthUp "${fx}/depth_up.hlsl" 0 kWheelVertex "${fx}/wheels.hlsl" 0 kWheelAlone "${fx}/wheels.hlsl" 1 kWheelShort "${fx}/wheels.hlsl" 2 kWheelLong "${fx}/wheels.hlsl" 3 kTreadShort "${fx}/wheels.hlsl" 4 kTreadLong "${fx}/wheels.hlsl" 5 kWheelGaps "${fx}/wheels.hlsl" 6
    kContact "${fx}/contact.hlsl" 0 kContactBlur "${fx}/contact.hlsl" 1 kContactWay "${fx}/contact.hlsl" 2 kContactOff "${fx}/contact.hlsl" 3 kContactOn "${fx}/contact.hlsl" 4 kContactBelow "${fx}/contact.hlsl" 10 kContactGround "${fx}/contact.hlsl" 11 kContactFound "${fx}/contact.hlsl" 9 kContactHid "${fx}/contact.hlsl" 14 kContactSun "${fx}/contact.hlsl" 5 kContactMoving "${fx}/contact.hlsl" 6 kContactMask "${fx}/contact.hlsl" 7 kContactLeft "${fx}/contact.hlsl" 8 kContactEarly "${fx}/contact.hlsl" 12 kOverlayPut "${fx}/contact.hlsl" 13 kOverlayAll "${fx}/overlay.hlsl" 0
    kHdrCurve "${fx}/hdr_curve.hlsl" 0 kHdrPicture "${fx}/hdr_interface.hlsl" 0 kHdrFlat "${fx}/hdr_interface.hlsl" 1
    kHdrOut "${fx}/hdr_out.hlsl" 0 kHdrView "${fx}/hdr_out.hlsl" 1 kHdrMeasure "${fx}/hdr_out.hlsl" 2 kHdrMeasure2 "${fx}/hdr_out.hlsl" 3
    kHdrTest "${fx}/hdr_out.hlsl" 4 kHdrToScrgb "${fx}/hdr_out.hlsl" 5 kHdrPortal "${fx}/hdr_portal.hlsl" 0
  COMMAND ${CMAKE_COMMAND} -E rename generated/shaders.tmp generated/shaders.h
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  DEPENDS compile_shader "${fx}/box.hlsl" "${fx}/shadow.hlsl" "${fx}/aoblur.hlsl" "${fx}/view.hlsl" "${fx}/exposure.hlsl" "${fx}/motion_view.hlsl"
    "${fx}/temporal.hlsl" "${fx}/temporal_light.hlsl" "${fx}/copy.hlsl" "${fx}/was.hlsl" "${fx}/depth_up.hlsl" "${fx}/wheels.hlsl" "${fx}/contact.hlsl" "${fx}/overlay.hlsl"
    "${fx}/hdr_curve.hlsl" "${fx}/hdr_interface.hlsl" "${fx}/hdr_out.hlsl" "${fx}/hdr_portal.hlsl"
  COMMENT "Compiling the fix's shaders"
  VERBATIM)

# Third-party libraries and the files built into the exe.
include(cmake/deps.cmake)
# SDL's controller table, for core/pad_identity.cpp.
foreach(t tl_core fix)
  target_include_directories(${t} SYSTEM PRIVATE "${sdl3_SOURCE_DIR}/src")
endforeach()
include(cmake/embed_assets.cmake)
tl_embed_assets("${CMAKE_BINARY_DIR}/generated/assets.cpp")

# As shown to the player and in the zip's name: "0.7", or "0.7.1" for a hotfix.
set(TL_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
if(PROJECT_VERSION_PATCH GREATER 0)
  string(APPEND TL_VERSION ".${PROJECT_VERSION_PATCH}")
endif()
# A test build says so everywhere the version shows, the logs and the zip's name too: -DTL_LABEL="hook test". Updates go by
# the number alone.
set(TL_LABEL "" CACHE STRING "Added to the version shown, for a test build")
if(TL_LABEL)
  string(APPEND TL_VERSION " ${TL_LABEL}")
endif()
string(REPLACE " " "-" tl_zip_version "${TL_VERSION}")

target_compile_definitions(fix PRIVATE TL_VERSION="${TL_VERSION}")

# Win32 layer and the launcher's own logic (profile, launch).
add_library(tl_win STATIC
  src/platform/win.cpp
  src/platform/paths.cpp
  src/platform/display.cpp
  src/platform/language.cpp
  src/platform/log.cpp
  src/platform/process.cpp
  src/platform/system_info.cpp
  src/platform/controllers.cpp
  src/platform/steam_pads.cpp
  src/platform/steam_input.cpp
  src/platform/picture_file.cpp
  src/platform/xinput_slots.cpp
  src/platform/crash.cpp
  src/platform/event_log.cpp
  src/app/profile.cpp
  src/app/fix_install.cpp
  src/app/steam_controls.cpp
  src/fix/content_id.cpp
  src/fix/table_changes.cpp
  src/platform/download.cpp
  src/assets/embedded.cpp
  "${CMAKE_BINARY_DIR}/generated/assets.cpp")
target_include_directories(tl_win PUBLIC src)
target_compile_definitions(tl_win PUBLIC UNICODE _UNICODE TL_VERSION="${TL_VERSION}" TL_VERSION_FULL="${PROJECT_VERSION}")
target_compile_options(tl_win PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(tl_win PUBLIC tl_core tl_freetype winhttp version shell32 advapi32 ole32 oleaut32 wbemuuid)

# The Avatar and Mii racers, converted from the user's own Xbox 360 disc (docs/PLAN.md §6).
# SSE2 doubles without fused multiply-add, so the arithmetic rounds as the reference tools do.
add_library(tl_racers STATIC
  src/racers/archives.cpp
  src/racers/unpack.cpp
  src/racers/miku.cpp
  src/racers/spc.cpp
  src/racers/convert_nodes.cpp
  src/racers/convert_tex.cpp
  src/racers/convert_mat.cpp
  src/racers/convert_model.cpp
  src/racers/miihead.cpp
  src/racers/convert_pkg.cpp
  src/racers/install.cpp)
target_compile_options(tl_racers PRIVATE -Wall -Wextra -Wshadow -msse2 -mfpmath=sse -mstackrealign -ffp-contract=off)
target_link_libraries(tl_racers PUBLIC tl_win)

# Getting the game folder in order, and starting the game.
add_library(tl_launch STATIC src/app/setup.cpp src/app/user_files.cpp src/app/dlss_download.cpp src/launch/game_launcher.cpp)
target_compile_options(tl_launch PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(tl_launch PUBLIC tl_racers)

# The window: SDL3, Dear ImGui's draw lists, libwebp for the art.
add_library(tl_ui STATIC
  src/ui/app.cpp
  src/ui/art.cpp
  src/ui/fonts.cpp
  src/ui/glyphs.cpp
  src/ui/icons.cpp
  src/ui/nav.cpp
  src/ui/painter.cpp
  src/ui/pads.cpp
  src/ui/screen_bindings.cpp
  src/ui/screen_controls.cpp
  src/ui/screen_display.cpp
  src/ui/screen_fixes.cpp
  src/ui/screen_main.cpp
  src/ui/screen_mods.cpp
  src/ui/screen_notice.cpp
  src/ui/screen_quality.cpp
  src/ui/screen_settings.cpp
  src/ui/theme.cpp
  src/ui/ui.cpp
  src/ui/viewport.cpp
  src/ui/widgets.cpp
  src/ui/worker.cpp)
target_compile_options(tl_ui PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(tl_ui PUBLIC tl_launch tl_imgui webpdecoder SDL3::SDL3-static)

add_executable(Launcher WIN32 src/app/main.cpp src/app/report.cpp src/support/nothrow.cpp)
target_compile_options(Launcher PRIVATE -Wall -Wextra)
target_link_options(Launcher PRIVATE -municode)
target_link_libraries(Launcher PRIVATE tl_ui)

# LauncherArt.pak, SEGA's art, beside the exe (never inside it). The repository carries the
# ready-made pack, committed by the project owner. Without it, the pack is built from art/
# where that folder and the packer exist (both are kept out of the repository).
set(tl_pak "${CMAKE_BINARY_DIR}/LauncherArt.pak")
set(tl_logo "${CMAKE_SOURCE_DIR}/art/logo.webp")
set(tl_racer "${CMAKE_SOURCE_DIR}/art/Sonic_asrt_racer_main_image.webp")
set(tl_packer "${CMAKE_SOURCE_DIR}/tools/assets/make_artpak.py")
set(tl_have_pak ON)
if(EXISTS "${CMAKE_SOURCE_DIR}/LauncherArt.pak")
  add_custom_command(OUTPUT "${tl_pak}"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/LauncherArt.pak" "${tl_pak}"
    DEPENDS "${CMAKE_SOURCE_DIR}/LauncherArt.pak"
    COMMENT "Copying LauncherArt.pak")
elseif(EXISTS "${tl_logo}" AND EXISTS "${tl_racer}" AND EXISTS "${tl_packer}")
  add_custom_command(OUTPUT "${tl_pak}"
    COMMAND Python3::Interpreter -I "${tl_packer}" "${tl_pak}" "logo.webp=${tl_logo}" "racer.webp=${tl_racer}"
    DEPENDS "${tl_packer}" "${tl_logo}" "${tl_racer}"
    COMMENT "Packing LauncherArt.pak")
else()
  set(tl_have_pak OFF)
  message(STATUS "No LauncherArt.pak: building without it, and without the release zip")
endif()

# The release: TransformedPatch-<version>.zip, extracted whole into the game folder, over an older version too.
# Release builds make it every time, other builds on request (--target release_zip).
# - Launcher.exe and LauncherArt.pak. The exe carries everything of the patch's own and installs it, so none of that is
#   beside it here: TransformedFix.ini above all, which would overwrite the player's settings.
# - dxvk/: DXVK, for Windows.
# - upscalers/: AMD's FSR, unmodified. (Without its frame generation, which players aren't offered. Nvidia's DLSS is
#   downloaded by the launcher.)
if(tl_have_pak)
  add_custom_target(artpak ALL DEPENDS "${tl_pak}")
  set(tl_pkg "${CMAKE_BINARY_DIR}/package")
  set(tl_zip "${CMAKE_BINARY_DIR}/TransformedPatch-${tl_zip_version}.zip")
  set(tl_zip_files "$<TARGET_FILE_NAME:Launcher>" LauncherArt.pak dxvk/d3d9.dll dxvk/LICENSE.txt)
  set(tl_zip_from "${CMAKE_SOURCE_DIR}/licenses/DXVK.txt" "${TL_DXVK_D3D9}")
  set(tl_zip_copy
    COMMAND ${CMAKE_COMMAND} -E copy "${TL_DXVK_D3D9}" "${tl_pkg}/dxvk/d3d9.dll"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/licenses/DXVK.txt" "${tl_pkg}/dxvk/LICENSE.txt")
  if(TL_UPSCALER_SDKS)
    set(tl_fsr "${TL_UPSCALER_SDKS}/fsr")
    list(APPEND tl_zip_files upscalers/amd_fidelityfx_loader_vk.dll upscalers/amd_fidelityfx_upscaler_vk.dll
      upscalers/LICENSE-AMD-FidelityFX.md)
    list(APPEND tl_zip_from "${tl_fsr}/signedbin/amd_fidelityfx_loader_vk.dll"
      "${tl_fsr}/signedbin/amd_fidelityfx_upscaler_vk.dll" "${tl_fsr}/docs/license.md")
    list(APPEND tl_zip_copy
      COMMAND ${CMAKE_COMMAND} -E copy "${tl_fsr}/signedbin/amd_fidelityfx_loader_vk.dll"
        "${tl_fsr}/signedbin/amd_fidelityfx_upscaler_vk.dll" "${tl_pkg}/upscalers/"
      COMMAND ${CMAKE_COMMAND} -E copy "${tl_fsr}/docs/license.md" "${tl_pkg}/upscalers/LICENSE-AMD-FidelityFX.md")
  else()
    message(STATUS "No TL_UPSCALER_SDKS: building without FSR and DLSS")
  endif()
  add_custom_command(OUTPUT "${tl_zip}"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${tl_pkg}" "${tl_zip}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${tl_pkg}/dxvk" "${tl_pkg}/upscalers"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:Launcher>" "${tl_pak}" "${tl_pkg}/"
    ${tl_zip_copy}
    COMMAND ${CMAKE_COMMAND} -E chdir "${tl_pkg}" ${CMAKE_COMMAND} -E tar cf "${tl_zip}" --format=zip -- ${tl_zip_files}
    DEPENDS Launcher "${tl_pak}" ${tl_zip_from}
    COMMENT "Zipping TransformedPatch-${tl_zip_version}.zip"
    VERBATIM)
  if(CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
    add_custom_target(release_zip ALL DEPENDS "${tl_zip}")
  else()
    add_custom_target(release_zip DEPENDS "${tl_zip}")
  endif()
endif()

# Tests: a console exe run by CTest (under Wine when cross-compiling). They are kept out of
# the repository, so they build only where tests/ exists.
include(CTest)
if(BUILD_TESTING AND EXISTS "${CMAKE_SOURCE_DIR}/tests/test_main.cpp")
  add_executable(tl_tests
    tests/test_main.cpp
    tests/test_guid.cpp
    tests/test_game_settings.cpp
    tests/test_controller_config.cpp
    tests/test_binder.cpp
    tests/test_pad_slots.cpp
    tests/test_first_run.cpp
    tests/test_ini.cpp
    tests/test_options.cpp
    tests/test_patch_settings.cpp
    tests/test_steam_layout.cpp
    tests/test_tilt.cpp
    tests/test_ui_logic.cpp
    tests/test_racers.cpp
    tests/test_fix_install.cpp
    tests/test_user_files.cpp
    tests/test_quality.cpp
    tests/test_content_id.cpp
    tests/test_launch_check.cpp
    tests/test_event_note.cpp
    tests/test_upscaler_trial.cpp
    tests/test_compatibility.cpp
    src/ui/icons.cpp
    src/ui/nav.cpp
    src/ui/viewport.cpp)
  target_link_libraries(tl_tests PRIVATE tl_launch)
  target_compile_options(tl_tests PRIVATE -Wall -Wextra)
  # The racer code's inline maths, as tl_racers builds it.
  set_source_files_properties(tests/test_racers.cpp PROPERTIES
    COMPILE_OPTIONS "-msse2;-mfpmath=sse;-mstackrealign;-ffp-contract=off")
  file(COPY tests/data/ DESTINATION "${CMAKE_BINARY_DIR}/test-data")
  add_test(NAME core COMMAND tl_tests WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

  # Developer check, not run by CTest: converts the racers from a disc image for comparing
  # with the reference tools' output. Needs the image, so it never runs unattended.
  add_executable(racers_tool tests/racers_tool.cpp)
  target_link_libraries(racers_tool PRIVATE tl_launch)
  target_link_options(racers_tool PRIVATE -municode)

  # End to end: Launcher.exe's commands against a stand-in for the game.
  add_executable(fake_game tests/fake_game.cpp)
  target_compile_definitions(fake_game PRIVATE UNICODE _UNICODE)
  target_link_options(fake_game PRIVATE -municode)
  add_test(NAME cli COMMAND "${CMAKE_COMMAND}"
    -DLAUNCHER=$<TARGET_FILE:Launcher> -DFAKE_GAME=$<TARGET_FILE:fake_game>
    -DRUNNER=${CMAKE_SOURCE_DIR}/tools/wine-run.sh -DWORK=${CMAKE_BINARY_DIR}/cli-test
    -P "${CMAKE_SOURCE_DIR}/tests/cli_test.cmake")

  # Every file the code writes goes where docs/PLACEMENT.md says.
  if(EXISTS "${CMAKE_SOURCE_DIR}/tests/placement_test.sh")
    add_test(NAME placement COMMAND "${CMAKE_SOURCE_DIR}/tests/placement_test.sh")
  endif()
endif()
