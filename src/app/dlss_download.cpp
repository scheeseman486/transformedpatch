#include "app/dlss_download.h"

#include "platform/download.h"
#include "platform/win.h"

namespace tl {

namespace {
// The release the helper is built with (cmake/upscaler.cmake), unmodified.
const DownloadSpec kDlss{L"raw.githubusercontent.com", L"/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll", 58956912,
                         "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e"};
} // namespace

std::string installDlss(const std::wstring& dir, racers::ImportProgress& progress) {
    constexpr const char* kCantWrite = "The game folder can't be written to.";
    if (!win::ensureDir(dir))
        return kCantWrite;
    const std::wstring to = dir + L"\\nvngx_dlss.dll", part = to + L".download";
    const auto step = [&](std::uint64_t n) {
        progress.set(static_cast<float>(static_cast<double>(n) / static_cast<double>(kDlss.size)));
        return !progress.cancel.load();
    };
    progress.downloading = true;
    DownloadResult r = download(kDlss, part, step);
    if (r == DownloadResult::NoConnection && !progress.cancel.load())
        r = download(kDlss, part, step);  // once more: connections break off
    switch (r) {
    case DownloadResult::Ok: break;
    case DownloadResult::Cancelled: return racers::kCancelled;
    case DownloadResult::NoConnection: return progress.done.load() > 0 ? "The download broke off." : "GitHub can't be reached.";
    case DownloadResult::Refused: return "GitHub didn't offer the download.";
    case DownloadResult::Changed: return "The file isn't the one it should be.";
    case DownloadResult::CantWrite: return kCantWrite;
    }
    if (!MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(part.c_str());
        return kCantWrite;
    }
    return "";
}

} // namespace tl
