#include "hdr.h"

#include <math.h>
#include <stdio.h>
#include <algorithm>

namespace hdr {

// DXVK's door, as in its d3d9_interfaces.h. Not in the unnamed namespace: there the compiler sees that nothing here implements
// it and takes every call for a mistake.
struct OutputDesc { float red[2], green[2], blue[2], white[2], least, most, mostAll; };
struct Metadata { // VkHdrMetadataEXT
    int type;
    const void* next;
    float red[2], green[2], blue[2], white[2], most, least, mostContent, mostAverage;
};
struct SwapchainExt : IUnknown {
    virtual BOOL STDMETHODCALLTYPE CheckColorSpaceSupport(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetColorSpace(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetHDRMetaData(const Metadata*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentOutputDesc(OutputDesc*) = 0;
    virtual void STDMETHODCALLTYPE UnlockAdditionalFormats() = 0;
};

namespace {

constexpr GUID kSwapchainExt = {0x13776e93, 0x4aa9, 0x430a, {0xa4, 0xec, 0xfe, 0x9e, 0x28, 0x11, 0x81, 0xd5}};
constexpr int kSrgb = 0, kHdr10 = 1000104008; // VkColorSpaceKHR

SwapchainExt* door(IDirect3DDevice9* dev) {
    IDirect3DSwapChain9* chain = nullptr;
    SwapchainExt* ext = nullptr;
    if (FAILED(dev->GetSwapChain(0, &chain))) return nullptr;
    if (FAILED(chain->QueryInterface(kSwapchainExt, reinterpret_cast<void**>(&ext)))) ext = nullptr;
    chain->Release();
    return ext;
}

} // namespace

Screen ask(IDirect3DDevice9* dev) {
    Screen s;
    SwapchainExt* ext = door(dev);
    if (!ext) return s;
    s.takes = ext->CheckColorSpaceSupport(kHdr10);
    OutputDesc d{};
    // 1499 and 799 are what DXVK says when the screen gives no numbers.
    if (SUCCEEDED(ext->GetCurrentOutputDesc(&d)) && d.most >= 300 && d.most <= 10000 && !(d.most == 1499 && d.mostAll == 799)) s.peak = d.most;
    ext->Release();
    return s;
}

bool start(IDirect3DDevice9* dev, const Levels& l) {
    SwapchainExt* ext = door(dev);
    if (!ext) return false;
    const Metadata m = {1000105000, nullptr, {.708f, .292f}, {.170f, .797f}, {.131f, .046f}, {.3127f, .3290f}, l.peak, 0.001f, l.peak, std::max(l.scene, l.menus)};
    const bool ok = SUCCEEDED(ext->SetColorSpace(kHdr10)) && SUCCEEDED(ext->SetHDRMetaData(&m));
    ext->Release();
    return ok;
}

void stop(IDirect3DDevice9* dev) {
    if (SwapchainExt* ext = door(dev)) {
        ext->SetColorSpace(kSrgb);
        ext->Release();
    }
}

void curve(const float (&game)[12][4], const Levels& l, float (&ours)[8]) {
    // The game's curve: y = ((x (A x + CB) + DE) / (x (A x + B) + DF) - E/F) / white. Where does it reach the pivot, half of
    // its own white, and how steep is it there?
    constexpr double kPivot = 0.5;
    const auto c = [&](int reg) { return game[reg - 37]; };
    const double A = c(43)[0], B = c(43)[1], CB = c(37)[0], DE = c(37)[1], DF = c(37)[2], EF = c(37)[3], white = 0.001 + c(44)[2];
    const double t = kPivot * white + EF, qa = A * (1 - t), qb = CB - t * B, qc = DE - t * DF, d = qb * qb - 4 * qa * qc;
    double x = -1, slope = 0;
    if (fabs(qa) < 1e-9) x = qb ? -qc / qb : -1;
    else if (d >= 0) x = (-qb + sqrt(d)) / (2 * qa);
    if (x > 0) {
        const double top = x * (A * x + CB) + DE, under = x * (A * x + B) + DF;
        slope = ((2 * A * x + CB) * under - top * (2 * A * x + B)) / (under * under) / white;
    }
    const bool fits = x > 0 && slope > 0 && isfinite(x) && isfinite(slope); // otherwise the game's curve as it is
    const double most = std::max(l.peak / l.scene, 1.f), knee = std::min(std::max(kPivot, .6 * most), most * .9), room = most - knee;
    const double out[8] = {fits ? x : 1e9, kPivot, fits ? slope : 0, l.scene / l.menus, knee, room, 1 / room, 0};
    for (int i = 0; i < 8; i++) ours[i] = float(out[i]);
}

// ---------------------------------------------------------------- the brightness view's scale

namespace {
IDirect3DTexture9* g_panel;
}

IDirect3DTexture9* panel(IDirect3DDevice9* dev, const Levels& l, int w, int h, float zoom, float average, float highest) {
    const auto z = [zoom](int n) { return int(lroundf(n * zoom)); };
    static float drawn[5];
    static int tick;
    const float now[5] = {l.peak, l.scene, l.menus, roundf(average), roundf(highest)};
    if (g_panel && (!memcmp(drawn, now, sizeof now) || ++tick % 15)) return g_panel; // numbers people can read
    if (!g_panel && FAILED(dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &g_panel, nullptr))) return g_panel = nullptr;
    memcpy(drawn, now, sizeof now);

    BITMAPINFO bi = {{sizeof bi.bmiHeader, w, -h, 1, 32}};
    DWORD* px = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&px), nullptr, 0);
    HFONT font = CreateFontW(z(-11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Arial");
    if (px) {
        const HGDIOBJ oldBmp = SelectObject(dc, bmp), oldFont = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, 0xffffff);
        const auto text = [&](int x, int y, UINT align, const wchar_t* s) {
            SetTextAlign(dc, align);
            TextOutW(dc, x, y, s, int(wcslen(s)));
        };
        wchar_t s[96];
        swprintf(s, 96, L"average %.0f    highest %.0f nits", average, highest);
        text(z(6), z(2), TA_LEFT, s);
        // As the shader lays it out: from a twentieth of scene white to a little past the peak, in equal ratios.
        const float lo = logf(l.scene * .05f), hi = logf(l.peak * 1.15f);
        const int barTop = z(17), barEnd = z(28);
        int last = -1000;
        const float marks[] = {l.scene * .1f, l.scene * .5f, l.scene, l.scene * 2, l.scene * 4, l.peak};
        for (float n : marks) {
            const int x = int((logf(n) - lo) / (hi - lo) * w);
            if (n > l.peak || x - last < z(34) || (n < l.peak && (logf(l.peak) - lo) / (hi - lo) * w - x < z(34))) continue;
            last = x;
            swprintf(s, 96, L"%.0f", n);
            text(x, barEnd + z(2), TA_CENTER, s);
            RECT r = {x, barTop - z(2), x + z(1), barEnd + z(2)};
            FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        }
        GdiFlush();
        D3DLOCKED_RECT r;
        if (SUCCEEDED(g_panel->LockRect(0, &r, nullptr, 0))) {
            for (int y = 0; y < h; y++) {
                auto out = reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * r.Pitch);
                const bool bar = y >= barTop && y < barEnd;
                for (int x = 0; x < w; x++) { // clear where the shader puts the colours, else on black
                    const DWORD c = px[y * w + x] & 0xffffff;
                    out[x] = bar && !c ? 0 : c | 0xff000000;
                }
            }
            g_panel->UnlockRect(0);
        }
        SelectObject(dc, oldBmp);
        SelectObject(dc, oldFont);
    }
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(dc);
    return g_panel;
}

void release() { frame::drop(g_panel); }

} // namespace hdr
