#pragma once

#include <array>
#include <string>

#include "qt_compatibility.h"

// Each host uses a separately built hook and an exact, complete Qt family.
// Sharing the Qt version is necessary, not proof that an arbitrary renamed
// executable is Nuke.
namespace NukeHostCompatibility {

struct Host {
    const wchar_t* executable;
    unsigned qtMajor;
    const wchar_t* hookRelativePath;
};

inline constexpr std::array<Host, 3> kQt5Hosts{{
    {L"Nuke15.0.exe", 5, L"qt5\\NukeChineseHook.dll"},
    {L"Nuke15.1.exe", 5, L"qt5\\NukeChineseHook.dll"},
    {L"Nuke15.2.exe", 5, L"qt5\\NukeChineseHook.dll"},
}};
inline constexpr std::array<Host, 4> kQt6Hosts{{
    {L"Nuke16.0.exe", 6, L"NukeChineseHook.dll"},
    {L"Nuke16.1.exe", 6, L"NukeChineseHook.dll"},
    {L"Nuke17.0.exe", 6, L"NukeChineseHook.dll"},
    {L"Nuke17.1.exe", 6, L"NukeChineseHook.dll"},
}};

inline constexpr ULONGLONG kQt5152Version =
    (5ull << 48) | (15ull << 32) | (2ull << 16);
inline constexpr ULONGLONG kQt653Version =
    (6ull << 48) | (5ull << 32) | (3ull << 16);

inline const Host* byExecutableName(const wchar_t* name) noexcept {
    if (!name) return nullptr;
    for (const Host& host : kQt5Hosts)
        if (_wcsicmp(name, host.executable) == 0) return &host;
    for (const Host& host : kQt6Hosts)
        if (_wcsicmp(name, host.executable) == 0) return &host;
    return nullptr;
}

inline bool isRegularAmd64Host(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
           NukeQtCompatibility::isAmd64Image(path);
}

// Refuse a directory containing two recognized host executables rather than
// choosing one based on iteration order. The launcher's adjacent directory is
// the only directory ever inspected.
inline const Host* installedHost(const std::wstring& root) {
    if (root.empty()) return nullptr;
    const Host* selected = nullptr;
    for (const Host& host : kQt5Hosts) {
        if (!isRegularAmd64Host(root + L"\\" + host.executable)) continue;
        if (selected) return nullptr;
        selected = &host;
    }
    for (const Host& host : kQt6Hosts) {
        if (!isRegularAmd64Host(root + L"\\" + host.executable)) continue;
        if (selected) return nullptr;
        selected = &host;
    }
    return selected;
}

inline bool hasRequiredQt(const std::wstring& root, const Host& host) {
    const unsigned major = host.qtMajor;
    if (major != 5 && major != 6) return false;
    const ULONGLONG expected = major == 5 ? kQt5152Version : kQt653Version;
    return NukeQtCompatibility::completeFamily(root, major) &&
           NukeQtCompatibility::fileVersion(root + L"\\Qt" +
               std::to_wstring(major) + L"Core.dll", major) == expected;
}

} // namespace NukeHostCompatibility
