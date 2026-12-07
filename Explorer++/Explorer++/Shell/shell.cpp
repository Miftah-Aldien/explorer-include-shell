#include "stdafx.h"
#include "Shell.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

typedef BOOL (*PFN_CREATE)();
typedef void (*PFN_DESTROY)();

// Dipanggil WinMain.obj - nama + signature HARUS persis seperti di log:
// bool IsShellCommandLine(wchar_t const*)
// int RunShellMode(void)
bool IsShellCommandLine(const wchar_t* cmd) {
    if (!cmd || !*cmd) return true;
    if (StrStrIW(cmd, L"/desktop") || StrStrIW(cmd, L"/shell") || StrStrIW(cmd, L"desktop=shell")) return true;
    return false;
}

int RunShellMode(void) {
    HANDLE hMutex = CreateMutexW(NULL, FALSE, L"ExplorerPlusShellSingleton");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Perintah shell ke-2: jangan tumpuk taskbar, hanya buka file manager biasa
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        ShellExecuteW(NULL, L"open", exe, L"", NULL, SW_SHOW);
        return 0;
    }
    HMODULE dll = LoadLibraryW(L"desktop.dll");
    if (!dll) {
        MessageBoxW(NULL, L"desktop.dll tidak ditemukan.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - desktop.dll hilang", MB_ICONWARNING | MB_OK);
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        ShellExecuteW(NULL, L"open", exe, L"", NULL, SW_SHOW);
        return 0;
    }
    PFN_CREATE create = (PFN_CREATE)GetProcAddress(dll, "Desktop_Create");
    if (!create || !create()) {
        MessageBoxW(NULL, L"Desktop_Create di desktop.dll gagal.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - Desktop_Create gagal", MB_ICONWARNING | MB_OK);
        FreeLibrary(dll);
        return 0;
    }
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    PFN_DESTROY destroy = (PFN_DESTROY)GetProcAddress(dll, "Desktop_Destroy");
    if (destroy) destroy();
    FreeLibrary(dll);
    return 0;
}
