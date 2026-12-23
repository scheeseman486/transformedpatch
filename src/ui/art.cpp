#include "ui/art.h"

#include "platform/log.h"
#include "platform/win.h"

#include <SDL3/SDL.h>
#include <webp/decode.h>

#include <cmath>
#include <cstring>

namespace tl::ui {

namespace {

std::uint32_t le32(const char* p) {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

const char* const kNames[] = {"logo.webp", "racer.webp"};

} // namespace

bool ArtPack::load(const std::wstring& path) {
    if (!win::readFile(path, data_))
        return false;
    const std::size_t n = data_.size();
    if (n < 12 || std::memcmp(data_.data(), "TLAP", 4) != 0 || le32(data_.data() + 4) != 1) {
        data_.clear();
        return false;
    }
    const std::uint32_t count = le32(data_.data() + 8);
    std::size_t pos = 12;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 4 > n)
            break;
        const std::uint32_t len = le32(data_.data() + pos);
        if (pos + 4 + len + 8 > n)
            break;
        std::string name(data_.data() + pos + 4, len);
        pos += 4 + len;
        const std::uint32_t off = le32(data_.data() + pos), size = le32(data_.data() + pos + 4);
        pos += 8;
        if (static_cast<std::size_t>(off) + size <= n)
            entries_[name] = std::string_view(data_.data() + off, size);
    }
    return !entries_.empty();
}

std::string_view ArtPack::entry(std::string_view name) const {
    const auto it = entries_.find(name);
    return it == entries_.end() ? std::string_view{} : it->second;
}

std::string decodeWebp(std::string_view webp, int w, int h) {
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config) || w <= 0 || h <= 0)
        return {};
    std::string pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, '\0');
    config.options.use_scaling = 1;
    config.options.scaled_width = w;
    config.options.scaled_height = h;
    config.output.colorspace = MODE_rgbA;  // premultiplied, so scaling doesn't darken edges
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = reinterpret_cast<std::uint8_t*>(pixels.data());
    config.output.u.RGBA.stride = w * 4;
    config.output.u.RGBA.size = pixels.size();
    const VP8StatusCode st =
        WebPDecode(reinterpret_cast<const std::uint8_t*>(webp.data()), webp.size(), &config);
    WebPFreeDecBuffer(&config.output);
    return st == VP8_STATUS_OK ? pixels : std::string{};
}

SDL_Texture* premultipliedTexture(SDL_Renderer* r, int w, int h, const std::string& pixels) {
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t)
        return nullptr;
    SDL_UpdateTexture(t, nullptr, pixels.data(), w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
}

void ArtImages::init(SDL_Renderer* r, Worker* w, const ArtPack* pack) {
    renderer_ = r;
    worker_ = w;
    for (int i = 0; i < static_cast<int>(Art::Count); ++i) {
        Slot& s = slots_[i];
        s.webp = pack ? pack->entry(kNames[i]) : std::string_view{};
        if (!s.webp.empty() &&
            !WebPGetInfo(reinterpret_cast<const std::uint8_t*>(s.webp.data()), s.webp.size(), &s.srcW, &s.srcH))
            s.webp = {};
    }
}

void ArtImages::shutdown() {
    for (Slot& s : slots_)
        if (s.tex) {
            SDL_DestroyTexture(s.tex);
            s.tex = nullptr;
        }
}

bool ArtImages::available(Art a) const {
    return !slots_[static_cast<int>(a)].webp.empty();
}

float ArtImages::aspect(Art a) const {
    const Slot& s = slots_[static_cast<int>(a)];
    return s.srcW ? static_cast<float>(s.srcH) / static_cast<float>(s.srcW) : 0.5f;
}

void ArtImages::upload(Art a, int w, int h, std::string pixels) {
    Slot& s = slots_[static_cast<int>(a)];
    if (s.pending == w)
        s.pending = 0;
    if (pixels.empty())
        return;
    SDL_Texture* t = premultipliedTexture(renderer_, w, h, pixels);
    if (!t)
        return;
    if (s.tex)
        SDL_DestroyTexture(s.tex);
    s.tex = t;
    s.texW = w;
}

SDL_Texture* ArtImages::get(Art a, int pxW) {
    Slot& s = slots_[static_cast<int>(a)];
    if (s.webp.empty() || pxW <= 0)
        return nullptr;
    pxW = std::min(pxW, 8192);
    const int h = std::max(1, static_cast<int>(std::lround(static_cast<double>(pxW) * s.srcH / s.srcW)));
    if (s.texW != pxW && sync_) {
        upload(a, pxW, h, decodeWebp(s.webp, pxW, h));
    } else if (s.texW != pxW && s.pending != pxW && worker_) {
        s.pending = pxW;
        const std::string_view webp = s.webp;
        Worker* w = worker_;
        w->post([this, a, webp, pxW, h, w] {
            std::string px = decodeWebp(webp, pxW, h);
            w->toMain([this, a, pxW, h, px = std::move(px)]() mutable { upload(a, pxW, h, std::move(px)); });
        });
    }
    return s.tex;
}

} // namespace tl::ui
