#include "platform/picture_file.h"

#include "platform/win.h"

#include <cstring>

namespace tl {

namespace {

// The few functions of GDI+ that are needed, from the DLL: its headers are C++ wrappers over them.
struct Startup { std::uint32_t version = 1; void* debug = nullptr; BOOL noThread = FALSE, noCodecs = FALSE; };
struct Bits { UINT w, h; INT stride; INT format; void* scan; UINT_PTR reserved; };
struct Box { INT x, y, w, h; };
constexpr INT kBgra = 0x26200a;  // PixelFormat32bppARGB
constexpr UINT kRead = 1;

struct Gdi {
    int(WINAPI* open)(const WCHAR*, void**) = nullptr;
    int(WINAPI* close)(void*) = nullptr;
    int(WINAPI* width)(void*, UINT*) = nullptr;
    int(WINAPI* height)(void*, UINT*) = nullptr;
    int(WINAPI* lock)(void*, const Box*, UINT, INT, Bits*) = nullptr;
    int(WINAPI* unlock)(void*, Bits*) = nullptr;
    bool ok = false;

    Gdi() {
        const HMODULE m = LoadLibraryW(L"gdiplus.dll");
        if (!m)
            return;
        const auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)));
            return f != nullptr;
        };
        int(WINAPI* start)(ULONG_PTR*, const Startup*, void*) = nullptr;
        ULONG_PTR token = 0;
        const Startup how;
        ok = get(start, "GdiplusStartup") && get(open, "GdipCreateBitmapFromFile") && get(close, "GdipDisposeImage") &&
             get(width, "GdipGetImageWidth") && get(height, "GdipGetImageHeight") && get(lock, "GdipBitmapLockBits") &&
             get(unlock, "GdipBitmapUnlockBits") && start(&token, &how, nullptr) == 0;
    }
};

} // namespace

PictureFile readPicture(const std::string& path) {
    static const Gdi gdi;  // stays loaded
    PictureFile out;
    void* image = nullptr;
    wchar_t wide[1024];
    if (!gdi.ok || path.empty() || !MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide, 1024) || gdi.open(wide, &image) != 0)
        return out;
    UINT w = 0, h = 0;
    Bits bits{};
    if (gdi.width(image, &w) == 0 && gdi.height(image, &h) == 0 && w && h && w <= 1024 && h <= 1024) {
        const Box all{0, 0, static_cast<INT>(w), static_cast<INT>(h)};
        if (gdi.lock(image, &all, kRead, kBgra, &bits) == 0) {
            out.w = static_cast<int>(w);
            out.h = static_cast<int>(h);
            out.bgra.resize(std::size_t{w} * h * 4);
            for (UINT y = 0; y < h; ++y)
                std::memcpy(out.bgra.data() + std::size_t{y} * w * 4, static_cast<const std::uint8_t*>(bits.scan) + static_cast<std::ptrdiff_t>(y) * bits.stride, std::size_t{w} * 4);
            gdi.unlock(image, &bits);
        }
    }
    gdi.close(image);
    return out;
}

} // namespace tl
