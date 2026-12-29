#include "platform/paths.h"

#include "platform/win.h"

#include <shlobj.h>

namespace tl {

bool Paths::inDocuments() const {
    const std::wstring user = userDir();
    return (win::fileExists(user + user_folder::kIni) || win::fileExists(user + L"launcher.ini")) && !win::fileExists(user + kUnfinishedMove);
}

user_folder::Places Paths::places() const {
    return inDocuments() ? user_folder::inDocuments(userDir()) : user_folder::inGameFolder(gameDir + L"\\");
}

Paths findPaths(const std::wstring& gameDirOverride) {
    Paths p;
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    p.exeDir = win::dirOf(buf);
    p.gameDir = gameDirOverride.empty() ? p.exeDir : gameDirOverride;
    while (p.gameDir.size() > 3 && (p.gameDir.back() == L'\\' || p.gameDir.back() == L'/'))
        p.gameDir.pop_back();

    p.sartDir = win::envVar(L"TL_SART_DIR");
    if (p.sartDir.empty()) {
        // The same call the game makes, so the folder is the one it reads.
        wchar_t docs[MAX_PATH] = {};
        SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs);
        p.sartDir = std::wstring(docs) + L"\\SART";
    }
    return p;
}

} // namespace tl
