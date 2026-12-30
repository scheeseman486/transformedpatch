# TransformedUpscaler.exe, the 64-bit program that runs FSR and DLSS for the game. The rest of the project is 32-bit, so
# this has a compiler of its own. Nvidia's library is made with Microsoft's: GNU ld loses parts of it, LLVM's ld doesn't.
find_program(TL_CXX64 x86_64-w64-mingw32-g++ REQUIRED)
find_program(TL_LLD ld.lld REQUIRED)
set(up "${CMAKE_SOURCE_DIR}/src/upscaler")
set(up_flags -O2 -std=c++20 -fno-exceptions -fno-threadsafe-statics -Wall -Wextra -Wno-missing-field-initializers
  -isystem "${TL_UPSCALER_SDKS}/include" -isystem "${TL_UPSCALER_SDKS}/fsr" -isystem "${TL_UPSCALER_SDKS}/dlss/include")
set(up_objects)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/upscaler")
foreach(f main device vk trace fsr dlss msvc)
  set(o "${CMAKE_BINARY_DIR}/upscaler/${f}.o")
  add_custom_command(OUTPUT "${o}"
    COMMAND "${TL_CXX64}" ${up_flags} -c "${up}/${f}.cpp" -o "${o}"
    DEPENDS "${up}/${f}.cpp" "${up}/vk.h" "${up}/link.h" "${up}/vendor.h" "${up}/device.h" "${up}/trace.h" "${CMAKE_SOURCE_DIR}/src/fix/user_folder.h"
    COMMENT "Compiling ${f}.cpp for 64-bit"
    VERBATIM)
  list(APPEND up_objects "${o}")
endforeach()
set(tl_upscaler "${CMAKE_BINARY_DIR}/upscaler/TransformedUpscaler.exe")
add_custom_command(OUTPUT "${tl_upscaler}"
  COMMAND "${TL_CXX64}" -mwindows -static -s -fuse-ld=lld
    -Wl,-Xlink=-nodefaultlib:libcmt,-Xlink=-nodefaultlib:libcpmt,-Xlink=-nodefaultlib:oldnames # Microsoft's runtime; msvc.cpp stands in
    ${up_objects} "${TL_UPSCALER_SDKS}/dlss/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib"
    -lcrypt32 -lwintrust -lversion -lshlwapi -lsetupapi -lcfgmgr32 -ldxgi -ladvapi32 -o "${tl_upscaler}"
  DEPENDS ${up_objects}
  COMMENT "Linking TransformedUpscaler.exe"
  VERBATIM)
add_custom_target(upscaler ALL DEPENDS "${tl_upscaler}")
