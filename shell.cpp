#include "stdafx.h"
#include "Shell.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

// Kontrak FINAL (jangan diubah lagi):
//   explorer.exe = forwarder tipis. Semua shell di desktop.dll.
//   Desktop_RunShell:  int Desktop_RunShell(void)  -- BLOCKING, loop di dalam desktop.dll.
//   explorer.exe TIDAK boleh membuat message loop kedua setelah memanggilnya.
//   explorer.exe TIDAK boleh memanggilnya 2x dalam satu proses / 2 proses.
//   File manager = panggil exe sendiri dengan argumen "/e" (BUKAN "" / tanpa argumen),
//   karena tanpa argumen = perintah shell (IsShellCommandLine("") == true).

typedef int (*PFN_RUNSHELL)(void);
typedef BOOL (*PFN_CREATE)(void);
typedef void (*PFN_DESTROY)(void);

// --- Singleton: panel sudah ada? ---
static BOOL ShellAlreadyRunning(void) {
    if (FindWindowW(L"Win7DesktopClass2", NULL)) return TRUE;
    if (FindWindowW(L"Win7TaskbarClass2", NULL)) return TRUE;
    if (FindWindowW(L"Progman", NULL)) return TRUE;
    if (FindWindowW(L"Shell_TrayWnd", NULL)) return TRUE;
    return FALSE;
}

static void OpenFileManagerOnly(void) {
    // PENTING: "/e" = Explorer++ file manager. "" akan dianggap shell -> rekursi tak berujung.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    ShellExecuteW(NULL, L"open", exe, L"/e", NULL, SW_SHOW);
}

bool IsShellCommandLine(const wchar_t* cmd) {
    // cmd = GetCommandLineW() lengkap, termasuk nama exe.
    // Aturan:
    //   "" / hanya exe saja            -> SHELL (dipakai wineboot / Winlogon Shell=explorer.exe)
    //   mengandung /desktop, /shell, desktop=shell -> SHELL
    //   mengandung /e /n /root /select /separate /factory -> FILE MANAGER (bukan shell)
    //   mengandung path folder / file  -> FILE MANAGER
    if (!cmd || !*cmd) return true;
    // File-manager duluan: kalau ada switch file-manager, itu menang atas kata "shell" di path.
    // Contoh: explorer.exe /e,C:\Users  -> file manager, bukan shell.
    if (StrStrIW(cmd, L"/e,") || StrStrIW(cmd, L"/e ") || StrStrIW(cmd, L"/n,") || StrStrIW(cmd, L"/n ") ||
        StrStrIW(cmd, L"/root") || StrStrIW(cmd, L"/select") || StrStrIW(cmd, L"/separate") || StrStrIW(cmd, L"/factory"))
        return false;
    if (StrStrIW(cmd, L"/desktop") || StrStrIW(cmd, L"/shell") || StrStrIW(cmd, L"desktop=shell"))
        return true;
    // Hanya nama exe saja (tanpa argumen setelah .exe) -> shell.
    // Cari ".exe" lalu lihat sisanya: kalau hanya spasi / kosong -> shell.
    const wchar_t* exe = StrStrIW(cmd, L".exe");
    if (exe) {
        const wchar_t* rest = exe + 4;
        while (*rest == L' ' || *rest == L'\t' || *rest == L'"') rest++;
        if (*rest == L'\0') return true;
        // Ada argumen lain yang bukan switch shell -> file manager (mis. path folder).
        return false;
    }
    // Tanpa .exe (jarang): anggap shell supaya wineboot tidak gagal.
    return true;
}

int RunShellMode(void) {
    // 1. Panel sudah ada -> JANGAN panggil Desktop_RunShell lagi.
    //    Ini penyebab "Shell No. 1" berulang + taskbar ganda.
    //    Perintah shell kedua hanya buka file manager.
    if (ShellAlreadyRunning()) {
        OpenFileManagerOnly();
        return 0;
    }
    // 2. Mutex proses: cegah 2 explorer.exe shell jalan bersamaan (wineboot + winlogon + autostart).
    HANDLE hMutex = CreateMutexW(NULL, FALSE, L"Win7Shell_Singleton_Mutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Mutex ada tapi jendela belum sempat dibuat (race) -> tunggu sebentar, cek lagi.
        Sleep(500);
        if (ShellAlreadyRunning()) { CloseHandle(hMutex); OpenFileManagerOnly(); return 0; }
        // Kalau tetap tidak ada jendela, lanjut: mutex ini yang akan jadi pemilik.
    }
    // 3. Cari desktop.dll: di samping exe dulu, lalu system32, lalu PATH.
    wchar_t dir[MAX_PATH]; GetModuleFileNameW(NULL, dir, MAX_PATH); PathRemoveFileSpecW(dir);
    wchar_t dllPath[MAX_PATH]; wsprintfW(dllPath, L"%s\\desktop.dll", dir);
    HMODULE dll = LoadLibraryW(dllPath);
    if (!dll) {
        wchar_t sysDir[MAX_PATH];
        if (GetSystemDirectoryW(sysDir, MAX_PATH)) {
            wchar_t p2[MAX_PATH]; wsprintfW(p2, L"%s\\desktop.dll", sysDir);
            dll = LoadLibraryW(p2);
        }
    }
    if (!dll) dll = LoadLibraryW(L"desktop.dll");
    if (!dll) {
        DWORD err = GetLastError();
        wchar_t msg[512];
        wsprintfW(msg, L"desktop.dll tidak ditemukan (err %lu).\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka.", err);
        MessageBoxW(NULL, msg, L"Explorer Shell - desktop.dll hilang", MB_ICONWARNING | MB_OK);
        if (hMutex) CloseHandle(hMutex);
        OpenFileManagerOnly();
        return 0;
    }
    // 4. Entry baru: Desktop_RunShell (BLOCKING, int). Jangan loop lagi setelahnya.
    PFN_RUNSHELL runShell = (PFN_RUNSHELL)GetProcAddress(dll, "Desktop_RunShell");
    if (runShell) {
        int r = runShell(); // 0 = shell jalan sampai user logoff / WM_QUIT. 1 = BuildShell gagal.
        FreeLibrary(dll);
        if (hMutex) CloseHandle(hMutex);
        if (r != 0) {
            // BuildShell gagal (mis. jendela tidak bisa dibuat) -> jangan layar hitam.
            // Buka file manager supaya user tetap bisa kerja.
            OpenFileManagerOnly();
        }
        return r;
    }
    // 5. Fallback desktop.dll lama (tanpa Desktop_RunShell): Desktop_Create + loop di sini.
    //    Hanya dipakai kalau desktop.dll lama. Loop ini HANYA di jalur fallback.
    PFN_CREATE create = (PFN_CREATE)GetProcAddress(dll, "Desktop_Create");
    if (!create || !create()) {
        MessageBoxW(NULL, L"Desktop_RunShell dan Desktop_Create di desktop.dll tidak ditemukan / gagal.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka.", L"Explorer Shell - desktop.dll tidak cocok", MB_ICONWARNING | MB_OK);
        FreeLibrary(dll);
        if (hMutex) CloseHandle(hMutex);
        OpenFileManagerOnly();
        return 0;
    }
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    PFN_DESTROY destroy = (PFN_DESTROY)GetProcAddress(dll, "Desktop_Destroy");
    if (destroy) destroy();
    FreeLibrary(dll);
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
