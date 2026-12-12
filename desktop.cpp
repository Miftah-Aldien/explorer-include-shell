// ============================================================
// desktop.cpp - Windows 7 Shell (dari nol, 1 file)
// Spesifikasi: Modul "Windows 7 Operating System"
//   College of Dentistry, University of Basra - Hania M. Salih
//   Hlm 3:  Desktop + Start Button + Taskbar + Notification Area + Time/Date
//   Hlm 4:  Start Menu bisa dibuka Windows Key / Ctrl+Esc
//   Hlm 5:  Ikon Computer / Recycle Bin / Documents / Internet Explorer
//   Hlm 6:  Start Menu pane kiri (program, All Programs, Search)
//           + pane kanan (User, Documents, Pictures, Music, Games,
//           Computer, Control Panel, Devices and Printers,
//           Default Programs, Help and Support)
//   Hlm 7:  Power: Switch user, Log off, Restart, Sleep, Lock, Hibernate
//   Hlm 8:  Control Panel + Folder
//
// Kontrak dengan explorer.exe (FINAL, tidak diubah):
//   explorer.exe hanya memanggil:
//     extern "C" int Desktop_RunShell();
//   Semua logika shell tinggal di DLL ini.
//   Return: 0 = shell jalan, 1 = user batal / gagal buat window,
//           2 = shell kita sudah jalan.
// Target: Win32, 32-bit, Windows 7.
// Build (GitHub Actions, cl): cl /LD /EHsc /DUNICODE /D_UNICODE
//   desktop.cpp /link user32.lib gdi32.lib shell32.lib ole32.lib
//   shlwapi.lib psapi.lib comctl32.lib
// ============================================================
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <commctrl.h>
#include <psapi.h>
#include <vector>
#include <string>
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"shlwapi.lib")
#pragma comment(lib,"psapi.lib")
#pragma comment(lib,"comctl32.lib")

// ============================================================
// 1. KONFIGURASI - semua angka tampilan di satu tempat
// ============================================================
namespace Cfg {
  const int kTaskbarH   = 40;   // tinggi taskbar
  const int kOrbW       = 52;   // lebar area orb
  const int kBtnW       = 48;   // lebar 1 tombol taskbar / pin
  const int kBtnH       = 36;
  const int kShowDeskW  = 12;   // strip Show Desktop, ujung kanan
  const int kMenuW      = 400;
  const int kMenuH      = 460;
  const int kIconBox    = 100;  // lebar kotak ikon desktop
  const int kIconStepY  = 110;  // jarak antar ikon desktop
  const COLORREF kTaskA = RGB(48,  80, 144);
  const COLORREF kTaskB = RGB(16,  37,  85);
  const COLORREF kMenuBg = RGB(240, 244, 250);
  const COLORREF kMenuHdr = RGB(0, 90, 170);
  const COLORREF kHover  = RGB(190, 220, 250);
}

// ============================================================
// 2. TIPE DATA - satu definisi per konsep, dipakai semua modul
// ============================================================
enum class Edge : int { Bottom = 0, Top = 1, Left = 2, Right = 3 };
enum class DeskKind : int { Computer = 0, RecycleBin = 1, File = 2 };
enum class StartMode : int { Home = 0, AllPrograms = 1, Search = 2 };

struct TaskItem {          // 1 jendela aplikasi yang terbuka
  HWND  hwnd = nullptr;
  WCHAR title[128] = L"";
  WCHAR exe[MAX_PATH] = L"";
  bool  isPinned = false;
};
struct PinnedItem {        // 1 shortcut di Quick Launch / TaskBar
  WCHAR name[128] = L"";   // nama tampil (tanpa .lnk)
  WCHAR target[MAX_PATH] = L""; // exe target hasil resolve .lnk
  HICON icon = nullptr;
};
struct DeskItem {          // 1 ikon di desktop
  DeskKind kind = DeskKind::File;
  WCHAR name[128] = L"";
  WCHAR path[MAX_PATH] = L"";
  HICON icon = nullptr;
};
struct MenuEntry {         // 1 baris di All Programs / Search
  WCHAR name[128] = L"";
  WCHAR path[MAX_PATH] = L"";
  bool  isFolder = false;
};

// ============================================================
// 3. STATE GLOBAL - hanya state, tidak ada logika di sini
// ============================================================
static HINSTANCE g_inst = nullptr;
static HWND g_hDesktop = nullptr, g_hTaskbar = nullptr, g_hStartMenu = nullptr;
static HWND g_hSearch = nullptr;
static HFONT g_font = nullptr, g_fontBold = nullptr;
static HBRUSH g_brDesktop = nullptr, g_brTaskbar = nullptr, g_brMenu = nullptr, g_brHover = nullptr;
static HICON g_iconPC = nullptr, g_iconBin = nullptr;
static Edge g_edge = Edge::Bottom;
static bool g_startOpen = false, g_showDesktop = false, g_lockTaskbar = false;
static bool g_dragging = false, g_dragMoved = false;
static POINT g_dragStart = {0, 0};
static StartMode g_startMode = StartMode::Home;
static std::vector<TaskItem> g_tasks;
static std::vector<PinnedItem> g_pinned;
static std::vector<DeskItem> g_desk;
static std::vector<MenuEntry> g_list;
static std::vector<HWND> g_minimized;
static int g_scroll = 0, g_hoverTask = -1, g_hoverDesk = -1, g_hoverList = -1;
static HHOOK g_keyHook = nullptr;

