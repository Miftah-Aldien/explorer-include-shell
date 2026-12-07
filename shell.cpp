
// shell.cpp - Loader tipis di dalam explorer.exe (Explorer++)
// Singleton: kalau shell sudah ada, perintah shell ke-2 hanya buka file manager, tidak menumpuk taskbar.
#include "stdafx.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
typedef BOOL (*PFN_CREATE)();
typedef void (*PFN_DESTROY)();
static HANDLE g_hMutex = NULL;
static bool IsShellMode() {
    LPWSTR cmd = GetCommandLineW();
    if (!cmd || !*cmd) return true;
    if (StrStrIW(cmd, L"/desktop") || StrStrIW(cmd, L"/shell") || StrStrIW(cmd, L"desktop=shell")) return true;
    return false;
}
static bool IsShellAlreadyRunning() {
    // Cek 1: mutex global. Kalau sudah ada, berarti shell sudah jalan.
    HANDLE m = CreateMutexW(NULL, FALSE, L"Global\\MifShellDesktopSingleton");
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(m); return true; }
    g_hMutex = m; // pegang mutex ini selama shell jalan, jangan dilepas
    // Cek 2: jendela Progman / Shell_TrayWnd sudah ada (taskbar sudah ada)
    if (FindWindowW(L"Progman", NULL) || FindWindowW(L"Shell_TrayWnd", NULL)) return true;
    return false;
}
struct ShellLoader {
    ShellLoader() {
        if (!IsShellMode()) return;
        if (IsShellAlreadyRunning()) {
            // Shell sudah ada -> jangan buat taskbar lagi.
            // Return saja, biarkan WinMain Explorer++ jalan sebagai file manager.
            // Lepas mutex duplikat yang barusan dibuat (yang asli tetap dipegang shell pertama)
            return;
        }
        wchar_t dir[MAX_PATH]; GetModuleFileNameW(NULL, dir, MAX_PATH); PathRemoveFileSpecW(dir);
        wchar_t dllPath[MAX_PATH]; wsprintfW(dllPath, L"%s\\desktop.dll", dir);
        HMODULE dll = LoadLibraryW(dllPath);
        if (!dll) dll = LoadLibraryW(L"desktop.dll");
        if (!dll) {
            MessageBoxW(NULL, L"desktop.dll tidak ditemukan di folder yang sama dengan explorer.exe.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.\n\nCopy desktop.dll ke folder yang sama dengan explorer.exe untuk mengaktifkan shell.", L"Explorer Shell - desktop.dll tidak ditemukan", MB_ICONWARNING | MB_OK);
            return;
        }
        PFN_CREATE create = (PFN_CREATE)GetProcAddress(dll, "Desktop_Create");
        if (!create || !create()) {
            MessageBoxW(NULL, L"Desktop_Create di desktop.dll gagal.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - Desktop_Create gagal", MB_ICONWARNING | MB_OK);
            return;
        }
        MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        PFN_DESTROY destroy = (PFN_DESTROY)GetProcAddress(dll, "Desktop_Destroy");
        if (destroy) destroy();
        ExitProcess(0);
    }
};
static ShellLoader g_shellLoader;
