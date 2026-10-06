// ============================================================================
//  Nuke Chinese Localizer - Launcher
// ============================================================================
//  This independent launcher starts an explicitly supported adjacent Nuke host
//  display localizer without registering a Nuke SDK plug-in. It injects via
//  a remote LoadLibraryW thread after GUI initialization. Original files are
//  never modified. Any command line (including a scene path) is passed
//  through unchanged to Nuke after the launcher's built-in mode, if any.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <string>
#include <utility>
#include <vector>

#include "nuke_host_compatibility.h"

namespace {

#if defined(NUKE_CHINESE_NUKEX) && defined(NUKE_CHINESE_STUDIO)
#error A launcher can select only one Nuke mode.
#endif
#if defined(NUKE_CHINESE_NUKEX)
constexpr const wchar_t* kLauncherMode = L"--nukex";
#elif defined(NUKE_CHINESE_STUDIO)
constexpr const wchar_t* kLauncherMode = L"--studio";
#else
constexpr const wchar_t* kLauncherMode = L"";
#endif

std::wstring ModeArguments(const wchar_t* mode, const wchar_t* args) {
    std::wstring result = mode ? mode : L"";
    if (args && *args) {
        if (!result.empty()) result += L' ';
        result += args;
    }
    return result;
}

std::wstring ParentDir(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

bool IsFile(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES &&
           !(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

std::wstring ExePath() {
    std::vector<wchar_t> buf(1024);
    while (buf.size() <= 32768) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (!n) return L"";
        if (n < buf.size() - 1) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
    return L"";
}

struct HostLocation {
    std::wstring root;
    const NukeHostCompatibility::Host* host = nullptr;
};

HostLocation FindNukeHost(const std::wstring& start) {
    // The installed launcher belongs to exactly one host. Searching ancestors
    // or a hard-coded fallback could open a different Nuke installation after
    // somebody copies the launcher to another directory.
    const size_t slash = start.find_last_of(L"\\/");
    if (slash == std::wstring::npos ||
        _wcsicmp(start.c_str() + slash + 1, L"ChineseLauncher") != 0) return {};
    const std::wstring root = start.substr(0, slash);
    const auto* host = NukeHostCompatibility::installedHost(root);
    return host ? HostLocation{root, host} : HostLocation{};
}

LPTHREAD_START_ROUTINE ResolveLoadLibrary(DWORD pid) {
    HMODULE local = GetModuleHandleW(L"kernel32.dll");
    if (!local) return nullptr;
    FARPROC fn = GetProcAddress(local, "LoadLibraryW");
    if (!fn) return nullptr;
    // Kernel32 exports can forward into KernelBase. Resolve the owning module
    // before computing its offset in the target process.
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(fn), &owner)) return nullptr;
    wchar_t ownerPath[MAX_PATH]{};
    if (!GetModuleFileNameW(owner, ownerPath, MAX_PATH)) return nullptr;
    const std::wstring ownerName = std::wstring(ownerPath).substr(
        std::wstring(ownerPath).find_last_of(L"\\/") + 1);
    uintptr_t rva = (uintptr_t)fn - (uintptr_t)owner;
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 3; ++attempt) {
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W mod{}; mod.dwSize = sizeof(mod);
        if (Module32FirstW(snap, &mod)) {
            do {
                if (_wcsicmp(mod.szModule, ownerName.c_str()) == 0 && rva < mod.modBaseSize) {
                    CloseHandle(snap);
                    return (LPTHREAD_START_ROUTINE)((uintptr_t)mod.modBaseAddr + rva);
                }
            } while (Module32NextW(snap, &mod));
        }
        CloseHandle(snap);
    }
    // Never assume a local function has the same address in another process.
    // Failure leaves the interactive host running without the translation DLL.
    return nullptr;
}

bool HasLoadedModule(DWORD pid, const std::wstring& expectedPath) {
    // LoadLibraryW returns a 64-bit module handle, whereas a remote thread exit
    // code is only DWORD. Confirm the module path instead of trusting its low
    // bits (or a nonzero exception exit code).
    for (int attempt = 0; attempt < 3; ++attempt) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
        if (snapshot == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_BAD_LENGTH) continue;
            return false;
        }
        MODULEENTRY32W module{};
        module.dwSize = sizeof(module);
        bool found = false;
        if (Module32FirstW(snapshot, &module)) {
            do {
                if (_wcsicmp(module.szExePath, expectedPath.c_str()) == 0) {
                    found = true;
                    break;
                }
            } while (Module32NextW(snapshot, &module));
        }
        CloseHandle(snapshot);
        return found;
    }
    return false;
}