// ============================================================
// 4. HELPER - kecil, murni, bisa dites satu-satu
// ============================================================
static void EnsureDirRecursive(const WCHAR* dir) {
  WCHAR tmp[MAX_PATH]; wcscpy_s(tmp, dir);
  for (size_t i = 1; i < wcslen(tmp); i++)
    if (tmp[i] == L'\\') { tmp[i] = 0; CreateDirectoryW(tmp, nullptr); tmp[i] = L'\\'; }
  CreateDirectoryW(dir, nullptr);
}
static void PinnedFolder(WCHAR* out) {
  ExpandEnvironmentStringsW(
    L"%APPDATA%\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar",
    out, MAX_PATH);
}
static HICON IconFromExe(const WCHAR* exe) {
  if (!exe || !exe[0]) return nullptr;
  HICON ic = nullptr; ExtractIconExW(exe, 0, &ic, nullptr, 1); return ic;
}
static bool SameExe(const WCHAR* a, const WCHAR* b) {
  WCHAR x[MAX_PATH], y[MAX_PATH];
  wcscpy_s(x, a); wcscpy_s(y, b);
  PathStripPathW(x); PathStripPathW(y);
  return _wcsicmp(x, y) == 0;
}
static void OpenPath(const WCHAR* exe, const WCHAR* args) {
  ShellExecuteW(nullptr, L"open", exe, args, nullptr, SW_SHOWNORMAL);
}
static void GetWorkArea(RECT* rc) {
  SystemParametersInfoW(SPI_GETWORKAREA, 0, rc, 0);
}
// Rect taskbar untuk tiap edge (Bottom/Top/Left/Right).
static void TaskbarRect(const RECT& wa, RECT* out) {
  if (g_edge == Edge::Bottom)      { out->left = wa.left;  out->top = wa.bottom - Cfg::kTaskbarH; out->right = wa.right; out->bottom = wa.bottom; }
  else if (g_edge == Edge::Top)    { out->left = wa.left;  out->top = wa.top;   out->right = wa.right; out->bottom = wa.top + Cfg::kTaskbarH; }
  else if (g_edge == Edge::Left)   { out->left = wa.left;  out->top = wa.top;   out->right = wa.left + 70; out->bottom = wa.bottom; }
  else                             { out->left = wa.right - 70; out->top = wa.top; out->right = wa.right; out->bottom = wa.bottom; }
}
static RECT OrbRect() {
  if (g_edge == Edge::Bottom || g_edge == Edge::Top) return {4, 1, 52, 39};
  return {4, 4, 52, 44};
}
static bool IsOrbPoint(POINT pt) { return PtInRect(&OrbRect(), pt) != FALSE; }
static bool IsShowDesktopPoint(POINT pt, const RECT& rcTaskbar) {
  if (g_edge == Edge::Bottom || g_edge == Edge::Top)
    return pt.x >= rcTaskbar.right - Cfg::kShowDeskW && pt.x < rcTaskbar.right;
  return pt.y >= rcTaskbar.bottom - Cfg::kShowDeskW && pt.y < rcTaskbar.bottom;
}
static RECT DeskIconRect(int idx, const RECT& rcDesk) {
  int maxRows = (rcDesk.bottom - 40) / Cfg::kIconStepY; if (maxRows < 1) maxRows = 1;
  int col = idx / maxRows, row = idx % maxRows;
  return {20 + col * Cfg::kIconBox, 20 + row * Cfg::kIconStepY,
          100 + col * Cfg::kIconBox, 20 + row * Cfg::kIconStepY + 90};
}

// ============================================================
// 5. WALLPAPER + IKON SISTEM
// ============================================================
static void LoadSystemIcons() {
  if (!g_iconPC) { SHFILEINFOW sfi = {}; SHGetFileInfoW(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON); g_iconPC = sfi.hIcon; }
  if (!g_iconBin) { SHFILEINFOW sfi = {}; SHGetFileInfoW(L"::{645FF040-5081-101B-9F08-00AA002F954E}", 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON); g_iconBin = sfi.hIcon; }
}
static void LoadWallpaper() {
  WCHAR path[MAX_PATH] = L"";
  HKEY h = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &h) == ERROR_SUCCESS) {
    DWORD n = sizeof(path); RegQueryValueExW(h, L"Wallpaper", nullptr, nullptr, (BYTE*)path, &n);
    RegCloseKey(h);
  }
  if (path[0]) { DeleteObject(g_brDesktop); g_brDesktop = CreatePatternBrush((HBITMAP)LoadImageW(nullptr, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE)); }
  if (!g_brDesktop) g_brDesktop = CreateSolidBrush(RGB(0, 90, 170));
}

// ============================================================
// 6. DESKTOP - ikon Computer / Recycle Bin / Documents / IE
//    (Modul hlm 5)
// ============================================================
static void RefreshDesktopItems() {
  g_desk.clear();
  DeskItem pc{}; pc.kind = DeskKind::Computer; wcscpy_s(pc.name, L"Computer"); pc.icon = g_iconPC; g_desk.push_back(pc);
  DeskItem rb{}; rb.kind = DeskKind::RecycleBin; wcscpy_s(rb.name, L"Recycle Bin"); rb.icon = g_iconBin; g_desk.push_back(rb);
  DeskItem dc{}; dc.kind = DeskKind::File; wcscpy_s(dc.name, L"Documents");
  ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents", dc.path, MAX_PATH);
  { SHFILEINFOW sfi = {}; SHGetFileInfoW(dc.path, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON); dc.icon = sfi.hIcon; }
  g_desk.push_back(dc);
  // File-file di Desktop pengguna (bukan folder sistem).
  WCHAR deskDir[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_DESKTOP, nullptr, 0, deskDir);
  WCHAR pat[MAX_PATH]; wsprintfW(pat, L"%s\\*", deskDir);
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      if (!_wcsicmp(fd.cFileName, L"desktop.ini")) continue;
      DeskItem it{}; it.kind = DeskKind::File; wcscpy_s(it.name, fd.cFileName);
      wsprintfW(it.path, L"%s\\%s", deskDir, fd.cFileName);
      SHFILEINFOW sfi = {}; SHGetFileInfoW(it.path, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON); it.icon = sfi.hIcon;
      g_desk.push_back(it);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
}
static void OpenDesktopItem(const DeskItem& it) {
  if (it.kind == DeskKind::Computer)      OpenPath(L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}");
  else if (it.kind == DeskKind::RecycleBin) OpenPath(L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}");
  else if (it.path[0])                    OpenPath(it.path, nullptr);
}

