#pragma once
// LauncherArt.pak (docs/PLAN.md §6): SEGA's logo and Sonic render, kept out of the exe.
// The images are WebP; each is decoded on the worker straight to the size it's drawn at
// (libwebp's own scaler), so it's never resampled by the GPU and stays sharp.

#include "ui/worker.h"

#include <map>
#include <string>
#include <string_view>

struct SDL_Renderer;
struct SDL_Texture;

namespace tl::ui {

// The pack's format: "TLAP", u32 version (1), u32 count, then per entry u32 name length,
// the name, u32 offset and u32 size (little-endian), then the data.
class ArtPack {
public:
    bool load(const std::wstring& path);
    bool loaded() const { return !data_.empty(); }
    std::string_view entry(std::string_view name) const;

private:
    std::string data_;
    std::map<std::string, std::string_view, std::less<>> entries_;
};

enum class Art { Logo, Racer, Count };

class ArtImages {
public:
    void init(SDL_Renderer* r, Worker* w, const ArtPack* pack);
    void shutdown();
    bool available(Art a) const;
    float aspect(Art a) const;  // height / width
    // The texture for drawing `a` at `pxW` pixels wide; requests a decode at that size if
    // the current one differs. Null until the first decode lands.
    SDL_Texture* get(Art a, int pxW);
    // While set, get() decodes on the spot: for the first frame, so the art is there when
    // the window appears, and for screenshots.
    void setSynchronous(bool on) { sync_ = on; }

private:
    struct Slot {
        std::string_view webp;
        int srcW = 0, srcH = 0;
        SDL_Texture* tex = nullptr;
        int texW = 0;
        int pending = 0;  // width being decoded
    };
    void upload(Art a, int w, int h, std::string pixels);
    SDL_Renderer* renderer_ = nullptr;
    bool sync_ = false;
    Worker* worker_ = nullptr;
    Slot slots_[static_cast<int>(Art::Count)];
};

// Decodes WebP to premultiplied RGBA at w × h. Empty on failure.
std::string decodeWebp(std::string_view webp, int w, int h);
// A texture of such pixels. Null on failure.
SDL_Texture* premultipliedTexture(SDL_Renderer* r, int w, int h, const std::string& pixels);

} // namespace tl::ui
