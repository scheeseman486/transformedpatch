#include "platform/win.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace tl::win {

std::string u8(std::wstring_view w) {
    if (w.empty())
        return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring wide(std::string_view s) {
    if (s.empty())
        return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

bool fileExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool dirExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool ensureDir(const std::wstring& path) {
    return dirExists(path) || CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool readFile(const std::wstring& path, std::string& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f)
        return false;
    out.clear();
    char buf[16384];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    std::fclose(f);
    return true;
}

bool writeFileAtomic(const std::wstring& path, std::string_view data) {
    const std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (std::fclose(f) != 0 || !ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool copyFile(const std::wstring& from, const std::wstring& to) {
    return CopyFileW(from.c_str(), to.c_str(), FALSE) != 0;
}

namespace {
HANDLE openToRead(const std::wstring& path) {
    return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
}
// Virus scanners and OneDrive look at new files, which locks them for a moment.
template <class F> bool withPatience(F&& f) {
    for (int i = 0;; ++i) {
        if (f())
            return true;
        const DWORD e = GetLastError();
        if (i == 20 || (e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION && e != ERROR_ACCESS_DENIED))
            return false;
        Sleep(50);
    }
}
} // namespace

bool sameContent(const std::wstring& a, const std::wstring& b) {
    const HANDLE f[2] = {openToRead(a), openToRead(b)};
    bool same = f[0] != INVALID_HANDLE_VALUE && f[1] != INVALID_HANDLE_VALUE;
    LARGE_INTEGER size[2]{};
    same = same && GetFileSizeEx(f[0], &size[0]) && GetFileSizeEx(f[1], &size[1]) && size[0].QuadPart == size[1].QuadPart;
    constexpr DWORD kPiece = 1 << 18;
    std::vector<char> data(same ? 2 * kPiece : 0);
    for (DWORD n[2] = {1, 1}; same && n[0];) {
        for (int i = 0; i < 2; ++i)
            same = same && ReadFile(f[i], data.data() + i * kPiece, kPiece, &n[i], nullptr);
        same = same && n[0] == n[1] && !std::memcmp(data.data(), data.data() + kPiece, n[0]);
    }
    for (const HANDLE h : f)
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    return same;
}

bool copyChecked(const std::wstring& from, const std::wstring& to) {
    const std::wstring fresh = to + L".new";
    bool ok = withPatience([&] { return CopyFileW(from.c_str(), fresh.c_str(), FALSE); });
    if (ok) {
        SetFileAttributesW(fresh.c_str(), FILE_ATTRIBUTE_NORMAL);
        // On the disk, not just in memory: the original may be deleted next.
        const HANDLE h = CreateFileW(fresh.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(h);
            CloseHandle(h);
        }
        ok = sameContent(from, fresh) &&
             withPatience([&] { return MoveFileExW(fresh.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); });
    }
    if (!ok) {
        const DWORD e = GetLastError();
        DeleteFileW(fresh.c_str());
        SetLastError(e);
    }
    return ok;
}

bool deleteFile(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    if (a == INVALID_FILE_ATTRIBUTES)
        return true;
    if (a & FILE_ATTRIBUTE_READONLY)
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    return withPatience([&] { return DeleteFileW(path.c_str()); });
}

bool moveFile(const std::wstring& from, const std::wstring& to) {
    if (withPatience([&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING); }))
        return true;
    return GetLastError() == ERROR_NOT_SAME_DEVICE && copyChecked(from, to) && deleteFile(from);
}

std::string fileVersion(const std::wstring& path) {
    DWORD ignored = 0;
    std::string data(GetFileVersionInfoSizeW(path.c_str(), &ignored), '\0');
    VS_FIXEDFILEINFO* v = nullptr;
    UINT size = 0;
    if (data.empty() || !GetFileVersionInfoW(path.c_str(), 0, static_cast<DWORD>(data.size()), data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&v), &size) || size < sizeof *v)
        return {};
    std::string s = std::to_string(HIWORD(v->dwFileVersionMS)) + "." + std::to_string(LOWORD(v->dwFileVersionMS)) + "." +
                    std::to_string(HIWORD(v->dwFileVersionLS));
    if (LOWORD(v->dwFileVersionLS))
        s += "." + std::to_string(LOWORD(v->dwFileVersionLS));
    return s;
}

std::wstring dirOf(const std::wstring& path) {
    const auto k = path.find_last_of(L"\\/");
    return k == std::wstring::npos ? L"." : path.substr(0, k);
}

std::wstring envVar(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0)
        return {};
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), n);
    v.resize(got);
    return v;
}

bool isWine() {
    static const bool wine = [] {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
    }();
    return wine;
}

Guid fromGUID(const GUID& g) {
    Guid out;
    out.data1 = static_cast<std::uint32_t>(g.Data1);
    out.data2 = g.Data2;
    out.data3 = g.Data3;
    for (std::size_t i = 0; i < 8; ++i)
        out.data4[i] = g.Data4[i];
    return out;
}

} // namespace tl::win
