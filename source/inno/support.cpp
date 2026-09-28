// Validate Nuke and ensure managed payload is not loaded. Original GUI and
// frame-server processes do not use ChineseLauncher and need no forced exit.
// No Qt dependency, process injection, process termination or shell execution.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <filesystem>
#include <string>
#include "../nuke_host_compatibility.h"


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
    if (root.size() < 4 || root.size() > 180 || root[1] != L':' || root[2] != L'\\' ||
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

bool hostStopped(const std::wstring& root) {
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.value == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W item{};
    item.dwSize = sizeof(item);
    if (!Process32FirstW(snapshot.value, &item)) return false;
    do {
        bool isLauncher = false;
        for (const wchar_t* name : kLaunchers)
            if (_wcsicmp(item.szExeFile, name) == 0) { isLauncher = true; break; }
        const auto* host = NukeHostCompatibility::byExecutableName(item.szExeFile);
        if (!host && !isLauncher) continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, item.th32ProcessID));
        if (!process.value) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) continue; // Exited meanwhile.
            return false;
        }
        wchar_t path[32768]{};
        DWORD length = 32768;
        if (!QueryFullProcessImageNameW(process.value, 0, path, &length)) return false;
        if (isLauncher)
            for (const wchar_t* name : kLaunchers)
                if (_wcsicmp(path, (root + L"\\ChineseLauncher\\" + name).c_str()) == 0)
                    return false;
        if (!host || _wcsicmp(path, (root + L"\\" + host->executable).c_str()) != 0) continue;
        Handle modules(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, item.th32ProcessID));
        if (modules.value == INVALID_HANDLE_VALUE) return false;
        MODULEENTRY32W module{};
        module.dwSize = sizeof(module);
        if (!Module32FirstW(modules.value, &module)) return false;
        const std::wstring qt6Hook = root + L"\\ChineseLauncher\\NukeChineseHook.dll";
        const std::wstring qt5Hook = root + L"\\ChineseLauncher\\qt5\\NukeChineseHook.dll";
        do {
            if (_wcsicmp(module.szExePath, qt6Hook.c_str()) == 0 ||
                _wcsicmp(module.szExePath, qt5Hook.c_str()) == 0) return false;
        } while (Module32NextW(modules.value, &module));
        if (GetLastError() != ERROR_NO_MORE_FILES) return false;
    } while (Process32NextW(snapshot.value, &item));
    return GetLastError() == ERROR_NO_MORE_FILES;
}

}

extern "C" __declspec(dllexport) BOOL __stdcall CheckTarget(
    const wchar_t* directory, BOOL checkVersion, wchar_t* message, unsigned capacity) {
    if (message && capacity) message[0] = L'\0';
    try {
        const std::wstring root(directory ? directory : L"");
        if (!safePath(root)) return fail(L"请选择本地、无目录链接的 Nuke 目录；路径长度上限为 180 字符。", message, capacity);
        unsigned count = 0;
        if (!safeTree(std::filesystem::path(root) / L"ChineseLauncher", 0, count))
            return fail(L"ChineseLauncher 内含目录链接、不可访问文件或超出检查上限，已停止操作。", message, capacity);
        if (checkVersion) {
            const auto* host = NukeHostCompatibility::installedHost(root);
            if (!host)
                return fail(L"请选择仅包含一个 x64 Nuke 15.0、15.1、15.2、16.0、16.1、17.0 或 17.1 主程序的软件目录。", message, capacity);
            if (!NukeHostCompatibility::hasRequiredQt(root, *host))
                return fail(host->qtMajor == 5
                    ? L"目标需要完整、同版的 x64 Qt 5.15.2 组件，请确认软件版本。"
                    : L"目标需要完整、同版的 x64 Qt 6.5.3 组件，请确认软件版本。", message, capacity);
        }
        if (!hostStopped(root))
            return fail(L"此目录的中文补丁正在使用，或无法确认进程状态。请保存工程并正常退出中文版后重试。", message, capacity);
        return TRUE;
    } catch (...) { return fail(L"目录检查出现异常，未执行安装或卸载。", message, capacity); }
}