// ============================================================
// 7. TASKBAR - enum jendela + pin
//    (Modul hlm 3-4: lihat program terbuka, luncurkan pin, jam)
// ============================================================
static HICON WindowIcon(HWND h) {
  HICON ic = (HICON)SendMessageW(h, WM_GETICON, ICON_BIG, 0);
  if (!ic) ic = (HICON)SendMessageW(h, WM_GETICON, ICON_SMALL, 0);
  if (!ic) ic = (HICON)GetClassLongPtrW(h, GCLP_HICON);
  if (!ic) ic = (HICON)GetClassLongPtrW(h, GCLP_HICONSM);
  if (!ic) { // Wine / jendela tanpa ikon kelas: ambil dari exe-nya.
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (hp) { WCHAR exe[MAX_PATH] = L""; DWORD sz = MAX_PATH;
      if (!QueryFullProcessImageNameW(hp, 0, exe, &sz)) GetModuleFileNameExW(hp, 0, exe, MAX_PATH);
      CloseHandle(hp); if (exe[0]) ic = IconFromExe(exe); }
  }
  return ic;
}
static BOOL CALLBACK EnumTaskWindows(HWND h, LPARAM) {
  if (h == g_hDesktop || h == g_hTaskbar || h == g_hStartMenu) return TRUE;
  if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
  if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
  WCHAR cls[64]; GetClassNameW(h, cls, 64);
  if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"Wine Desktop")) return TRUE;
  WCHAR title[128]; GetWindowTextW(h, title, 128); if (!title[0]) return TRUE;
  TaskItem t{}; t.hwnd = h; wcscpy_s(t.title, title);
  DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
  HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
  if (hp) { DWORD sz = MAX_PATH;
    if (!QueryFullProcessImageNameW(hp, 0, t.exe, &sz)) GetModuleFileNameExW(hp, 0, t.exe, MAX_PATH);
    CloseHandle(hp); }
  for (auto& p : g_pinned) if (SameExe(p.target, t.exe)) t.isPinned = true;
  g_tasks.push_back(t); return TRUE;
}
static void RefreshTasks() {
  // Pin dulu, karena EnumTaskWindows butuh daftar pin untuk tandai duplikat.
  g_pinned.clear();
  WCHAR ql[MAX_PATH]; PinnedFolder(ql);
  WCHAR pat[MAX_PATH]; wsprintfW(pat, L"%s\\*.lnk", ql);
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      PinnedItem p{}; wcscpy_s(p.name, fd.cFileName); PathRemoveExtensionW(p.name);
      WCHAR lnk[MAX_PATH]; wsprintfW(lnk, L"%s\\%s", ql, fd.cFileName);
      IShellLinkW* sl = nullptr;
      if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) {
        IPersistFile* pf = nullptr;
        if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) {
          if (SUCCEEDED(pf->Load(lnk, STGM_READ))) sl->GetPath(p.target, MAX_PATH, nullptr, 0);
          pf->Release();
        }
        sl->Release();
      }
      if (!p.target[0]) wcscpy_s(p.target, lnk);
      { SHFILEINFOW sfi = {}; SHGetFileInfoW(p.target, 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON); p.icon = sfi.hIcon; }
      if (!p.icon) p.icon = IconFromExe(p.target);
      g_pinned.push_back(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  g_tasks.clear(); EnumWindows(EnumTaskWindows, 0);
  if (g_hTaskbar) InvalidateRect(g_hTaskbar, nullptr, TRUE);
}
static void PinExe(const WCHAR* exe, const WCHAR* title) {
  if (!exe || !exe[0]) return;
  WCHAR dir[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, dir);
  wcscat_s(dir, L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar");
  EnsureDirRecursive(dir);
  WCHAR lnk[MAX_PATH]; wsprintfW(lnk, L"%s\\%s.lnk", dir, (title && title[0]) ? title : L"App");
  IShellLinkW* sl = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) {
    sl->SetPath(exe); sl->SetDescription(title);
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) { pf->Save(lnk, TRUE); pf->Release(); }
    sl->Release();
  }
  RefreshTasks();
}
// Unpin HANYA menghapus .lnk. Tidak pernah DeleteFile(exe).
static void UnpinExe(const WCHAR* exe) {
  if (!exe || !exe[0]) return;
  for (auto& p : g_pinned) if (SameExe(p.target, exe)) {
    WCHAR ql[MAX_PATH]; PinnedFolder(ql);
    WCHAR lnk[MAX_PATH]; wsprintfW(lnk, L"%s\\%s.lnk", ql, p.name);
    DeleteFileW(lnk); break;
  }
  RefreshTasks();
}
static bool IsPinned(const WCHAR* exe) {
  for (auto& p : g_pinned) if (SameExe(p.target, exe)) return true; return false;
}

// ============================================================
// 8. SHOW DESKTOP - manual, deterministik di Wine & Win7
//    (tidak pakai COM ToggleDesktop: di Wine sering sukses
//     tapi tidak meminimalkan apa-apa sehingga flag terbalik)
// ============================================================
static void ToggleShowDesktop() {
  if (!g_showDesktop) {
    g_minimized.clear();
    EnumWindows([](HWND h, LPARAM) -> BOOL {
      if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
      if (h == g_hDesktop || h == g_hTaskbar || h == g_hStartMenu) return TRUE;
      if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
      WCHAR cls[64]; GetClassNameW(h, cls, 64);
      if (!wcscmp(cls, L"ExplorerPlusDesktop") || !wcscmp(cls, L"ExplorerPlusTaskbar") ||
          !wcscmp(cls, L"ExplorerPlusStartMenu") || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"Wine Desktop")) return TRUE;
      WCHAR tt[128]; GetWindowTextW(h, tt, 128); if (!tt[0] || IsIconic(h)) return TRUE;
      g_minimized.push_back(h); ShowWindow(h, SW_MINIMIZE); return TRUE;
    }, 0);
    g_showDesktop = true;
  } else {
    for (HWND h : g_minimized) if (IsWindow(h)) ShowWindow(h, SW_RESTORE);
    g_minimized.clear(); g_showDesktop = false;
  }
}

