#include "stdafx.h"
#include "Shell.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

typedef BOOL (*PFN_CREATE)();
typedef void (*PFN_DESTROY)();
typedef int (*PFN_RUNSHELL)(); // Desktop_RunShell di desktop.dll - urus SEMUA urusan shell

// Dipanggil WinMain.obj - nama + signature HARUS persis seperti di log:
// bool IsShellCommandLine(wchar_t const*)
// int RunShellMode(void)
bool IsShellCommandLine(const wchar_t* cmd) {
    if (!cmd || !*cmd) return true;
    if (StrStrIW(cmd, L"/desktop") || StrStrIW(cmd, L"/shell") || StrStrIW(cmd, L"desktop=shell")) return true;
    return false;
}

static void OpenFileManagerOnly() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    ShellExecuteW(NULL, L"open", exe, L"", NULL, SW_SHOW);
}

int RunShellMode(void) {
    // explorer.exe TIDAK ambil keputusan shell di sini.
    // Kalau perintah shell -> limpahkan SEMUA ke desktop.dll.
    // explorer.exe hanya urus file manager.
    wchar_t dir[MAX_PATH]; GetModuleFileNameW(NULL, dir, MAX_PATH); PathRemoveFileSpecW(dir);
    wchar_t dllPath[MAX_PATH]; wsprintfW(dllPath, L"%s\\desktop.dll", dir);
    HMODULE dll = LoadLibraryW(dllPath);
    if (!dll) dll = LoadLibraryW(L"desktop.dll");
    if (!dll) {
        MessageBoxW(NULL, L"desktop.dll tidak ditemukan.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - desktop.dll hilang", MB_ICONWARNING | MB_OK);
        OpenFileManagerOnly();
        return 0;
    }
    // Coba entry baru dulu: Desktop_RunShell (urus semua urusan shell di dalam desktop.dll)
    PFN_RUNSHELL runShell = (PFN_RUNSHELL)GetProcAddress(dll, "Desktop_RunShell");
    if (runShell) {
        int r = runShell(); // 0 = sudah ditangani di dalam desktop.dll (bikin panel / tanya / buka file manager)
        FreeLibrary(dll);
        return r;
    }
    // Fallback untuk desktop.dll lama yang belum ada Desktop_RunShell: pakai cara lama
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
