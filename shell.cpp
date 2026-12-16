#include "stdafx.h"
#include "Shell.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
// shell.cpp v12 (perbaiki build v11: MAKEINTATOMW -> MAKEINTATOM) - KOMPREHENSIF dari Wine 8.0, bukan tambal-sulam.
// Sumber yang dipelajari:
//  programs/explorer/explorer.c (Wine 8.0): struct parameters { explorer_mode, systray_mode, desktop_mode, root, selection }
//   ParseCommandLine: /desktop -> desktop_mode, /systray -> systray_mode, /e,/n,/root,/select -> file manager
//   WinMain: desktop_mode -> manage_desktop(); systray -> do_systray_loop(); else file manager / winefile.
//   TIDAK ADA /Embedding, /factory, /NoShell di explorer Wine. Itu urusan COM shell32, bukan explorer.exe.
//  programs/explorer/desktop.c (Wine 8.0, manage_desktop):
//   hwnd = CreateWindowExW(0, DESKTOP_CLASS_ATOM /* MAKEINTATOM(32769) */, NULL,
//            WS_POPUP|WS_CLIPSIBLINGS|WS_CLIPCHILDREN, 0,0, W,H, 0,0,0, NULL);
//   if (hwnd != GetDesktopWindow()) return; // some other process beat us to it
//   SetWindowLongPtrW(hwnd, GWLP_WNDPROC, desktop_wnd_proc); // WM_SYSCOMMAND SC_CLOSE->Exit, WM_SETCURSOR, WM_NCHITTEST HTCLIENT, WM_ERASEBKGND/WM_PAINT PaintDesktop
//   while (GetMessageW(...)) DispatchMessageW(...);
//  dlls/win32u/winstation.c (Wine 8.0, get_desktop_window):
//   Wine (bukan wineboot) yang meluncurkan C:\windows\system32\explorer.exe /desktop
//   untuk membuat desktop window. Kalau explorer kita tidak buat jendela atom 32769,
//   get_desktop_window() gagal -> "failed to start explorer c0000135" + "get_desktop_window failed"
//   MESKIPUN file explorer.exe + desktop.dll ada.
// Kesalahan v9/v10 yang diperbaiki v11:
//  1. v9/v10 anggap "tanpa argumen = shell". SALAH menurut Wine: explorer tanpa argumen = file manager (winefile).
//     Yang minta shell adalah argumen /desktop dari win32u. v11: tanpa argumen -> file manager.
//  2. v9/v10 anggap /Embedding,/factory,/separate,/idlist = shell. SALAH: tidak ada di ParseCommandLine Wine.
//     v11: hanya /desktop, /systray, /e, /n, /root, /select yang dikenali; sisanya -> file manager (seperti Wine: "unrecognized options as file to open").
//  3. v9/v10 delegasikan SEMUA ke Desktop_RunShell, desktop.dll buat Progman sendiri -> 2 desktop.
//     v11: explorer.exe SENDIRI yang buat desktop window atom 32769 (manage_desktop), lalu desktop.dll
//     menempelkan UI Win7 (DefView/SysListView32, taskbar, StartMenu, tray) sebagai ANAK jendela itu.
//     Satu desktop, satu pemilik: Wine.
//  4. v9 MessageBox + file manager kedua saat desktop.dll gagal -> Shell No.1/2/3. v11: tidak ada MessageBox,
//     tidak ada proses kedua. Gagal -> OutputDebugString + return 1, proses keluar diam.
//  5. v9/v10 tidak ada mutex? v10 sudah ada. v11 pertahankan mutex, tapi mutex dipegang SELAMA manage_desktop jalan,
//     bukan hanya saat load.
typedef int (*PFN_RUNSHELL)();
#ifndef DESKTOP_CLASS_ATOM
#define DESKTOP_CLASS_ATOM ((LPCWSTR)(ULONG_PTR)32769) // = MAKEINTATOM(32769), atom kelas desktop Wine (desktop.c)
#endif
static HANDLE g_hShellMutex = NULL;
static HWND g_hWineDesktop = NULL;
static LRESULT CALLBACK WineDesktopWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    // = desktop_wnd_proc Wine 8.0 desktop.c
    switch (msg) {
    case WM_SYSCOMMAND: if ((wp & 0xfff0) == SC_CLOSE) { PostQuitMessage(0); return 0; } break;
    case WM_SETCURSOR: SetCursor(LoadCursorW(NULL, IDC_ARROW)); return TRUE;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_ERASEBKGND: return TRUE; // latar digambar desktop.dll (wallpaper), bukan di sini
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); EndPaint(hwnd, &ps); return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static BOOL ParseDesktopArg(const wchar_t* cmd, wchar_t* nameOut, int nameCap, int* pW, int* pH) {
    // /desktop=name[,WxH]  atau  /desktop  atau  /desktop=shell,WxH  -> nama diabaikan, W/H dipakai
    // Mengikuti Wine: explorer /desktop=name[,widthxheight] app.exe [args]
    *pW = 0; *pH = 0; if (nameOut) nameOut[0] = 0;
    const wchar_t* p = wcsstr(cmd, L"/desktop");
    if (!p) p = wcsstr(cmd, L"/DESKTOP");
    if (!p) return FALSE;
    p += 8; if (*p == L'=' || *p == L':') p++;
    // nama sampai ',' atau spasi
    int i = 0; while (*p && *p != L',' && *p != L' ' && *p != L'\t' && i < nameCap-1) nameOut[i++] = *p++;
    if (nameOut) nameOut[i] = 0;
    if (*p == L',') { p++; *pW = _wtoi(p); const wchar_t* x = wcschr(p, L'x'); if (x) *pH = _wtoi(x+1); }
    return TRUE;
}
static HMODULE TryLoadDesktop(LPCWSTR fullPath) {
    HMODULE dll = LoadLibraryW(fullPath); if (!dll) return NULL;
    if (!GetProcAddress(dll, "Desktop_RunShell")) { FreeLibrary(dll); return NULL; } // tolak stub FakeDll 1KB
    return dll;
}
// Dipanggil WinMain.obj. HANYA /desktop dan /systray yang shell/desktop. Sisanya file manager.
bool IsShellCommandLine(const wchar_t* cmd) {
    if (!cmd) return false;
    if (wcsstr(cmd, L"/desktop") || wcsstr(cmd, L"/DESKTOP") || wcsstr(cmd, L"/systray") || wcsstr(cmd, L"/SYSTRAY")) return true;
    return false; // tanpa argumen, /e, /n, /root, /select, /Embedding, dll -> file manager (seperti Wine)
}
int RunShellMode(void) {
    // Mutex selama shell jalan: shell kedua keluar, tidak buat Shell No.2
    g_hShellMutex = CreateMutexW(NULL, TRUE, L"WineExplorerShellMutex");
    if (g_hShellMutex && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(g_hShellMutex); g_hShellMutex = NULL; return 0; }
    OleInitialize(NULL);
    // 1. manage_desktop (Wine 8.0 desktop.c): buat desktop window atom 32769
    wchar_t dname[128]; int fw = 0, fh = 0; ParseDesktopArg(GetCommandLineW(), dname, 128, &fw, &fh);
    int sw = (fw > 0 ? fw : GetSystemMetrics(SM_CXSCREEN));
    int sh = (fh > 0 ? fh : GetSystemMetrics(SM_CYSCREEN));
    g_hWineDesktop = CreateWindowExW(0, DESKTOP_CLASS_ATOM, NULL, WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, sw, sh, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!g_hWineDesktop || g_hWineDesktop != GetDesktopWindow()) {
        // Some other process beat us to it (persis Wine) -> keluar, jangan buat desktop kedua
        OutputDebugStringW(L"[explorer.exe] Desktop window bukan milik kita (sudah ada), keluar.\n");
        OleUninitialize(); if (g_hShellMutex) { ReleaseMutex(g_hShellMutex); CloseHandle(g_hShellMutex); g_hShellMutex = NULL; }
        return 0;
    }
    SetWindowLongPtrW(g_hWineDesktop, GWLP_WNDPROC, (LONG_PTR)WineDesktopWndProc);
    // 2. Load desktop.dll ASLI (verifikasi export), lalu Desktop_RunShell menempelkan UI Win7 ke jendela ini.
    //    desktop.dll fix6: GetDesktopWindow() = jendela ini, DefView/SysListView32/taskbar/tray = anaknya.
    HMODULE dll = NULL; wchar_t path[MAX_PATH];
    if (GetSystemDirectoryW(path, MAX_PATH)) { PathAppendW(path, L"desktop.dll"); dll = TryLoadDesktop(path); }
    if (!dll && GetWindowsDirectoryW(path, MAX_PATH)) { PathAppendW(path, L"desktop.dll"); dll = TryLoadDesktop(path); }
    if (!dll) { wchar_t dir[MAX_PATH]; GetModuleFileNameW(NULL, dir, MAX_PATH); PathRemoveFileSpecW(dir); wsprintfW(path, L"%s\\desktop.dll", dir); dll = TryLoadDesktop(path); }
    if (!dll) dll = TryLoadDesktop(L"desktop.dll");
    int r = 1;
    if (dll) {
        PFN_RUNSHELL runShell = (PFN_RUNSHELL)GetProcAddress(dll, "Desktop_RunShell");
        if (runShell) r = runShell(); // message loop di dalam desktop.dll; keluar saat WM_QUIT / SC_CLOSE
        FreeLibrary(dll);
    } else {
        // desktop.dll tidak ada / hanya stub: JANGAN buka file manager kedua, JANGAN MessageBox.
        // Biarkan desktop window Wine tetap ada (kosong) supaya Wine tidak laporkan c0000135 berulang.
        // Message loop minimal supaya proses tidak langsung mati dan Wine tidak relaunch berkali-kali.
        OutputDebugStringW(L"[explorer.exe] desktop.dll asli tidak ketemu / hanya stub. Desktop Wine dibiarkan kosong.\n");
        MSG msg; while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        r = 0;
    }
    OleUninitialize();
    if (g_hShellMutex) { ReleaseMutex(g_hShellMutex); CloseHandle(g_hShellMutex); g_hShellMutex = NULL; }
    return r;
}