// ============================================================
// 9. START MENU - data
//    (Modul hlm 6-7)
// ============================================================
struct StartRow { WCHAR label[64]; int id; }; // id: lihat StartMenu_Click
static const StartRow kRightPane[] = {
  {L"User", 100}, {L"Documents", 101}, {L"Pictures", 102}, {L"Music", 103},
  {L"Games", 104}, {L"Computer", 105}, {L"Control Panel", 106},
  {L"Devices and Printers", 107}, {L"Default Programs", 108},
  {L"Help and Support", 109},
};
static void BuildAllPrograms() {
  g_list.clear(); g_startMode = StartMode::AllPrograms; g_scroll = 0;
  WCHAR startDir[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, startDir);
  WCHAR pat[MAX_PATH]; wsprintfW(pat, L"%s\\*", startDir);
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!_wcsicmp(fd.cFileName, L".") || !_wcsicmp(fd.cFileName, L"..")) continue;
      MenuEntry e{}; wcscpy_s(e.name, fd.cFileName);
      wsprintfW(e.path, L"%s\\%s", startDir, fd.cFileName);
      e.isFolder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
      g_list.push_back(e);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  if (g_hStartMenu) InvalidateRect(g_hStartMenu, nullptr, TRUE);
}
static void BuildSearch(const WCHAR* q) {
  g_list.clear(); g_startMode = StartMode::Search; g_scroll = 0;
  if (!q || !q[0]) { if (g_hStartMenu) InvalidateRect(g_hStartMenu, nullptr, TRUE); return; }
  // Cari di Start Menu: nama mengandung kata kunci (case-insensitive).
  WCHAR startDir[MAX_PATH]; SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, startDir);
  WCHAR pat[MAX_PATH]; wsprintfW(pat, L"%s\\*", startDir);
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      WCHAR lowName[128], lowQ[128]; wcscpy_s(lowName, fd.cFileName); wcscpy_s(lowQ, q);
      _wcslwr_s(lowName); _wcslwr_s(lowQ);
      if (!wcsstr(lowName, lowQ)) continue;
      MenuEntry e{}; wcscpy_s(e.name, fd.cFileName);
      wsprintfW(e.path, L"%s\\%s", startDir, fd.cFileName);
      e.isFolder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
      g_list.push_back(e);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  if (g_hStartMenu) InvalidateRect(g_hStartMenu, nullptr, TRUE);
}
static void LaunchEntry(const MenuEntry& e) {
  if (e.isFolder) OpenPath(L"explorer.exe", e.path);
  else OpenPath(e.path, nullptr);
}

// ============================================================
// 10. START MENU - aksi (satu fungsi per kelompok)
// ============================================================
static void StartMenu_Hide();
static void StartMenu_Click(int id) {
  switch (id) {
    case 0: BuildAllPrograms(); return;                       // All Programs
    case 100: { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%", p, MAX_PATH); OpenPath(L"explorer.exe", p); break; }
    case 101: OpenPath(L"explorer.exe", L"::{450D8FBA-AD25-11D0-98A8-0800361B1103}"); break; // Documents
    case 102: OpenPath(L"explorer.exe", L"::{33E28130-4E1E-4676-835A-98395C3BCBB3}"); break; // Pictures
    case 103: OpenPath(L"explorer.exe", L"::{4BD8D571-6D19-48D1-BEFC-847E9E9E0AF4}"); break; // Music
    case 104: { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Saved Games", p, MAX_PATH); OpenPath(L"explorer.exe", p); break; }
    case 105: OpenPath(L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"); break; // Computer
    case 106: OpenPath(L"control.exe", nullptr); break;       // Control Panel
    case 107: OpenPath(L"control.exe", L"/name Microsoft.DevicesAndPrinters"); break;
    case 108: OpenPath(L"control.exe", L"/name Microsoft.DefaultPrograms"); break;
    case 109: OpenPath(L"hh.exe", L"ms-its:help.chm"); break; // Help and Support
  }
  StartMenu_Hide();
}
static void Power_Action(int cmd) {
  // cmd: 0 Shutdown, 1 Switch user, 2 Log off, 3 Restart, 4 Sleep, 5 Lock, 6 Hibernate
  switch (cmd) {
    case 0: ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCEIFHUNG, 0); break;
    case 1: { typedef BOOL (WINAPI* WTSDisconnect)(HANDLE, DWORD, BOOL); auto f = (WTSDisconnect)GetProcAddress(GetModuleHandleW(L"wtsapi32.dll"), "WTSDisconnectSession"); if (f) f(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, FALSE); break; }
    case 2: ExitWindowsEx(EWX_LOGOFF | EWX_FORCEIFHUNG, 0); break;
    case 3: ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, 0); break;
    case 4: SetSuspendState(FALSE, FALSE, FALSE); break;
    case 5: LockWorkStation(); break;
    case 6: SetSuspendState(TRUE, FALSE, FALSE); break;
  }
}

// ============================================================
// 11. LAYOUT - satu tempat yang mengatur posisi semua window
// ============================================================
static void StartMenu_Hide() {
  if (g_hStartMenu) ShowWindow(g_hStartMenu, SW_HIDE);
  g_startOpen = false; g_startMode = StartMode::Home;
  if (g_hDesktop) InvalidateRect(g_hDesktop, nullptr, FALSE);
}
static void LayoutAll() {
  RECT wa; GetWorkArea(&wa);
  RECT tr; TaskbarRect(wa, &tr);
  if (g_hDesktop) SetWindowPos(g_hDesktop, HWND_BOTTOM, wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  if (g_hTaskbar) SetWindowPos(g_hTaskbar, HWND_TOPMOST, tr.left, tr.top, tr.right - tr.left, tr.bottom - tr.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  if (g_hStartMenu) {
    int mx = wa.left, my = wa.bottom - Cfg::kTaskbarH - Cfg::kMenuH;
    if (g_edge == Edge::Top) my = wa.top + Cfg::kTaskbarH;
    else if (g_edge == Edge::Left) { mx = wa.left + 70; my = wa.bottom - Cfg::kMenuH; }
    else if (g_edge == Edge::Right) { mx = wa.right - 70 - Cfg::kMenuW; my = wa.bottom - Cfg::kMenuH; }
    if (mx < wa.left) mx = wa.left; if (mx + Cfg::kMenuW > wa.right) mx = wa.right - Cfg::kMenuW;
    if (my < wa.top) my = wa.top; if (my + Cfg::kMenuH > wa.bottom) my = wa.bottom - Cfg::kMenuH;
    SetWindowPos(g_hStartMenu, HWND_TOPMOST, mx, my, Cfg::kMenuW, Cfg::kMenuH,
                 (g_startOpen ? SWP_SHOWWINDOW : SWP_HIDEWINDOW) | SWP_NOACTIVATE);
  }
}
static void StartMenu_Toggle() {
  if (g_startOpen) { StartMenu_Hide(); return; }
  if (!g_hStartMenu) return;
  g_startMode = StartMode::Home; g_scroll = 0;
  LayoutAll();
  ShowWindow(g_hStartMenu, SW_SHOW);
  SetForegroundWindow(g_hStartMenu); SetActiveWindow(g_hStartMenu);
  if (g_hSearch) SetFocus(g_hSearch);
  g_startOpen = true;
}
static void RaiseTaskbar() {
  if (g_hTaskbar) SetWindowPos(g_hTaskbar, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// ============================================================
// 12. MENU POPUP - Jump List, Orb, Taskbar, Power
// ============================================================
static void ShowJumpList(int x, int y, HWND target, const WCHAR* exe, const WCHAR* title) {
  HMENU m = CreatePopupMenu();
  bool pinned = IsPinned(exe);
  AppendMenuW(m, MF_STRING, 2001, L"Open new window");
  AppendMenuW(m, MF_STRING, 2002, pinned ? L"Unpin from Taskbar" : L"Pin to Taskbar");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, 2003, L"Close window");
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd == 2001 && exe && exe[0]) OpenPath(exe, nullptr);
  else if (cmd == 2002) { if (pinned) UnpinExe(exe); else PinExe(exe, title); }
  else if (cmd == 2003 && target && IsWindow(target)) SendMessageW(target, WM_CLOSE, 0, 0);
}
static void ShowOrbMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, 2101, L"Open Task Manager");
  AppendMenuW(m, MF_STRING, 2102, L"Properties");
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd == 2101) OpenPath(L"taskmgr.exe", nullptr);
}
static void ShowTaskbarMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, 2201, L"Task Manager");
  AppendMenuW(m, MF_STRING, g_lockTaskbar ? MF_CHECKED : MF_UNCHECKED, 2202, L"Lock the taskbar");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, 2203, L"Show desktop");
  RECT wa; GetWorkArea(&wa); RECT tr; TaskbarRect(wa, &tr);
  if (g_edge == Edge::Bottom && y + 130 > tr.top) y = tr.top - 130;
  if (g_edge == Edge::Top && y < tr.bottom) y = tr.bottom;
  if (y < wa.top) y = wa.top; if (y + 130 > wa.bottom) y = wa.bottom - 130;
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd == 2201) OpenPath(L"taskmgr.exe", nullptr);
  else if (cmd == 2202) g_lockTaskbar = !g_lockTaskbar;
  else if (cmd == 2203) ToggleShowDesktop();
}
static void ShowPowerMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  const WCHAR* names[] = {L"Switch user", L"Log off", L"Restart", L"Sleep", L"Lock", L"Hibernate"};
  for (int i = 0; i < 6; i++) AppendMenuW(m, MF_STRING, 2301 + i, names[i]);
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd >= 2301 && cmd <= 2306) Power_Action(cmd - 2300);
}
static void ShowDesktopIconMenu(int x, int y, DeskKind kind) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, 2401, L"Open");
  if (kind == DeskKind::RecycleBin) AppendMenuW(m, MF_STRING, 2402, L"Empty Recycle Bin");
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd == 2401) { for (auto& it : g_desk) if (it.kind == kind) { OpenDesktopItem(it); break; } }
  else if (cmd == 2402) SHEmptyRecycleBinW(nullptr, nullptr, SHERB_NOCONFIRMATION);
}
static void ShowWallpaperMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, 2501, L"Personalize");
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, nullptr);
  DestroyMenu(m);
  if (cmd == 2501) OpenPath(L"control.exe", L"/name Microsoft.Personalization");
}

