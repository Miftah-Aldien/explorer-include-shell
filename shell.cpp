#include "stdafx.h"
#include "Shell.h"
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

typedef BOOL (*PFN_CREATE)();
typedef void (*PFN_DESTROY)();
typedef int (*PFN_RUNSHELL)();
typedef int (__cdecl *PFN_RUNSHELLEX)(const wchar_t*); // Desktop_RunShellEx(params) - params = L"nama,WxH|program args" atau L""

// Dipanggil WinMain.obj - nama + signature HARUS persis seperti di log:
// bool IsShellCommandLine(wchar_t const*)
// int RunShellMode(void)
//
// PERBAIKAN v9 - kenapa versi lama gagal jadi shell Wine:
// 1. Versi lama: if (!cmd || !*cmd) return true;
//    GetCommandLineW() TIDAK PERNAH kosong, isinya selalu "C:\...\explorer.exe" + arg.
//    Jadi cabang itu tidak pernah kena.
// 2. Versi lama: hanya cek StrStrIW(cmd, "/desktop").
//    Kalau Wine menjalankan explorer.exe TANPA argumen (cara Wine boot /
//    get_desktop_window meminta shell), cmd hanya berisi path exe saja,
//    tidak ada "/desktop", jadi return false -> WinMain jatuh ke file manager.
//    Wine menunggu desktop window, tidak dapat, lalu lapor:
//    "failed to start explorer c0000135" + "get_desktop_window failed".
//    Padahal file-nya ada, desktop.dll-nya ada.
// 3. Versi lama: OpenFileManagerOnly() pakai ShellExecute(exe, "").
//    "" = tanpa argumen = setelah perbaikan no.2 akan dianggap shell lagi
//    -> rekursi RunShellMode -> loop. Makanya sekarang pakai "/e" eksplisit
//    + CreateProcess, bukan ShellExecute.
// 4. "/e", "/select", "/n", "/root" adalah file manager, BUKAN shell.
//    Harus tetap return false supaya Explorer++ buka file manager.
bool IsShellCommandLine(const wchar_t* cmd) {
    if (!cmd) return true;
    // Lewati token pertama = path exe-nya sendiri ("..." atau C:\...exe).
    // Sisanya = argumen asli yang dikirim Wine / pemanggil.
    const wchar_t* p = cmd;
    if (*p == L'"') {
        p++;
        while (*p && *p != L'"') p++;
        if (*p == L'"') p++;
    } else {
        while (*p && *p != L' ' && *p != L'\t') p++;
    }
    while (*p == L' ' || *p == L'\t') p++;
    if (!*p) {
        // Tanpa argumen sama sekali = Wine minta shell (boot / get_desktop_window).
        // Di Win7, klik explorer.exe juga harusnya tampil shell, bukan file manager kosong.
        return true;
    }
    // File manager: jangan ditelan sebagai shell.
    if (StrStrIW(p, L"/e") == p || StrStrIW(p, L"-e") == p ||
        StrStrIW(p, L"/select") == p || StrStrIW(p, L"-select") == p ||
        StrStrIW(p, L"/n") == p || StrStrIW(p, L"-n") == p ||
        StrStrIW(p, L"/root") == p || StrStrIW(p, L"-root") == p) {
        return false;
    }
    // Shell: /desktop, -desktop, /desktop=shell, desktop=shell, /shell, dll.
    if (StrStrIW(p, L"/desktop") || StrStrIW(p, L"-desktop") ||
        StrStrIW(p, L"/shell") || StrStrIW(p, L"-shell") ||
        StrStrIW(p, L"desktop=shell")) return true;
    return false;
}

