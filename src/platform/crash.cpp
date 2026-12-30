#include "platform/crash.h"

#include "platform/log.h"
#include "platform/win.h"

#include <cstdio>

namespace tl {

namespace {

// "nvd3dum.dll+0x1a2b", with no folder, as that can name the user. False if `address` isn't in a program file's code.
bool describe(const void* address, char (&out)[160]) {
    MEMORY_BASIC_INFORMATION m{};
    constexpr DWORD kCode = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!VirtualQuery(address, &m, sizeof m) || m.State != MEM_COMMIT || m.Type != MEM_IMAGE || !(m.Protect & kCode))
        return false;
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(static_cast<HMODULE>(m.AllocationBase), path, MAX_PATH);
    const wchar_t* name = path;
    for (const wchar_t* p = path; *p; ++p)
        if (*p == L'\\' || *p == L'/')
            name = p + 1;
    char utf8[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof utf8 - 1, nullptr, nullptr);
    std::snprintf(out, sizeof out, "%s+0x%x", utf8,
                  static_cast<unsigned>(static_cast<const BYTE*>(address) - static_cast<const BYTE*>(m.AllocationBase)));
    return true;
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    static LONG once = 0;
    if (InterlockedExchange(&once, 1))
        return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD& r = *e->ExceptionRecord;
    char where[160];
    if (!describe(r.ExceptionAddress, where))
        std::snprintf(where, sizeof where, "%p, in no program file", r.ExceptionAddress);
    char what[64] = "";
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2)
        std::snprintf(what, sizeof what, ", %s %p", r.ExceptionInformation[0] == 8 ? "running" : r.ExceptionInformation[0] ? "writing" : "reading",
                      reinterpret_cast<void*>(r.ExceptionInformation[1]));
    log::writeNow("CRASH 0x%08lx at %s%s", r.ExceptionCode, where, what);

#if defined(__i386__)
    // Return addresses still on the stack, newest first: roughly who called whom.
    const auto* sp = reinterpret_cast<const DWORD*>(e->ContextRecord->Esp);
    const auto* top = static_cast<const DWORD*>(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase);
    if (sp < reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackLimit)
        return EXCEPTION_CONTINUE_SEARCH;
    int shown = 0;
    for (int i = 0; i < 2048 && sp + i < top && shown < 16; ++i)
        if (describe(reinterpret_cast<const void*>(sp[i]), where)) {
            log::writeNow("  %s", where);
            ++shown;
        }
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

// The first to hear of a fault, also of one that never comes to onCrash: another program's file in this process, such as an
// overlay, can put its own handler in that place. Some faults are expected by whoever causes them, so this only notes them.
LONG WINAPI onFault(EXCEPTION_POINTERS* e) {
    static LONG count = 0;
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    constexpr DWORD kHeap = 0xc0000374, kFailFast = 0xc0000409, kNoFile = 0xc06d007e, kNoFunction = 0xc06d007f;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION &&
        code != EXCEPTION_IN_PAGE_ERROR && code != kHeap && code != kFailFast && code != kNoFile && code != kNoFunction)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&count) > 8)
        return EXCEPTION_CONTINUE_SEARCH;
    char where[160];
    if (!describe(e->ExceptionRecord->ExceptionAddress, where))
        std::snprintf(where, sizeof where, "%p, in no program file", e->ExceptionRecord->ExceptionAddress);
    log::writeNow("fault 0x%08lx at %s, thread %lu", code, where, GetCurrentThreadId());
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void logCrashes() {
    SetUnhandledExceptionFilter(onCrash);
    AddVectoredExceptionHandler(1, onFault);
}

} // namespace tl
