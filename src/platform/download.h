#pragma once
// Downloads one file over HTTPS (WinHTTP) and checks its size and SHA-256.

#include <cstdint>
#include <functional>
#include <string>

namespace tl {

struct DownloadSpec {
    const wchar_t* host;
    const wchar_t* path;
    std::uint64_t size;
    const char* sha256;  // lower-case hex
};

enum class DownloadResult {
    Ok,
    Cancelled,
    NoConnection,  // no answer, or it broke off
    Refused,       // the site answered with an error
    Changed,       // not the file it should be
    CantWrite,
};

// `step` gets the bytes so far, a few times a second or more, and returns false to stop.
// Redirects are followed, never from HTTPS to HTTP. For a worker thread. A file that isn't
// complete and right is deleted.
DownloadResult download(const DownloadSpec& spec, const std::wstring& to, const std::function<bool(std::uint64_t)>& step);

// The SHA-256 of a file in lower-case hex, or "" if it can't be read or `step` (as above) stops it.
std::string sha256File(const std::wstring& path, const std::function<bool(std::uint64_t)>& step = {});

} // namespace tl
