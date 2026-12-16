// ============================================================
// desktop.cpp - Desktop Win7, FOKUS TAMPILAN + FUNGSI
// v3_22+wineshell-full-fix7 (perbaiki build fix6: forward WineShellFillDefView + get_Count) + fix6 (Wine 8.0: attach ke DESKTOP_CLASS_ATOM, tanpa Progman buatan) (GitHub, shell Wine penuh REAL: CoRegisterClassObject ShellWindows + DefView/SysListView32 + ShellDDEInit + SHAppBarMessage + TrayNotify parse): dari v3_22 + tempel Wine Shell (folder+ShellWindows+panel owner+Desktop_RunDLL alias)
// v3_22: dari v3_21 + tutup bocor GDI + grup taskbar per aplikasi + preview hover
// v2 tampilan: gambar manual (owner-draw), tanpa LISTBOX / BUTTON standar
// Target: Win7 32-bit, /MT, UNICODE
// Header: windows.h PALING ATAS. Lib: user32 gdi32 shell32 ole32
// shlwapi psapi comctl32 gdiplus msimg32 advapi32
// TIDAK ADA: API sesi terminal, API daya/suspend, lambda penangkap [&]
// AppendMenu selalu 4 argumen. EnumWindows pakai fungsi static.
// ============================================================
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <exdisp.h>
#include <ole2.h>
#include <shlwapi.h>
#include <psapi.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
using namespace Gdiplus;

#define IDT_CLOCK 1
#define IDT_REFRESH 2
#define IDT_PREVSHOW 5
#define IDT_PREVCHECK 6
#define IDC_SEARCH 1005
#define IDM_OPEN 2001
#define IDM_REFRESH 2002
#define IDM_SHUTDOWN 2003
#define IDM_RESTART 2004
#define IDM_LOGOFF 2005
#define IDM_LOCK 2006
#define IDM_HIBERNATE 2007
#define IDM_COMPUTER 2010
#define IDM_RECYCLE 2011
#define IDM_NOTEPAD 2020
#define IDM_TASKMGR 2021
#define IDM_EXPLORER 2022
#define IDM_DOCUMENTS 2023
#define IDM_PICTURES 2024
#define IDM_MUSIC 2025
#define IDM_CONTROLPANEL 2026
#define IDM_ALLPROGRAMS 2030
#define TASKBAR_H 48
#define STARTMENU_W 400
#define STARTMENU_H 480
#define ICON_SZ 48
#define ICON_CELL_W 96
#define ICON_CELL_H 92

HINSTANCE g_hInst = NULL;
static HWND g_hDesktop = NULL, g_hTaskbar = NULL, g_hStartMenu = NULL, g_hSearch = NULL;
static HFONT g_fNormal = NULL, g_fBold = NULL, g_fSmall = NULL, g_fStart = NULL;
static BOOL g_startOpen = FALSE, g_showDesktop = FALSE;
static wchar_t g_desktopPath[MAX_PATH] = L"";
static wchar_t g_search[256] = L"";
static int g_hoverTask = -1, g_hoverIcon = -1, g_hoverStartItem = -1, g_hoverSysItem = -1;
static int g_selIcon = -1;
static int g_taskbarEdge = 0;
static BOOL g_dragTaskbar = FALSE;
static BOOL g_taskbarLocked = TRUE;
static int g_forcedW = 0, g_forcedH = 0;
static BOOL g_showAll = FALSE;
static int g_allScroll = 0;
static int ScreenW(void) { if (g_forcedW>0) return g_forcedW; RECT rc; if (GetWindowRect(GetDesktopWindow(),&rc)) { int w=rc.right-rc.left; if(w>=320&&w<=7680) return w; } int w2=GetSystemMetrics(SM_CXSCREEN); if(w2>=320&&w2<=7680) return w2; return 1024; }
static int ScreenH(void) { if (g_forcedH>0) return g_forcedH; RECT rc; if (GetWindowRect(GetDesktopWindow(),&rc)) { int h=rc.bottom-rc.top; if(h>=200&&h<=4320) return h; } int h2=GetSystemMetrics(SM_CYSCREEN); if(h2>=200&&h2<=4320) return h2; return 600; }
static void ParseForcedSize(void) { g_forcedW=0; g_forcedH=0; LPWSTR cmd=GetCommandLineW(); if(!cmd) return; LPWSTR p=wcsstr(cmd,L"shell,"); if(!p) return; int w=0,h=0; if(swscanf_s(p+6,L"%dx%d",&w,&h)==2){ if(w>=320&&w<=7680&&h>=200&&h<=4320){ g_forcedW=w; g_forcedH=h; } } }
struct ProgItem { wchar_t name[128]; wchar_t lnk[MAX_PATH]; BOOL isFolder; };
static ProgItem g_progs[256]; static int g_progCount=0;
static wchar_t g_navStack[16][MAX_PATH]; static int g_navDepth=0;
static HHOOK g_hKbdHook = NULL;
static HANDLE g_hWatchThread = NULL;
static wchar_t g_searchFiltered[5][64]; static int g_searchCount = 0;
// Jalur + jenis tiap hasil search. Tanpa ini, hasil dari subfolder tidak punya
// jalur dan tidak bisa dipetakan kembali ke programnya (dulu jatuh ke Explorer).
// kind: 0 = program (.lnk), 1 = folder, 2 = file, 3 = item sistem.
static wchar_t g_searchPaths[5][MAX_PATH]; static int g_searchKind[5]; static int g_searchSysId[5];

// Ikon desktop: nama + path + icon + posisi grid
struct DIcon { wchar_t name[128]; wchar_t path[MAX_PATH]; HICON hIcon; int gx, gy; BOOL isSpecial; int specialId; };
static DIcon g_icons[128]; static int g_iconCount = 0;
// Task button
struct TaskItem { HWND hwnd; wchar_t title[128]; HICON hIcon; };
static TaskItem g_tasks[64]; static int g_taskCount = 0;
struct PinnedItem { wchar_t exe[MAX_PATH]; wchar_t name[128]; HICON hIcon; };
static PinnedItem g_pinned[32]; static int g_pinCount=0;
// Grup taskbar: satu tombol per aplikasi (exe), bukan per jendela.
// hIcon grup adalah PINJAMAN dari TaskItem (milik jendela/kelas) - jangan DestroyIcon.
struct GroupItem { wchar_t exe[MAX_PATH]; wchar_t title[128]; HWND hwnd; HICON hIcon; int count; int pinIndex; };
static GroupItem g_groups[64]; static int g_groupCount = 0;
// Preview hover: thumbnail per jendela dalam grup.
static HWND g_hPreview = NULL;
static wchar_t g_prevExe[MAX_PATH]; static int g_prevHover = -1;
static HBITMAP g_prevBmp[16]; static HWND g_prevHwnd[16]; static int g_prevCount = 0; static int g_prevGroup = -1; static BOOL g_prevVertical = FALSE; /* TRUE = thumbnail susun vertikal (taskbar di samping) */
static int g_previewTimerBtn = -1;
static BOOL IsPinnedExe(const wchar_t* e){ for(int i=0;i<g_pinCount;i++) if(_wcsicmp(g_pinned[i].exe,e)==0) return TRUE; return FALSE; }
static void UnpinExe(const wchar_t* e){ for(int i=0;i<g_pinCount;i++) if(_wcsicmp(g_pinned[i].exe,e)==0){ if(g_pinned[i].hIcon){ DestroyIcon(g_pinned[i].hIcon); g_pinned[i].hIcon=NULL; } for(int j=i;j<g_pinCount-1;j++) g_pinned[j]=g_pinned[j+1]; g_pinned[g_pinCount-1].hIcon=NULL; g_pinCount--; break; } }
static void ExeOfWindow(HWND hw,wchar_t* out,int cap){ out[0]=L'\0'; DWORD pid=0; GetWindowThreadProcessId(hw,&pid); if(!pid) return; HANDLE h=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid); if(!h) return; GetModuleFileNameExW(h,NULL,out,cap); CloseHandle(h); }
static BOOL TaskIsPinned(HWND hw){ wchar_t e[MAX_PATH]; ExeOfWindow(hw,e,MAX_PATH); return e[0]?IsPinnedExe(e):FALSE; }
static int VisibleTaskCount(void){ int n=0; for(int i=0;i<g_taskCount;i++) if(!TaskIsPinned(g_tasks[i].hwnd)) n++; return n; }
static BOOL IsExeRunning(const wchar_t* exe){ if(!exe||!exe[0]) return FALSE; for(int i=0;i<g_taskCount;i++){ wchar_t e[MAX_PATH]; ExeOfWindow(g_tasks[i].hwnd,e,MAX_PATH); if(e[0]&&_wcsicmp(e,exe)==0) return TRUE; } return FALSE; }

LRESULT CALLBACK DesktopWndProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK TaskbarWndProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK StartMenuWndProc(HWND, UINT, WPARAM, LPARAM);
static BOOL CALLBACK EnumTaskWindowsProc(HWND, LPARAM);
static void BuildGroups(void);
static void FreeDesktopIcons(void);
static void FreePinIcons(void);
static LRESULT CALLBACK PreviewWndProc(HWND, UINT, WPARAM, LPARAM);
static void HidePreview(void);
static void ShowPreviewForGroup(int g, POINT anchor);
static BOOL TaskbarButtonAt(int btn, int* pPin, int* pGroup);
static int TaskbarButtonCount(void);
static void ActivateGroupWindow(HWND hw);
static void GroupClick(int g, POINT anchor);
static void RefreshTasks(void);
static void ToggleStartMenu(void);
static void CloseStartMenu(void);
static void ShowStartMenu(void);
static void DoShowDesktop(void);
static void FillDesktopIcons(void);
static void WineShellFillDefView(void); // forward: definisi di bawah (Wine Shell), dipakai DesktopWndProc di atas
static void UpdateSearchFilter(void);
static void RunSearchResult(int idx);
static void ParseForcedSize(void);
static void ScanPrograms(void);
static void SavePins(void);
static void LoadPins(void);
static LRESULT CALLBACK SearchEditProc(HWND, UINT, WPARAM, LPARAM);
static WNDPROC g_oldSearchProc = NULL;
static ULONG_PTR g_gdiToken = 0;
static BOOL TaskIsPinned(HWND hw);
static void ExeOfWindow(HWND hw, wchar_t* out, int cap);
static int VisibleTaskCount(void);
static BOOL IsExeRunning(const wchar_t* exe);
static void LoadProgDir(const wchar_t* dir);
static void SortProgs(void);
static void NavEnterFolder(int idx);
static void NavBack(void);
static void DrawEdgeGlow(HDC hdc, RECT rc);
static void UniqueName(const wchar_t* dir, const wchar_t* base, const wchar_t* ext, wchar_t* out, int cap);
static void OpenNewWindow(const wchar_t* exe);
static void DeletePinnedLink(const wchar_t* exe);
static void CreatePinnedLink(const wchar_t* exe, const wchar_t* name);
static DWORD WINAPI WatchDesktopThread(LPVOID p);
#define WM_DESKTOP_CHANGED (WM_USER + 10)
static void OpenIcon(int idx);
static void RunCmd(int id);
static void DoPower(int kind); // 0 shutdown 1 restart 2 logoff 3 lock 4 hibernate

// ---------- util gambar ----------
static HFONT MakeFont(int h, BOOL bold, const wchar_t* name) {
    return CreateFontW(h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, name);
}
static void FillGrad(HDC hdc, RECT rc, COLORREF top, COLORREF mid, COLORREF bot) {
    TRIVERTEX v[4]; GRADIENT_RECT gr[2];
    v[0].x = rc.left; v[0].y = rc.top; v[0].Red = GetRValue(top) << 8; v[0].Green = GetGValue(top) << 8; v[0].Blue = GetBValue(top) << 8; v[0].Alpha = 0;
    v[1].x = rc.right; v[1].y = (rc.top + rc.bottom) / 2; v[1].Red = GetRValue(mid) << 8; v[1].Green = GetGValue(mid) << 8; v[1].Blue = GetBValue(mid) << 8; v[1].Alpha = 0;
    v[2].x = rc.left; v[2].y = (rc.top + rc.bottom) / 2; v[2].Red = GetRValue(mid) << 8; v[2].Green = GetGValue(mid) << 8; v[2].Blue = GetBValue(mid) << 8; v[2].Alpha = 0;
    v[3].x = rc.right; v[3].y = rc.bottom; v[3].Red = GetRValue(bot) << 8; v[3].Green = GetGValue(bot) << 8; v[3].Blue = GetBValue(bot) << 8; v[3].Alpha = 0;
    gr[0].UpperLeft = 0; gr[0].LowerRight = 1; gr[1].UpperLeft = 2; gr[1].LowerRight = 3;
    GradientFill(hdc, v, 4, gr, 2, GRADIENT_FILL_RECT_V);
}
static void DrawTextShadow(HDC hdc, const wchar_t* s, RECT rc, COLORREF col, UINT fmt, HFONT f) {
    HFONT old = (HFONT)SelectObject(hdc, f);
    SetBkMode(hdc, TRANSPARENT);
    RECT r2 = rc; r2.left += 1; r2.top += 1;
    SetTextColor(hdc, RGB(0, 0, 0)); DrawTextW(hdc, s, -1, &r2, fmt);
    SetTextColor(hdc, col); DrawTextW(hdc, s, -1, &rc, fmt);
    SelectObject(hdc, old);
}
static void DrawRoundRect(HDC hdc, RECT rc, int rad, COLORREF fill, COLORREF line) {
    HRGN rgn = CreateRoundRectRgn(rc.left, rc.top, rc.right, rc.bottom, rad, rad);
    HBRUSH br = CreateSolidBrush(fill); FillRgn(hdc, rgn, br); DeleteObject(br);
    HBRUSH lb = CreateSolidBrush(line); FrameRgn(hdc, rgn, lb, 1, 1); DeleteObject(lb);
    DeleteObject(rgn);
}
// ATURAN KEPEMILIKAN IKON (anti bocor GDI):
// - Shell32Icon / IconForPath SELALU mengembalikan ikon MILIK pemanggil.
//   Pemanggil WAJIB DestroyIcon() setelah dipakai, atau menyimpannya dan
//   membebaskannya saat entri dihapus / di-refresh. Fallback memakai CopyIcon
//   supaya ikon hasil fallback pun milik pemanggil (boleh di-DestroyIcon),
//   bukan ikon shared yang tidak boleh dihancurkan.
// - Ikon dari WM_GETICON / GetClassLongPtrW adalah PINJAMAN milik jendela/kelas:
//   JANGAN pernah DestroyIcon() ikon pinjaman.
static HICON Shell32Icon(int idx) {
    HICON hL = NULL;
    if (ExtractIconExW(L"shell32.dll", idx, &hL, NULL, 1) > 0) return hL;
    HICON sh = (HICON)LoadImageW(NULL, IDI_APPLICATION, IMAGE_ICON, 48, 48, LR_SHARED);
    return sh ? (HICON)CopyIcon(sh) : NULL;
}
static HICON IconForPath(const wchar_t* path, BOOL isDir) {
    SHFILEINFOW fi; memset(&fi, 0, sizeof(fi));
    DWORD fl = SHGFI_ICON | SHGFI_LARGEICON | (isDir ? SHGFI_USEFILEATTRIBUTES : 0);
    if (SHGetFileInfoW(path, isDir ? FILE_ATTRIBUTE_DIRECTORY : 0, &fi, sizeof(fi), fl)) return fi.hIcon;
    HICON sh = (HICON)LoadImageW(NULL, IDI_APPLICATION, IMAGE_ICON, 48, 48, LR_SHARED);
    return sh ? (HICON)CopyIcon(sh) : NULL;
}
static void FreeDesktopIcons(void){ for(int i=0;i<g_iconCount;i++){ if(g_icons[i].hIcon){ DestroyIcon(g_icons[i].hIcon); g_icons[i].hIcon=NULL; } } }
static void FreePinIcons(void){ for(int i=0;i<g_pinCount;i++){ if(g_pinned[i].hIcon){ DestroyIcon(g_pinned[i].hIcon); g_pinned[i].hIcon=NULL; } } }

