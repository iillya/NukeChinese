#include "../launcher.cpp"
#include <iostream>

bool checkGuiReadiness() {
    const HANDLE process = GetCurrentProcess();
    if (WaitForQtGui(process, 0, 0) != GuiReadiness::TimedOut ||
        WaitForQtGui(nullptr, GetCurrentProcessId(), 0) != GuiReadiness::WaitFailed)
        return false;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    auto checkWindow = [instance, process](const wchar_t* className, bool visible,
                                           GuiReadiness expected) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = className;
        if (!RegisterClassW(&windowClass)) return false;
        // An off-screen, non-activating fixture tests only the launcher policy;
        // it never reads or interacts with Nuke or the user's desktop windows.
        const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            className, L"Readiness fixture", WS_POPUP | (visible ? WS_VISIBLE : 0),
            -32000, -32000, 1, 1, nullptr, nullptr, instance, nullptr);
        const bool result = window && WaitForQtGui(process, GetCurrentProcessId(), 0) == expected;
        if (window) DestroyWindow(window);
        UnregisterClassW(className, instance);
        return result;
    };
    if (!checkWindow(L"NukeChineseNativeFixture", true, GuiReadiness::TimedOut) ||
        !checkWindow(L"QtNukeChineseHiddenFixture", false, GuiReadiness::TimedOut) ||
        !checkWindow(L"QtNukeChineseVisibleFixture", true, GuiReadiness::Ready)) return false;
    const std::wstring executable = ExePath();
    std::wstring command = L"\"" + executable + L"\" --exit-child";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) return false;
    const bool exited = WaitForQtGui(child.hProcess, child.dwProcessId, 10000) ==
                        GuiReadiness::ProcessExited;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return exited;
}

bool checkOriginalExitStatus() {
    if (WaitForOriginalExit(nullptr) != 3) return false;
    const std::wstring executable = ExePath();
    for (const int expected : {0, 37}) {
        std::wstring command = L"\"" + executable + L"\" --exit-child " +
            std::to_wstring(expected) + L" 150";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION child{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr,
                FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) return false;
        const int actual = WaitForOriginalExit(child.hProcess);
        const bool stopped = WaitForSingleObject(child.hProcess, 0) == WAIT_OBJECT_0;
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        if (!stopped || actual != expected) return false;
    }
    return true;
}

bool checkHostMappings(const std::wstring& image, const std::wstring& directory) {
    if (!CreateDirectoryW(directory.c_str(), nullptr)) return false;
    bool passed = true;
    const auto checkHost = [&](const NukeHostCompatibility::Host& host) {
        const std::wstring target = directory + L"\\" + host.executable;
        if (!CopyFileW(image.c_str(), target.c_str(), TRUE)) return false;
        const auto* selected = NukeHostCompatibility::installedHost(directory);
        const HostLocation location = FindNukeHost(directory + L"\\ChineseLauncher");
        const bool matched = selected == &host && location.root == directory &&
            location.host == &host && host.qtMajor == (host.executable[4] == L'1' &&
                host.executable[5] == L'5' ? 5u : 6u);
        DeleteFileW(target.c_str());
        return matched;
    };
    for (const auto& host : NukeHostCompatibility::kQt5Hosts)
        if (!checkHost(host)) { passed = false; break; }
    for (const auto& host : NukeHostCompatibility::kQt6Hosts)
        if (passed && !checkHost(host)) { passed = false; break; }
    const std::wstring first = directory + L"\\" + NukeHostCompatibility::kQt5Hosts[0].executable;
    const std::wstring second = directory + L"\\" + NukeHostCompatibility::kQt6Hosts[1].executable;
    if (passed && CopyFileW(image.c_str(), first.c_str(), TRUE) &&
        CopyFileW(image.c_str(), second.c_str(), TRUE)) {
        passed = !NukeHostCompatibility::installedHost(directory) &&
                 !FindNukeHost(directory + L"\\ChineseLauncher").host;
    } else passed = false;
    DeleteFileW(first.c_str());
    DeleteFileW(second.c_str());
    return RemoveDirectoryW(directory.c_str()) && passed;
}

