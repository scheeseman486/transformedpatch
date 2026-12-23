#include "platform/language.h"

#include "platform/win.h"

namespace tl {

std::string steamLanguage() {
    wchar_t buf[64] = {};
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"Language", RRF_RT_REG_SZ, nullptr, buf, &size) !=
        ERROR_SUCCESS)
        return {};
    return win::u8(buf);
}

unsigned osLanguage() {
    return GetUserDefaultUILanguage();
}

} // namespace tl