// ============================================================
// 13. GAMBAR - Orb, Taskbar, Start Menu, Desktop
//     (Aturan: hit-test di WndProc HARUS memakai rect yang sama
//      dengan yang digambar di sini. Itu sumber bug v13-v15.)
// ============================================================
static void DrawOrb(HDC hdc, const RECT& r, bool hover) {
  HBRUSH b = CreateSolidBrush(hover ? RGB(120, 190, 255) : RGB(40, 110, 200));
  Ellipse(hdc, r.left, r.top, r.right, r.bottom); DeleteObject(b);
  SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255));
  WCHAR w[2] = L"W"; TextOutW(hdc, r.left + 20, r.top + 10, w, 1);
}

// --- Start Menu ---
static LRESULT CALLBACK StartMenuProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_ACTIVATE: if (wParam != WA_INACTIVE && g_hSearch) SetFocus(g_hSearch); break;
    case WM_SETFOCUS: if (g_hSearch) SetFocus(g_hSearch); break;
    case WM_MOUSEACTIVATE: if (g_hSearch) SetFocus(g_hSearch); return MA_ACTIVATE;
    case WM_CREATE: {
      g_hSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
        10, 400, 280, 24, hWnd, (HMENU)3001, g_inst, nullptr);
      HFONT f = CreateFontW(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
      if (g_hSearch) SendMessageW(g_hSearch, WM_SETFONT, (WPARAM)f, TRUE);
      break;
    }
    case WM_COMMAND: if (LOWORD(wParam) == 3001 && HIWORD(wParam) == EN_CHANGE) {
      WCHAR q[128]; GetWindowTextW(g_hSearch, q, 128);
      if (q[0]) BuildSearch(q); else { g_startMode = StartMode::Home; InvalidateRect(hWnd, nullptr, TRUE); }
      break;
    }
    case WM_LBUTTONUP: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      if (g_startMode != StartMode::Home) {
        RECT back = {10, 45, 110, 68};
        if (PtInRect(&back, pt)) { g_startMode = StartMode::Home; g_scroll = 0; if (g_hSearch) SetWindowTextW(g_hSearch, L""); InvalidateRect(hWnd, nullptr, TRUE); return 0; }
        int idx = (pt.y - 75) / 25 + g_scroll;
        if (pt.x >= 10 && pt.x <= 390 && pt.y >= 75 && pt.y < 400 && idx >= 0 && idx < (int)g_list.size()) { LaunchEntry(g_list[idx]); StartMenu_Hide(); return 0; }
      } else {
        // Pane kiri: All Programs (10,45,210,70)
        RECT all = {10, 45, 210, 70};
        if (PtInRect(&all, pt)) { BuildAllPrograms(); return 0; }
        // Pane kanan (220, ...): 10 baris, tiap 30px dari y=45.
        for (int i = 0; i < 10; i++) {
          RECT r = {220, 45 + i * 30, 390, 45 + i * 30 + 25};
          if (PtInRect(&r, pt)) { StartMenu_Click(kRightPane[i].id); return 0; }
        }
      }
      // Tombol Shutdown (300,410,390,434) + panah power (370,410,390,434).
      RECT pw = {300, 410, 370, 434};
      if (PtInRect(&pw, pt)) { Power_Action(0); return 0; }
      RECT arrow = {370, 410, 390, 434};
      if (PtInRect(&arrow, pt)) { POINT sp = pt; ClientToScreen(hWnd, &sp); ShowPowerMenu(sp.x, sp.y); return 0; }
      break;
    }
    case WM_MOUSEWHEEL:
      if (g_startMode != StartMode::Home) { g_scroll += (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -1 : 1); if (g_scroll < 0) g_scroll = 0; InvalidateRect(hWnd, nullptr, TRUE); }
      break;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps); RECT rc; GetClientRect(hWnd, &rc);
      FillRect(hdc, &rc, g_brMenu);
      RECT hdr = {0, 0, rc.right, 38}; HBRUSH bh = CreateSolidBrush(Cfg::kMenuHdr); FillRect(hdc, &hdr, bh); DeleteObject(bh);
      SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255)); SelectObject(hdc, g_fontBold);
      TextOutW(hdc, 10, 10, L"Start", 5);
      WCHAR user[64]; DWORD n = 64; GetUserNameW(user, &n); TextOutW(hdc, 220, 10, user, (int)wcslen(user));
      SelectObject(hdc, g_font);
      if (g_startMode != StartMode::Home) {
        SetTextColor(hdc, RGB(0, 90, 170)); SelectObject(hdc, g_fontBold);
        TextOutW(hdc, 10, 48, g_startMode == StartMode::AllPrograms ? L"< Back   All Programs" : L"< Back   Search Results", 24);
        SelectObject(hdc, g_font); SetTextColor(hdc, RGB(30, 30, 30));
        if (g_list.empty()) TextOutW(hdc, 10, 90, L"Tidak ditemukan. Coba kata lain.", 31);
        for (int i = 0; i < 13; i++) {
          int idx = i + g_scroll; if (idx >= (int)g_list.size()) break;
          int y = 75 + i * 25; RECT r = {10, y, 390, y + 24};
          if (idx == g_hoverList) FillRect(hdc, &r, g_brHover);
          WCHAR line[160]; wsprintfW(line, L"%s%s", g_list[idx].isFolder ? L"[+] " : L"", g_list[idx].name);
          TextOutW(hdc, 18, y + 4, line, (int)wcslen(line));
        }
      } else {
        SetTextColor(hdc, RGB(30, 30, 30));
        TextOutW(hdc, 10, 48, L"All Programs", 12);
        for (int i = 0; i < 10; i++) {
          RECT r = {220, 45 + i * 30, 390, 45 + i * 30 + 25};
          TextOutW(hdc, 225, 48 + i * 30, kRightPane[i].label, (int)wcslen(kRightPane[i].label));
          (void)r;
        }
        TextOutW(hdc, 10, 375, L"Search programs and files:", 25);
        TextOutW(hdc, 300, 415, L"Shut down", 9);
        TextOutW(hdc, 375, 415, L">", 1);
      }
      EndPaint(hWnd, &ps); return 0;
    }
  }
  return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// --- Taskbar ---
