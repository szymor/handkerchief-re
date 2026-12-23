// launch.exe GAME.exe ORACLE.dll: starts the game with the DLL loaded first.
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv)
{
    if (argc != 3) return fprintf(stderr, "usage: launch GAME.exe ORACLE.dll\n"), 2;
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    char line[] = "HDKWIN.exe -w";  // windowed, no question
    if (!CreateProcessA(argv[1], line, 0, 0, TRUE, CREATE_SUSPENDED, 0, 0, &si, &pi)) return fprintf(stderr, "cannot start the game\n"), 1;
    void* p = VirtualAllocEx(pi.hProcess, 0, 4096, MEM_COMMIT, PAGE_READWRITE);
    WriteProcessMemory(pi.hProcess, p, argv[2], strlen(argv[2]) + 1, 0);
    HANDLE t = CreateRemoteThread(pi.hProcess, 0, 0, (LPTHREAD_START_ROUTINE)(void*)GetProcAddress(GetModuleHandleA("kernel32"), "LoadLibraryA"), p, 0, 0);
    DWORD ok = 0;
    WaitForSingleObject(t, 20000);
    GetExitCodeThread(t, &ok);
    if (!ok) {
        fprintf(stderr, "cannot load the DLL\n");
        TerminateProcess(pi.hProcess, 1);
        return 1;
    }
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    return 0;
}