// ---------- tasks ----------
static BOOL CALLBACK EnumTaskWindowsProc(HWND hwnd, LPARAM lParam) {
    int* pCount = (int*)lParam;
    if (!hwnd || !IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != NULL) return TRUE;
    LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    if (hwnd == g_hDesktop || hwnd == g_hTaskbar || hwnd == g_hStartMenu) return TRUE;
    wchar_t t[128] = L""; GetWindowTextW(hwnd, t, 128);
    if (t[0] == L'\0') return TRUE;
    if (*pCount >= 64) return FALSE;
    TaskItem* it = &g_tasks[*pCount];
    it->hwnd = hwnd; wcsncpy_s(it->title, 128, t, _TRUNCATE);
    HICON ic = (HICON)SendMessageW(hwnd, WM_GETICON, (WPARAM)ICON_SMALL, 0);
    if (!ic) ic = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (!ic) ic = LoadIconW(NULL, IDI_APPLICATION);
    it->hIcon = ic; (*pCount)++; return TRUE;
}
static void CollectTasks(void) {
    g_taskCount = 0; memset(g_tasks, 0, sizeof(g_tasks));
    int c = 0; EnumWindows(EnumTaskWindowsProc, (LPARAM)&c); g_taskCount = c;
}
static void BuildGroups(void){
    g_groupCount = 0;
    for(int i=0;i<g_taskCount;i++){
        wchar_t e[MAX_PATH]; ExeOfWindow(g_tasks[i].hwnd, e, MAX_PATH);
        int gi = -1;
        for(int g=0;g<g_groupCount;g++) if(_wcsicmp(g_groups[g].exe, e)==0){ gi=g; break; }
        if(gi<0){
            if(g_groupCount>=64) continue;
            gi = g_groupCount++;
            wcsncpy_s(g_groups[gi].exe, MAX_PATH, e, _TRUNCATE);
            wcsncpy_s(g_groups[gi].title, 128, g_tasks[i].title, _TRUNCATE);
            g_groups[gi].hwnd = g_tasks[i].hwnd;
            g_groups[gi].hIcon = g_tasks[i].hIcon;
            g_groups[gi].count = 0;
            g_groups[gi].pinIndex = -1;
            for(int p=0;p<g_pinCount;p++) if(_wcsicmp(g_pinned[p].exe, e)==0){ g_groups[gi].pinIndex=p; break; }
        }
        g_groups[gi].count++;
        if(g_tasks[i].hwnd == GetForegroundWindow()){
            g_groups[gi].hwnd = g_tasks[i].hwnd;
            g_groups[gi].hIcon = g_tasks[i].hIcon;
            wcsncpy_s(g_groups[gi].title, 128, g_tasks[i].title, _TRUNCATE);
        }
    }
}
static void RefreshTasks(void) { CollectTasks(); BuildGroups(); if (g_hTaskbar) InvalidateRect(g_hTaskbar, NULL, TRUE); }

// ---------- power ----------
static void DoPower(int kind) {
    if (kind == 3) { LockWorkStation(); return; }
    HANDLE tok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        TOKEN_PRIVILEGES tp; memset(&tp, 0, sizeof(tp)); tp.PrivilegeCount = 1;
        LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid);
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL); CloseHandle(tok);
    }
    if (kind == 4) { SetSystemPowerState(TRUE, FALSE); return; }
    if (kind == 0) ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCEIFHUNG, 0);
    else if (kind == 1) ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, 0);
    else ExitWindowsEx(EWX_LOGOFF | EWX_FORCEIFHUNG, 0);
}
static void DoShowDesktop(void) {
    for (int i = 0; i < g_taskCount; i++) {
        if (g_showDesktop) ShowWindow(g_tasks[i].hwnd, SW_RESTORE);
        else ShowWindow(g_tasks[i].hwnd, SW_MINIMIZE);
    }
    g_showDesktop = !g_showDesktop;
}
static void RunCmd(int id) {
    CloseStartMenu();
    switch (id) {
        case IDM_COMPUTER: ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NULL, SW_SHOWNORMAL); break;
        case IDM_RECYCLE: ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}", NULL, SW_SHOWNORMAL); break;
        case IDM_NOTEPAD: ShellExecuteW(NULL, L"open", L"notepad.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_TASKMGR: ShellExecuteW(NULL, L"open", L"taskmgr.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_EXPLORER: ShellExecuteW(NULL, L"open", L"explorer.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_DOCUMENTS: ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{450D8FBA-AD25-11D0-98A8-0800361B1103}", NULL, SW_SHOWNORMAL); break;
        case IDM_PICTURES: ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{FDD39AD0-238F-46AF-ADB4-6C85480369C7}", NULL, SW_SHOWNORMAL); break;
        case IDM_MUSIC: ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{AEBE4E30-FCF5-11D0-B65B-00A0C90DCA0F}", NULL, SW_SHOWNORMAL); break;
        case IDM_CONTROLPANEL: ShellExecuteW(NULL, L"open", L"control.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_SHUTDOWN: DoPower(0); break;
        case IDM_RESTART: DoPower(1); break;
        case IDM_LOGOFF: DoPower(2); break;
        case IDM_LOCK: DoPower(3); break;
        case IDM_HIBERNATE: DoPower(4); break;
        default: if (id >= 9000 && id - 9000 < g_progCount) { if (g_progs[id-9000].isFolder) NavEnterFolder(id-9000); else ShellExecuteW(NULL, L"open", g_progs[id-9000].lnk, NULL, NULL, SW_SHOWNORMAL); } break;
    }
}