static LRESULT CALLBACK TaskbarProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_MOUSEMOVE: {
      if (g_dragging && !g_lockTaskbar) {
        POINT sp = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; ClientToScreen(hWnd, &sp);
        if (abs(sp.x - g_dragStart.x) > 4 || abs(sp.y - g_dragStart.y) > 4) g_dragMoved = true;
        if (g_dragMoved) {
          int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
          Edge ne = g_edge;
          if (sp.y < 40) ne = Edge::Top; else if (sp.y > sh - 40) ne = Edge::Bottom;
          else if (sp.x < 70) ne = Edge::Left; else if (sp.x > sw - 70) ne = Edge::Right;
          if (ne != g_edge) { g_edge = ne; LayoutAll(); }
        }
        return 0;
      }
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd, &rc);
      int hover = -1;
      if (IsOrbPoint(pt)) hover = 1000;
      else if (IsShowDesktopPoint(pt, rc)) hover = 1001;
      if (hover != g_hoverTask) { g_hoverTask = hover; InvalidateRect(hWnd, nullptr, FALSE); }
      TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hWnd, 0}; TrackMouseEvent(&tme); break;
    }
    case WM_MOUSELEAVE: if (g_hoverTask != -1) { g_hoverTask = -1; InvalidateRect(hWnd, nullptr, FALSE); } break;
    case WM_LBUTTONDOWN: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd, &rc);
      // Klik di atas tombol / orb / Show Desktop / jam = BUKAN drag.
      if (IsOrbPoint(pt) || IsShowDesktopPoint(pt, rc)) break;
      if ((g_edge == Edge::Bottom || g_edge == Edge::Top)) {
        bool onPin = (pt.x >= 56 && pt.x < 56 + (int)g_pinned.size() * Cfg::kBtnW);
        bool onBtn = (pt.x >= 56 + (int)g_pinned.size() * Cfg::kBtnW && pt.x < rc.right - 90);
        bool onClock = (pt.x >= rc.right - 70);
        if (onPin || onBtn || onClock) break;
      }
      if (!g_lockTaskbar) { g_dragging = true; g_dragMoved = false; POINT sp = pt; ClientToScreen(hWnd, &sp); g_dragStart = sp; SetCapture(hWnd); return 0; }
      break;
    }
    case WM_LBUTTONUP: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd, &rc); POINT sp = pt; ClientToScreen(hWnd, &sp);
      if (g_dragging) { // Drag hanya sah kalau mouse benar-benar bergerak.
        bool wasDrag = g_dragMoved; g_dragging = false; g_dragMoved = false;
        if (GetCapture() == hWnd) ReleaseCapture();
        if (wasDrag) {
          int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
          Edge ne = g_edge;
          if (sp.y < 40) ne = Edge::Top; else if (sp.y > sh - 40) ne = Edge::Bottom;
          else if (sp.x < 70) ne = Edge::Left; else if (sp.x > sw - 70) ne = Edge::Right;
          if (ne != g_edge) { g_edge = ne; LayoutAll(); }
          return 0;
        }
        // Jatuh ke bawah: klik biasa, bukan drag.
      }
      if (IsOrbPoint(pt)) { StartMenu_Toggle(); return 0; }
      if (IsShowDesktopPoint(pt, rc)) { ToggleShowDesktop(); return 0; }
      if (g_edge == Edge::Bottom || g_edge == Edge::Top) {
        int pinIdx = (pt.x - 56) / Cfg::kBtnW;
        if (pinIdx >= 0 && pinIdx < (int)g_pinned.size() && pt.x < 56 + (int)g_pinned.size() * Cfg::kBtnW) { OpenPath(g_pinned[pinIdx].target, nullptr); return 0; }
        int baseX = 56 + (int)g_pinned.size() * Cfg::kBtnW;
        int idx = (pt.x - baseX) / Cfg::kBtnW;
        if (idx >= 0) { int cnt = 0; for (auto& t : g_tasks) { if (t.isPinned) continue; if (cnt == idx) { if (IsIconic(t.hwnd)) ShowWindow(t.hwnd, SW_RESTORE); else SetForegroundWindow(t.hwnd); return 0; } cnt++; } }
        RECT clk = {rc.right - 70, 0, rc.right - 12, 40};
        if (PtInRect(&clk, pt)) { SYSTEMTIME st; GetLocalTime(&st); WCHAR b[128]; wsprintfW(b, L"%02d/%02d/%04d  %02d:%02d", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute); MessageBoxW(hWnd, b, L"Date and Time", MB_OK | MB_ICONINFORMATION); return 0; }
      }
      if (g_startOpen) StartMenu_Hide(); break;
    }
    case WM_RBUTTONUP: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; POINT sp = pt; ClientToScreen(hWnd, &sp);
      if (IsOrbPoint(pt)) { ShowOrbMenu(sp.x, sp.y); return 0; }
      int pinIdx = (pt.x - 56) / Cfg::kBtnW;
      if (pinIdx >= 0 && pinIdx < (int)g_pinned.size() && pt.x < 56 + (int)g_pinned.size() * Cfg::kBtnW) { ShowJumpList(sp.x, sp.y, nullptr, g_pinned[pinIdx].target, g_pinned[pinIdx].name); return 0; }
      int baseX = 56 + (int)g_pinned.size() * Cfg::kBtnW;
      int idx = (pt.x - baseX) / Cfg::kBtnW; int cnt = 0;
      for (auto& t : g_tasks) { if (t.isPinned) continue; if (cnt == idx) { ShowJumpList(sp.x, sp.y, t.hwnd, t.exe, t.title); return 0; } cnt++; }
      ShowTaskbarMenu(sp.x, sp.y); return 0;
    }
    case WM_TIMER:
      if (wParam == 1) { InvalidateRect(hWnd, nullptr, FALSE); RefreshTasks(); if (g_startOpen) break; RaiseTaskbar(); }
      break;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps); RECT rc; GetClientRect(hWnd, &rc);
      TRIVERTEX v[2] = {}; v[0].x = 0; v[0].y = 0; v[0].Red = 0x3000; v[0].Green = 0x5000; v[0].Blue = 0x9000;
      v[1].x = rc.right; v[1].y = rc.bottom; v[1].Red = 0x1000; v[1].Green = 0x2500; v[1].Blue = 0x5500;
      GRADIENT_RECT gr = {0, 1}; GradientFill(hdc, v, 2, &gr, 1, GRADIENT_FILL_RECT_V);
      SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255)); SelectObject(hdc, g_fontBold);
      if (g_edge == Edge::Bottom || g_edge == Edge::Top) {
        DrawOrb(hdc, OrbRect(), g_hoverTask == 1000);
        int x = 56;
        for (auto& p : g_pinned) { // RECT SAMA dengan hit-test: x, 4, x+44, 36.
          RECT r = {x, 4, x + 44, 36};
          if (p.icon) DrawIconEx(hdc, r.left + 6, r.top + 2, p.icon, 32, 32, 0, nullptr, DI_NORMAL);
          else TextOutW(hdc, r.left + 4, r.top + 8, p.name, min(6, (int)wcslen(p.name)));
          x += Cfg::kBtnW;
        }
        int bx = x;
        for (auto& t : g_tasks) { if (t.isPinned) continue; RECT r = {bx, 4, bx + 44, 36};
          BOOL active = (GetForegroundWindow() == t.hwnd);
          HBRUSH ba = CreateSolidBrush(active ? RGB(90, 160, 230) : RGB(60, 110, 180)); FillRect(hdc, &r, ba); DeleteObject(ba);
          HICON ic = WindowIcon(t.hwnd);
          if (ic) DrawIconEx(hdc, r.left + 6, r.top + 2, ic, 32, 32, 0, nullptr, DI_NORMAL);
          else TextOutW(hdc, r.left + 6, r.top + 8, t.title, min(6, (int)wcslen(t.title)));
          bx += Cfg::kBtnW; if (bx > rc.right - 90) break;
        }
        SYSTEMTIME st; GetLocalTime(&st); WCHAR tt[32]; wsprintfW(tt, L"%02d:%02d", st.wHour, st.wMinute);
        TextOutW(hdc, rc.right - 60, 12, tt, (int)wcslen(tt));
        RECT sd = {rc.right - 12, 2, rc.right - 2, 38};
        HBRUSH bs = CreateSolidBrush(g_hoverTask == 1001 ? RGB(140, 200, 255) : RGB(100, 160, 220)); FillRect(hdc, &sd, bs); DeleteObject(bs);
      } else {
        DrawOrb(hdc, OrbRect(), g_hoverTask == 1000);
      }
      EndPaint(hWnd, &ps); return 0;
    }
  }
  return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// --- Desktop ---
