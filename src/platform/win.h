#pragma once
// Win32 includes and small helpers shared by the platform layer.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "core/guid.h"

#include <string>
#include <string_view>

namespace tl::win {

std::string u8(std::wstring_view w);
std::wstring wide(std::string_view s);

bool fileExists(const std::wstring& path);
bool dirExists(const std::wstring& path);
bool ensureDir(const std::wstring& path);
bool readFile(const std::wstring& path, std::string& out);
// Writes a temporary file beside `path`, then renames it over `path`, so a crash never
// leaves the game a half-written config.
bool writeFileAtomic(const std::wstring& path, std::string_view data);
bool copyFile(const std::wstring& from, const std::wstring& to);
// Copies a file whole or not at all: beside `to` first, compared with `from`, then in its place. A file that another program
// has open is tried again for a moment.
bool copyChecked(const std::wstring& from, const std::wstring& to);
// Moves a file, over `to` if that's there, also from one drive to another.
bool moveFile(const std::wstring& from, const std::wstring& to);
bool sameContent(const std::wstring& a, const std::wstring& b);
bool deleteFile(const std::wstring& path);  // also a read-only one. True if it's gone
// A program file's version, "310.9.16" (a fourth part only if it isn't 0), or "".
std::string fileVersion(const std::wstring& path);
std::wstring dirOf(const std::wstring& path);
std::wstring envVar(const wchar_t* name);

// True under Wine, including Proton.
bool isWine();

Guid fromGUID(const GUID& g);

} // namespace tl::win
