#include "trial_note.h"

#include <windows.h>
#include <stdio.h>
#include <atomic>

#include "core/upscaler_trial.h"

namespace trial_note {
namespace {

std::wstring g_file;
tl::UpscalerTrial g_trial;
enum { kNone, kStarting, kHung };
std::atomic<int> g_there; // which note is

void write(bool hung, const char* name) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char when[48];
    snprintf(when, sizeof when, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    tl::UpscalerTrial now = g_trial;
    now.hung = hung;
    now.ran = name;
    now.when = when;
    const std::string text = tl::trialText(now);
    // Straight to the disk: a hang can take the whole computer with it.
    const HANDLE f = CreateFileW(g_file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD n;
    WriteFile(f, text.data(), DWORD(text.size()), &n, nullptr);
    CloseHandle(f);
}

} // namespace

std::string install(const std::wstring& file, int upscaler, int fsrVersion) {
    g_file = file;
    g_trial.upscaler = upscaler;
    g_trial.fsrVersion = fsrVersion;
    const HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "";
    char text[1024];
    DWORD n = 0;
    ReadFile(f, text, sizeof text, &n, nullptr);
    CloseHandle(f);
    const auto last = tl::readTrial({text, n});
    tl::PatchSettings p;
    p.upscaler = upscaler;
    p.fsrVersion = fsrVersion;
    return last && tl::stillChosen(*last, p) ? tl::trialSaid(*last) : "";
}

void put(upscale::Trial t, const char* name) {
    int starting = kStarting, none = kNone;
    if (t == upscale::Trial::Hung) {
        if (g_there.exchange(kHung) != kHung) write(true, name);
    } else if (t == upscale::Trial::Starting) {
        if (g_there.compare_exchange_strong(none, kStarting) || none == kStarting) write(false, name); // again, once the name is known
    } else if (g_there.compare_exchange_strong(starting, kNone)) DeleteFileW(g_file.c_str());
}

void quit() {
    if (!upscale::unproven()) put(upscale::Trial::Over, "");
}

} // namespace trial_note