static LRESULT CALLBACK DesktopProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE: LoadSystemIcons(); LoadWallpaper(); RefreshDesktopItems(); SetTimer(hWnd, 7, 2000, nullptr); break;
    case WM_TIMER: if (wParam == 7) { RefreshDesktopItems(); InvalidateRect(hWnd, nullptr, TRUE); } break;
    case WM_MOUSEMOVE: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd, &rc);
      int hit = -1; for (size_t i = 0; i < g_desk.size(); i++) { RECT ic = DeskIconRect((int)i, rc); if (PtInRect(&ic, pt)) { hit = (int)i; break; } }
      if (hit != g_hoverDesk) { g_hoverDesk = hit; InvalidateRect(hWnd, nullptr, FALSE); } break;
    }
    case WM_LBUTTONDBLCLK: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd, &rc);
      for (size_t i = 0; i < g_desk.size(); i++) { RECT ic = DeskIconRect((int)i, rc); if (PtInRect(&ic, pt)) { OpenDesktopItem(g_desk[i]); return 0; } }
      if (g_startOpen) StartMenu_Hide(); break;
    }
    case WM_LBUTTONDOWN: if (g_startOpen) StartMenu_Hide(); RaiseTaskbar(); break;
    case WM_RBUTTONUP: {
      POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; POINT sp = pt; ClientToScreen(hWnd, &sp); RECT rc; GetClientRect(hWnd, &rc);
      for (size_t i = 0; i < g_desk.size(); i++) { RECT ic = DeskIconRect((int)i, rc); if (PtInRect(&ic, pt)) { ShowDesktopIconMenu(sp.x, sp.y, g_desk[i].kind); return 0; } }
      ShowWallpaperMenu(sp.x, sp.y); return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc = BeginPaint(hWnd, &ps); RECT rc; GetClientRect(hWnd, &rc);
      FillRect(hdc, &rc, g_brDesktop);
      SelectObject(hdc, g_font); SetTextColor(hdc, RGB(255, 255, 255)); SetBkMode(hdc, TRANSPARENT);
      for (size_t i = 0; i < g_desk.size(); i++) {
        RECT ic = DeskIconRect((int)i, rc);
        if ((int)i == g_hoverDesk) FillRect(hdc, &ic, g_brHover);
        HICON icn = g_desk[i].icon ? g_desk[i].icon : (g_desk[i].kind == DeskKind::Computer ? g_iconPC : g_iconBin);
        if (icn) DrawIconEx(hdc, ic.left + 20, ic.top + 4, icn, 48, 48, 0, nullptr, DI_NORMAL);
        TextOutW(hdc, ic.left + 2, ic.top + 60, g_desk[i].name, (int)wcslen(g_desk[i].name));
      }
      EndPaint(hWnd, &ps); return 0;
    }
  }
  return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ============================================================
