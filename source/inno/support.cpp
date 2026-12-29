// Validate Nuke and ensure managed payload is not loaded. Original GUI and
// frame-server processes do not use ChineseLauncher and need no forced exit.
// No Qt dependency, injection or shell execution; consent-gated scoped process closure.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <filesystem>
#include <string>
#include "../nuke_host_compatibility.h"


#include "install_process.h"
#include "install_paths.h"

namespace {
constexpr const wchar_t* kLaunchers[] = {
    L"NukeChineseLauncher.exe",
    L"NukeXChineseLauncher.exe",
    L"NukeStudioChineseLauncher.exe",
};

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE v) : value(v) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

bool fail(const wchar_t* text, wchar_t* out, unsigned capacity) {
    if (out && capacity) wcsncpy_s(out, capacity, text, _TRUNCATE);
    return false;
}

bool safePath(const std::wstring& root) {
    // A host directory, not a drive root, UNC share or Win32 device path.
    if (root.size() < 4 || root[1] != L':' || root[2] != L'\\' ||
        !((root[0] >= L'A' && root[0] <= L'Z') || (root[0] >= L'a' && root[0] <= L'z')) ||
        root.find_first_of(L"\"<>|?*") != std::wstring::npos || root.find(L':', 2) != std::wstring::npos) return false;
    wchar_t full[32768]{};
    const DWORD count = GetFullPathNameW(root.c_str(), 32768, full, nullptr);
    if (!count || count >= 32768 || _wcsicmp(full, root.c_str()) != 0) return false;
    std::filesystem::path current(root);
    while (!current.empty()) {
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        const auto parent = current.parent_path();
        if (current == parent) break;
        current = parent;
    }
    return (GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool safeTree(const std::filesystem::path& path, unsigned depth, unsigned& count) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || depth > 16 || ++count > 10000) return false;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    std::error_code error;
    std::filesystem::directory_iterator it(path, error), end;
    if (error) return false;
    while (it != end) {
        if (!safeTree(it->path(), depth + 1, count)) return false;
        it.increment(error);
        if (error) return false;
    }
    return true;
}

std::vector<std::wstring> installProcessPaths(const std::wstring& root) {
    std::vector<std::wstring> paths;
    for (const auto& host : NukeHostCompatibility::kQt5Hosts) paths.push_back(root + L"\\" + host.executable);
    for (const auto& host : NukeHostCompatibility::kQt6Hosts) paths.push_back(root + L"\\" + host.executable);
    for (const auto* name : kLaunchers) paths.push_back(root + L"\\ChineseLauncher\\" + name);
    return paths;
}
bool hostStopped(const std::wstring& root) {
    return InstallerProcess::state(installProcessPaths(root)) == 0;
}

}

extern "C" __declspec(dllexport) BOOL __stdcall CheckInstallCleanupTree(const wchar_t* directory) {
    try {
        if (InstallPaths::inspect(directory, true, false)) return FALSE;
        unsigned count = 0;
        return safeTree(std::filesystem::path(directory), 0, count);
    } catch (...) { return FALSE; }
}

extern "C" __declspec(dllexport) BOOL __stdcall CheckTargetEx(
    const wchar_t* directory, BOOL checkVersion, BOOL checkRunning, wchar_t* message, unsigned capacity) {
    if (message && capacity) message[0] = L'\0';
    try {
        const std::wstring root(directory ? directory : L"");
        if (!safePath(root)) return fail(L"请选择本地磁盘上真实存在、无目录链接的 Nuke 目录。", message, capacity);
        unsigned count = 0;
        if (!InstallPaths::coreDirectories(root) ||
            (!checkVersion && !safeTree(std::filesystem::path(root) / L"ChineseLauncher", 0, count)))
            return fail(L"ChineseLauncher 的必要路径或安装记录不安全，请检查链接和访问权限。", message, capacity);
        if (checkVersion) {
            const auto* host = NukeHostCompatibility::installedHost(root);
            if (!host)
                return fail(L"请选择仅包含一个 x64 Nuke 15.0、15.1、15.2、16.0、16.1、17.0 或 17.1 主程序的软件目录。", message, capacity);
            if (!NukeHostCompatibility::hasRequiredQt(root, *host))
                return fail(host->qtMajor == 5
                    ? L"目标需要完整、同版的 x64 Qt 5.15.2 组件，请确认软件版本。"
                    : L"目标需要完整、同版的 x64 Qt 6.5.3 组件，请确认软件版本。", message, capacity);
        }
        if (checkRunning && !hostStopped(root))
            return fail(L"此目录的中文补丁正在使用，或无法确认进程状态。请保存工程并正常退出中文版后重试。", message, capacity);
        return TRUE;
    } catch (...) { return fail(L"目录检查出现异常，未执行安装或卸载。", message, capacity); }
}


// Preserve installed uninstaller ABI; setup can validate separately from running state.
extern "C" __declspec(dllexport) BOOL __stdcall CheckTarget(
    const wchar_t* directory, BOOL checkVersion, wchar_t* message, unsigned capacity) {
    return CheckTargetEx(directory, checkVersion, TRUE, message, capacity);
}
extern "C" __declspec(dllexport) int __stdcall QueryInstallProcesses(const wchar_t* directory) {
    try {
        if (!directory || !safePath(directory)) return -1;
        return InstallerProcess::state(installProcessPaths(directory));
    } catch (...) { return -1; }
}
extern "C" __declspec(dllexport) BOOL __stdcall StopInstallProcesses(
    const wchar_t* directory, DWORD* stopped, wchar_t* message, unsigned capacity) {
    if (stopped) *stopped = 0;
    if (!CheckTargetEx(directory, TRUE, FALSE, message, capacity)) return FALSE;
    try {
        if (!InstallerProcess::stop(installProcessPaths(directory), stopped))
            return fail(L"无法关闭目标进程、进程重新启动或状态无法确认。尚未替换汉化文件，请重新检测。", message, capacity);
        return CheckTargetEx(directory, TRUE, TRUE, message, capacity);
    } catch (...) { return fail(L"关闭目标进程失败，尚未替换汉化文件。", message, capacity); }
}