bool checkQtFamilyFixtures(const std::wstring& version0, const std::wstring& version1,
                           const std::wstring& directory) {
    if (!CreateDirectoryW(directory.c_str(), nullptr)) return false;
    constexpr const wchar_t* modules[] = {
        L"Qt6Core.dll", L"Qt6Gui.dll", L"Qt6Widgets.dll",
        L"Qt6Qml.dll", L"Qt6Quick.dll", L"Qt6QuickWidgets.dll"};
    bool passed = true;
    for (const wchar_t* name : modules)
        if (!CopyFileW(version0.c_str(), (directory + L"\\" + name).c_str(), TRUE)) {
            passed = false;
            break;
        }
    if (passed)
        passed = NukeHostCompatibility::hasRequiredQt(directory,
            NukeHostCompatibility::kQt6Hosts[0]);
    if (passed) {
        passed = CopyFileW(version1.c_str(), (directory + L"\\Qt6Gui.dll").c_str(), FALSE) &&
                 !NukeHostCompatibility::hasRequiredQt(directory,
                     NukeHostCompatibility::kQt6Hosts[0]);
    }
    if (passed) {
        for (const wchar_t* name : modules)
            if (!CopyFileW(version1.c_str(), (directory + L"\\" + name).c_str(), FALSE)) {
                passed = false;
                break;
            }
        if (passed)
            passed = NukeQtCompatibility::completeFamily(directory, 6) &&
                     !NukeHostCompatibility::hasRequiredQt(directory,
                         NukeHostCompatibility::kQt6Hosts[0]);
    }
    for (const wchar_t* name : modules)
        DeleteFileW((directory + L"\\" + name).c_str());
    return RemoveDirectoryW(directory.c_str()) && passed;
}