static void SortProgs(void){ for(int i=0;i<g_progCount;i++) for(int j=i+1;j<g_progCount;j++){ BOOL swp=FALSE; if(g_progs[j].isFolder && !g_progs[i].isFolder) swp=TRUE; else if(g_progs[j].isFolder==g_progs[i].isFolder && _wcsicmp(g_progs[j].name,g_progs[i].name)<0) swp=TRUE; if(swp){ ProgItem t=g_progs[i]; g_progs[i]=g_progs[j]; g_progs[j]=t; } } }
static void LoadProgDir(const wchar_t* dir){
    if(!dir||!dir[0]) return;
    WIN32_FIND_DATAW fd; wchar_t pat[MAX_PATH];
    swprintf_s(pat,MAX_PATH,L"%s\\*",dir); HANDLE h=FindFirstFileW(pat,&fd);
    if(h!=INVALID_HANDLE_VALUE){ do{ if(wcscmp(fd.cFileName,L".")==0||wcscmp(fd.cFileName,L"..")==0) continue; if(!(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) continue; if(fd.dwFileAttributes&FILE_ATTRIBUTE_HIDDEN) continue; if(g_progCount>=256) break; wchar_t nm[128]; wcsncpy_s(nm,128,fd.cFileName,_TRUNCATE); BOOL dup=FALSE; for(int i=0;i<g_progCount;i++) if(_wcsicmp(g_progs[i].name,nm)==0) dup=TRUE; if(dup) continue; wcsncpy_s(g_progs[g_progCount].name,128,nm,_TRUNCATE); swprintf_s(g_progs[g_progCount].lnk,MAX_PATH,L"%s\\%s",dir,fd.cFileName); g_progs[g_progCount].isFolder=TRUE; g_progCount++; }while(FindNextFileW(h,&fd)); FindClose(h); }
    swprintf_s(pat,MAX_PATH,L"%s\\*.lnk",dir); h=FindFirstFileW(pat,&fd);
    if(h!=INVALID_HANDLE_VALUE){ do{ if(g_progCount>=256) break; wchar_t nm[128]; wcsncpy_s(nm,128,fd.cFileName,_TRUNCATE); wchar_t* dot=wcsrchr(nm,L'.'); if(dot) *dot=L'\0'; BOOL dup=FALSE; for(int i=0;i<g_progCount;i++) if(_wcsicmp(g_progs[i].name,nm)==0) dup=TRUE; if(dup) continue; wcsncpy_s(g_progs[g_progCount].name,128,nm,_TRUNCATE); swprintf_s(g_progs[g_progCount].lnk,MAX_PATH,L"%s\\%s",dir,fd.cFileName); g_progs[g_progCount].isFolder=FALSE; g_progCount++; }while(FindNextFileW(h,&fd)); FindClose(h); }
}
static void ScanPrograms(void){ g_progCount=0; g_navDepth=0; wchar_t a[MAX_PATH],b[MAX_PATH]; if(SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,a)==S_OK) LoadProgDir(a); if(SHGetFolderPathW(NULL,CSIDL_COMMON_PROGRAMS,NULL,0,b)==S_OK) LoadProgDir(b); SortProgs(); }
static void NavEnterFolder(int idx){ if(idx<0||idx>=g_progCount) return; if(!g_progs[idx].isFolder) return; if(g_navDepth>=16) return; wcsncpy_s(g_navStack[g_navDepth],MAX_PATH,g_progs[idx].lnk,_TRUNCATE); g_navDepth++; g_progCount=0; LoadProgDir(g_navStack[g_navDepth-1]); SortProgs(); g_allScroll=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); }
static void NavBack(void){ if(g_navDepth<=0){ g_showAll=FALSE; g_allScroll=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); return; } if(g_navDepth==1){ ScanPrograms(); g_allScroll=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); return; } g_navDepth--; g_progCount=0; LoadProgDir(g_navStack[g_navDepth-1]); SortProgs(); g_allScroll=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); }
// ---------- pin taskbar ala Win7: file .lnk di User Pinned\\TaskBar, BUKAN registry ----------
// Pin Win7 asli = satu file .lnk per program di folder ini. Registry HANYA menyimpan
// urutan (Taskband\\Favorites, biner). Unpin = hapus file .lnk-nya saja.
// File .exe target TIDAK PERNAH dihapus, disentuh, atau dipindah.
static BOOL GetPinnedTaskBarDir(wchar_t* out,int cap){ wchar_t app[MAX_PATH]; if(SHGetFolderPathW(NULL,CSIDL_APPDATA,NULL,0,app)!=S_OK) return FALSE; swprintf_s(out,cap,L"%s\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar",app); return TRUE; }
static BOOL ResolveLnkTarget(const wchar_t* lnk, wchar_t* out, int cap){ out[0]=L'\0'; IShellLinkW* sl=NULL; if(FAILED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))) return FALSE; IPersistFile* pf=NULL; BOOL ok=FALSE; if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ if(SUCCEEDED(pf->Load(lnk,STGM_READ))){ if(SUCCEEDED(sl->GetPath(out,cap,NULL,0))) ok=(out[0]!=L'\0'); } pf->Release(); } sl->Release(); return ok; }
static BOOL FindPinnedLink(const wchar_t* exe, wchar_t* lnkOut, int cap){ wchar_t dir[MAX_PATH]; if(!GetPinnedTaskBarDir(dir,MAX_PATH)) return FALSE; wchar_t pat[MAX_PATH]; swprintf_s(pat,MAX_PATH,L"%s\\*.lnk",dir); WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pat,&fd); if(h==INVALID_HANDLE_VALUE) return FALSE; BOOL found=FALSE; do{ wchar_t p[MAX_PATH]; swprintf_s(p,MAX_PATH,L"%s\\%s",dir,fd.cFileName); wchar_t tgt[MAX_PATH]; if(ResolveLnkTarget(p,tgt,MAX_PATH) && _wcsicmp(tgt,exe)==0){ wcsncpy_s(lnkOut,cap,p,_TRUNCATE); found=TRUE; break; } }while(FindNextFileW(h,&fd)); FindClose(h); return found; }
static void SanitizeLnkName(const wchar_t* in, wchar_t* out, int cap){ wcsncpy_s(out,cap,in,_TRUNCATE); for(wchar_t* p=out;*p;p++){ if(*p==L'\\'||*p==L'/'||*p==L':'||*p==L'*'||*p==L'?'||*p==L'\"'||*p==L'<'||*p==L'>'||*p==L'|') *p=L'_'; } if(out[0]==L'\0') wcsncpy_s(out,cap,L"Program",_TRUNCATE); }
static void CreatePinnedLink(const wchar_t* exe, const wchar_t* name){ if(!exe||!exe[0]) return; wchar_t dir[MAX_PATH]; if(!GetPinnedTaskBarDir(dir,MAX_PATH)) return; SHCreateDirectoryExW(NULL,dir,NULL); wchar_t dummy[MAX_PATH]; if(FindPinnedLink(exe,dummy,MAX_PATH)) return; wchar_t base[128]; SanitizeLnkName(name&&name[0]?name:exe,base,128); wchar_t p[MAX_PATH]; swprintf_s(p,MAX_PATH,L"%s\\%s.lnk",dir,base); for(int n=2;n<1000 && GetFileAttributesW(p)!=INVALID_FILE_ATTRIBUTES;n++) swprintf_s(p,MAX_PATH,L"%s\\%s (%d).lnk",dir,base,n); IShellLinkW* sl=NULL; if(FAILED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))) return; sl->SetPath(exe); wchar_t wdir[MAX_PATH]; wcsncpy_s(wdir,MAX_PATH,exe,_TRUNCATE); wchar_t* bs=wcsrchr(wdir,L'\\'); if(bs) *bs=L'\0'; sl->SetWorkingDirectory(wdir); IPersistFile* pf=NULL; if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ pf->Save(p,TRUE); pf->Release(); } sl->Release(); }
static void DeletePinnedLink(const wchar_t* exe){ wchar_t lnk[MAX_PATH]; if(FindPinnedLink(exe,lnk,MAX_PATH)) DeleteFileW(lnk); } // HANYA file .lnk-nya yang dihapus. File .exe target tidak pernah disentuh.
static void SavePins(void){ for(int i=0;i<g_pinCount;i++) CreatePinnedLink(g_pinned[i].exe,g_pinned[i].name); } // hanya membuat .lnk yang belum ada; tidak menghapus apa pun
static void LoadPins(void){ FreePinIcons(); g_pinCount=0; wchar_t dir[MAX_PATH]; if(!GetPinnedTaskBarDir(dir,MAX_PATH)) return; wchar_t pat[MAX_PATH]; swprintf_s(pat,MAX_PATH,L"%s\\*.lnk",dir); WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pat,&fd); if(h!=INVALID_HANDLE_VALUE){ do{ wchar_t p[MAX_PATH]; swprintf_s(p,MAX_PATH,L"%s\\%s",dir,fd.cFileName); wchar_t tgt[MAX_PATH]; if(!ResolveLnkTarget(p,tgt,MAX_PATH)||!tgt[0]) continue; BOOL dup=FALSE; for(int i=0;i<g_pinCount;i++) if(_wcsicmp(g_pinned[i].exe,tgt)==0) dup=TRUE; if(dup||g_pinCount>=32) continue; wcsncpy_s(g_pinned[g_pinCount].exe,MAX_PATH,tgt,_TRUNCATE); wchar_t nm[128]; wcsncpy_s(nm,128,fd.cFileName,_TRUNCATE); wchar_t* dot=wcsrchr(nm,L'.'); if(dot) *dot=L'\0'; wcsncpy_s(g_pinned[g_pinCount].name,128,nm,_TRUNCATE); g_pinned[g_pinCount].hIcon = IconForPath(tgt, FALSE); g_pinCount++; }while(FindNextFileW(h,&fd)); FindClose(h); } if(g_pinCount==0){ HKEY k=NULL; if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Win7Shell",0,KEY_READ|KEY_WRITE,&k)==ERROR_SUCCESS){ DWORD n=0,sz=sizeof(n),tp=0; if(RegQueryValueExW(k,L"PinCount",NULL,&tp,(BYTE*)&n,&sz)==ERROR_SUCCESS){ for(DWORD i=0;i<n&&g_pinCount<32;i++){ wchar_t vn[32],buf[MAX_PATH]=L""; swprintf_s(vn,32,L"Pin%d",i); sz=sizeof(buf); if(RegQueryValueExW(k,vn,NULL,NULL,(BYTE*)buf,&sz)==ERROR_SUCCESS&&buf[0]){ wchar_t nm[128]=L""; wchar_t nn[32]; swprintf_s(nn,32,L"PinName%d",i); sz=sizeof(nm); if(RegQueryValueExW(k,nn,NULL,NULL,(BYTE*)nm,&sz)!=ERROR_SUCCESS||!nm[0]){ wchar_t* bs=wcsrchr(buf,L'\\'); wcsncpy_s(nm,128,bs?bs+1:buf,_TRUNCATE); } wcsncpy_s(g_pinned[g_pinCount].exe,MAX_PATH,buf,_TRUNCATE); wcsncpy_s(g_pinned[g_pinCount].name,128,nm,_TRUNCATE); g_pinned[g_pinCount].hIcon = IconForPath(buf, FALSE); g_pinCount++; CreatePinnedLink(buf,nm); } } for(DWORD i=0;i<n;i++){ wchar_t vn[32],nn[32]; swprintf_s(vn,32,L"Pin%d",i); swprintf_s(nn,32,L"PinName%d",i); RegDeleteValueW(k,vn); RegDeleteValueW(k,nn); } RegDeleteValueW(k,L"PinCount"); } RegCloseKey(k); } } } // migrasi sekali: pin lama (registry) diubah jadi .lnk, lalu nilai registry-nya saja yang dihapus. Exe tidak disentuh.
static void OpenNewWindow(const wchar_t* exe){ if(!exe||!exe[0]) return; ShellExecuteW(NULL,L"open",exe,NULL,NULL,SW_SHOWNORMAL); } // Win7 juga hanya menjalankan exe-nya lagi; program yang multi-window membuka jendela baru, program single-instance memutuskan sendiri (sama seperti Win7 asli)
static void UniqueName(const wchar_t* dir, const wchar_t* base, const wchar_t* ext, wchar_t* out, int cap){ swprintf_s(out,cap,L"%s\\%s%s",dir,base,ext); if(GetFileAttributesW(out)==INVALID_FILE_ATTRIBUTES) return; for(int n=2;n<1000;n++){ swprintf_s(out,cap,L"%s\\%s (%d)%s",dir,base,n,ext); if(GetFileAttributesW(out)==INVALID_FILE_ATTRIBUTES) return; } }
// ---------- desktop icons ----------
static void FillDesktopIcons(void){
    FreeDesktopIcons();
    g_iconCount = 0;
    DIcon* d = &g_icons[g_iconCount++]; wcsncpy_s(d->name,128,L"Computer",_TRUNCATE); d->path[0]=L'\0'; d->isSpecial=TRUE; d->specialId=IDM_COMPUTER; d->hIcon=Shell32Icon(15);
    d = &g_icons[g_iconCount++]; wcsncpy_s(d->name,128,L"Recycle Bin",_TRUNCATE); d->path[0]=L'\0'; d->isSpecial=TRUE; d->specialId=IDM_RECYCLE; d->hIcon=Shell32Icon(31);
    wchar_t dirs[2][MAX_PATH]; dirs[0][0]=L'\0'; dirs[1][0]=L'\0';
    if (g_desktopPath[0]) wcsncpy_s(dirs[0],MAX_PATH,g_desktopPath,_TRUNCATE);
    SHGetFolderPathW(NULL,CSIDL_COMMON_DESKTOPDIRECTORY,NULL,0,dirs[1]);
    for (int di=0; di<2; di++) {
        if (!dirs[di][0]) continue;
        wchar_t pat[MAX_PATH]; swprintf_s(pat,MAX_PATH,L"%s\\*",dirs[di]);
        WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pat,&fd);
        if (h==INVALID_HANDLE_VALUE) continue;
        do {
            if (wcscmp(fd.cFileName,L".")==0||wcscmp(fd.cFileName,L"..")==0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
            if (g_iconCount>=128) break;
            wchar_t disp[128]; wcsncpy_s(disp,128,fd.cFileName,_TRUNCATE);
            wchar_t* dot=wcsrchr(disp,L'.'); if (dot && _wcsicmp(dot,L".lnk")==0) *dot=L'\0';
            BOOL dup=FALSE; for (int k=2;k<g_iconCount;k++) if (_wcsicmp(g_icons[k].name,disp)==0) dup=TRUE;
            if (dup) continue;
            DIcon* it=&g_icons[g_iconCount]; wcsncpy_s(it->name,128,disp,_TRUNCATE);
            swprintf_s(it->path,MAX_PATH,L"%s\\%s",dirs[di],fd.cFileName);
            it->isSpecial=FALSE; it->specialId=0;
            it->hIcon=IconForPath(it->path,(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0);
            g_iconCount++;
        } while (FindNextFileW(h,&fd));
        FindClose(h);
    }
    for (int i=2;i<g_iconCount;i++) for (int j=i+1;j<g_iconCount;j++) if (_wcsicmp(g_icons[j].name,g_icons[i].name)<0) { DIcon t=g_icons[i]; g_icons[i]=g_icons[j]; g_icons[j]=t; }
    int availH = ScreenH() - TASKBAR_H - 20; if (availH<100) availH=100;
    int rows = availH / ICON_CELL_H; if (rows<1) rows=1;
    for (int i=0;i<g_iconCount;i++) { g_icons[i].gx = i / rows; g_icons[i].gy = i % rows; }
}
static void DesktopSig(wchar_t* out,int cap){ out[0]=L'\0'; for(int i=0;i<g_iconCount;i++){ wcsncat_s(out,cap,g_icons[i].name,_TRUNCATE); wcsncat_s(out,cap,L"|",_TRUNCATE); } }
static int IconAt(int x, int y) {
    for (int i = 0; i < g_iconCount; i++) {
        int ix = 12 + g_icons[i].gx * ICON_CELL_W;
        int iy = 12 + g_icons[i].gy * ICON_CELL_H;
        if (x >= ix && x < ix + ICON_CELL_W && y >= iy && y < iy + ICON_CELL_H) return i;
    }
    return -1;
}
static void OpenIcon(int idx) {
    if (idx < 0 || idx >= g_iconCount) return;
    DIcon* d = &g_icons[idx];
    if (d->isSpecial) { RunCmd(d->specialId); return; }
    ShellExecuteW(NULL, L"open", d->path, NULL, NULL, SW_SHOWNORMAL);
}

// ---------- Start Menu ----------
static LRESULT CALLBACK SearchEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam){ if(msg==WM_KEYDOWN){ if(wParam==VK_RETURN){ UpdateSearchFilter(); if(g_searchCount>0) RunSearchResult(0); return 0; } if(wParam==VK_ESCAPE){ if(g_hSearch) SetWindowTextW(g_hSearch,L""); g_search[0]=L'\0'; CloseStartMenu(); return 0; } } return CallWindowProcW(g_oldSearchProc,hwnd,msg,wParam,lParam); }
static void ShowStartMenu(void){
    if(!g_hStartMenu) return;
    g_search[0]=L'\0'; if(g_hSearch) SetWindowTextW(g_hSearch,L"");
    g_showAll=FALSE; g_allScroll=0; g_navDepth=0; ScanPrograms(); UpdateSearchFilter();
    int sw=ScreenW(); int sh=ScreenH(); int x=0,y=0;
    if(g_taskbarEdge==0){ x=0; y=sh-TASKBAR_H-STARTMENU_H; }
    else if(g_taskbarEdge==1){ x=0; y=TASKBAR_H; }
    else if(g_taskbarEdge==2){ x=TASKBAR_H; y=sh-STARTMENU_H; }
    else { x=sw-TASKBAR_H-STARTMENU_W; y=sh-STARTMENU_H; }
    if(y<0) y=0; if(x<0) x=0;
    SetWindowPos(g_hStartMenu,HWND_TOPMOST,x,y,STARTMENU_W,STARTMENU_H,SWP_SHOWWINDOW);
    g_startOpen=TRUE;
    SetForegroundWindow(g_hStartMenu); SetActiveWindow(g_hStartMenu);
    if(g_hSearch){ EnableWindow(g_hSearch,TRUE); SetWindowPos(g_hSearch,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW); SetFocus(g_hSearch); }
    else SetFocus(g_hStartMenu);
}
static void CloseStartMenu(void) { HidePreview(); if (g_hStartMenu) ShowWindow(g_hStartMenu, SW_HIDE); g_startOpen = FALSE; }
static void ToggleStartMenu(void) { if (g_startOpen) CloseStartMenu(); else ShowStartMenu(); }
static LRESULT CALLBACK LowLevelKbdProc(int nCode, WPARAM wParam, LPARAM lParam){ if(nCode==HC_ACTION && wParam==WM_KEYDOWN){ KBDLLHOOKSTRUCT* k=(KBDLLHOOKSTRUCT*)lParam; if(k && (k->vkCode==VK_LWIN || k->vkCode==VK_RWIN)){ ToggleStartMenu(); return 1; } } return CallNextHookEx(g_hKbdHook, nCode, wParam, lParam); }

// ---------- Desktop WndProc ----------
static LRESULT CALLBACK DesktopWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            BOOL drew = FALSE;
            wchar_t cand[3][MAX_PATH]; cand[0][0]=L'\0'; cand[1][0]=L'\0'; cand[2][0]=L'\0';
            SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, cand[0], 0);
            { HKEY k=NULL; if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\Desktop",0,KEY_READ,&k)==ERROR_SUCCESS){ DWORD sz=sizeof(cand[1]); RegQueryValueExW(k,L"Wallpaper",NULL,NULL,(BYTE*)cand[1],&sz); RegCloseKey(k); } }
            { wchar_t app[MAX_PATH]=L""; if(SHGetFolderPathW(NULL,CSIDL_APPDATA,NULL,0,app)==S_OK) swprintf_s(cand[2],MAX_PATH,L"%s\\Microsoft\\Windows\\Themes\\TranscodedWallpaper",app); }
            for(int ci=0;ci<3&&!drew;ci++){ if(!cand[ci][0]) continue; if(g_gdiToken){ Image* img=Image::FromFile(cand[ci]); if(img&&img->GetLastStatus()==Ok){ Graphics g(hdc); g.DrawImage(img,0,0,rc.right,rc.bottom); drew=TRUE; } delete img; } if(!drew){ HBITMAP hb=(HBITMAP)LoadImageW(NULL,cand[ci],IMAGE_BITMAP,0,0,LR_LOADFROMFILE); if(hb){ HDC mem=CreateCompatibleDC(hdc); HBITMAP old=(HBITMAP)SelectObject(mem,hb); BITMAP bm; GetObjectW(hb,sizeof(bm),&bm); StretchBlt(hdc,0,0,rc.right,rc.bottom,mem,0,0,bm.bmWidth,bm.bmHeight,SRCCOPY); SelectObject(mem,old); DeleteDC(mem); DeleteObject(hb); drew=TRUE; } } }
            if (!drew) { HBRUSH br = CreateSolidBrush(RGB(0, 90, 140)); FillRect(hdc, &rc, br); DeleteObject(br); }
            // Ikon desktop
            for (int i = 0; i < g_iconCount; i++) {
                DIcon* d = &g_icons[i];
                int ix = 12 + d->gx * ICON_CELL_W; int iy = 12 + d->gy * ICON_CELL_H;
                RECT cell = { ix, iy, ix + ICON_CELL_W, iy + ICON_CELL_H };
                if (i == g_selIcon || i == g_hoverIcon) {
                    HBRUSH hb2 = CreateSolidBrush(RGB(120, 170, 220)); HPEN pen = CreatePen(PS_SOLID, 1, RGB(180, 220, 250));
                    HBRUSH ob = (HBRUSH)SelectObject(hdc, hb2); HPEN op = (HPEN)SelectObject(hdc, pen);
                    RoundRect(hdc, cell.left, cell.top, cell.right, cell.bottom, 8, 8);
                    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(hb2); DeleteObject(pen);
                }
                if (d->hIcon) DrawIconEx(hdc, ix + (ICON_CELL_W - ICON_SZ) / 2, iy + 4, d->hIcon, ICON_SZ, ICON_SZ, 0, NULL, DI_NORMAL);
                RECT tr = { ix, iy + 56, ix + ICON_CELL_W, iy + 88 };
                DrawTextShadow(hdc, d->name, tr, RGB(255, 255, 255), DT_CENTER | DT_WORDBREAK | DT_TOP, g_fNormal);
            }
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_DESKTOP_CHANGED: { FillDesktopIcons(); InvalidateRect(hwnd, NULL, TRUE); return 0; }
        case WM_TIMER: { if (wParam==3) { wchar_t old[4096]; DesktopSig(old,4096); FillDesktopIcons(); wchar_t nw[4096]; DesktopSig(nw,4096); if (wcscmp(old,nw)!=0) InvalidateRect(hwnd, NULL, TRUE); return 0; } break; }
        case WM_MOUSEMOVE: { int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam); int h = IconAt(x, y); if (h != g_hoverIcon) { g_hoverIcon = h; InvalidateRect(hwnd, NULL, FALSE); } return 0; }
        case WM_LBUTTONDOWN: { if (g_startOpen) { CloseStartMenu(); return 0; } int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam); g_selIcon = IconAt(x, y); InvalidateRect(hwnd, NULL, FALSE); return 0; }
        case WM_LBUTTONDBLCLK: { int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam); int idx = IconAt(x, y); if (idx >= 0) OpenIcon(idx); return 0; }
        case WM_RBUTTONDOWN: {
            if (g_startOpen) { CloseStartMenu(); return 0; }
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            int idx = IconAt(x, y);
            POINT pt; GetCursorPos(&pt);
            if (idx >= 0) {
                g_selIcon = idx; InvalidateRect(hwnd, NULL, FALSE);
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, IDM_OPEN, L"Open");
                AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(menu, MF_STRING, 3001, L"Cut");
                AppendMenuW(menu, MF_STRING, 3002, L"Copy");
                AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(menu, MF_STRING, 3003, L"Delete");
                AppendMenuW(menu, MF_STRING, 3004, L"Rename");
                AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
                AppendMenuW(menu, MF_STRING, 3005, L"Properties");
                int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(menu);
                if (cmd == IDM_OPEN) OpenIcon(idx);
                else if (cmd == 3003) {
                    if (MessageBoxW(hwnd, L"Hapus item ini?", L"Delete", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        if (!g_icons[idx].isSpecial) { DeleteFileW(g_icons[idx].path); RemoveDirectoryW(g_icons[idx].path); }
                        FillDesktopIcons(); WineShellFillDefView(); InvalidateRect(hwnd, NULL, TRUE);
                    }
                }
                else if (cmd == 3005) {
                    if (g_icons[idx].isSpecial) RunCmd(g_icons[idx].specialId);
                    else ShellExecuteW(NULL, L"properties", g_icons[idx].path, NULL, NULL, SW_SHOWNORMAL);
                }
                return 0;
            }
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 3101, L"View");
            AppendMenuW(menu, MF_STRING, 3102, L"Sort By");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, IDM_REFRESH, L"Refresh");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            HMENU sub = CreatePopupMenu();
            AppendMenuW(sub, MF_STRING, 3105, L"Folder");
            AppendMenuW(sub, MF_STRING, 3106, L"Shortcut");
            AppendMenuW(sub, MF_STRING, 3107, L"Text Document");
            AppendMenuW(menu, MF_POPUP, (UINT_PTR)sub, L"New");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, 3103, L"Personalize");
            AppendMenuW(menu, MF_STRING, IDM_COMPUTER, L"Computer");
            AppendMenuW(menu, MF_STRING, IDM_NOTEPAD, L"Notepad");
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(menu);
            if (cmd == IDM_REFRESH) { FillDesktopIcons(); InvalidateRect(hwnd, NULL, TRUE); }
            else if (cmd == 3103) ShellExecuteW(NULL, L"open", L"control.exe", L"/name Microsoft.Personalization", NULL, SW_SHOWNORMAL);
            else if (cmd == 3105 || cmd == 3106 || cmd == 3107) {
                wchar_t p[MAX_PATH];
                if (cmd==3105) { UniqueName(g_desktopPath, L"New folder", L"", p, MAX_PATH); CreateDirectoryW(p,NULL); }
                else if (cmd==3107) { UniqueName(g_desktopPath, L"New Text Document", L".txt", p, MAX_PATH); HANDLE hf=CreateFileW(p,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL); if(hf!=INVALID_HANDLE_VALUE) CloseHandle(hf); }
                else if (cmd==3106) { UniqueName(g_desktopPath, L"New shortcut", L".lnk", p, MAX_PATH); IShellLinkW* sl=NULL; if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))){ sl->SetPath(L"C:\\Windows\\notepad.exe"); IPersistFile* pf=NULL; if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ pf->Save(p,TRUE); pf->Release(); } sl->Release(); } }
                FillDesktopIcons(); WineShellFillDefView(); InvalidateRect(hwnd, NULL, TRUE);
            }
            else if (cmd == IDM_COMPUTER || cmd == IDM_NOTEPAD) RunCmd(cmd);
            return 0;
        }
        case WM_KEYDOWN: if (wParam == VK_LWIN || wParam == VK_RWIN) { ToggleStartMenu(); return 0; } break;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}


