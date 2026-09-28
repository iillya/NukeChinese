#include "../launcher.cpp"
#include <iostream>
int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const DWORD pid = wcstoul(argv[1], nullptr, 10);
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) return 3;
    const size_t bytes = (wcslen(argv[2]) + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    SIZE_T written = 0;
    HANDLE thread = nullptr;
    auto loader = ResolveLoadLibrary(pid);
    if (remote && loader && WriteProcessMemory(process, remote, argv[2], bytes, &written) && written == bytes)
        thread = CreateRemoteThread(process, nullptr, 0, loader, remote, 0, nullptr);
    const bool complete = thread && WaitForSingleObject(thread, 15000) == WAIT_OBJECT_0;
    DWORD status = 0;
    if (complete) { GetExitCodeThread(thread, &status); VirtualFreeEx(process, remote, 0, MEM_RELEASE); }
    else if (remote && !thread) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    if (thread) CloseHandle(thread);
    CloseHandle(process);
    const bool loaded = complete && HasLoadedModule(pid, argv[2]);
    std::cout << "qt_window=" << HasInitializedQtWindow(pid) << " complete=" << complete
              << " thread_exit=" << status << " loaded=" << loaded << '\n';
    return loaded ? 0 : 4;
}
