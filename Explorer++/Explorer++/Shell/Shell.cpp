// Shell.cpp - v4 - SAMAKAN dengan WinMain.cpp
// WinMain.cpp baris 185: IsShellCommandLine(GetCommandLineW())
// Jadi fungsi ini TERIMA 1 argumen, jangan 0 argumen.
#include "stdafx.h"
#include "Shell.h"
#include <windows.h>

typedef int (__cdecl *PFN_DESKTOP_RUNSHELL)();

BOOL IsShellCommandLine(LPCWSTR pszCommandLine)
{
    if (!pszCommandLine) return FALSE;
    WCHAR szLower[4096] = { 0 };
    size_t n = wcslen(pszCommandLine);
    if (n >= 4096) n = 4095;
    for (size_t i = 0; i < n; i++)
    {
        WCHAR c = pszCommandLine[i];
        if (c >= L'A' && c <= L'Z') c = (WCHAR)(c - L'A' + L'a');
        szLower[i] = c;
    }
    if (wcsstr(szLower, L"/desktop=shell") != NULL) return TRUE;
    if (wcsstr(szLower, L"/desktop") != NULL) return TRUE;
    if (wcsstr(szLower, L"/shell") != NULL) return TRUE;
    return FALSE;
}

BOOL Shell_RunShell()
{
    WCHAR szPath[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, szPath, MAX_PATH);
    WCHAR* pSlash = wcsrchr(szPath, L'\\');
    if (pSlash) *pSlash = 0;
    wcscat_s(szPath, L"\\desktop.dll");
    HMODULE hDll = LoadLibraryW(szPath);
    if (!hDll)
    {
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
    int nResult = pfn();
    FreeLibrary(hDll);
    return (nResult != 0);
}

int RunShellMode()
{
    BOOL bOk = Shell_RunShell();
    return bOk ? 0 : 1;
}
