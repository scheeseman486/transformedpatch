// The parts of Microsoft's C++ runtime that Nvidia's library was compiled against and MinGW doesn't have. Written from
// their public descriptions. Exceptions aren't supported: one ends the helper, and the fix then carries on without it.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

namespace {
[[noreturn]] void end(const char* what) {
    fprintf(stderr, "the helper ends: %s\n", what);
    TerminateProcess(GetCurrentProcess(), 70);
    __builtin_unreachable();
}
SRWLOCK g_lock = SRWLOCK_INIT;
CONDITION_VARIABLE g_done = CONDITION_VARIABLE_INIT;
int g_epoch = INT32_MIN;
} // namespace

extern "C" {

void* new_(size_t n) __asm__("\"??2@YAPEAX_K@Z\"");
void* new_(size_t n) {
    if (void* p = malloc(n ? n : 1)) return p;
    end("out of memory");
}
void delete_(void* p) __asm__("\"??3@YAXPEAX@Z\"");
void delete_(void* p) { free(p); }
void deleteSized(void* p, size_t) __asm__("\"??3@YAXPEAX_K@Z\"");
void deleteSized(void* p, size_t) { free(p); }
void badAlloc() __asm__("\"?_Xbad_alloc@std@@YAXXZ\"");
void badAlloc() { end("out of memory"); }
void lengthError(const char* s) __asm__("\"?_Xlength_error@std@@YAXPEBD@Z\"");
void lengthError(const char* s) { end(s); }
void outOfRange(const char* s) __asm__("\"?_Xout_of_range@std@@YAXPEBD@Z\"");
void outOfRange(const char* s) { end(s); }

[[noreturn]] void _CxxThrowException(void*, void*) { end("an exception"); }
EXCEPTION_DISPOSITION __CxxFrameHandler3(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }
EXCEPTION_DISPOSITION __CxxFrameHandler4(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }
EXCEPTION_DISPOSITION __GSHandlerCheck(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }
EXCEPTION_DISPOSITION __GSHandlerCheck_EH(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }
EXCEPTION_DISPOSITION __GSHandlerCheck_EH4(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }
EXCEPTION_DISPOSITION __GSHandlerCheck_SEH(EXCEPTION_RECORD*, void*, CONTEXT*, void*) { return ExceptionContinueSearch; }

// Statics that are set up at their first use. The compiler skips the call if the static's number isn't above this thread's
// epoch; that stays at the lowest here, so it always calls, and the lock decides.
void _Init_thread_header(int* s) {
    AcquireSRWLockExclusive(&g_lock);
    while (*s == -1) SleepConditionVariableSRW(&g_done, &g_lock, INFINITE, 0);
    if (!*s) *s = -1;
    ReleaseSRWLockExclusive(&g_lock);
}
void _Init_thread_footer(int* s) {
    AcquireSRWLockExclusive(&g_lock);
    *s = ++g_epoch;
    ReleaseSRWLockExclusive(&g_lock);
    WakeAllConditionVariable(&g_done);
}
void _Init_thread_abort(int* s) {
    AcquireSRWLockExclusive(&g_lock);
    *s = 0;
    ReleaseSRWLockExclusive(&g_lock);
    WakeAllConditionVariable(&g_done);
}

int _fltused_ __asm__("_fltused") = 0x9875;

// The check for overwritten stacks: a function puts this number, changed by its stack's address, before its return address.
uintptr_t __security_cookie = 0x2b992ddfa232;
[[noreturn]] void smashed() { end("its stack was overwritten"); }
}

// Nothing but the flags may change in these.
__asm__(R"(
    .section .tls$TPM,"dw"
    .globl _Init_thread_epoch
    .balign 4
_Init_thread_epoch:
    .long 0x80000000
    .text
nothing_:
    ret
jump_:
    jmp *%rax
    .globl __security_check_cookie
__security_check_cookie:
    cmpq __security_cookie(%rip), %rcx
    jne smashed
    ret
    .section .rdata,"dr"
    .balign 8
    .globl __guard_check_icall_fptr
__guard_check_icall_fptr:
    .quad nothing_
    .globl __guard_dispatch_icall_fptr
__guard_dispatch_icall_fptr:
    .quad jump_
    .text
)");
