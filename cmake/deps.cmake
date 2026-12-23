# Third-party libraries, fetched at configure time from pinned release archives and
# checked against their SHA-256. Archives are cached in build/_downloads, shared by every
# preset. Versions and licences: THIRD_PARTY.md.

include(FetchContent)
set(TL_DOWNLOADS "${CMAKE_SOURCE_DIR}/build/_downloads" CACHE PATH "Where dependency archives are cached")

# Downloads `url` once into the shared cache, then declares it for FetchContent.
function(tl_fetch name url sha256)
  cmake_path(GET url FILENAME file)
  if(file MATCHES "^v[0-9]")  # a bare tag archive: name it after the project
    set(file "${name}-${file}")
  endif()
  set(archive "${TL_DOWNLOADS}/${file}")
  if(NOT EXISTS "${archive}")
    message(STATUS "Downloading ${file}")
    file(DOWNLOAD "${url}" "${archive}.part" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS st)
    list(GET st 0 code)
    if(NOT code EQUAL 0)
      file(REMOVE "${archive}.part")
      message(FATAL_ERROR "Download of ${url} failed: ${st}")
    endif()
    file(RENAME "${archive}.part" "${archive}")
  endif()
  FetchContent_Declare(${name} URL "${archive}" URL_HASH SHA256=${sha256} SYSTEM EXCLUDE_FROM_ALL)
endfunction()

tl_fetch(sdl3 https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
  60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
tl_fetch(imgui https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
  ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af)
tl_fetch(freetype https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz
  93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5)
tl_fetch(libwebp https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz
  e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564)
tl_fetch(dxvk https://github.com/doitsujin/dxvk/releases/download/v2.5.1/dxvk-2.5.1.tar.gz
  eb27507e9b1d4aa5439605d241bb97584c13a7589b885a0df5c4da091194d842)

# ---- SDL3: static, with only what the launcher uses (window, events, renderer, gamepads,
# the system's file prompt).
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_DIALOG ON CACHE BOOL "" FORCE)
foreach(opt SDL_TEST_LIBRARY SDL_TESTS SDL_EXAMPLES SDL_INSTALL SDL_UNINSTALL
            SDL_AUDIO SDL_GPU SDL_CAMERA SDL_HAPTIC SDL_POWER SDL_SENSOR SDL_TRAY
            SDL_VULKAN SDL_RENDER_VULKAN SDL_RENDER_GPU SDL_RENDER_D3D SDL_RENDER_D3D12
            SDL_OPENGLES SDL_OFFSCREEN SDL_VIRTUAL_JOYSTICK SDL_HIDAPI_LIBUSB SDL_OPENVR)
  set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
# Kept: OpenGL (used under Wine), D3D11 (Windows), the software renderer with the dummy
# video driver (headless screenshots in tests), DirectInput, XInput, RawInput, WGI, HIDAPI.
FetchContent_MakeAvailable(sdl3)

# ---- FreeType: only TrueType outlines, the smooth rasteriser, the auto-hinter (light
# hinting) and its built-in zlib (for FT_Gzip_Uncompress, which unpacks the fonts).
FetchContent_MakeAvailable(freetype)
set(ft "${freetype_SOURCE_DIR}")
add_library(tl_freetype STATIC
  ${ft}/src/base/ftsystem.c ${ft}/src/base/ftinit.c ${ft}/src/base/ftdebug.c
  ${ft}/src/base/ftbase.c ${ft}/src/base/ftbbox.c ${ft}/src/base/ftsynth.c
  ${ft}/src/base/ftbitmap.c
  ${ft}/src/truetype/truetype.c ${ft}/src/sfnt/sfnt.c ${ft}/src/smooth/smooth.c
  ${ft}/src/autofit/autofit.c ${ft}/src/gzip/ftgzip.c)
target_include_directories(tl_freetype SYSTEM PUBLIC "${ft}/include" "${CMAKE_SOURCE_DIR}/cmake/freetype")
target_compile_definitions(tl_freetype
  PUBLIC "FT_CONFIG_MODULES_H=<tl_ftmodule.h>" "FT_CONFIG_OPTIONS_H=<tl_ftoption.h>"
  PRIVATE FT2_BUILD_LIBRARY)
target_compile_options(tl_freetype PRIVATE -w)

# ---- libwebp: the decoder library only.
foreach(opt WEBP_BUILD_ANIM_UTILS WEBP_BUILD_CWEBP WEBP_BUILD_DWEBP WEBP_BUILD_GIF2WEBP
            WEBP_BUILD_IMG2WEBP WEBP_BUILD_VWEBP WEBP_BUILD_WEBPINFO WEBP_BUILD_LIBWEBPMUX
            WEBP_BUILD_WEBPMUX WEBP_BUILD_EXTRAS WEBP_USE_THREAD WEBP_BUILD_FUZZTEST)
  set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_MakeAvailable(libwebp)
target_compile_options(webpdecode PRIVATE -w)
target_compile_options(webpdspdecode PRIVATE -w)
target_compile_options(webputilsdecode PRIVATE -w)
# Installed, the headers are <webp/decode.h>; in the source tree they're under src/.
target_include_directories(webpdecoder SYSTEM INTERFACE "$<BUILD_INTERFACE:${libwebp_SOURCE_DIR}/src>")

# ---- Dear ImGui with the FreeType loader and the SDL_Renderer backend. The launcher feeds
# input itself, so the SDL3 platform backend isn't built.
FetchContent_MakeAvailable(imgui)
set(ig "${imgui_SOURCE_DIR}")
add_library(tl_imgui STATIC
  ${ig}/imgui.cpp ${ig}/imgui_draw.cpp ${ig}/imgui_tables.cpp ${ig}/imgui_widgets.cpp
  ${ig}/misc/freetype/imgui_freetype.cpp
  ${ig}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(tl_imgui SYSTEM PUBLIC "${ig}" "${ig}/backends" "${ig}/misc/freetype"
  "${CMAKE_SOURCE_DIR}/src/ui/config")
target_compile_definitions(tl_imgui PUBLIC IMGUI_USER_CONFIG="tl_imconfig.h")
target_link_libraries(tl_imgui PUBLIC SDL3::SDL3-static tl_freetype)

# ---- DXVK: only its 32-bit d3d9.dll, which the fix's loader uses on Windows. Nothing is built.
FetchContent_MakeAvailable(dxvk)
set(TL_DXVK_D3D9 "${dxvk_SOURCE_DIR}/x32/d3d9.dll")