static void ApplyTaskbarEdge(void) {
    if (!g_hTaskbar || !g_hDesktop) return;
    int sw = ScreenW(); int sh = ScreenH();
    RECT wa = {0,0,sw,sh};
    if (g_taskbarEdge == 0) {
        SetWindowPos(g_hTaskbar, HWND_TOPMOST, 0, sh - TASKBAR_H, sw, TASKBAR_H, SWP_SHOWWINDOW);
        SetWindowPos(g_hDesktop, NULL, 0, 0, sw, sh - TASKBAR_H, SWP_NOZORDER);
        wa.bottom = sh - TASKBAR_H;
    } else if (g_taskbarEdge == 1) {
        SetWindowPos(g_hTaskbar, HWND_TOPMOST, 0, 0, sw, TASKBAR_H, SWP_SHOWWINDOW);
        SetWindowPos(g_hDesktop, NULL, 0, TASKBAR_H, sw, sh - TASKBAR_H, SWP_NOZORDER);
        wa.top = TASKBAR_H;
    } else if (g_taskbarEdge == 2) {
        SetWindowPos(g_hTaskbar, HWND_TOPMOST, 0, 0, TASKBAR_H, sh, SWP_SHOWWINDOW);
        SetWindowPos(g_hDesktop, NULL, TASKBAR_H, 0, sw - TASKBAR_H, sh, SWP_NOZORDER);
        wa.left = TASKBAR_H;
    } else {
        SetWindowPos(g_hTaskbar, HWND_TOPMOST, sw - TASKBAR_H, 0, TASKBAR_H, sh, SWP_SHOWWINDOW);
        SetWindowPos(g_hDesktop, NULL, 0, 0, sw - TASKBAR_H, sh, SWP_NOZORDER);
        wa.right = sw - TASKBAR_H;
    }
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);
    if (g_hStartMenu && g_startOpen) CloseStartMenu();
    InvalidateRect(g_hTaskbar, NULL, TRUE); InvalidateRect(g_hDesktop, NULL, TRUE);
}

// ---------- Grup taskbar + preview (v3_22) ----------
// Preview: thumbnail PrintWindow per jendela dalam grup, tampil saat hover 400ms.
// Bitmap preview dibebaskan di HidePreview (jangan dibiarkan menumpuk).
static HBITMAP CaptureWindowThumb(HWND hw, int w, int h){
    // Tangkap isi jendela lalu SKALAKAN agar PAS (autofit) di kotak w x h,
    // rasio dipertahankan, sisanya letterbox. PrintWindow lama menggambar
    // jendela apa adanya, jadi jendela besar hanya kelihatan pojoknya.
    RECT cr; GetClientRect(hw, &cr); int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
    if (cw <= 0 || ch <= 0) { cw = 200; ch = 120; }
    HDC sc = GetDC(NULL); if(!sc) return NULL;
    HDC mem = CreateCompatibleDC(sc); HBITMAP bmp = CreateCompatibleBitmap(sc, w, h);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
    RECT rc = {0,0,w,h}; HBRUSH br = CreateSolidBrush(RGB(40,40,40)); FillRect(mem, &rc, br); DeleteObject(br);
    HDC cap = CreateCompatibleDC(sc); HBITMAP capBmp = CreateCompatibleBitmap(sc, cw, ch);
    HBITMAP capOld = (HBITMAP)SelectObject(cap, capBmp);
    BOOL ok = PrintWindow(hw, cap, PW_CLIENTONLY);
    if (ok) {
        double sx = (double)w / cw, sy = (double)h / ch; double s = sx < sy ? sx : sy;
        int dw = (int)(cw * s), dh = (int)(ch * s); if (dw < 1) dw = 1; if (dh < 1) dh = 1;
        int dx = (w - dw) / 2, dy = (h - dh) / 2;
        SetStretchBltMode(mem, HALFTONE);
        StretchBlt(mem, dx, dy, dw, dh, cap, 0, 0, cw, ch, SRCCOPY);
    }
    SelectObject(cap, capOld); DeleteDC(cap); DeleteObject(capBmp);
    SelectObject(mem, old); DeleteDC(mem); ReleaseDC(NULL, sc);
    return bmp;
}
static void HidePreview(void){
    for(int i=0;i<g_prevCount;i++){ if(g_prevBmp[i]){ DeleteObject(g_prevBmp[i]); g_prevBmp[i]=NULL; } g_prevHwnd[i]=NULL; }
    g_prevCount = 0; g_prevGroup = -1; g_prevExe[0] = L'\0'; g_prevHover = -1;
    if(g_hPreview){ DestroyWindow(g_hPreview); g_hPreview = NULL; }
}
static LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam){
    switch(msg){
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(240,245,250)); FillRect(hdc, &rc, bg); DeleteObject(bg);
            for(int i=0;i<g_prevCount;i++){
                int tx = g_prevVertical ? 5 : 5 + i*210, ty = g_prevVertical ? 30 + i*150 : 30;
                if(g_prevBmp[i]){ HDC mem = CreateCompatibleDC(hdc); HBITMAP old=(HBITMAP)SelectObject(mem, g_prevBmp[i]); BitBlt(hdc, tx, ty, 200, 120, mem, 0, 0, SRCCOPY); SelectObject(mem, old); DeleteDC(mem); } if(i==g_prevHover){ HPEN hp=CreatePen(PS_SOLID,2,RGB(60,140,220)); HPEN ohp=(HPEN)SelectObject(hdc,hp); HBRUSH ob2=(HBRUSH)SelectObject(hdc,GetStockObject(NULL_BRUSH)); Rectangle(hdc,tx-1,ty-1,tx+201,ty+121); SelectObject(hdc,ohp); SelectObject(hdc,ob2); DeleteObject(hp); }
                RECT tr = {tx, ty-25, tx+200, ty-5}; /* judul tepat di atas thumbnail-nya */ SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(20,20,20));
                wchar_t t[128]=L""; GetWindowTextW(g_prevHwnd[i], t, 128);
                HFONT of=(HFONT)SelectObject(hdc, g_fNormal); DrawTextW(hdc, t, -1, &tr, DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS); SelectObject(hdc, of);
                RECT cb = {tx+180, ty, tx+200, ty+20}; SetTextColor(hdc, RGB(160,60,60)); DrawTextW(hdc, L"X", -1, &cb, DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            }
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme; tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd; tme.dwHoverTime = 0; TrackMouseEvent(&tme);
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            int idx = -1;
            if (g_prevVertical) { int t = (y - 5) / 150; if (t >= 0 && t < g_prevCount) { int ty = 30 + t*150; if (x >= 5 && x <= 205 && y >= ty && y <= ty+120) idx = t; } }
            else { int t = (x - 5) / 210; if (t >= 0 && t < g_prevCount) { int tx = 5 + t*210; if (x >= tx && x <= tx+200 && y >= 30 && y <= 150) idx = t; } }
            if (idx != g_prevHover) {
                g_prevHover = idx;
                // Sorot thumbnail = jendelanya MAJU KE DEPAN (tanpa merebut fokus),
                // supaya bisa dipilih jendela mana yang mau dipakai. Preview tetap di atas.
                if (idx >= 0) { HWND hw = g_prevHwnd[idx]; if (hw) { if (IsIconic(hw)) ShowWindow(hw, SW_SHOWNOACTIVATE); SetWindowPos(hw, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); } }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE: { if (g_prevHover != -1) { g_prevHover = -1; InvalidateRect(hwnd, NULL, FALSE); } return 0; }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            int idx = g_prevVertical ? (y - 5) / 150 : (x - 5) / 210;
            if(idx >= 0 && idx < g_prevCount){
                int tx = g_prevVertical ? 5 : 5 + idx*210;
                int ty = g_prevVertical ? 30 + idx*150 : 30;
                if(x >= tx+180 && x <= tx+200 && y >= ty && y <= ty+20){ HWND cw = g_prevHwnd[idx]; HidePreview(); if(cw) PostMessageW(cw, WM_CLOSE, 0, 0); RefreshTasks(); return 0; }
                HWND hw = g_prevHwnd[idx];
                HidePreview();
                if(hw){ ShowWindow(hw, SW_RESTORE); SetForegroundWindow(hw); }
                RefreshTasks();
            }
            return 0;
        }
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
static void ShowPreviewForExe(const wchar_t* exe, POINT anchor){
    if(!exe || !exe[0]) return;
    wcsncpy_s(g_prevExe, MAX_PATH, exe, _TRUNCATE);
    int c = 0;
    for(int i=0;i<g_taskCount && c<16;i++){
        wchar_t e[MAX_PATH]; ExeOfWindow(g_tasks[i].hwnd, e, MAX_PATH);
        if(_wcsicmp(e, exe)==0){ g_prevHwnd[c]=g_tasks[i].hwnd; g_prevBmp[c]=CaptureWindowThumb(g_tasks[i].hwnd, 200, 120); c++; }
    }
    g_prevCount = c;
    if(c == 0){ g_prevGroup = -1; g_prevExe[0] = L'\0'; return; }
    /* Layout ikut orientasi taskbar, seperti Win7:
       taskbar bawah/atas -> thumbnail berjajar horizontal;
       taskbar kiri/kanan -> thumbnail tersusun vertikal (satu kolom). */
    g_prevVertical = (g_taskbarEdge >= 2);
    int pw = g_prevVertical ? 220 : c*210 + 10, ph = g_prevVertical ? c*150 + 10 : 170;
    /* Posisi preview dipatok ke tepi WORK AREA (tepi dalam taskbar),
       seperti preview Win7 asli: bawah preview menempel di tepi atas
       taskbar, tidak pernah menindih taskbar / menutup ikon.
       Dulu y dihitung dari posisi kursor (anchor) yang berada DI DALAM
       taskbar, jadi bawah preview masuk ke area taskbar. */
    RECT rcWork; SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);
    int x = anchor.x - pw/2, y = rcWork.bottom - ph - 6; /* taskbar bawah (edge 0) */
    if(g_taskbarEdge == 1){ y = rcWork.top + 6; }
    else if(g_taskbarEdge == 2){ x = rcWork.left + 6; y = anchor.y - ph/2; }
    else if(g_taskbarEdge == 3){ x = rcWork.right - pw - 6; y = anchor.y - ph/2; }
    if(x < 0) x = 0; if(x + pw > ScreenW()) x = ScreenW() - pw; if(x < 0) x = 0;
    if(y < 0) y = 0; if(y + ph > ScreenH()) y = ScreenH() - ph; if(y < 0) y = 0;
    /* Kunci terakhir: clamp di atas jangan sampai mendorong preview
       kembali menindih taskbar. */
    if(g_taskbarEdge == 0){ if(y + ph > rcWork.bottom) y = rcWork.bottom - ph; if(y < 0) y = 0; }
    else if(g_taskbarEdge == 1){ if(y < rcWork.top) y = rcWork.top; }
    else if(g_taskbarEdge == 2){ if(x < rcWork.left) x = rcWork.left; }
    else if(g_taskbarEdge == 3){ if(x + pw > rcWork.right) x = rcWork.right - pw; }
    g_hPreview = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Win7ShellPreview", L"", WS_POPUP, x, y, pw, ph, NULL, NULL, g_hInst, NULL);
    if(g_hPreview) ShowWindow(g_hPreview, SW_SHOWNOACTIVATE);
}
static void ShowPreviewForGroup(int g, POINT anchor){
    if(g < 0 || g >= g_groupCount) return;
    if(g_prevGroup == g && g_hPreview) return;
    HidePreview();
    g_prevGroup = g;
    ShowPreviewForExe(g_groups[g].exe, anchor);
}
// Klik tombol PIN: 0 jendela -> buka baru; 1 jendela -> minimize/restore;
// >1 jendela -> preview untuk memilih (dulu hanya toggle jendela pertama).
static void PinClick(int pin){
    if(pin < 0 || pin >= g_pinCount) return;
    if(g_hPreview && _wcsicmp(g_prevExe, g_pinned[pin].exe)==0){ HidePreview(); return; }
    HidePreview();
    HWND first = NULL; int n = 0;
    for(int k=0;k<g_taskCount;k++){ wchar_t e[MAX_PATH]; ExeOfWindow(g_tasks[k].hwnd,e,MAX_PATH); if(_wcsicmp(e,g_pinned[pin].exe)==0){ if(!first) first=g_tasks[k].hwnd; n++; } }
    if(n == 0){ OpenNewWindow(g_pinned[pin].exe); return; }
    if(n == 1){ if(GetForegroundWindow()==first) ShowWindow(first,SW_MINIMIZE); else { ShowWindow(first,SW_RESTORE); SetForegroundWindow(first); } return; }
    POINT pt; GetCursorPos(&pt); g_prevGroup = -1; ShowPreviewForExe(g_pinned[pin].exe, pt);
}
static BOOL TaskbarButtonAt(int btn, int* pPin, int* pGroup){
    if(btn < 0) return FALSE;
    if(btn < g_pinCount){ *pPin = btn; *pGroup = -1; return TRUE; }
    int gi = btn - g_pinCount;
    int vis = -1;
    for(int g=0;g<g_groupCount;g++){
        if(g_groups[g].pinIndex >= 0) continue;
        vis++;
        if(vis == gi){ *pPin = -1; *pGroup = g; return TRUE; }
    }
    return FALSE;
}
static int TaskbarButtonCount(void){
    int n = g_pinCount;
    for(int g=0;g<g_groupCount;g++) if(g_groups[g].pinIndex < 0) n++;
    return n;
}
static void ActivateGroupWindow(HWND hw){
    if(!hw) return;
    if(GetForegroundWindow() == hw) ShowWindow(hw, SW_MINIMIZE);
    else { ShowWindow(hw, SW_RESTORE); SetForegroundWindow(hw); }
}
static void GroupClick(int g, POINT anchor){
    if(g < 0 || g >= g_groupCount) return;
    if(g_groups[g].count <= 1){ ActivateGroupWindow(g_groups[g].hwnd); return; }
    if(g_prevGroup == g && g_hPreview){ HidePreview(); return; }
    ShowPreviewForGroup(g, anchor);
}

