# Fonts, PlayStation glyphs, the controller database, the grid plugin, Transformed Fix and every licence text, built
# into the exe as zlib streams by tools/assets/embed.py. The project's own licence comes first in the list,
# then licenses/*.txt in name order, each named after its file.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

function(tl_embed_assets out)
  set(args)
  set(deps "${CMAKE_SOURCE_DIR}/tools/assets/embed.py")
  file(GLOB fonts CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/fonts/*.ttf")
  list(SORT fonts)
  foreach(f IN LISTS fonts)
    cmake_path(GET f FILENAME n)
    list(APPEND args --asset "fonts/${n}" "${f}")
  endforeach()
  list(APPEND fonts "${CMAKE_SOURCE_DIR}/assets/gamecontrollerdb-windows.txt")
  list(APPEND args --asset gamecontrollerdb.txt "${CMAKE_SOURCE_DIR}/assets/gamecontrollerdb-windows.txt")
  list(APPEND deps ${fonts})
  file(GLOB glyphs CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/glyphs/*.webp")
  list(SORT glyphs)
  foreach(f IN LISTS glyphs)
    cmake_path(GET f FILENAME n)
    list(APPEND args --asset "glyphs/${n}" "${f}")
  endforeach()
  list(APPEND deps ${glyphs})
  # The character grid plugin, a build output.
  list(APPEND args --asset gridext.asi "$<TARGET_FILE:gridext>")
  list(APPEND deps gridext)
  # Transformed Fix, as the launcher installs it beside the game (src/app/fix_install.cpp).
  # DXVK, FSR and DLSS aren't among them: the release zip brings the first two, the launcher downloads DLSS on request,
  # and users may supply their own.
  set(fa "${CMAKE_SOURCE_DIR}/assets/fix")
  list(APPEND args --asset fix/d3d9.dll "$<TARGET_FILE:fix_loader>"
                   --asset fix/TransformedFix.asi "$<TARGET_FILE:fix>"
                   --asset fix/TransformedFix.ini "${fa}/TransformedFix.ini"
                   --asset fix/TransformedFix.txt "${fa}/TransformedFix.txt")
  list(APPEND deps fix_loader fix "${fa}/TransformedFix.ini" "${fa}/TransformedFix.txt")
  # The helper that runs FSR and DLSS, if this build has it (cmake/upscaler.cmake).
  if(TL_UPSCALER_SDKS)
    list(APPEND args --asset fix/TransformedUpscaler.exe "${tl_upscaler}")
    list(APPEND deps upscaler "${tl_upscaler}")
  endif()

  list(APPEND args --license "Transformed Patch" "${CMAKE_SOURCE_DIR}/LICENSE")
  list(APPEND deps "${CMAKE_SOURCE_DIR}/LICENSE")
  file(GLOB lics CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/licenses/*.txt")
  list(SORT lics CASE INSENSITIVE)
  foreach(f IN LISTS lics)
    cmake_path(GET f STEM n)
    list(APPEND args --license "${n}" "${f}")
  endforeach()
  list(APPEND deps ${lics})

  add_custom_command(OUTPUT "${out}"
    COMMAND Python3::Interpreter -I "${CMAKE_SOURCE_DIR}/tools/assets/embed.py" "${out}" ${args}
    DEPENDS ${deps}
    COMMENT "Packing fonts, controller database, grid plugin, fix and licences"
    VERBATIM)
endfunction()
