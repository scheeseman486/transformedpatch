#include "platform/log.h"

#include "platform/win.h"

#include <cstdarg>
#include <cstdio>
#include <fcntl.h>
#include <io.h>

namespace tl::log {

namespace {
SRWLOCK gLock = SRWLOCK_INIT;

struct Guard {
    Guard() { AcquireSRWLockExclusive(&gLock); }
    ~Guard() { ReleaseSRWLockExclusive(&gLock); }
};
FILE* gFile = nullptr;

// Lets another launcher rename the file away while this one still writes, as one watching its game does. A plain fopen
// doesn't: both would then write over each other in the same file.
FILE* create(const std::wstring& path) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return nullptr;
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), _O_BINARY);
    if (fd == -1) {
        CloseHandle(h);
        return nullptr;
    }
    FILE* f = _fdopen(fd, "wb");
    if (!f)
        _close(fd);
    return f;
}
} // namespace

double sinceStartMs() {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(now) - ticks(created)) / 10000.0;  // 100 ns units
}

bool open(const std::wstring& path) {
    Guard lock;
    if (gFile)
        return true;
    const std::wstring prev = path.substr(0, path.size() - 4) + L".prev.log";
    MoveFileExW(path.c_str(), prev.c_str(), MOVEFILE_REPLACE_EXISTING);
    gFile = create(path);
    if (!gFile)
        return false;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(gFile, "Transformed Launcher %s, %04u-%02u-%02u %02u:%02u:%02u%s\r\n", TL_VERSION, t.wYear, t.wMonth,
                 t.wDay, t.wHour, t.wMinute, t.wSecond, win::isWine() ? ", under Wine" : "");
    std::fflush(gFile);
    return true;
}

void write(const char* fmt, ...) {
    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    Guard lock;
    if (!gFile)
        return;
    std::fprintf(gFile, "[%9.1f] %s\r\n", sinceStartMs(), msg);
    std::fflush(gFile);
}

void writeNow(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    bool mine = false;
    for (int i = 0; i < 50 && !(mine = TryAcquireSRWLockExclusive(&gLock)); ++i)
        Sleep(1);
    if (!mine)
        return;
    if (gFile) {
        std::fprintf(gFile, "[%9.1f] %s\r\n", sinceStartMs(), msg);
        std::fflush(gFile);
    }
    ReleaseSRWLockExclusive(&gLock);
}

} // namespace tl::log
