// Shell.cpp - TIPIS FINAL
// explorer.exe TIDAK boleh putuskan apa-apa soal shell.
// Tugasnya cuma: kalau perintah shell -> lempar ke desktop.dll -> selesai.
// Semua keputusan (panel ada / belum ada / panel kita / panel orang lain) ada di desktop.dll.
#include "stdafx.h"
#include "Shell.h"
#include <windows.h>

typedef int (__cdecl *PFN_DESKTOP_RUNSHELL)();

BOOL Shell_RunShell()
{
    // Cari desktop.dll di folder yang sama dengan explorer.exe
    WCHAR szPath[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, szPath, MAX_PATH);
    WCHAR* pSlash = wcsrchr(szPath, L'\\');
    if (pSlash) *pSlash = 0;
    wcscat_s(szPath, L"\\desktop.dll");

    HMODULE hDll = LoadLibraryW(szPath);
    if (!hDll)
    {
        // desktop.dll tidak ada -> JANGAN putuskan sendiri, JANGAN buat panel sendiri.
        // Kasih tahu saja, biar user yang perbaiki file-nya.
        MessageBoxW(NULL, L"desktop.dll tidak ditemukan di folder yang sama dengan explorer.exe.", L"Explorer++ Shell", MB_OK | MB_ICONERROR);
        return FALSE;
    }

    PFN_DESKTOP_RUNSHELL pfn = (PFN_DESKTOP_RUNSHELL)GetProcAddress(hDll, "Desktop_RunShell");
    if (!pfn)
    {
        MessageBoxW(NULL, L"desktop.dll tidak punya fungsi Desktop_RunShell.", L"Explorer++ Shell", MB_OK | MB_ICONERROR);
        FreeLibrary(hDll);
        return FALSE;
    }

    // Semua keputusan shell ada di dalam Desktop_RunShell() di desktop.dll.
    int nResult = pfn();
    FreeLibrary(hDll);
    return (nResult != 0);
}