int wmain(int argc, wchar_t** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (argc >= 2 && wcscmp(argv[1], L"--exit-child") == 0) {
        if (argc > 3) Sleep(static_cast<DWORD>(_wtoi(argv[3])));
        return argc > 2 ? _wtoi(argv[2]) : 0;
    }
    if (argc != 12) return 2;
    const std::wstring hostRoot(argv[2]);
    if (FindNukeHost(hostRoot + L"\\ChineseLauncher").root != hostRoot ||
        FindNukeHost(hostRoot + L"\\Elsewhere").host ||
        FindNukeHost(ParentDir(ExePath())).host) return 9;
    std::wcout << L"launcher binds only to its adjacent Nuke host=PASS\n";
    const std::wstring quotedHost = L"\"" + hostRoot + L"\\Nuke17.1.exe\"";
    const std::wstring executable = hostRoot + L"\\Nuke17.1.exe";
    if (ModeArguments(L"", nullptr) != L"" ||
        ModeArguments(L"--nukex", nullptr) != L"--nukex" ||
        ModeArguments(L"--studio", L"\"D:\\项目 空格\\shot.hrox\"") !=
            L"--studio \"D:\\项目 空格\\shot.hrox\"" ||
        !IsNonInteractiveInvocation(ModeArguments(L"--nukex", L"-t script.py").c_str()) ||
        NukeCommandLine(executable, nullptr) != quotedHost ||
        NukeCommandLine(executable, L"--nukex") != quotedHost + L" --nukex" ||
        NukeCommandLine(executable, L"--studio \"D:\\项目 空格\\shot.hrox\"") !=
            quotedHost + L" --studio \"D:\\项目 空格\\shot.hrox\"") return 10;
    std::wcout << L"NukeX and Studio mode arguments preserve project paths=PASS\n";
    const std::wstring fixture = std::wstring(argv[8]) + L"-" +
        std::to_wstring(GetCurrentProcessId());
    if (!checkHostMappings(argv[1], fixture)) return 11;
    std::wcout << L"explicit 15.0-17.1 host map and cross-family ambiguity rejection=PASS\n";
    if (!checkQtFamilyFixtures(argv[3], argv[4], fixture)) return 13;
    std::wcout << L"six-module Qt 6.5.3 exact version and mixed-family rejection=PASS\n";
    if (!checkGuiReadiness()) return 8;
    std::wcout << L"Qt GUI readiness / native-window / hidden-window / exit guards=PASS\n";
    for (const wchar_t* args : {L"-t script.py", L"-m 2 -ti script.py", L"--tg script.py",
         L"-x scene.nk", L"-X Write1 scene.nk", L"--help", L"--version", L"--gpulist",
         L"-d display.nk -t tool.py", L"--log-file output.nk --help"})
        if (!IsNonInteractiveInvocation(args)) return 5;
    for (const wchar_t* args : {L"", L"--nukex", L"--studio", L"--nukex \"C:\\项目 空格\\shot.nk\"",
         L"--studio \"D:\\项目 空格\\shot.hrox\"", L"--nc --studio",
         L"\"C:\\项目 空格\\-t.nk\"",
         L"--studio --script tool.py -t", L"tool.py -x", L"-- --help.nk",
         L"--workspace -t --studio", L"-d -x scene.nk", L"scene.nk -x",
         L"--studio --script=tool.py -t"})
        if (IsNonInteractiveInvocation(args)) return 6;
    std::wcout << L"GUI/render/script invocation separation=PASS\n";
    if (!checkOriginalExitStatus()) return 17;
    std::wcout << L"terminal invocation waits and preserves original success/failure exit codes=PASS\n";
    const auto localLoadLibrary = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    if (ResolveLoadLibrary(GetCurrentProcessId()) !=
        reinterpret_cast<LPTHREAD_START_ROUTINE>(localLoadLibrary) ||
        ResolveLoadLibrary(MAXDWORD) != nullptr) return 4;
    std::wcout << L"remote loader address validation=PASS\n";
    using namespace NukeQtCompatibility;
    const ULONGLONG baseVersion = (6ull << 48) | (5ull << 32) | (3ull << 16);
    if (!isAmd64Image(argv[3]) || !isAmd64Image(argv[4]) ||
        fileVersion(argv[3], 6) != baseVersion ||
        fileVersion(argv[4], 6) != baseVersion + 1 ||
        fileVersion(argv[3], 5) != 0) return 7;
    std::wcout << L"four-part Qt version comparison=PASS\n";
    if (!supportedRuntime("6.5.3", 6) || !supportedRuntime("6.8.3", 6) || !supportedRuntime("6.10.3", 6) ||
        supportedRuntime("5.15.2", 6) || supportedRuntime("6.4.3", 6) ||
        supportedRuntime("6.10.bad", 6) || supportedRuntime("6.10.3.extra", 6) ||
        supportedRuntime("6", 6) || supportedRuntime(nullptr, 6)) return 3;
    // Earlier Qt 5 families cannot satisfy the Nuke 15 gate. The Qt 6 host
    // remains pinned to 6.5.3 even when the Qt 5 payload is also installed.
    for (int i = 5; i < 8; ++i)
        if (!completeFamily(argv[i], 5) || completeFamily(argv[i], 6)) return 9;
    if (!NukeHostCompatibility::hasRequiredQt(argv[11], NukeHostCompatibility::kQt5Hosts[0]) ||
        NukeHostCompatibility::hasRequiredQt(argv[5], NukeHostCompatibility::kQt5Hosts[0]) ||
        NukeHostCompatibility::hasRequiredQt(argv[6], NukeHostCompatibility::kQt5Hosts[0]) ||
        NukeHostCompatibility::hasRequiredQt(argv[11], NukeHostCompatibility::kQt6Hosts[0])) return 15;
    std::wcout << L"exact six-module Qt 5.15.2 host gate=PASS\n";
    const bool family = NukeHostCompatibility::hasRequiredQt(argv[2],
        NukeHostCompatibility::kQt6Hosts[0]);
    if (!completeFamily(argv[9], 6) ||
        NukeHostCompatibility::hasRequiredQt(argv[9], NukeHostCompatibility::kQt6Hosts[0])) return 12;
    std::wcout << L"Qt 6.8.3 SDK rejected by strict Qt 6.5.3 host gate=PASS\n";
    auto error = missingQtImport(argv[1], argv[2]);
    const auto qt5Error = missingQtImport(argv[10], argv[11], 5);
    if (!qt5Error.empty() || missingQtImport(argv[10], argv[2], 6).empty() ||
        missingQtImport(argv[1], argv[11], 5).empty()) return 16;
    // An unrelated x64 image can import Kernel32 but no Qt. It is not a
    // compatible translation hook merely because every Qt import vacuously
    // resolves.
    if (missingQtImport(ExePath(), argv[2]).empty()) return 14;
    std::wcout << L"family=" << family << L" imports=" << (error.empty() ? L"PASS" : error) << '\n';
    return family && error.empty() ? 0 : 1;
}