bool IsNonInteractiveInvocation(const wchar_t* args) {
    if (!args || !*args) return false;
    const std::wstring command = std::wstring(L"Nuke ") + args;
    int count = 0;
    wchar_t** parsed = CommandLineToArgvW(command.c_str(), &count);
    if (!parsed) return false;
    bool terminal = false;
    for (int i = 1; i < count; ++i) {
        const std::wstring arg(parsed[i]);
        // Arguments following a Python script belong to that script. Never
        // interpret a script argument or a quoted project name as a Nuke flag.
        if (arg == L"--" || arg == L"--script" || arg.rfind(L"--script=", 0) == 0) break;
        // These switches consume one value. A display/workspace/log filename
        // may itself look like a flag or end in .nk; it is not a script or mode.
        constexpr const wchar_t* valueOptions[] = {
            L"-c", L"-d", L"-F", L"-m", L"-s", L"-V", L"--Pf",
            L"--view", L"--var", L"--blinkcache", L"--priority",
            L"--log-file", L"--log-level", L"--workspace"};
        bool consumesValue = false;
        for (const wchar_t* option : valueOptions) {
            if (arg == option) { consumesValue = true; break; }
        }
        if (consumesValue) { ++i; continue; }
        const size_t dot = arg.find_last_of(L'.');
        if (dot != std::wstring::npos) {
            const std::wstring suffix = arg.substr(dot);
            if (_wcsicmp(suffix.c_str(), L".nk") == 0 ||
                _wcsicmp(suffix.c_str(), L".py") == 0 ||
                _wcsicmp(suffix.c_str(), L".tcl") == 0 ||
                _wcsicmp(suffix.c_str(), L".hrox") == 0) break;
        }
        if (arg == L"-t" || arg == L"-ti" || arg == L"-it" ||
            arg == L"--tg" || arg == L"-x" || arg == L"-X" ||
            arg == L"-h" || arg == L"--help" || arg == L"--version" ||
            arg == L"--gpulist") {
            terminal = true;
            break;
        }
    }
    LocalFree(parsed);
    return terminal;
}

bool HasInitializedQtWindow(DWORD pid) {
    // Nuke's viewer may continuously post paint events, so WaitForInputIdle
    // need not signal even after the main window is usable. A visible Qt
    // native window proves that Qt's GUI/platform initialization has run.
    struct State { DWORD pid; bool found; } state{pid, false};
    EnumWindows([](HWND window, LPARAM context) -> BOOL {
        auto& current = *reinterpret_cast<State*>(context);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner != current.pid || !IsWindowVisible(window)) return TRUE;
        wchar_t name[128]{};
        GetClassNameW(window, name, 128);
        if (wcsncmp(name, L"Qt", 2) == 0) {
            current.found = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&state));
    return state.found;
}

// A translated Nuke process may keep shutting down after its Qt window has
// closed. Starting the next GUI project during that interval can make Nuke's
// short-lived handoff process exit before the hook is loaded.
bool WaitForExistingNukeTransition(const std::wstring& exePath,
                                   const std::wstring& dllPath,
                                   DWORD timeoutMs) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true;
    std::vector<std::pair<DWORD, HANDLE>> pending;
    const std::wstring imageName = exePath.substr(exePath.find_last_of(L"\\/") + 1);
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == GetCurrentProcessId() ||
                _wcsicmp(entry.szExeFile, imageName.c_str()) != 0) continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                                         FALSE, entry.th32ProcessID);
            if (!process) continue;
            std::vector<wchar_t> image(32768);
            DWORD length = static_cast<DWORD>(image.size());
            const bool sameImage = QueryFullProcessImageNameW(process, 0, image.data(), &length) &&
                                   _wcsicmp(std::wstring(image.data(), length).c_str(),
                                            exePath.c_str()) == 0;
            if (sameImage && WaitForSingleObject(process, 0) == WAIT_TIMEOUT &&
                HasLoadedModule(entry.th32ProcessID, dllPath) &&
                !HasInitializedQtWindow(entry.th32ProcessID)) {
                pending.emplace_back(entry.th32ProcessID, process);
            } else {
                CloseHandle(process);
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    bool ready = true;
    for (const auto& old : pending) {
        while (WaitForSingleObject(old.second, 0) == WAIT_TIMEOUT &&
               !HasInitializedQtWindow(old.first)) {
            if (GetTickCount64() >= deadline) { ready = false; break; }
            Sleep(100);
        }
        if (!ready) break;
    }
    for (const auto& old : pending) CloseHandle(old.second);
    return ready;
}

