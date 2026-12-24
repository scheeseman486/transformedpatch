#include "platform/download.h"

#include "platform/log.h"
#include "platform/win.h"

#include <wincrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <vector>

namespace tl {

namespace {

// SHA-256 from Windows' own crypto.
class Sha256 {
public:
    Sha256() {
        if (CryptAcquireContextW(&prov_, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
            CryptCreateHash(prov_, CALG_SHA_256, 0, 0, &hash_);
    }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    ~Sha256() {
        if (hash_)
            CryptDestroyHash(hash_);
        if (prov_)
            CryptReleaseContext(prov_, 0);
    }
    void add(const void* p, DWORD n) {
        if (!hash_ || !CryptHashData(hash_, static_cast<const BYTE*>(p), n, 0))
            bad_ = true;
    }
    std::string hex() {
        BYTE d[32];
        DWORD n = sizeof d;
        if (bad_ || !hash_ || !CryptGetHashParam(hash_, HP_HASHVAL, d, &n, 0) || n != sizeof d)
            return "";
        std::string s;
        for (BYTE b : d) {
            s += "0123456789abcdef"[b >> 4];
            s += "0123456789abcdef"[b & 15];
        }
        return s;
    }

private:
    HCRYPTPROV prov_ = 0;
    HCRYPTHASH hash_ = 0;
    bool bad_ = false;
};

// WinHTTP calls back from its own threads until it reports the request handle closed.
struct Call {
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD error = 0, bytes = 0;
};

void CALLBACK onStatus(HINTERNET, DWORD_PTR context, DWORD status, void* info, DWORD length) {
    auto* c = reinterpret_cast<Call*>(context);
    if (!c)
        return;
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        c->bytes = length;
        SetEvent(c->done);
        break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        SetEvent(c->done);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        c->error = static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError;
        SetEvent(c->done);
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        SetEvent(c->closed);
        break;
    default:
        break;
    }
}

DownloadResult fetch(HINTERNET request, Call& call, const DownloadSpec& spec, HANDLE file,
                     const std::function<bool(std::uint64_t)>& step) {
    std::uint64_t got = 0;
    // Waits for the call under way; false once it failed or `step` asked to stop.
    bool stop = false;
    auto wait = [&](BOOL started) {
        if (!started) {
            call.error = GetLastError();
            return false;
        }
        while (WaitForSingleObject(call.done, 100) == WAIT_TIMEOUT)
            if (!step(got)) {
                stop = true;
                return false;
            }
        return call.error == 0;
    };
    auto failed = [&] {
        if (stop)
            return DownloadResult::Cancelled;
        log::write("download: error %lu after %llu bytes", call.error, static_cast<unsigned long long>(got));
        return DownloadResult::NoConnection;
    };
    if (!wait(WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                                 reinterpret_cast<DWORD_PTR>(&call))) ||
        !wait(WinHttpReceiveResponse(request, nullptr)))
        return failed();
    DWORD status = 0, n = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &n, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        log::write("download: status %lu", status);
        return DownloadResult::Refused;
    }
    Sha256 hash;
    std::vector<char> buf(1 << 16);
    for (;;) {
        if (!wait(WinHttpReadData(request, buf.data(), static_cast<DWORD>(buf.size()), nullptr)))
            return failed();
        if (call.bytes == 0)
            break;
        got += call.bytes;
        if (got > spec.size)
            return DownloadResult::Changed;
        hash.add(buf.data(), call.bytes);
        DWORD written = 0;
        if (!WriteFile(file, buf.data(), call.bytes, &written, nullptr) || written != call.bytes)
            return DownloadResult::CantWrite;
        if (!step(got))
            return DownloadResult::Cancelled;
    }
    if (got == spec.size && hash.hex() == spec.sha256)
        return DownloadResult::Ok;
    log::write("download: %llu bytes, %s", static_cast<unsigned long long>(got), hash.hex().c_str());
    // Cut short without an error counts as a broken connection.
    return got < spec.size ? DownloadResult::NoConnection : DownloadResult::Changed;
}

} // namespace

DownloadResult download(const DownloadSpec& spec, const std::wstring& to, const std::function<bool(std::uint64_t)>& step) {
    HINTERNET session = WinHttpOpen(L"Launcher/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session)
        return DownloadResult::NoConnection;
    WinHttpSetTimeouts(session, 15000, 15000, 15000, 30000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;  // before Windows 11
        WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    }
    WinHttpSetStatusCallback(session, onStatus, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);

    DownloadResult result = DownloadResult::NoConnection;
    HINTERNET connect = WinHttpConnect(session, spec.host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", spec.path, nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                : nullptr;
    if (request) {
        auto* call = new Call;
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(call);
        WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context);
        const HANDLE file = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            result = DownloadResult::CantWrite;
        } else {
            result = fetch(request, *call, spec, file, step);
            CloseHandle(file);
        }
        WinHttpCloseHandle(request);
        // The last callback uses `call`; if it never comes, leave the few bytes rather than risk them.
        if (WaitForSingleObject(call->closed, 5000) == WAIT_OBJECT_0) {
            CloseHandle(call->done);
            CloseHandle(call->closed);
            delete call;
        }
    }
    if (connect)
        WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    if (result != DownloadResult::Ok)
        DeleteFileW(to.c_str());
    return result;
}

std::string sha256File(const std::wstring& path, const std::function<bool(std::uint64_t)>& step) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return "";
    Sha256 hash;
    std::vector<char> buf(1 << 18);
    DWORD n = 0;
    std::uint64_t done = 0;
    BOOL ok;
    while ((ok = ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr)) && n) {
        hash.add(buf.data(), n);
        done += n;
        if (step && !step(done)) {
            ok = FALSE;
            break;
        }
    }
    CloseHandle(f);
    return ok ? hash.hex() : "";
}

} // namespace tl