// ---------- Taskbar WndProc ----------
static void DrawOrb(HDC hdc, RECT rc, BOOL hover, BOOL open) {
    int cx = rc.left + (rc.right - rc.left) / 2; int cy = rc.top + (rc.bottom - rc.top) / 2; int r = 19;
    // lingkaran orb: gradasi biru -> lebih terang saat hover / terbuka
    COLORREF c1 = open ? RGB(140, 200, 255) : (hover ? RGB(90, 160, 230) : RGB(40, 110, 190));
    COLORREF c2 = RGB(10, 50, 110);
    HBRUSH br = CreateSolidBrush(c1); HPEN pen = CreatePen(PS_SOLID, 2, RGB(200, 230, 255));
    HBRUSH ob = (HBRUSH)SelectObject(hdc, br); HPEN op = (HPEN)SelectObject(hdc, pen);
    Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(br); DeleteObject(pen);
    // logo Windows: 4 kotak (merah hijau biru kuning) di dalam orb
    int s = 7; int ox = cx - s - 1, oy = cy - s - 1;
    HBRUSH b1 = CreateSolidBrush(RGB(240, 80, 60)); HBRUSH b2 = CreateSolidBrush(RGB(120, 200, 80));
    HBRUSH b3 = CreateSolidBrush(RGB(60, 140, 240)); HBRUSH b4 = CreateSolidBrush(RGB(250, 200, 40));
    RECT q1 = { ox, oy, ox + s, oy + s }; FillRect(hdc, &q1, b1);
    RECT q2 = { ox + s + 2, oy, ox + s + 2 + s, oy + s }; FillRect(hdc, &q2, b2);
    RECT q3 = { ox, oy + s + 2, ox + s, oy + s + 2 + s }; FillRect(hdc, &q3, b3);
    RECT q4 = { ox + s + 2, oy + s + 2, ox + s + 2 + s, oy + s + 2 + s }; FillRect(hdc, &q4, b4);
    DeleteObject(b1); DeleteObject(b2); DeleteObject(b3); DeleteObject(b4);
    // Orb saja, tanpa tulisan Start menempel (sesuai Win7)
}
static void DrawEdgeGlow(HDC hdc, RECT rc){ HBRUSH gb=CreateSolidBrush(RGB(180,230,255)); RECT g={0,0,0,0}; if(g_taskbarEdge==0){ g.left=0; g.top=0; g.right=rc.right; g.bottom=3; } else if(g_taskbarEdge==1){ g.left=0; g.top=rc.bottom-3; g.right=rc.right; g.bottom=rc.bottom; } else if(g_taskbarEdge==2){ g.left=rc.right-3; g.top=0; g.right=rc.right; g.bottom=rc.bottom; } else { g.left=0; g.top=0; g.right=3; g.bottom=rc.bottom; } FillRect(hdc,&g,gb); DeleteObject(gb); }
static LRESULT CALLBACK TaskbarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            FillGrad(hdc, rc, RGB(60, 100, 150), RGB(30, 60, 100), RGB(10, 25, 50));
            DrawEdgeGlow(hdc, rc);
            if (g_taskbarEdge >= 2) {
                POINT pt2; GetCursorPos(&pt2); ScreenToClient(hwnd, &pt2);
                BOOL hovOrb2 = (pt2.y>=0 && pt2.y<48);
                RECT orbRc2 = { 0, 0, rc.right, 48 }; DrawOrb(hdc, orbRc2, hovOrb2, g_startOpen);
                int by = 54;
                for (int b = 0; b < TaskbarButtonCount(); b++) { int pin=-1, grp=-1; if(!TaskbarButtonAt(b,&pin,&grp)) break; RECT brc={5,by,rc.right-5,by+42}; BOOL hov=(b==g_hoverTask);
                    if(pin>=0){ BOOL run=IsExeRunning(g_pinned[pin].exe); DrawRoundRect(hdc,brc,6,run?RGB(100,150,210):(hov?RGB(80,120,170):RGB(45,75,115)),run?RGB(200,230,255):RGB(140,180,220)); if(g_pinned[pin].hIcon) DrawIconEx(hdc,brc.left+3,brc.top+5,g_pinned[pin].hIcon,32,32,0,NULL,DI_NORMAL); if(run){ RECT glow={brc.left+6,brc.bottom-5,brc.right-6,brc.bottom-2}; HBRUSH gb=CreateSolidBrush(RGB(180,230,255)); FillRect(hdc,&glow,gb); DeleteObject(gb); } }
                    else { BOOL act=(g_groups[grp].hwnd==GetForegroundWindow()); DrawRoundRect(hdc,brc,6,act?RGB(100,150,210):(hov?RGB(80,120,170):RGB(45,75,115)),act?RGB(200,230,255):RGB(140,180,220)); if(g_groups[grp].hIcon) DrawIconEx(hdc,brc.left+3,brc.top+5,g_groups[grp].hIcon,32,32,0,NULL,DI_NORMAL); if(g_groups[grp].count>1){ RECT badge={brc.right-24,brc.bottom-20,brc.right-6,brc.bottom-4}; HBRUSH bb=CreateSolidBrush(RGB(30,60,100)); FillRect(hdc,&badge,bb); DeleteObject(bb); wchar_t nb[8]; swprintf_s(nb,8,L"%d",g_groups[grp].count); SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); HFONT ofb=(HFONT)SelectObject(hdc,g_fSmall); DrawTextW(hdc,nb,-1,&badge,DT_CENTER|DT_VCENTER|DT_SINGLELINE); SelectObject(hdc,ofb); } if(act){ RECT glow={brc.left+6,brc.bottom-5,brc.right-6,brc.bottom-2}; HBRUSH gb=CreateSolidBrush(RGB(180,230,255)); FillRect(hdc,&glow,gb); DeleteObject(gb); } }
                    by+=48; if(by>rc.bottom-70) break; }
                SYSTEMTIME st; GetLocalTime(&st); wchar_t tm[32]; swprintf_s(tm,32,L"%02d:%02d",st.wHour,st.wMinute); RECT trc={0,rc.bottom-64,rc.right,rc.bottom-42}; SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); HFONT ofc=(HFONT)SelectObject(hdc,g_fNormal); DrawTextW(hdc,tm,-1,&trc,DT_CENTER|DT_VCENTER|DT_SINGLELINE); wchar_t dt2[32]; swprintf_s(dt2,32,L"%02d/%02d",st.wDay,st.wMonth); RECT trd={0,rc.bottom-42,rc.right,rc.bottom-22}; DrawTextW(hdc,dt2,-1,&trd,DT_CENTER|DT_VCENTER|DT_SINGLELINE); SelectObject(hdc,ofc);
                RECT sd2={0,rc.bottom-18,rc.right,rc.bottom}; HBRUSH sbr2=CreateSolidBrush(RGB(150,200,240)); FillRect(hdc,&sd2,sbr2); DeleteObject(sbr2);
                HPEN wp=CreatePen(PS_SOLID,1,RGB(255,255,255)); HPEN wop=(HPEN)SelectObject(hdc,wp); MoveToEx(hdc,0,rc.bottom-18,NULL); LineTo(hdc,rc.right,rc.bottom-18); int gx=(rc.right-20)/2; MoveToEx(hdc,gx,rc.bottom-14,NULL); LineTo(hdc,gx+20,rc.bottom-14); LineTo(hdc,gx+20,rc.bottom-4); LineTo(hdc,gx,rc.bottom-4); LineTo(hdc,gx,rc.bottom-14); SelectObject(hdc,wop); DeleteObject(wp);
                DrawEdgeGlow(hdc, rc);
                EndPaint(hwnd,&ps); return 0;
            }
            POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
            BOOL hoverOrb = (pt.x >= 0 && pt.x < 110 && pt.y >= 0 && pt.y < rc.bottom);
            RECT orbRc = { 0, 0, 110, rc.bottom };
            DrawOrb(hdc, orbRc, hoverOrb, g_startOpen);
            int bx = 118;
            for (int b = 0; b < TaskbarButtonCount(); b++) { int pin=-1, grp=-1; if(!TaskbarButtonAt(b,&pin,&grp)) break; RECT brc={bx,5,bx+48,rc.bottom-5}; BOOL hov=(b==g_hoverTask);
                if(pin>=0){ BOOL run=IsExeRunning(g_pinned[pin].exe); DrawRoundRect(hdc,brc,6,run?RGB(100,150,210):(hov?RGB(80,120,170):RGB(45,75,115)),run?RGB(200,230,255):RGB(140,180,220)); if(g_pinned[pin].hIcon) DrawIconEx(hdc,brc.left+8,brc.top+3,g_pinned[pin].hIcon,32,32,0,NULL,DI_NORMAL); if(run){ RECT glow={brc.left+6,brc.bottom-5,brc.right-6,brc.bottom-2}; HBRUSH gb=CreateSolidBrush(RGB(180,230,255)); FillRect(hdc,&glow,gb); DeleteObject(gb); } }
                else { BOOL act=(g_groups[grp].hwnd==GetForegroundWindow()); DrawRoundRect(hdc,brc,6,act?RGB(100,150,210):(hov?RGB(80,120,170):RGB(45,75,115)),act?RGB(200,230,255):RGB(140,180,220)); if(g_groups[grp].hIcon) DrawIconEx(hdc,brc.left+8,brc.top+3,g_groups[grp].hIcon,32,32,0,NULL,DI_NORMAL); if(g_groups[grp].count>1){ RECT badge={brc.right-24,brc.bottom-20,brc.right-6,brc.bottom-4}; HBRUSH bb=CreateSolidBrush(RGB(30,60,100)); FillRect(hdc,&badge,bb); DeleteObject(bb); wchar_t nb[8]; swprintf_s(nb,8,L"%d",g_groups[grp].count); SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); HFONT ofb=(HFONT)SelectObject(hdc,g_fSmall); DrawTextW(hdc,nb,-1,&badge,DT_CENTER|DT_VCENTER|DT_SINGLELINE); SelectObject(hdc,ofb); } if(act){ RECT glow={brc.left+6,brc.bottom-5,brc.right-6,brc.bottom-2}; HBRUSH gb=CreateSolidBrush(RGB(180,230,255)); FillRect(hdc,&glow,gb); DeleteObject(gb); } }
                bx+=54; if(bx>rc.right-240) break; }
            // Jam 2 baris + tanggal
            SYSTEMTIME st; GetLocalTime(&st);
            wchar_t tm[32], dt[32]; swprintf_s(tm, 32, L"%02d:%02d", st.wHour, st.wMinute); swprintf_s(dt, 32, L"%02d/%02d/%d", st.wDay, st.wMonth, st.wYear);
            RECT tr1 = { rc.right - 150, 4, rc.right - 22, 24 }; RECT tr2 = { rc.right - 150, 24, rc.right - 22, 44 };
            SetBkMode(hdc, TRANSPARENT);
            HFONT of2 = (HFONT)SelectObject(hdc, g_fNormal); SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, tm, -1, &tr1, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, g_fSmall); DrawTextW(hdc, dt, -1, &tr2, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, of2);
            // Show Desktop (ujung kanan, kaca)
            RECT sd = { rc.right - 16, 0, rc.right, rc.bottom };
            HBRUSH sbr = CreateSolidBrush(RGB(120, 180, 230)); FillRect(hdc, &sd, sbr); DeleteObject(sbr);
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam); int y = GET_Y_LPARAM(lParam); (void)y;
            int hov = -1;
            if (g_taskbarEdge <= 1) { if (x >= 118) { hov = (x - 118) / 54; if (hov >= TaskbarButtonCount()) hov = -1; } }
            else { if (y >= 54) { hov = (y - 54) / 48; if (hov >= TaskbarButtonCount()) hov = -1; } }
            if (hov != g_hoverTask) {
                g_hoverTask = hov;
                KillTimer(hwnd, IDT_PREVSHOW); g_previewTimerBtn = -1;
                HidePreview();
                if (hov >= 0) { g_previewTimerBtn = hov; SetTimer(hwnd, IDT_PREVSHOW, 400, NULL); }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            { TRACKMOUSEEVENT tme; tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd; tme.dwHoverTime = 0; TrackMouseEvent(&tme); }
            if (g_dragTaskbar) {
                POINT pt; GetCursorPos(&pt);
                int sw = ScreenW(); int sh = ScreenH();
                int ne = g_taskbarEdge;
                if (pt.y <= 30) ne = 1; else if (pt.y >= sh - 30) ne = 0;
                else if (pt.x <= 30) ne = 2; else if (pt.x >= sw - 30) ne = 3;
                if (ne != g_taskbarEdge) { g_taskbarEdge = ne; ApplyTaskbarEdge(); }
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            if (g_hoverTask != -1) { g_hoverTask = -1; InvalidateRect(hwnd, NULL, FALSE); }
            KillTimer(hwnd, IDT_PREVSHOW); g_previewTimerBtn = -1;
            if (g_hPreview) SetTimer(hwnd, IDT_PREVCHECK, 200, NULL);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam); int y = GET_Y_LPARAM(lParam);
            RECT rc; GetClientRect(hwnd, &rc);
            if (g_startOpen) { BOOL onOrbT = (g_taskbarEdge<=1) ? (x>=0&&x<110) : (y>=0&&y<48); if (!onOrbT) { HidePreview(); CloseStartMenu(); return 0; } }
            if (g_taskbarEdge >= 2) {
                if (y>=0 && y<48) { HidePreview(); ToggleStartMenu(); return 0; }
                if (y>=rc.bottom-18) { HidePreview(); DoShowDesktop(); return 0; }
                if (y>=54 && y<54+TaskbarButtonCount()*48) { int btn=(y-54)/48; int pin=-1, grp=-1; if(TaskbarButtonAt(btn,&pin,&grp)){
                    if(pin>=0){ PinClick(pin); RefreshTasks(); return 0; }
                    POINT pt; GetCursorPos(&pt); GroupClick(grp, pt); RefreshTasks(); return 0; } }
                if (!g_taskbarLocked) { HidePreview(); g_dragTaskbar=TRUE; SetCapture(hwnd); }
                return 0;
            }
            if (x >= 0 && x < 110) { HidePreview(); ToggleStartMenu(); return 0; }
            if (x >= rc.right - 16) { HidePreview(); DoShowDesktop(); return 0; }
            if (x >= 118) {
                if (x < 118 + TaskbarButtonCount()*54) { int btn=(x-118)/54; int pin=-1, grp=-1; if(TaskbarButtonAt(btn,&pin,&grp)){
                    if(pin>=0){ PinClick(pin); RefreshTasks(); return 0; }
                    POINT pt; GetCursorPos(&pt); GroupClick(grp, pt); RefreshTasks(); return 0; } }
                if (!g_taskbarLocked && x < rc.right-150) { HidePreview(); g_dragTaskbar=TRUE; SetCapture(hwnd); }
            }
            return 0;
        }
        case WM_LBUTTONUP: { if (g_dragTaskbar) { g_dragTaskbar = FALSE; ReleaseCapture(); } return 0; }
        case WM_RBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam); int y = GET_Y_LPARAM(lParam);
            RECT rc; GetClientRect(hwnd, &rc);
            POINT pt; GetCursorPos(&pt);
            HMENU m = CreatePopupMenu();
            BOOL onOrb = (g_taskbarEdge<=1) ? (x>=0&&x<110) : (y>=0&&y<48);
            if (onOrb) {
                if (g_startOpen) CloseStartMenu();
                AppendMenuW(m, MF_STRING, 3202, L"Properties");
                AppendMenuW(m, MF_STRING, 3201, L"Open Explorer");
                int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(m);
                if (cmd == 3201) ShellExecuteW(NULL, L"open", L"explorer.exe", NULL, NULL, SW_SHOWNORMAL);
                else if (cmd == 3202) ShellExecuteW(NULL, L"open", L"rundll32.exe", L"shell32.dll,Options_RunDLL 3", NULL, SW_SHOWNORMAL);
                return 0;
            }
            if ((g_taskbarEdge <= 1 && x >= rc.right - 150) || (g_taskbarEdge >= 2 && y >= rc.bottom - 48 && y < rc.bottom - 18)) {
                AppendMenuW(m, MF_STRING, 3301, L"Adjust date/time");
                AppendMenuW(m, MF_SEPARATOR, 0, NULL);
                AppendMenuW(m, MF_STRING, 3303, L"Show desktop");
                int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(m);
                if (cmd == 3301) ShellExecuteW(NULL, L"open", L"control.exe", L"timedate.cpl", NULL, SW_SHOWNORMAL);
                else if (cmd == 3303) DoShowDesktop();
                return 0;
            }
            {
                BOOL inTaskArea = (g_taskbarEdge<=1) ? (x>=118 && x<rc.right-150) : (y>=54 && y<rc.bottom-48);
                if (inTaskArea) {
                    int btn = (g_taskbarEdge<=1) ? (x-118)/54 : (y-54)/48;
                    int pin=-1, grp=-1;
                    if (btn>=0 && btn<TaskbarButtonCount() && TaskbarButtonAt(btn,&pin,&grp)) {
                        if (pin>=0) {
                            HMENU pm=CreatePopupMenu(); AppendMenuW(pm,MF_STRING,3451,L"Open new window"); AppendMenuW(pm,MF_STRING,3452,L"Unpin this program from taskbar"); HWND run=NULL; for(int k=0;k<g_taskCount;k++){ wchar_t e[MAX_PATH]; ExeOfWindow(g_tasks[k].hwnd,e,MAX_PATH); if(_wcsicmp(e,g_pinned[pin].exe)==0){ run=g_tasks[k].hwnd; break; } } if(run){ AppendMenuW(pm,MF_SEPARATOR,0,NULL); AppendMenuW(pm,MF_STRING,3453,L"Close window"); } int pc=TrackPopupMenu(pm,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,NULL); DestroyMenu(pm); if(pc==3451) OpenNewWindow(g_pinned[pin].exe); else if(pc==3452){ DeletePinnedLink(g_pinned[pin].exe); UnpinExe(g_pinned[pin].exe); SavePins(); InvalidateRect(hwnd,NULL,TRUE); } else if(pc==3453&&run) PostMessageW(run,WM_CLOSE,0,0); RefreshTasks(); return 0;
                        }
                        wchar_t exT[MAX_PATH]; wcsncpy_s(exT,MAX_PATH,g_groups[grp].exe,_TRUNCATE);
                        HWND rep = g_groups[grp].hwnd;
                        AppendMenuW(m, MF_STRING, 3405, L"Open new window");
                        AppendMenuW(m, MF_STRING, 3406, L"Pin this program to taskbar");
                        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
                        AppendMenuW(m, MF_STRING, 3401, L"Restore");
                        AppendMenuW(m, MF_STRING, 3402, L"Minimize");
                        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
                        AppendMenuW(m, MF_STRING, 3403, L"Close window");
                        if (g_groups[grp].count > 1) AppendMenuW(m, MF_STRING, 3404, L"Close all windows");
                        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                        DestroyMenu(m);
                        if (cmd == 3405) { OpenNewWindow(exT); }
                        else if (cmd == 3406) { if(exT[0] && g_pinCount<32){ wcsncpy_s(g_pinned[g_pinCount].exe,MAX_PATH,exT,_TRUNCATE); wcsncpy_s(g_pinned[g_pinCount].name,128,g_groups[grp].title,_TRUNCATE); g_pinned[g_pinCount].hIcon = IconForPath(exT, FALSE); g_pinCount++; SavePins(); } }
                        else if (cmd == 3401) { ShowWindow(rep, SW_RESTORE); SetForegroundWindow(rep); }
                        else if (cmd == 3402) ShowWindow(rep, SW_MINIMIZE);
                        else if (cmd == 3403) PostMessageW(rep, WM_CLOSE, 0, 0);
                        else if (cmd == 3404) { for(int k=0;k<g_taskCount;k++){ wchar_t e2[MAX_PATH]; ExeOfWindow(g_tasks[k].hwnd,e2,MAX_PATH); if(_wcsicmp(e2,exT)==0) PostMessageW(g_tasks[k].hwnd, WM_CLOSE, 0, 0); } }
                        RefreshTasks();
                        return 0;
                    }
                }
            }
            AppendMenuW(m, MF_STRING, 3501, L"Task Manager");
            AppendMenuW(m, MF_STRING | (g_taskbarLocked ? MF_CHECKED : MF_UNCHECKED), 3502, L"Lock the taskbar");
            AppendMenuW(m, MF_STRING, 3503, L"Properties");
            AppendMenuW(m, MF_SEPARATOR, 0, NULL);
            AppendMenuW(m, MF_STRING, 3504, L"Show the desktop");
            int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(m);
            if (cmd == 3501) RunCmd(IDM_TASKMGR);
            else if (cmd == 3502) { g_taskbarLocked = !g_taskbarLocked; InvalidateRect(hwnd, NULL, TRUE); }
            else if (cmd == 3503) ShellExecuteW(NULL, L"open", L"rundll32.exe", L"shell32.dll,Options_RunDLL 1", NULL, SW_SHOWNORMAL);
            else if (cmd == 3504) DoShowDesktop();
            return 0;
        }
        case WM_TIMER:
            if (wParam == IDT_PREVSHOW) {
                KillTimer(hwnd, IDT_PREVSHOW);
                int btn = g_previewTimerBtn; g_previewTimerBtn = -1;
                if (btn >= 0) {
                    int pin=-1, grp=-1;
                    if (TaskbarButtonAt(btn, &pin, &grp)) {
                        POINT pt; GetCursorPos(&pt);
                        if (pin >= 0) {
                            int gg = -1; for(int k=0;k<g_groupCount;k++) if(g_groups[k].pinIndex==pin){ gg=k; break; }
                            if (gg >= 0) ShowPreviewForGroup(gg, pt);
                        } else if (grp >= 0) {
                            ShowPreviewForGroup(grp, pt);
                        }
                    }
                }
                return 0;
            }
            if (wParam == IDT_PREVCHECK) {
                KillTimer(hwnd, IDT_PREVCHECK);
                POINT pt; GetCursorPos(&pt);
                HWND hov = WindowFromPoint(pt);
                if (hov == hwnd || hov == g_hPreview) { SetTimer(hwnd, IDT_PREVCHECK, 200, NULL); }
                else HidePreview();
                return 0;
            }
            if (wParam == IDT_CLOCK) { InvalidateRect(hwnd, NULL, FALSE); return 0; }
            if (wParam == IDT_REFRESH) { RefreshTasks(); return 0; }
            break;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------- StartMenu WndProc ----------
