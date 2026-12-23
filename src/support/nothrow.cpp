// The launcher and the fix are built with -fno-exceptions. libstdc++'s headers still call its
// __throw_* helpers on impossible paths (allocation failure, out-of-range), and its own
// versions build exception objects, which links in its exception classes, copy-on-write
// strings and std::random_device. These replacements just stop the program instead.
// Its default terminate handler likewise links in the C++ demangler (about 60 KB).
#include <cstddef>
#include <cstdlib>
#include <new>

namespace std {
[[noreturn]] void __throw_bad_exception() { std::abort(); }
[[noreturn]] void __throw_bad_alloc() { std::abort(); }
[[noreturn]] void __throw_bad_array_new_length() { std::abort(); }
[[noreturn]] void __throw_bad_cast() { std::abort(); }
[[noreturn]] void __throw_bad_typeid() { std::abort(); }
[[noreturn]] void __throw_logic_error(const char*) { std::abort(); }
[[noreturn]] void __throw_domain_error(const char*) { std::abort(); }
[[noreturn]] void __throw_invalid_argument(const char*) { std::abort(); }
[[noreturn]] void __throw_length_error(const char*) { std::abort(); }
[[noreturn]] void __throw_out_of_range(const char*) { std::abort(); }
[[noreturn]] void __throw_out_of_range_fmt(const char*, ...) { std::abort(); }
[[noreturn]] void __throw_runtime_error(const char*) { std::abort(); }
[[noreturn]] void __throw_range_error(const char*) { std::abort(); }
[[noreturn]] void __throw_overflow_error(const char*) { std::abort(); }
[[noreturn]] void __throw_underflow_error(const char*) { std::abort(); }
[[noreturn]] void __throw_system_error(int) { std::abort(); }
[[noreturn]] void __throw_bad_function_call() { std::abort(); }
} // namespace std

namespace __gnu_cxx {
void __verbose_terminate_handler() {
    std::abort();
}
} // namespace __gnu_cxx

// libstdc++'s prebuilt string code carries unwind tables that name the C++ personality
// routine and _Unwind_Resume. With nothing ever thrown they're never called, but linking
// the real ones brings in libgcc's DWARF unwinder and, through it, winpthreads.
extern "C" {
struct _Unwind_Exception;
[[noreturn]] void _Unwind_Resume(_Unwind_Exception*) { std::abort(); }
int __gxx_personality_v0(...) { std::abort(); }
[[noreturn]] void __cxa_rethrow() { std::abort(); }
void* __cxa_begin_catch(void*) noexcept { std::abort(); }
void __cxa_end_catch() { std::abort(); }
}

// The standard operator new throws std::bad_alloc, which links the throwing machinery
// back in. Out of memory, the program stops.
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n ? n : 1))
        return p;
    std::abort();
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return std::malloc(n ? n : 1); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return std::malloc(n ? n : 1); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