// 14. KEYBOARD - Windows Key / Ctrl+Esc = Start Menu, Win+E = Computer
//     (Modul hlm 4: "Start menu can be activated by using keyboard
//      (Windows Key) or (ctrl + esc)")
// ============================================================
static LRESULT CALLBACK KeyHook(int nCode, WPARAM wParam, LPARAM lParam) {
  if (nCode == HC_ACTION && wParam == WM_KEYDOWN) {
    KBDLLHOOKSTRUCT* k = (KBDLLHOOKSTRUCT*)lParam;
    bool win = (GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000);
    bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000);
    if (win && k->vkCode == 'E') { OpenPath(L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"); return 1; }
    if ((k->vkCode == VK_LWIN || k->vkCode == VK_RWIN) || (ctrl && k->vkCode == VK_ESCAPE)) {
      if (g_hTaskbar) PostMessageW(g_hTaskbar, WM_USER + 100, 0, 0); return 1;
    }
  }
  return CallNextHookEx(g_keyHook, nCode, wParam, lParam);
}

// ============================================================
// 15. ENTRY - dipanggil explorer.exe (FINAL)
// ============================================================
static bool ShellAlreadyRunning() {
  return FindWindowW(L"ExplorerPlusDesktop", nullptr) != nullptr ||
         FindWindowW(L"ExplorerPlusTaskbar", nullptr) != nullptr;
}
static bool OtherShellRunning() {
  return FindWindowW(L"Progman", nullptr) != nullptr;
}
static void Desktop_Create() {
  g_font = CreateFontW(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
  g_fontBold = CreateFontW(16, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
  g_brTaskbar = CreateSolidBrush(Cfg::kTaskB);
  g_brMenu = CreateSolidBrush(Cfg::kMenuBg);
  g_brHover = CreateSolidBrush(Cfg::kHover);
  CoInitialize(nullptr);
}
extern "C" __declspec(dllexport) int Desktop_RunShell() {
  if (ShellAlreadyRunning()) return 2;
  if (OtherShellRunning()) {
    int r = MessageBoxW(nullptr,
      L"Sudah ada Shell yang berjalan (Wine / Windows / shell lain).\n"
      L"Mau GANTI dengan shell kita, atau TETAP pakai shell yang ada?\n\n"
      L"Yes = Ganti dengan shell kita\nNo = Tetap pakai shell yang ada, hanya buka file manager",
      L"Explorer++ Shell", MB_YESNO | MB_ICONQUESTION);
    if (r != IDYES) return 1;
  }
  Desktop_Create();
  // Daftarkan 3 class: Desktop, Taskbar, StartMenu.
  WNDCLASSW wc = {}; wc.hInstance = g_inst; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = DesktopProc; wc.lpszClassName = L"ExplorerPlusDesktop"; wc.hbrBackground = g_brDesktop; RegisterClassW(&wc);
  wc.lpfnWndProc = TaskbarProc; wc.lpszClassName = L"ExplorerPlusTaskbar"; wc.hbrBackground = g_brTaskbar; wc.style = 0; RegisterClassW(&wc);
  wc.lpfnWndProc = StartMenuProc; wc.lpszClassName = L"ExplorerPlusStartMenu"; wc.hbrBackground = g_brMenu; RegisterClassW(&wc);

  RECT wa; GetWorkArea(&wa);
  g_hDesktop = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"ExplorerPlusDesktop", L"Desktop",
    WS_POPUP | WS_VISIBLE, wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, nullptr, nullptr, g_inst, nullptr);
  if (!g_hDesktop) return 1;
  RECT tr; TaskbarRect(wa, &tr);
  g_hTaskbar = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"ExplorerPlusTaskbar", L"Taskbar",
    WS_POPUP | WS_VISIBLE, tr.left, tr.top, tr.right - tr.left, tr.bottom - tr.top, nullptr, nullptr, g_inst, nullptr);
  if (!g_hTaskbar) return 1;
  g_hStartMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ExplorerPlusStartMenu", L"Start",
    WS_POPUP, 0, 0, Cfg::kMenuW, Cfg::kMenuH, nullptr, nullptr, g_inst, nullptr);
  if (!g_hStartMenu) return 1;

  // Pesan WM_USER+100 dipakai hook keyboard untuk toggle Start Menu.
  // (TaskbarProc belum menangani pesan ini: tambahkan di bawah bila perlu.)
  g_keyHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyHook, g_inst, 0);
  SetTimer(g_hTaskbar, 1, 1000, nullptr);
  RefreshTasks(); RefreshDesktopItems(); LayoutAll();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg); DispatchMessageW(&msg);
    if (msg.message == WM_USER + 100 && msg.hwnd == g_hTaskbar) StartMenu_Toggle();
  }
  if (g_keyHook) UnhookWindowsHookEx(g_keyHook);
  return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) { g_inst = h; DisableThreadLibraryCalls(h); }
  return TRUE;
}