static void OpenFileManagerOnly() {
    // JANGAN pakai ShellExecute(exe, "") - itu akan balik lagi ke RunShellMode.
    // Pakai CreateProcess + argumen "/e" eksplisit supaya WinMain tahu ini file manager.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wchar_t cmdline[MAX_PATH + 16];
    wsprintfW(cmdline, L"\"%s\" /e", exe);
    STARTUPINFOW si; memset(&si, 0, sizeof(si)); si.cb = sizeof(si);
    PROCESS_INFORMATION pi; memset(&pi, 0, sizeof(pi));
    if (CreateProcessW(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}


// v10 - LEM parse /desktop : Wine: explorer /desktop=nama,WxH program.exe args...
// Contoh: /desktop=shell,1024x600 notepad.exe  -> nama=shell, W=1024, H=600, program=notepad.exe
//         /desktop=shell -> nama=shell, program kosong (shell saja)
//         tanpa argumen -> nama=shell, program kosong
// Hasil disimpan ke buf "nama,WxH|program args" untuk Desktop_RunShellEx.
// Kalau desktop.dll lama (tanpa RunShellEx), fallback ke Desktop_RunShell() lama.
static void ParseDesktopParams(const wchar_t* cmd, wchar_t* out, int cap) {
    out[0]=L'\0';
    if(!cmd){ wcscpy_s(out,cap,L"shell,0x0|"); return; }
    const wchar_t* p=cmd;
    if(*p==L'"'){ p++; while(*p && *p!=L'"') p++; if(*p==L'"') p++; } else { while(*p && *p!=L' ' && *p!=L'\t') p++; }
    while(*p==L' '||*p==L'\t') p++;
    if(!*p){ wcscpy_s(out,cap,L"shell,0x0|"); return; }
    // Cari /desktop=... atau desktop=... (toleran /desktop, -desktop, /desktop=shell)
    const wchar_t* d = StrStrIW(p, L"/desktop");
    if(!d) d = StrStrIW(p, L"-desktop");
    if(!d) d = StrStrIW(p, L"desktop=");
    wchar_t name[128]=L"shell"; int w=0,h=0; const wchar_t* prog=L"";
    if(d){
        const wchar_t* q = wcschr(d, L'=');
        if(q){ q++; const wchar_t* end=q; while(*end && *end!=L' ' && *end!=L'\t') end++;
            wchar_t spec[256]; size_t n=(size_t)(end-q); if(n>=255) n=255; wcsncpy_s(spec,q,n); spec[n]=L'\0';
            // spec = nama atau nama,WxH
            wchar_t* comma = wcschr(spec, L',');
            if(comma){ *comma=L'\0'; wcscpy_s(name, spec); swscanf_s(comma+1, L"%dx%d", &w, &h); }
            else if(spec[0]) wcscpy_s(name, spec);
            prog = end; while(*prog==L' '||*prog==L'\t') prog++;
        } else {
            // "/desktop" tanpa = : nama=shell, program = sesudah token /desktop
            const wchar_t* e=d; while(*e && *e!=L' ' && *e!=L'\t') e++; while(*e==L' '||*e==L'\t') e++; prog=e;
        }
    } else {
        // Tanpa /desktop (Wine boot tanpa argumen) -> shell saja, program kosong
        prog=L"";
    }
    wchar_t tmp[1024]; swprintf_s(tmp, L"%s,%dx%d|%s", name, w, h, prog);
    wcscpy_s(out,cap,tmp);
}

int RunShellMode(void) {
    // explorer.exe TIDAK ambil keputusan shell di sini.
    // Kalau perintah shell -> limpahkan SEMUA ke desktop.dll.
    // explorer.exe hanya urus file manager.
    wchar_t dllPath[MAX_PATH];
    HMODULE dll = NULL;
    // 1. system32 dulu - tempat Wine menaruh explorer.exe + desktop.dll saat jadi shell.
    //    Ini yang bikin copy manual ke system32 kemarin tetap gagal di versi lama:
    //    versi lama hanya coba folder exe, padahal Wine bisa jalankan explorer.exe
    //    dari i386-windows / path lain.
    if (GetSystemDirectoryW(dllPath, MAX_PATH)) {
        PathAppendW(dllPath, L"desktop.dll");
        dll = LoadLibraryW(dllPath);
    }
    // 2. Folder yang sama dengan explorer.exe.
    if (!dll) {
        wchar_t dir[MAX_PATH]; GetModuleFileNameW(NULL, dir, MAX_PATH); PathRemoveFileSpecW(dir);
        wsprintfW(dllPath, L"%s\\desktop.dll", dir);
        dll = LoadLibraryW(dllPath);
    }
    // 3. Search path standar (system32, windows, dll cache).
    if (!dll) dll = LoadLibraryW(L"desktop.dll");
    if (!dll) {
        MessageBoxW(NULL, L"desktop.dll tidak ditemukan.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - desktop.dll hilang", MB_ICONWARNING | MB_OK);
        OpenFileManagerOnly();
        return 0;
    }
    // v10: coba Desktop_RunShellEx dulu (bawa nama+ukuran+program), fallback ke yang lama.
    wchar_t params[1024]; ParseDesktopParams(GetCommandLineW(), params, 1024);
    PFN_RUNSHELLEX runShellEx = (PFN_RUNSHELLEX)GetProcAddress(dll, "Desktop_RunShellEx");
    if (runShellEx) { int r = runShellEx(params); FreeLibrary(dll); return r; }
    PFN_RUNSHELL runShell = (PFN_RUNSHELL)GetProcAddress(dll, "Desktop_RunShell");
    if (runShell) { int r = runShell(); FreeLibrary(dll); return r; }
    // Fallback untuk desktop.dll lama yang belum ada Desktop_RunShell: pakai cara lama
    PFN_CREATE create = (PFN_CREATE)GetProcAddress(dll, "Desktop_Create");
    if (!create || !create()) {
        MessageBoxW(NULL, L"Desktop_Create di desktop.dll gagal.\n\nShell Win7 tidak bisa dimuat, file manager tetap dibuka seperti biasa.", L"Explorer Shell - Desktop_Create gagal", MB_ICONWARNING | MB_OK);
        FreeLibrary(dll);
        return 0;
    }
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessage(&msg); }
    PFN_DESTROY destroy = (PFN_DESTROY)GetProcAddress(dll, "Desktop_Destroy");
    if (destroy) destroy();
    FreeLibrary(dll);
    return 0;
}