enum class GuiReadiness { Ready, ProcessExited, TimedOut, WaitFailed };

GuiReadiness WaitForQtGui(HANDLE process, DWORD pid, DWORD timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        const DWORD status = WaitForSingleObject(process, 0);
        if (status == WAIT_OBJECT_0) return GuiReadiness::ProcessExited;
        if (status != WAIT_TIMEOUT) return GuiReadiness::WaitFailed;
        if (HasInitializedQtWindow(pid)) return GuiReadiness::Ready;
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return GuiReadiness::TimedOut;
        const DWORD interval = static_cast<DWORD>(
            deadline - now < 100 ? deadline - now : 100);
        const DWORD waited = WaitForSingleObject(process, interval);
        if (waited == WAIT_OBJECT_0) return GuiReadiness::ProcessExited;
        if (waited != WAIT_TIMEOUT) return GuiReadiness::WaitFailed;
    }
}

std::wstring NukeCommandLine(const std::wstring& executable, const wchar_t* args) {
    std::wstring command = L"\"" + executable + L"\"";
    if (args && *args) { command += L" "; command += args; }
    return command;
}

int WaitForOriginalExit(HANDLE process) {
    // A render/script invocation is a synchronous command. Preserve its exit
    // status instead of reporting success as soon as CreateProcess succeeds.
    DWORD exitCode = 3;
    if (WaitForSingleObject(process, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(process, &exitCode)) return 3;
    return static_cast<int>(exitCode);
}

int StartOriginal(const std::wstring& root, const std::wstring& executable,
                  const wchar_t* args,
                  const std::wstring& reason) {
    std::wstring command = NukeCommandLine(executable, args);
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(executable.c_str(),
        command.data(), nullptr, nullptr, FALSE, 0, nullptr, root.c_str(), &startup, &process) != FALSE;
    if (started) { CloseHandle(process.hThread); CloseHandle(process.hProcess); }
    const std::wstring message = reason + (started
        ? L"\n已启动原版 Nuke，本次未加载汉化。"
        : L"\n原版 Nuke 启动也失败，请直接运行原程序检查。");
    MessageBoxW(nullptr, message.c_str(), L"Nuke 中文补丁", MB_OK | MB_ICONWARNING);
    return started ? 0 : 3;
}

} // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR cmdLine, int) {
    const std::wstring own = ExePath();
    const std::wstring dir = ParentDir(own);
    const HostLocation location = FindNukeHost(dir);
    const std::wstring& root = location.root;
    const std::wstring exePath = location.host
        ? root + L"\\" + location.host->executable : std::wstring();
    const std::wstring arguments = ModeArguments(kLauncherMode, cmdLine);

    if (!location.host) {
        MessageBoxW(nullptr,
                    L"找不到唯一的相邻 x64 Nuke 15.0、15.1、15.2、16.0、16.1、17.0 或 17.1 主程序。请检查安装目录。",
                    L"Nuke 中文补丁", MB_OK | MB_ICONERROR);
        return 1;
    }
    const std::wstring dllPath = dir + L"\\" + location.host->hookRelativePath;
    const bool terminal = IsNonInteractiveInvocation(arguments.c_str());
    if (!terminal && !IsFile(dllPath))
        return StartOriginal(root, exePath, arguments.c_str(), L"找不到汉化 DLL。");
    if (!terminal && !NukeHostCompatibility::hasRequiredQt(root, *location.host))
        return StartOriginal(root, exePath, arguments.c_str(),
            location.host->qtMajor == 5
                ? L"此版汉化需要完整、同版的 x64 Qt 5.15.2 组件。"
                : L"此版汉化需要完整、同版的 x64 Qt 6.5.3 组件。");
    const auto missing = terminal ? std::wstring() :
        NukeQtCompatibility::missingQtImport(dllPath, root, location.host->qtMajor);
    if (!missing.empty()) return StartOriginal(root, exePath, arguments.c_str(), missing);

    if (!terminal && !WaitForExistingNukeTransition(exePath, dllPath, 30000)) {
        MessageBoxW(nullptr, L"上一个 Nuke 进程仍在关闭。请稍后再打开工程。",
                    L"Nuke 中文补丁", MB_OK | MB_ICONWARNING);
        return 3;
    }

    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cl = NukeCommandLine(exePath, arguments.c_str());
    std::vector<wchar_t> clBuf(cl.begin(), cl.end()); clBuf.push_back(L'\0');

    if (!CreateProcessW(exePath.c_str(), clBuf.data(), nullptr, nullptr, FALSE,
                        0, nullptr, root.c_str(), &si, &pi)) {
        MessageBoxW(nullptr, L"无法启动相邻目录中的 Nuke 主程序。",
                    L"Nuke 中文补丁", MB_OK | MB_ICONERROR);
        return 2;
    }

    if (terminal) {
        CloseHandle(pi.hThread);
        const int exitCode = WaitForOriginalExit(pi.hProcess);
        CloseHandle(pi.hProcess);
        return exitCode;
    }

    // Loading Qt Quick from a remote thread before QApplication is constructed
    // can register that thread as Qt 6's main thread. QPixmap then fails during
    // Windows platform initialization. Let the host create its GUI first.
    // An idle native licensing/helper window does not prove that Qt is ready.
    // The DLL's Qt imports initialize before its worker can wait for QApplication.
    const GuiReadiness readiness = WaitForQtGui(pi.hProcess, pi.dwProcessId, 300000);
    if (readiness == GuiReadiness::ProcessExited) {
        DWORD exitCode = 3;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        if (exitCode == 0) return 0; // The user closed it or Nuke handed off the project.
        MessageBoxW(nullptr, L"Nuke 在汉化加载前异常退出。请检查原版软件的启动日志。",
                    L"Nuke 中文补丁", MB_OK | MB_ICONWARNING);
        return 3;
    }
    if (readiness != GuiReadiness::Ready) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        MessageBoxW(nullptr, L"Nuke 未在等待时间内完成界面初始化。本次保留原版运行，请稍后通过中文启动器重新打开。",
                    L"Nuke 中文补丁", MB_OK | MB_ICONWARNING);
        return 3;
    }

    size_t bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(pi.hProcess, nullptr, bytes,
                                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    SIZE_T written = 0;
    bool pathOk = remote &&
        WriteProcessMemory(pi.hProcess, remote, dllPath.c_str(), bytes, &written) &&
        written == bytes;

    auto loadLib = ResolveLoadLibrary(pi.dwProcessId);
    HANDLE thread = nullptr;
    if (pathOk && loadLib)
        thread = CreateRemoteThread(pi.hProcess, nullptr, 0, loadLib, remote, 0, nullptr);

    bool ok = false;
    bool remoteThreadCompleted = false;
    if (thread) {
        DWORD wait = WaitForSingleObject(thread, 30000);
        remoteThreadCompleted = wait == WAIT_OBJECT_0;
        const bool loaded = remoteThreadCompleted &&
                            HasLoadedModule(pi.dwProcessId, dllPath);
        CloseHandle(thread);
        ok = loaded;
    }

    // A timed-out loader may still read the path. Leave that small allocation
    // to process teardown. Never terminate a now-interactive Nuke session.
    if (remote && (!thread || remoteThreadCompleted))
        VirtualFreeEx(pi.hProcess, remote, 0, MEM_RELEASE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!ok) MessageBoxW(nullptr, L"汉化 DLL 未能完成加载，当前 Nuke 会话已保留。请退出软件后修复补丁，再通过中文启动器打开。",
                         L"Nuke 中文补丁", MB_OK | MB_ICONWARNING);
    return ok ? 0 : 3;
}