static LRESULT CALLBACK StartMenuWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            // Panel kanan biru muda (Win7), panel kiri putih
            RECT left = { 0, 0, 250, rc.bottom }; RECT right = { 250, 0, rc.right, rc.bottom };
            HBRUSH bl = CreateSolidBrush(RGB(255, 255, 255)); FillRect(hdc, &left, bl); DeleteObject(bl);
            FillGrad(hdc, right, RGB(200, 225, 250), RGB(170, 205, 240), RGB(140, 185, 225));
            // Header: lingkaran user + nama
            HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255)); HBRUSH ub = CreateSolidBrush(RGB(80, 140, 200));
            HBRUSH ob = (HBRUSH)SelectObject(hdc, ub); HPEN op = (HPEN)SelectObject(hdc, pen);
            Ellipse(hdc, 262, 10, 300, 48); SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(ub); DeleteObject(pen);
            RECT ur = { 308, 10, rc.right - 8, 48 };
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(30, 60, 100));
            HFONT of = (HFONT)SelectObject(hdc, g_fBold); DrawTextW(hdc, L"User", -1, &ur, DT_LEFT | DT_VCENTER | DT_SINGLELINE); SelectObject(hdc, of);
            // Garis pemisah
            HPEN lp = CreatePen(PS_SOLID, 1, RGB(180, 200, 220)); HPEN op2 = (HPEN)SelectObject(hdc, lp);
            MoveToEx(hdc, 250, 0, NULL); LineTo(hdc, 250, rc.bottom); SelectObject(hdc, op2); DeleteObject(lp);
            // Item kiri (program)
            const wchar_t* items[] = { L"Computer", L"Recycle Bin", L"Notepad", L"Task Manager", L"Explorer" };
            const int ids[] = { IDM_COMPUTER, IDM_RECYCLE, IDM_NOTEPAD, IDM_TASKMGR, IDM_EXPLORER };
            if (g_showAll) {
                int vis = 10;
                for (int k=0;k<vis;k++) { int idx=g_allScroll+k; if(idx>=g_progCount) break; RECT ir={8,10+k*36,242,10+k*36+32}; if(k==g_hoverStartItem) DrawRoundRect(hdc,ir,6,RGB(210,230,250),RGB(150,190,230)); HICON ic=IconForPath(g_progs[idx].lnk,g_progs[idx].isFolder); if(ic){ DrawIconEx(hdc,ir.left+4,ir.top+4,ic,24,24,0,NULL,DI_NORMAL); DestroyIcon(ic); } RECT tr=ir; tr.left+=36; SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(20,20,20)); HFONT of3=(HFONT)SelectObject(hdc,g_fNormal); wchar_t lbl[160]; wcsncpy_s(lbl,160,g_progs[idx].name,_TRUNCATE); if(g_progs[idx].isFolder) wcsncat_s(lbl,160,L"  >",_TRUNCATE); DrawTextW(hdc,lbl,-1,&tr,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS); SelectObject(hdc,of3); }
            } else if (g_search[0] != L'\0') {
                for (int i=0;i<g_searchCount;i++) { RECT ir={8,10+i*36,242,10+i*36+32}; if(i==g_hoverStartItem) DrawRoundRect(hdc,ir,6,RGB(210,230,250),RGB(150,190,230)); HICON ic=NULL; if(g_searchKind[i]==1) ic=Shell32Icon(4); else if(g_searchSysId[i]==IDM_COMPUTER) ic=Shell32Icon(15); else if(g_searchSysId[i]==IDM_RECYCLE) ic=Shell32Icon(31); else if(g_searchSysId[i]==IDM_NOTEPAD) ic=IconForPath(L"C:\\Windows\\notepad.exe",FALSE); else if(g_searchSysId[i]==IDM_TASKMGR) ic=IconForPath(L"C:\\Windows\\System32\\taskmgr.exe",FALSE); else if(g_searchSysId[i]==IDM_EXPLORER) ic=IconForPath(L"C:\\Windows\\explorer.exe",FALSE); else if(g_searchPaths[i][0]) ic=IconForPath(g_searchPaths[i],FALSE); if(ic){ DrawIconEx(hdc,ir.left+4,ir.top+4,ic,24,24,0,NULL,DI_NORMAL); DestroyIcon(ic); } RECT tr=ir; tr.left+=36; SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(20,20,20)); HFONT of3=(HFONT)SelectObject(hdc,g_fNormal); wchar_t lbl[160]; wcsncpy_s(lbl,160,g_searchFiltered[i],_TRUNCATE); if(g_searchKind[i]==1) wcsncat_s(lbl,160,L"  >",_TRUNCATE); DrawTextW(hdc,lbl,-1,&tr,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS); SelectObject(hdc,of3); const wchar_t* kindTxt = (g_searchKind[i]==1) ? L"Folder" : (g_searchKind[i]==3) ? L"System" : (g_searchKind[i]==2) ? L"File" : L"Program"; RECT kr=ir; kr.left=150; SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(100,130,160)); HFONT ofk=(HFONT)SelectObject(hdc,g_fSmall); DrawTextW(hdc,kindTxt,-1,&kr,DT_RIGHT|DT_VCENTER|DT_SINGLELINE); SelectObject(hdc,ofk); }
            } else {
                for (int i = 0; i < 5; i++) { RECT ir = { 8, 10 + i * 36, 242, 10 + i * 36 + 32 }; if (i == g_hoverStartItem) { DrawRoundRect(hdc, ir, 6, RGB(210, 230, 250), RGB(150, 190, 230)); } HICON ic = NULL; if (i == 0) ic = Shell32Icon(15); else if (i == 1) ic = Shell32Icon(31); else if (i == 2) ic = IconForPath(L"C:\\Windows\\notepad.exe", FALSE); else if (i == 3) ic = IconForPath(L"C:\\Windows\\System32\\taskmgr.exe", FALSE); else ic = IconForPath(L"C:\\Windows\\explorer.exe", FALSE); if (ic) { DrawIconEx(hdc, ir.left + 4, ir.top + 4, ic, 24, 24, 0, NULL, DI_NORMAL); DestroyIcon(ic); } RECT tr = ir; tr.left += 36; SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(20, 20, 20)); HFONT of3 = (HFONT)SelectObject(hdc, g_fNormal); DrawTextW(hdc, items[i], -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE); SelectObject(hdc, of3); (void)ids[i]; }
            }
            {
                RECT ap = { 8, STARTMENU_H - 42 - 32, 242, STARTMENU_H - 42 - 2 };
                int apId = g_showAll ? 100 : 5;
                if (g_hoverStartItem == apId) DrawRoundRect(hdc, ap, 6, RGB(210, 230, 250), RGB(150, 190, 230));
                SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(30, 90, 160));
                HFONT of4 = (HFONT)SelectObject(hdc, g_fBold); DrawTextW(hdc, g_showAll ? L"<  Back" : L"All Programs  >", -1, &ap, DT_LEFT | DT_VCENTER | DT_SINGLELINE); SelectObject(hdc, of4);
            }
            // Item kanan
            const wchar_t* sys[] = { L"Documents", L"Pictures", L"Music", L"Control Panel" };
            const int sysIds[] = { IDM_DOCUMENTS, IDM_PICTURES, IDM_MUSIC, IDM_CONTROLPANEL };
            for (int i = 0; i < 4; i++) {
                RECT ir = { 258, 60 + i * 36, rc.right - 8, 60 + i * 36 + 32 };
                if (i == g_hoverSysItem) { DrawRoundRect(hdc, ir, 6, RGB(230, 245, 255), RGB(180, 210, 240)); }
                SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(30, 60, 100));
                HFONT of5 = (HFONT)SelectObject(hdc, g_fNormal); DrawTextW(hdc, sys[i], -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE); SelectObject(hdc, of5);
                (void)sysIds[i];
            }
            // Tombol Shutdown (bawah kanan, Win7 style) + panah
            RECT sh = { rc.right - 140, rc.bottom - 42, rc.right - 28, rc.bottom - 10 };
            DrawRoundRect(hdc, sh, 8, RGB(60, 120, 190), RGB(30, 80, 140));
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255));
            HFONT of6 = (HFONT)SelectObject(hdc, g_fBold); DrawTextW(hdc, L"Shut down", -1, &sh, DT_CENTER | DT_VCENTER | DT_SINGLELINE); SelectObject(hdc, of6);
            RECT ar = { rc.right - 24, rc.bottom - 42, rc.right - 8, rc.bottom - 10 };
            DrawRoundRect(hdc, ar, 6, RGB(60, 120, 190), RGB(30, 80, 140));
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextW(hdc, L">", -1, &ar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            // Search box digambar oleh EDIT control (g_hSearch) di bawah kiri, bukan teks statis
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            int ns = -1, ny = -1;
            if (x >= 8 && x <= 242) { if (y >= STARTMENU_H-42-32 && y < STARTMENU_H-42-2) ns = g_showAll ? 100 : 5; else { int idx = (y - 10) / 36; if (idx >= 0 && idx < 10) ns = idx; } }
            if (x >= 258) { int idx = (y - 60) / 36; if (idx >= 0 && idx < 4) ny = idx; }
            if (ns != g_hoverStartItem || ny != g_hoverSysItem) { g_hoverStartItem = ns; g_hoverSysItem = ny; InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (x >= 8 && x <= 242) {
                if (y >= STARTMENU_H-42 && y < STARTMENU_H-42+26) { if (g_hSearch) SetFocus(g_hSearch); return 0; }
                if (y >= STARTMENU_H-42-32 && y < STARTMENU_H-42-2) { if (g_showAll) { NavBack(); return 0; } ScanPrograms(); g_showAll=TRUE; g_allScroll=0; InvalidateRect(hwnd,NULL,TRUE); return 0; }
                int idx = (y - 10) / 36;
                if (g_showAll) { if (idx>=0 && idx<10) { int pi=g_allScroll+idx; if(pi>=0&&pi<g_progCount){ if(g_progs[pi].isFolder) NavEnterFolder(pi); else RunCmd(9000+pi); return 0; } } return 0; }
                if (g_search[0] != L'\0') { if (idx>=0 && idx<g_searchCount) { RunSearchResult(idx); return 0; } return 0; }
                const int ids[] = { IDM_COMPUTER, IDM_RECYCLE, IDM_NOTEPAD, IDM_TASKMGR, IDM_EXPLORER };
                if (idx >= 0 && idx < 5) { RunCmd(ids[idx]); return 0; }
            }
            if (x >= 258) {
                int idx = (y - 60) / 36;
                const int sysIds[] = { IDM_DOCUMENTS, IDM_PICTURES, IDM_MUSIC, IDM_CONTROLPANEL };
                if (idx >= 0 && idx < 4) { RunCmd(sysIds[idx]); return 0; }
            }
            RECT rc; GetClientRect(hwnd, &rc);
            if (x >= rc.right - 140 && x < rc.right - 28 && y >= rc.bottom - 42) { RunCmd(IDM_SHUTDOWN); return 0; }
            if (x >= rc.right - 24 && y >= rc.bottom - 42) {
                // Panah shutdown -> menu Restart / Log off / Lock / Switch
                HMENU m = CreatePopupMenu();
                AppendMenuW(m, MF_STRING, IDM_RESTART, L"Restart");
                AppendMenuW(m, MF_STRING, IDM_HIBERNATE, L"Hibernate");
                AppendMenuW(m, MF_STRING, IDM_LOGOFF, L"Log off");
                POINT pt; GetCursorPos(&pt);
                int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
                DestroyMenu(m);
                if (cmd) RunCmd(cmd);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: { if (g_showAll) { int d = GET_WHEEL_DELTA_WPARAM(wParam); if (d>0) { if (g_allScroll>0) g_allScroll--; } else { if (g_allScroll+10<g_progCount) g_allScroll++; } InvalidateRect(hwnd,NULL,TRUE); } return 0; }
        case WM_KILLFOCUS: return 0;
        case WM_SETFOCUS: if (g_hSearch) SetFocus(g_hSearch); return 0;
        case WM_MOUSEACTIVATE: return MA_ACTIVATE;
        case WM_CHAR: if (g_hSearch) { SendMessageW(g_hSearch, WM_CHAR, wParam, lParam); return 0; } break;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) { if (g_hSearch) SetWindowTextW(g_hSearch, L""); g_search[0] = L'\0'; CloseStartMenu(); return 0; }
            if (wParam == VK_RETURN) { UpdateSearchFilter(); if (g_searchCount > 0) RunSearchResult(0); return 0; }
            break;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_SEARCH && HIWORD(wParam) == EN_CHANGE) {
                if (g_hSearch) GetWindowTextW(g_hSearch, g_search, 256);
                UpdateSearchFilter(); InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (LOWORD(wParam) == IDC_SEARCH) {
                if (g_hSearch) GetWindowTextW(g_hSearch, g_search, 256);
                // Ketik di search lalu Enter -> buka Notepad / Explorer sesuai kata (sederhana, Win7-like)
                if (HIWORD(wParam) == EN_CHANGE) { /* live, tidak perlu aksi */ }
            }
            break;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}


static DWORD WINAPI WatchDesktopThread(LPVOID p) {
    (void)p;
    if (g_desktopPath[0] == L'\0') return 0;
    HANDLE h = FindFirstChangeNotificationW(g_desktopPath, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (h == INVALID_HANDLE_VALUE) return 0;
    while (1) {
        DWORD w = WaitForSingleObject(h, INFINITE);
        if (w != WAIT_OBJECT_0) break;
        if (g_hDesktop) PostMessageW(g_hDesktop, WM_DESKTOP_CHANGED, 0, 0);
        if (!FindNextChangeNotification(h)) break;
    }
    return 0;
}
static BOOL SearchMatch(const wchar_t* name) {
    if (g_search[0] == L'\0') return TRUE;
    wchar_t low[256]; wcsncpy_s(low, 256, g_search, _TRUNCATE); CharLowerW(low);
    wchar_t tmp[128]; wcsncpy_s(tmp, 128, name, _TRUNCATE); CharLowerW(tmp);
    return wcsstr(tmp, low) != NULL;
}
static void SearchAdd(const wchar_t* name, const wchar_t* path, int kind, int sysId) {
    if (g_searchCount >= 5) return;
    if (path[0]) { for (int i = 0; i < g_searchCount; i++) if (g_searchPaths[i][0] && _wcsicmp(g_searchPaths[i], path) == 0) return; }
    wcsncpy_s(g_searchFiltered[g_searchCount], 64, name, _TRUNCATE);
    wcsncpy_s(g_searchPaths[g_searchCount], MAX_PATH, path, _TRUNCATE);
    g_searchKind[g_searchCount] = kind; g_searchSysId[g_searchCount] = sysId;
    g_searchCount++;
}
// Pindai satu folder secara REKURSIF (depth<=3): folder dulu, lalu .lnk, lalu file lain.
// LoadProgDir lama hanya membaca 1 level, jadi program di dalam subfolder
// Start Menu (mis. Word di dalam Microsoft Office) tidak pernah ketemu search.
static void SearchDir(const wchar_t* dir, int depth) {
    if (g_searchCount >= 5 || depth > 3) return;
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h;
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir); h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
            wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            if (SearchMatch(fd.cFileName)) SearchAdd(fd.cFileName, full, 1, 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir); h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
            wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            SearchDir(full, depth + 1);
            if (g_searchCount >= 5) break;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    swprintf_s(pat, MAX_PATH, L"%s\\*.lnk", dir); h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            wchar_t nm[128]; wcsncpy_s(nm, 128, fd.cFileName, _TRUNCATE);
            wchar_t* dot = wcsrchr(nm, L'.'); if (dot) *dot = L'\0';
            if (!SearchMatch(nm)) continue;
            wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            SearchAdd(nm, full, 0, 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    swprintf_s(pat, MAX_PATH, L"%s\\*", dir); h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
            wchar_t* dot = wcsrchr(fd.cFileName, L'.');
            if (dot && _wcsicmp(dot, L".lnk") == 0) continue; // sudah ditambah di pass .lnk
            if (!SearchMatch(fd.cFileName)) continue;
            wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            SearchAdd(fd.cFileName, full, 2, 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}
// Pindai %SystemRoot%\System32 untuk *.exe: cmd.exe, regedit.exe, calc.exe,
// msconfig.exe, dll tidak ada di Start Menu/Desktop, tapi search Win7
// menemukannya. GetSystemDirectoryW dipakai supaya benar di Win7 maupun Wine.
// notepad/taskmgr/explorer diskip: sudah terwakili builtin kind 3.
static void SearchSystem32(void) {
    if (g_searchCount >= 5) return;
    wchar_t sysdir[MAX_PATH];
    if (GetSystemDirectoryW(sysdir, MAX_PATH) == 0) return;
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW fd; HANDLE h;
    swprintf_s(pat, MAX_PATH, L"%s\\*.exe", sysdir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
        if (_wcsicmp(fd.cFileName, L"notepad.exe") == 0 ||
            _wcsicmp(fd.cFileName, L"taskmgr.exe") == 0 ||
            _wcsicmp(fd.cFileName, L"explorer.exe") == 0) continue;
        if (!SearchMatch(fd.cFileName)) continue;
        wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", sysdir, fd.cFileName);
        SearchAdd(fd.cFileName, full, 2, 0);
        if (g_searchCount >= 5) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void UpdateSearchFilter(void){
    g_searchCount = 0;
    const wchar_t* builtin[] = { L"Computer", L"Recycle Bin", L"Notepad", L"Task Manager", L"Explorer" };
    const int builtinIds[] = { IDM_COMPUTER, IDM_RECYCLE, IDM_NOTEPAD, IDM_TASKMGR, IDM_EXPLORER };
    if (g_search[0] == L'\0') { for (int i = 0; i < 5; i++) SearchAdd(builtin[i], L"", 3, builtinIds[i]); return; }
    for (int i = 0; i < 5 && g_searchCount < 5; i++) if (SearchMatch(builtin[i])) SearchAdd(builtin[i], L"", 3, builtinIds[i]);
    wchar_t dir[MAX_PATH];
    if (SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, 0, dir) == S_OK) SearchDir(dir, 0);
    if (SHGetFolderPathW(NULL, CSIDL_COMMON_PROGRAMS, NULL, 0, dir) == S_OK) SearchDir(dir, 0);
    if (g_desktopPath[0]) SearchDir(g_desktopPath, 0); // file/folder Desktop ikut dicari
    SearchSystem32(); // executable sistem (cmd.exe, regedit.exe, ...) ikut dicari
}
// Navigasi ke folder dari HASIL SEARCH lewat jalur - bukan lewat RunCmd.
// RunCmd selalu CloseStartMenu() dulu, jadi klik folder di hasil search selama
// ini malah menutup Start Menu. Fungsi ini tidak menutup apa pun.
static void NavToFolderPath(const wchar_t* path) {
    if (!path || !path[0]) return;
    if (g_navDepth >= 16) return;
    wcsncpy_s(g_navStack[g_navDepth], MAX_PATH, path, _TRUNCATE); g_navDepth++;
    g_progCount = 0; LoadProgDir(path); SortProgs(); g_allScroll = 0; g_showAll = TRUE;
    if (g_hStartMenu) InvalidateRect(g_hStartMenu, NULL, TRUE);
}
static void RunSearchResult(int idx) {
    if (idx < 0 || idx >= g_searchCount) return;
    if (g_searchKind[idx] == 1) { NavToFolderPath(g_searchPaths[idx]); return; }
    if (g_searchKind[idx] == 3) { RunCmd(g_searchSysId[idx]); return; }
    CloseStartMenu();
    ShellExecuteW(NULL, L"open", g_searchPaths[idx], NULL, NULL, SW_SHOWNORMAL);
}




// ---------- Wine Shell REAL (fix5) ----------
// Perbedaan vs fix4 (yang palsu):
// fix4: CoCreateInstance(CLSID_ShellWindows) = jadi CLIENT, minta server orang lain.
//       DefView 10x10 DefWindowProc kosong. Tray WM_COPYDATA return 1 tanpa parse.
// fix5: CoRegisterClassObject(CLSID_ShellWindows) = jadi SERVER.
//       DefView berisi SysListView32 beneran berisi ikon desktop.
//       ShellDDEInit(TRUE) via ordinal 188. Taskbar daftar AppBar via SHAppBarMessage.
//       TrayNotifyWnd parse NOTIFYICONDATA beneran, class name benar "TrayNotifyWnd".
static IShellWindows* g_pShellWindowsUnused = NULL;
static int g_shellMode = 0;
static HWND g_hProgman = NULL;
static HWND g_hDefView = NULL;
static HWND g_hDefList = NULL;
static HWND g_hTrayNotify = NULL;
static BOOL g_isWineBoot = FALSE;
static DWORD g_dwShellWindowsCookie = 0;
static IClassFactory* g_pShellWindowsFactory = NULL;
static BOOL g_ddeInitDone = FALSE;
static BOOL g_appBarRegistered = FALSE;
#define WM_APPBAR_CALLBACK (WM_USER + 100)
struct TrayIconItem { DWORD dwID; HWND hWnd; UINT uCallback; HICON hIcon; wchar_t szTip[128]; BOOL used; };
static TrayIconItem g_trayIcons[64];
static int g_trayCount = 0;

// --- IShellWindows server (minimal tapi nyata) ---
class CShellWindows : public IShellWindows {
public:
  LONG m_ref;
  struct Reg { LONG cookie; LONG hwnd; IDispatch* pdisp; int swClass; };
  Reg m_regs[64]; int m_nReg; LONG m_nextCookie;
  CShellWindows(): m_ref(1), m_nReg(0), m_nextCookie(1) { memset(m_regs,0,sizeof(m_regs)); }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER; *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, IID_IShellWindows)) { *ppv = (IShellWindows*)this; AddRef(); return S_OK; }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() { return InterlockedIncrement(&m_ref); }
  ULONG STDMETHODCALLTYPE Release() { LONG r = InterlockedDecrement(&m_ref); if (r==0) delete this; return r; }
  HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* p) { if(p) *p=0; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE Item(VARIANT index, IDispatch** ppid) {
    if(!ppid) return E_POINTER; *ppid=NULL;
    LONG i = 0; if (index.vt==VT_I4||index.vt==VT_I2) i=index.lVal; else if(index.vt==VT_UI4) i=(LONG)index.ulVal; else return E_INVALIDARG;
    for(int k=0;k<m_nReg;k++) if(m_regs[k].cookie==i && m_regs[k].pdisp){ m_regs[k].pdisp->AddRef(); *ppid=m_regs[k].pdisp; return S_OK; }
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE _NewEnum(IUnknown** ppunk) { if(ppunk) *ppunk=NULL; return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE get_Count(long* pCount) { if(pCount) *pCount = m_nReg; return S_OK; } // WAJIB di MSVC SDK: IShellWindows::get_Count abstrak, fix5/fix6 lupa -> C2259
  HRESULT STDMETHODCALLTYPE Register(IDispatch* pid, LONG hwnd, int swClass, LONG* plCookie) {
    if(!plCookie) return E_POINTER; if(m_nReg>=64) return E_FAIL;
    LONG c = m_nextCookie++; m_regs[m_nReg].cookie=c; m_regs[m_nReg].hwnd=hwnd; m_regs[m_nReg].pdisp=pid; m_regs[m_nReg].swClass=swClass; if(pid) pid->AddRef(); m_nReg++; *plCookie=c; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE RegisterPending(LONG, VARIANT*, VARIANT*, int, LONG* plCookie) { if(plCookie) *plCookie=0; return S_OK; }
  HRESULT STDMETHODCALLTYPE Revoke(LONG lCookie) {
    for(int k=0;k<m_nReg;k++) if(m_regs[k].cookie==lCookie){ if(m_regs[k].pdisp) m_regs[k].pdisp->Release(); memmove(&m_regs[k],&m_regs[k+1],sizeof(Reg)*(m_nReg-k-1)); m_nReg--; return S_OK; }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnNavigate(LONG, VARIANT*) { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnActivated(LONG, VARIANT_BOOL) { return S_OK; }
  HRESULT STDMETHODCALLTYPE FindWindowSW(VARIANT*, VARIANT*, int, LONG* phwnd, int, IDispatch** ppid) { if(phwnd) *phwnd=0; if(ppid) *ppid=NULL; return S_OK; }
  HRESULT STDMETHODCALLTYPE OnCreated(LONG, IUnknown*) { return S_OK; }
  HRESULT STDMETHODCALLTYPE ProcessAttachDetach(VARIANT_BOOL) { return S_OK; }
};
class CShellWindowsFactory : public IClassFactory {
public:
  LONG m_ref; CShellWindowsFactory(): m_ref(1) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) { if(!ppv) return E_POINTER; *ppv=NULL; if(IsEqualIID(riid,IID_IUnknown)||IsEqualIID(riid,IID_IClassFactory)){ *ppv=(IClassFactory*)this; AddRef(); return S_OK; } return E_NOINTERFACE; }
  ULONG STDMETHODCALLTYPE AddRef() { return InterlockedIncrement(&m_ref); }
  ULONG STDMETHODCALLTYPE Release() { LONG r=InterlockedDecrement(&m_ref); if(r==0) delete this; return r; }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) {
    if(pUnkOuter) return CLASS_E_NOAGGREGATION; CShellWindows* o=new CShellWindows(); if(!o) return E_OUTOFMEMORY; HRESULT hr=o->QueryInterface(riid,ppv); o->Release(); return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) { return S_OK; }
};
static void WineShellParseMode(void) {
    g_shellMode = 0; g_isWineBoot = FALSE; LPWSTR cmd = GetCommandLineW();
    if (cmd) {
        if (wcsstr(cmd, L"/desktop") || wcsstr(cmd, L"/DESKTOP")) g_shellMode = 1;
        else if (wcsstr(cmd, L"wineboot") || wcsstr(cmd, L"WINEBOOT")) { g_shellMode = 1; g_isWineBoot = TRUE; }
        else if (wcsstr(cmd, L"/e,") || wcsstr(cmd, L"/n,") || wcsstr(cmd, L"/root") || wcsstr(cmd, L"/select")) g_shellMode = 2;
        else g_shellMode = 1;
    } else g_shellMode = 1;
    ParseForcedSize();
}
static void WineShellRegisterShellWindows(void) {
    if (g_dwShellWindowsCookie) return;
    HRESULT hr = OleInitialize(NULL); (void)hr;
    CShellWindowsFactory* f = new CShellWindowsFactory(); g_pShellWindowsFactory = f;
    hr = CoRegisterClassObject(CLSID_ShellWindows, (IUnknown*)f, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &g_dwShellWindowsCookie);
    if (FAILED(hr)) { OutputDebugStringW(L"[desktop.dll] CoRegisterClassObject ShellWindows GAGAL\n"); g_dwShellWindowsCookie = 0; }
    else OutputDebugStringW(L"[desktop.dll] CoRegisterClassObject ShellWindows OK (SERVER)\n");
}
static void WineShellUnregisterShellWindows(void) {
    if (g_dwShellWindowsCookie) { CoRevokeClassObject(g_dwShellWindowsCookie); g_dwShellWindowsCookie = 0; }
    if (g_pShellWindowsFactory) { g_pShellWindowsFactory->Release(); g_pShellWindowsFactory = NULL; }
}
static void WineShellDDEInit(void) {
    if (g_ddeInitDone) return; g_ddeInitDone = TRUE;
    HMODULE h = GetModuleHandleW(L"shell32.dll"); if (!h) return;
    typedef void (WINAPI* PFNDDE)(BOOL); PFNDDE fn = (PFNDDE)GetProcAddress(h, MAKEINTRESOURCEA(188));
    if (fn) { fn(TRUE); OutputDebugStringW(L"[desktop.dll] ShellDDEInit(TRUE) OK\n"); }
    else OutputDebugStringW(L"[desktop.dll] ShellDDEInit ordinal 188 tidak ketemu\n");
}
static void WineShellRegisterAppBar(void) {
    if (g_appBarRegistered || !g_hTaskbar) return;
    APPBARDATA abd; memset(&abd,0,sizeof(abd)); abd.cbSize=sizeof(abd); abd.hWnd=g_hTaskbar; abd.uCallbackMessage=WM_APPBAR_CALLBACK;
    abd.uEdge=ABE_BOTTOM; abd.rc.left=0; abd.rc.right=ScreenW(); abd.rc.top=ScreenH()-TASKBAR_H; abd.rc.bottom=ScreenH();
    UINT_PTR r = SHAppBarMessage(ABM_NEW, &abd);
    if (r) { SHAppBarMessage(ABM_SETPOS, &abd); g_appBarRegistered=TRUE; OutputDebugStringW(L"[desktop.dll] SHAppBarMessage ABM_NEW OK\n"); }
    else OutputDebugStringW(L"[desktop.dll] SHAppBarMessage ABM_NEW gagal (shell32 Wine belum layani)\n");
}
static void WineShellUnregisterAppBar(void) {
    if (!g_appBarRegistered || !g_hTaskbar) return; APPBARDATA abd; memset(&abd,0,sizeof(abd)); abd.cbSize=sizeof(abd); abd.hWnd=g_hTaskbar; SHAppBarMessage(ABM_REMOVE,&abd); g_appBarRegistered=FALSE;
}
static LRESULT CALLBACK ProgmanWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (msg == WM_COPYDATA) { return 1; } // AppBar / shell COPYDATA diterima, tidak ditolak
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static LRESULT CALLBACK DefViewWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SIZE && g_hDefList) { RECT rc; GetClientRect(hwnd,&rc); MoveWindow(g_hDefList,0,0,rc.right,rc.bottom,TRUE); }
    if (msg == WM_NOTIFY && g_hDefList) {
        LPNMHDR nm = (LPNMHDR)lp; if (nm && nm->code == NM_DBLCLK) { int idx = ListView_GetNextItem(g_hDefList,-1,LVNI_SELECTED); if (idx>=0 && idx<g_iconCount) OpenIcon(idx); }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static LRESULT CALLBACK TrayNotifyWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COPYDATA) {
        COPYDATASTRUCT* cds = (COPYDATASTRUCT*)lp;
        if (cds && cds->lpData && cds->cbData >= (DWORD)sizeof(NOTIFYICONDATAW)) {
            NOTIFYICONDATAW* nid = (NOTIFYICONDATAW*)cds->lpData;
            DWORD dwMsg = (DWORD)cds->dwData; // 0=ADD 1=MODIFY 2=DELETE (NIM_*)
            if (dwMsg==0) {
                int slot=-1; for(int i=0;i<64;i++) if(!g_trayIcons[i].used){slot=i;break;}
                if(slot>=0){ g_trayIcons[slot].used=TRUE; g_trayIcons[slot].dwID=nid->uID; g_trayIcons[slot].hWnd=nid->hWnd; g_trayIcons[slot].uCallback=nid->uCallbackMessage; g_trayIcons[slot].hIcon=nid->hIcon; wcsncpy(g_trayIcons[slot].szTip,nid->szTip,127); g_trayCount++; if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE); }
            } else if (dwMsg==2) {
                for(int i=0;i<64;i++) if(g_trayIcons[i].used && g_trayIcons[i].hWnd==nid->hWnd && g_trayIcons[i].dwID==nid->uID){ g_trayIcons[i].used=FALSE; g_trayCount--; }
                if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
            } else if (dwMsg==1) {
                for(int i=0;i<64;i++) if(g_trayIcons[i].used && g_trayIcons[i].hWnd==nid->hWnd && g_trayIcons[i].dwID==nid->uID){ g_trayIcons[i].hIcon=nid->hIcon; wcsncpy(g_trayIcons[i].szTip,nid->szTip,127); }
                if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
            }
            return 1;
        }
        return 1;
    }
    if (msg == WM_DESTROY) return 0;
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static BOOL WineShellCreateProgmanAndTray(HINSTANCE hInst) {
    // WINE 8.0 (programs/explorer/desktop.c, manage_desktop):
    //  Desktop window = CreateWindowExW(0, DESKTOP_CLASS_ATOM /* MAKEINTATOMW(32769) */, ...)
    //  lalu: if (hwnd != GetDesktopWindow()) return; // some other process beat us to it
    //  BUKAN Progman. Progman adalah jendela Win7, bukan Wine.
    //  Kesalahan fix1-fix5: kita buat Progman sendiri (10x10 / fullscreen) SEHINGGA
    //  Wine punya 2 desktop: milik Wine (atom 32769) + milik kita (Progman).
    //  Wine menunggu GetDesktopWindow() miliknya, kita gambar di jendela lain ->
    //  Shell No.1 menumpuk, get_desktop_window failed.
    // fix6: JANGAN buat Progman. Ambil GetDesktopWindow() milik Wine.
    //  DefView + SysListView32 + TrayNotify jadi anak / milik jendela itu.
    HWND hDesk = GetDesktopWindow();
    if (!hDesk) { OutputDebugStringW(L"[desktop.dll] GetDesktopWindow() NULL\n"); return FALSE; }
    g_hProgman = hDesk; // nama variabel dipertahankan supaya sisa kode tidak berubah, tapi ini JENDELA WINE, bukan buatan kita
    WNDCLASSEXW wc; memset(&wc,0,sizeof(wc)); wc.cbSize=sizeof(wc);
    wc.lpfnWndProc=DefViewWndProc; wc.hInstance=hInst; wc.lpszClassName=L"SHELLDLL_DefView"; RegisterClassExW(&wc);
    memset(&wc,0,sizeof(wc)); wc.cbSize=sizeof(wc); wc.lpfnWndProc=TrayNotifyWndProc; wc.hInstance=hInst; wc.lpszClassName=L"TrayNotifyWnd"; RegisterClassExW(&wc);
    int sw=ScreenW(), sh=ScreenH();
    // DefView sebagai anak desktop Wine, ukuran layar penuh. SysListView32 di dalamnya.
    g_hDefView = CreateWindowExW(0, L"SHELLDLL_DefView", NULL, WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS, 0, 0, sw, sh-TASKBAR_H, g_hProgman, NULL, hInst, NULL);
    if (g_hDefView) {
        InitCommonControls();
        g_hDefList = CreateWindowExW(0, WC_LISTVIEWW, NULL, WS_CHILD|WS_VISIBLE|LVS_ICON|LVS_AUTOARRANGE|LVS_SINGLESEL, 0, 0, sw, sh-TASKBAR_H, g_hDefView, NULL, hInst, NULL);
        if (g_hDefList) ListView_SetExtendedListViewStyle(g_hDefList, LVS_EX_DOUBLEBUFFER);
    }
    g_hTrayNotify = CreateWindowExW(0, L"TrayNotifyWnd", L"TrayNotify", WS_POPUP, 0, 0, 10, 10, NULL, NULL, hInst, NULL);
    return TRUE;
}
static void WineShellFillDefView(void) {
    if (!g_hDefList) return; ListView_DeleteAllItems(g_hDefList);
    HIMAGELIST himl = ImageList_Create(32,32,ILC_COLOR32|ILC_MASK, g_iconCount+1, 4); if(!himl) return;
    ListView_SetImageList(g_hDefList, himl, LVSIL_NORMAL);
    for(int i=0;i<g_iconCount;i++){ LVITEMW it; memset(&it,0,sizeof(it)); it.mask=LVIF_TEXT|LVIF_IMAGE; it.iItem=i; it.pszText=g_icons[i].name; int img=-1; if(g_icons[i].hIcon) img=ImageList_AddIcon(himl,g_icons[i].hIcon); it.iImage=img; ListView_InsertItem(g_hDefList,&it); }
}
static void WineShellDestroyProgmanAndTray(void) {
    if (g_hDefList) DestroyWindow(g_hDefList); g_hDefList=NULL;
    if (g_hDefView) DestroyWindow(g_hDefView); g_hDefView=NULL;
    if (g_hProgman) DestroyWindow(g_hProgman); g_hProgman=NULL;
    if (g_hTrayNotify) DestroyWindow(g_hTrayNotify); g_hTrayNotify=NULL;
    memset(g_trayIcons,0,sizeof(g_trayIcons)); g_trayCount=0;
}
static void WineShellEnsureFolders(void) {
    static const int ids[] = { CSIDL_DESKTOPDIRECTORY, CSIDL_STARTMENU, CSIDL_PROGRAMS, CSIDL_STARTUP, CSIDL_PERSONAL, CSIDL_APPDATA };
    for (int i=0;i<(int)(sizeof(ids)/sizeof(ids[0]));i++){ wchar_t path[MAX_PATH]; if(SUCCEEDED(SHGetFolderPathW(NULL,ids[i],NULL,SHGFP_TYPE_CURRENT,path))){ if(path[0]) SHCreateDirectoryExW(NULL,path,NULL); } }
}
static void WineShellRegisterShellWindowsPersistent(void) { WineShellRegisterShellWindows(); }
static BOOL WineShellPanelAlreadyOurs(void) { HWND h=FindWindowW(L"Win7TaskbarClass2",L"Taskbar"); return (h!=NULL); }
static BOOL WineShellEnsurePanelOwner(void) { if (WineShellPanelAlreadyOurs()) { OutputDebugStringW(L"[desktop.dll] Panel sendiri sudah ada, jangan buat lagi.\n"); return FALSE; } return TRUE; }


// ---------- Build ----------
static BOOL BuildShell(void) {
    SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, g_desktopPath);
    // --- Wine Shell: tempelan ---
    WineShellParseMode();
    WineShellEnsureFolders();
    WineShellCreateProgmanAndTray(g_hInst);
    WineShellRegisterShellWindows();
    // Kalau panel sendiri sudah ada, jangan buat shell kedua (hindari tumpuk taskbar).
    // Return TRUE tetap agar pemanggil tidak menganggap gagal total; jendela lama tetap dipakai.
    if (!WineShellEnsurePanelOwner()) return TRUE;
    g_fNormal = MakeFont(15, FALSE, L"Segoe UI");
    g_fBold = MakeFont(15, TRUE, L"Segoe UI");
    g_fSmall = MakeFont(12, FALSE, L"Segoe UI");
    g_fStart = MakeFont(16, TRUE, L"Segoe UI");
    WNDCLASSEXW wc; memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS; wc.lpfnWndProc = DesktopWndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"Win7DesktopClass2"; RegisterClassExW(&wc);
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.lpfnWndProc = TaskbarWndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"Win7TaskbarClass2"; RegisterClassExW(&wc);
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.lpfnWndProc = StartMenuWndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"Win7StartMenuClass2"; RegisterClassExW(&wc);
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.lpfnWndProc = PreviewWndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW); wc.lpszClassName = L"Win7ShellPreview"; RegisterClassExW(&wc);
    ParseForcedSize();
    { GdiplusStartupInput si; GdiplusStartup(&g_gdiToken, &si, NULL); }
    int sw = ScreenW(); int sh = ScreenH();
    g_hDesktop = CreateWindowExW(0, L"Win7DesktopClass2", L"Desktop", WS_CHILD | WS_VISIBLE, 0, 0, sw, sh - TASKBAR_H, g_hProgman, NULL, g_hInst, NULL); // anak desktop Wine (fix6), bukan POPUP kedua
    if (!g_hDesktop) return FALSE;
    FillDesktopIcons(); WineShellFillDefView();
    LoadPins();
    ScanPrograms();
    g_hTaskbar = CreateWindowExW(WS_EX_TOPMOST, L"Win7TaskbarClass2", L"Taskbar", WS_POPUP | WS_VISIBLE, 0, sh - TASKBAR_H, sw, TASKBAR_H, NULL, NULL, g_hInst, NULL);
    if (!g_hTaskbar) return FALSE;
    WineShellDDEInit(); WineShellRegisterAppBar();
    g_hStartMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Win7StartMenuClass2", L"Start Menu", WS_POPUP, 0, 0, STARTMENU_W, STARTMENU_H, NULL, NULL, g_hInst, NULL);
    if (!g_hStartMenu) return FALSE;
    // Search EDIT di dalam Start Menu (bisa diketik, bukan teks statis)
    g_hSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 8, STARTMENU_H - 42, 234, 26, g_hStartMenu, (HMENU)(INT_PTR)IDC_SEARCH, g_hInst, NULL);
    if (g_hSearch) { SendMessageW(g_hSearch, WM_SETFONT, (WPARAM)g_fNormal, TRUE); SetWindowTextW(g_hSearch, L""); EnableWindow(g_hSearch, TRUE); g_oldSearchProc = (WNDPROC)SetWindowLongPtrW(g_hSearch, GWLP_WNDPROC, (LONG_PTR)SearchEditProc); }
    RECT wa = { 0, 0, sw, sh - TASKBAR_H };
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);
    g_hWatchThread = CreateThread(NULL, 0, WatchDesktopThread, NULL, 0, NULL);
    SetTimer(g_hTaskbar, IDT_CLOCK, 1000, NULL);
    SetTimer(g_hDesktop, 3, 2000, NULL);
    SetTimer(g_hTaskbar, IDT_REFRESH, 2000, NULL);
    RefreshTasks();
    if (!g_hKbdHook) g_hKbdHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKbdProc, g_hInst, 0);
    return TRUE;
}
extern "C" __declspec(dllexport) int Desktop_RunShell() {
    if (!BuildShell()) return 1;
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    WineShellUnregisterAppBar(); WineShellUnregisterShellWindows(); WineShellDestroyProgmanAndTray(); OleUninitialize(); return 0;
}
// Alias SETELAH definisi - tanpa forward declaration, jadi MSVC tidak bingung linkage.
extern "C" __declspec(dllexport) int Desktop_RunDLL() { return Desktop_RunShell(); }
BOOL APIENTRY DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) { g_hInst = hInst; DisableThreadLibraryCalls(hInst); InitCommonControls(); }
    return TRUE;
}
