// PERBAIKAN FALLBACK - letakkan di Shell.cpp, fungsi yang dipanggil dari WinMain saat /desktop=shell
// Masalah lama: kalau LoadLibrary gagal, kode langsung MessageBox lalu return - file manager tidak kebuka.
// Masalah kedua: pesan 'tidak ditemukan' muncul padahal file ADA - karena LoadLibrary gagal karena
// alasan lain (bit salah / CRT tidak ada / import tidak ada di Win7), bukan karena file tidak ada.
//
// Logika baru yang benar:
// 1. Cek file dulu pakai GetFileAttributesW - kalau file tidak ada, baru bilang 'tidak ditemukan'
// 2. Kalau file ADA tapi LoadLibrary gagal, bilang 'gagal diload' + kode error GetLastError, jangan bilang 'tidak ditemukan'
// 3. Sesudah MessageBox apapun, JANGAN return - lanjut ke file manager biasa (Explorer++ asli)

#include <windows.h>

// Panggil ini dari WinMain saat /desktop=shell, SEBELUM return
// Return: TRUE kalau shell dari desktop.dll jalan, FALSE kalau harus lanjut ke file manager biasa
BOOL Shell_TryLoadDesktopDll()
{
    WCHAR szExePath[MAX_PATH] = { 0 };
    WCHAR szDllPath[MAX_PATH] = { 0 };
    WCHAR* pSlash = NULL;

    GetModuleFileNameW(NULL, szExePath, MAX_PATH);
    // ambil folder explorer.exe
    lstrcpyW(szDllPath, szExePath);
    pSlash = wcsrchr(szDllPath, L'\\');
    if (pSlash) *(pSlash + 1) = 0;
    lstrcatW(szDllPath, L"desktop.dll");

    // 1. Cek file benar-benar ada atau tidak
    DWORD attr = GetFileAttributesW(szDllPath);
    if (attr == INVALID_FILE_ATTRIBUTES)
    {
        MessageBoxW(NULL, L"desktop.dll tidak ditemukan di folder yang sama dengan explorer.exe.", L"Explorer++ Shell", MB_OK | MB_ICONWARNING);
        return FALSE; // <-- FALSE = lanjut ke file manager, JANGAN return dari WinMain
    }

    // 2. File ada, coba load
    HMODULE hDll = LoadLibraryW(szDllPath);
    if (!hDll)
    {
        DWORD err = GetLastError();
        WCHAR msg[512];
        wsprintfW(msg, L"desktop.dll ada tapi gagal diload.\nKode error: %lu\n\nKemungkinan: beda 32/64-bit, atau butuh Visual C++ Runtime, atau butuh API Win7.\nFile manager biasa akan dibuka.", err);
        MessageBoxW(NULL, msg, L"Explorer++ Shell", MB_OK | MB_ICONWARNING);
        return FALSE; // <-- FALSE = lanjut ke file manager
    }

    // 3. File ada dan keload, cari Desktop_RunShell
    typedef int (*PFN_RunShell)();
    PFN_RunShell pRun = (PFN_RunShell)GetProcAddress(hDll, "Desktop_RunShell");
    if (!pRun)
    {
        MessageBoxW(NULL, L"desktop.dll keload tapi Desktop_RunShell tidak ditemukan di dalamnya.", L"Explorer++ Shell", MB_OK | MB_ICONWARNING);
        FreeLibrary(hDll);
        return FALSE;
    }

    pRun(); // shell jalan dari desktop.dll
    return TRUE; // shell sudah jalan, WinMain boleh return
}

// Di WinMain.cpp, pola yang benar:
//   if (IsShellCommand(...)) {
//       if (Shell_TryLoadDesktopDll()) return 0; // shell jalan, selesai
//       // kalau FALSE, JANGAN return - jatuh ke bawah, ke kode Explorer++ asli (file manager)
//   }
//   ... kode Explorer++ asli (file manager) ...
