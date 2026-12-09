// desktop.cpp v8 - shell Win7 semirip mungkin, untuk Explorer++ pisah
// Target: Win7 32-bit + Wine/Porteus, build /MT, WINVER 0x0601
// explorer.exe hanya load DLL ini dan panggil Desktop_RunShell().
// Perbaikan v8:
//  - Panel (taskbar) TIDAK PERNAH keluar layar: semua posisi dihitung dari Work Area (rcWork)
//    + dikunci (clamp) ke dalam layar. Ada panel Linux (LXQt di atas/bawah) -> desktop mulai di bawah/atas panel.
//    Tidak ada panel Linux -> desktop pakai layar penuh, tetap normal.
//  - Desktop nutupin Work Area penuh, wallpaper Wine tidak ngintip lagi.
//  - WM_DISPLAYCHANGE / WM_SETTINGCHANGE -> posisi ulang otomatis kalau panel/resolusi berubah.
//  - Tampilan Win7: taskbar Aero gradient + transparan tipis, orb Start glow saat hover,
//    Start Menu 2 kolom + search + tombol Shutdown/Restart/Log off, ikon Computer/Recycle Bin.
//  - Fungsi: hover + klik Start Menu, klik kanan orb/taskbar/wallpaper/ikon, dobel klik ikon,
//    klik jam -> kalender mini (MessageBox tanggal), Show Desktop, Task Manager.

#define UNICODE
#define _UNICODE
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#define _WIN32_WINDOWS 0x0601
#define NTDDI_VERSION 0x06010000
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <string.h>
#include <stdio.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
using namespace Gdiplus;

extern "C" __declspec(dllexport) BOOL Desktop_Create();
extern "C" __declspec(dllexport) void Desktop_Destroy();
extern "C" __declspec(dllexport) int Desktop_RunShell();

static HINSTANCE g_hInst = NULL;
static HWND g_hDesktop = NULL, g_hTaskbar = NULL, g_hStartMenu = NULL, g_hSearch = NULL;
static BOOL g_shellRunning = FALSE, g_startOpen = FALSE;
static int g_hoverMenu = -1, g_hoverIcon = -1, g_hoverOrb = 0;
static ULONG_PTR g_gdiplusToken = 0;
static HFONT g_hFont = NULL, g_hFontBold = NULL, g_hFontBig = NULL;
static HBRUSH g_brDesktop = NULL, g_brTaskbar = NULL, g_brHover = NULL, g_brMenu = NULL, g_brWhite = NULL;

#define IDM_TASKMGR 1001
#define IDM_TASKBAR_PROP 1002
#define IDM_LOCK_TASKBAR 1003
#define IDM_SHOW_DESKTOP 1004
#define IDM_ORB_OPEN 1010
#define IDM_ORB_PROP 1011
#define IDM_WALL_REFRESH 1020
#define IDM_WALL_PERSONALIZE 1021
#define IDM_WALL_NEW_FOLDER 1022
#define IDM_ICON_OPEN 1030
#define IDM_ICON_RENAME 1031
#define IDM_POWER_SHUTDOWN 1040
#define IDM_POWER_RESTART 1041
#define IDM_POWER_LOGOFF 1042

// ---------- Work Area: kunci panel tidak keluar layar ----------
static void ClampToScreen(RECT* r) {
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    if (r->left < 0) { int w = r->right - r->left; r->left = 0; r->right = w; }
    if (r->top < 0) { int h = r->bottom - r->top; r->top = 0; r->bottom = h; }
    if (r->right > sw) { int w = r->right - r->left; r->right = sw; r->left = sw - w; if (r->left < 0) r->left = 0; }
    if (r->bottom > sh) { int h = r->bottom - r->top; r->bottom = sh; r->top = sh - h; if (r->top < 0) r->top = 0; }
}
// Work Area = layar dikurangi panel (LXQt di atas/bawah, taskbar Windows/Wine).
// Kalau tidak ada panel, rcWork == layar penuh -> tetap normal.
static void GetWorkAreaRect(RECT* out) {
    RECT wa;
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        // Validasi: kalau wa aneh (0,0,0,0) pakai layar penuh
        if (wa.right > wa.left && wa.bottom > wa.top) { *out = wa; ClampToScreen(out); return; }
    }
    // Fallback: Monitor work area
    HMONITOR hm = MonitorFromWindow(g_hDesktop ? g_hDesktop : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfoW(hm, &mi) && mi.rcWork.right > mi.rcWork.left) { *out = mi.rcWork; ClampToScreen(out); return; }
    out->left = 0; out->top = 0; out->right = GetSystemMetrics(SM_CXSCREEN); out->bottom = GetSystemMetrics(SM_CYSCREEN);
}
static void RepositionAll() {
    RECT wa; GetWorkAreaRect(&wa);
    int wx = wa.left, wy = wa.top, sw = wa.right - wa.left, sh = wa.bottom - wa.top;
    if (g_hDesktop) SetWindowPos(g_hDesktop, HWND_TOP, wx, wy, sw, sh, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (g_hTaskbar) SetWindowPos(g_hTaskbar, HWND_TOPMOST, wx, wy + sh - 40, sw, 40, SWP_SHOWWINDOW);
    if (g_hStartMenu) {
        int mw = 400, mh = 460;
        int mx = wx; if (mx + mw > wx + sw) mx = wx + sw - mw; if (mx < wx) mx = wx;
        int my = wy + sh - 40 - mh; if (my < wy) my = wy;
        SetWindowPos(g_hStartMenu, HWND_TOPMOST, mx, my, mw, mh, g_startOpen ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
    }
}

// ---------- Util ----------
static void HideStartMenu() { if (g_hStartMenu) ShowWindow(g_hStartMenu, SW_HIDE); g_startOpen = FALSE; if (g_hDesktop) InvalidateRect(g_hDesktop, NULL, FALSE); }
static void ToggleStartMenu() {
    if (g_startOpen) { HideStartMenu(); return; }
    if (!g_hStartMenu) return;
    RECT wa; GetWorkAreaRect(&wa);
    int mw = 400, mh = 460;
    int mx = wa.left; if (mx + mw > wa.right) mx = wa.right - mw;
    int my = wa.bottom - 40 - mh; if (my < wa.top) my = wa.top;
    SetWindowPos(g_hStartMenu, HWND_TOPMOST, mx, my, mw, mh, SWP_SHOWWINDOW);
    ShowWindow(g_hStartMenu, SW_SHOW); SetForegroundWindow(g_hStartMenu);
    if (g_hSearch) SetFocus(g_hSearch);
    g_startOpen = TRUE;
}
static void OpenPath(const WCHAR* exe, const WCHAR* param) { ShellExecuteW(NULL, L"open", exe, param, NULL, SW_SHOWNORMAL); }
static void OpenComputer() { OpenPath(L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"); }
static void OpenDocs() { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents", p, MAX_PATH); OpenPath(L"explorer.exe", p); }
static void OpenPics() { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Pictures", p, MAX_PATH); OpenPath(L"explorer.exe", p); }
static void OpenMusic() { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Music", p, MAX_PATH); OpenPath(L"explorer.exe", p); }
static void OpenControl() { OpenPath(L"control.exe", NULL); }
static void OpenRecycle() { OpenPath(L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}"); }
static void OpenTaskMgr() { OpenPath(L"taskmgr.exe", NULL); }
static void ShowAllPrograms() { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Windows\\Start Menu\\Programs", p, MAX_PATH); OpenPath(L"explorer.exe", p); HideStartMenu(); }

// ---------- Menu klik kanan ----------
static void PopupOrbMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_ORB_OPEN, L"Open");
    AppendMenuW(m, MF_STRING, IDM_ORB_PROP, L"Properties");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_TASKMGR, L"Task Manager");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, NULL);
    DestroyMenu(m);
    if (cmd == IDM_ORB_OPEN) ToggleStartMenu();
    else if (cmd == IDM_ORB_PROP) MessageBoxW(g_hDesktop, L"Start Menu Properties belum diimplementasikan di versi ini.", L"Properties", MB_OK | MB_ICONINFORMATION);
    else if (cmd == IDM_TASKMGR) OpenTaskMgr();
}
static void PopupTaskbarMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_TASKMGR, L"Task Manager");
    AppendMenuW(m, MF_STRING, IDM_TASKBAR_PROP, L"Properties");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_LOCK_TASKBAR, L"Lock the taskbar");
    AppendMenuW(m, MF_STRING, IDM_SHOW_DESKTOP, L"Show desktop");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, NULL);
    DestroyMenu(m);
    if (cmd == IDM_TASKMGR) OpenTaskMgr();
    else if (cmd == IDM_TASKBAR_PROP) MessageBoxW(g_hDesktop, L"Taskbar Properties belum diimplementasikan di versi ini.", L"Properties", MB_OK | MB_ICONINFORMATION);
    else if (cmd == IDM_SHOW_DESKTOP) EnumWindows([](HWND h, LPARAM l)->BOOL { if (IsWindowVisible(h) && GetWindow(h, GW_OWNER)==NULL) ShowWindow(h, SW_MINIMIZE); return TRUE; }, 0);
}
static void PopupWallpaperMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_WALL_REFRESH, L"Refresh");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_WALL_NEW_FOLDER, L"New Folder");
    AppendMenuW(m, MF_STRING, IDM_WALL_PERSONALIZE, L"Personalize");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, NULL);
    DestroyMenu(m);
    if (cmd == IDM_WALL_REFRESH) { if (g_hDesktop) InvalidateRect(g_hDesktop, NULL, TRUE); }
    else if (cmd == IDM_WALL_PERSONALIZE) OpenPath(L"control.exe", L"/name Microsoft.Personalization");
    else if (cmd == IDM_WALL_NEW_FOLDER) {
        WCHAR d[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Desktop", d, MAX_PATH);
        WCHAR f[MAX_PATH]; wsprintfW(f, L"%s\\New Folder", d); CreateDirectoryW(f, NULL);
        if (g_hDesktop) InvalidateRect(g_hDesktop, NULL, TRUE);
    }
}
static void PopupIconMenu(int x, int y, int iconId) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_ICON_OPEN, L"Open");
    AppendMenuW(m, MF_STRING, IDM_ICON_RENAME, L"Rename");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hDesktop, NULL);
    DestroyMenu(m);
    if (cmd == IDM_ICON_OPEN) { if (iconId==0) OpenComputer(); else if (iconId==1) OpenRecycle(); }
    else if (cmd == IDM_ICON_RENAME) MessageBoxW(g_hDesktop, L"Rename ikon sistem tidak bisa dari sini di Win7.", L"Rename", MB_OK | MB_ICONINFORMATION);
}
static void PopupPowerMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_POWER_SHUTDOWN, L"Shut down");
    AppendMenuW(m, MF_STRING, IDM_POWER_RESTART, L"Restart");
    AppendMenuW(m, MF_STRING, IDM_POWER_LOGOFF, L"Log off");
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, g_hStartMenu, NULL);
    DestroyMenu(m);
    if (cmd == IDM_POWER_SHUTDOWN) ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCE, 0);
    else if (cmd == IDM_POWER_RESTART) ExitWindowsEx(EWX_REBOOT | EWX_FORCE, 0);
    else if (cmd == IDM_POWER_LOGOFF) ExitWindowsEx(EWX_LOGOFF | EWX_FORCE, 0);
}

// ---------- Start Menu ----------
static BOOL StartMenuHit(POINT pt, int* outId) {
    struct { RECT r; int id; } items[] = {
        {{10, 45, 210, 70}, 0}, {{10, 75, 210, 100}, 1}, {{10, 105, 210, 130}, 2},
        {{10, 135, 210, 160}, 3}, {{10, 165, 210, 190}, 4},
        {{220, 45, 390, 70}, 5}, {{220, 75, 390, 100}, 6}, {{220, 105, 390, 130}, 7},
        {{220, 135, 390, 160}, 8},
    };
    for (int i=0;i<9;i++) if (PtInRect(&items[i].r, pt)) { *outId = items[i].id; return TRUE; }
    return FALSE;
}
static const WCHAR* StartMenuLabel(int id) {
    switch(id){case 0:return L"All Programs";case 1:return L"Computer";case 2:return L"Documents";case 3:return L"Pictures";case 4:return L"Control Panel";case 5:return L"User";case 6:return L"Documents";case 7:return L"Music";case 8:return L"Games";} return L"";
}
static void StartMenuClick(int id) {
    switch(id){
        case 0: ShowAllPrograms(); break;
        case 1: OpenComputer(); HideStartMenu(); break;
        case 2: OpenDocs(); HideStartMenu(); break;
        case 3: OpenPics(); HideStartMenu(); break;
        case 4: OpenControl(); HideStartMenu(); break;
        case 5: case 6: OpenDocs(); HideStartMenu(); break;
        case 7: OpenMusic(); HideStartMenu(); break;
        case 8: { WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Saved Games", p, MAX_PATH); OpenPath(L"explorer.exe", p); HideStartMenu(); break; }
    }
}
static LRESULT CALLBACK StartMenuProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg){
        case WM_CREATE:
            g_hSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL, 10, 410, 280, 24, hWnd, NULL, g_hInst, NULL);
            SendMessageW(g_hSearch, WM_SETFONT, (WPARAM)g_hFont, TRUE);
            break;
        case WM_MOUSEMOVE: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; int id=-1;
            if (StartMenuHit(pt,&id)) { if(id!=g_hoverMenu){g_hoverMenu=id; InvalidateRect(hWnd,NULL,FALSE);} }
            else if (g_hoverMenu!=-1){g_hoverMenu=-1; InvalidateRect(hWnd,NULL,FALSE);}
            TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hWnd,0}; TrackMouseEvent(&tme); break;
        }
        case WM_MOUSELEAVE: if(g_hoverMenu!=-1){g_hoverMenu=-1; InvalidateRect(hWnd,NULL,FALSE);} break;
        case WM_LBUTTONUP: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; int id=-1;
            if (StartMenuHit(pt,&id)) StartMenuClick(id);
            // Tombol power di bawah kanan: area 300,410,390,434
            RECT pr={300,410,390,434}; if (PtInRect(&pr,pt)) { POINT sp=pt; ClientToScreen(hWnd,&sp); PopupPowerMenu(sp.x, sp.y); }
            break;
        }
        case WM_RBUTTONUP: HideStartMenu(); break;
        case WM_KEYDOWN:
            if (wParam==VK_ESCAPE) HideStartMenu();
            if (wParam==VK_RETURN && GetFocus()==g_hSearch) {
                WCHAR q[256]; GetWindowTextW(g_hSearch,q,256);
                if (q[0]) { WCHAR cmd[MAX_PATH+300]; wsprintfW(cmd,L"search-ms:query=%s",q); ShellExecuteW(NULL,L"open",cmd,NULL,NULL,SW_SHOWNORMAL); HideStartMenu(); }
            } break;
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps);
            RECT rc; GetClientRect(hWnd,&rc); FillRect(hdc,&rc,g_brMenu);
            RECT hdr={0,0,rc.right,38}; HBRUSH bh=CreateSolidBrush(RGB(0,90,170)); FillRect(hdc,&hdr,bh); DeleteObject(bh);
            SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold);
            TextOutW(hdc,10,10,L"Start",5);
            // User di kanan header
            WCHAR user[64]; DWORD n=64; GetUserNameW(user,&n); TextOutW(hdc,220,10,user,(int)wcslen(user));
            SelectObject(hdc,g_hFont);
            struct {RECT r;int id;} items[]={{{10,45,210,70},0},{{10,75,210,100},1},{{10,105,210,130},2},{{10,135,210,160},3},{{10,165,210,190},4},{{220,45,390,70},5},{{220,75,390,100},6},{{220,105,390,130},7},{{220,135,390,160},8}};
            for(int i=0;i<9;i++){ RECT r=items[i].r; if(items[i].id==g_hoverMenu) FillRect(hdc,&r,g_brHover); SetTextColor(hdc,RGB(30,30,30)); TextOutW(hdc,r.left+8,r.top+5,StartMenuLabel(items[i].id),(int)wcslen(StartMenuLabel(items[i].id))); }
            HPEN pen=CreatePen(PS_SOLID,1,RGB(200,200,200)); HPEN old=(HPEN)SelectObject(hdc,pen); MoveToEx(hdc,215,40,NULL); LineTo(hdc,215,400); SelectObject(hdc,old); DeleteObject(pen);
            SetTextColor(hdc,RGB(100,100,100)); TextOutW(hdc,10,390,L"Search programs and files",25);
            // Tombol power
            RECT pr={300,410,390,434}; HBRUSH bp=CreateSolidBrush(RGB(0,110,200)); FillRect(hdc,&pr,bp); DeleteObject(bp);
            SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,308,415,L"Power >",7);
            EndPaint(hWnd,&ps); return 0;
        }
        case WM_DESTROY: g_hStartMenu=NULL; break;
    }
    return DefWindowProcW(hWnd,msg,wParam,lParam);
}

// ---------- Taskbar ----------
static LRESULT CALLBACK TaskbarProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg){
        case WM_MOUSEMOVE: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT orb={0,0,56,40};
            int h = PtInRect(&orb,pt)?1:0; if(h!=g_hoverOrb){g_hoverOrb=h; InvalidateRect(hWnd,NULL,FALSE);}
            TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hWnd,0}; TrackMouseEvent(&tme); break;
        }
        case WM_MOUSELEAVE: if(g_hoverOrb){g_hoverOrb=0; InvalidateRect(hWnd,NULL,FALSE);} break;
        case WM_LBUTTONUP: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT orb={0,0,56,40};
            if (PtInRect(&orb,pt)) { ToggleStartMenu(); return 0; }
            // Klik jam -> tanggal
            RECT rc; GetClientRect(hWnd,&rc); RECT clk={rc.right-70,0,rc.right,40};
            if (PtInRect(&clk,pt)) { SYSTEMTIME st; GetLocalTime(&st); WCHAR b[128]; wsprintfW(b,L"%02d/%02d/%04d  %02d:%02d",st.wDay,st.wMonth,st.wYear,st.wHour,st.wMinute); MessageBoxW(hWnd,b,L"Date and Time",MB_OK|MB_ICONINFORMATION); return 0; }
            if (g_startOpen) HideStartMenu(); break;
        }
        case WM_RBUTTONUP: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT orb={0,0,56,40}; POINT sp=pt; ClientToScreen(hWnd,&sp);
            if (PtInRect(&orb,pt)) PopupOrbMenu(sp.x,sp.y); else PopupTaskbarMenu(sp.x,sp.y); return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc);
            // Aero: gradient + transparan tipis
            TRIVERTEX v[2]={}; v[0].x=0;v[0].y=0;v[0].Red=0x3000;v[0].Green=0x5000;v[0].Blue=0x9000;v[0].Alpha=0;
            v[1].x=rc.right;v[1].y=rc.bottom;v[1].Red=0x1000;v[1].Green=0x2500;v[1].Blue=0x5500;v[1].Alpha=0;
            GRADIENT_RECT gr={0,1}; GradientFill(hdc,v,2,&gr,1,GRADIENT_FILL_RECT_V);
            // Garis atas terang (Aero)
            HPEN pen=CreatePen(PS_SOLID,1,RGB(180,220,255)); HPEN old=(HPEN)SelectObject(hdc,pen); MoveToEx(hdc,0,0,NULL); LineTo(hdc,rc.right,0); SelectObject(hdc,old); DeleteObject(pen);
            // Orb
            RECT orb={2,1,56,39};
            HBRUSH brOrb=CreateSolidBrush(g_hoverOrb?RGB(0,150,255):RGB(0,120,200)); FillRect(hdc,&orb,brOrb); DeleteObject(brOrb);
            SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,8,12,L"Start",5);
            // Tombol aplikasi contoh: Explorer++ (aktif)
            RECT app={70,4,220,36}; HBRUSH ba=CreateSolidBrush(RGB(60,110,180)); FillRect(hdc,&app,ba); DeleteObject(ba);
            SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFont); TextOutW(hdc,80,12,L"Explorer++",10);
            // Jam + Show Desktop
            SYSTEMTIME st; GetLocalTime(&st); WCHAR t[32]; wsprintfW(t,L"%02d:%02d",st.wHour,st.wMinute);
            TextOutW(hdc,rc.right-60,12,t,(int)wcslen(t));
            RECT sd={rc.right-12,2,rc.right-2,38}; HBRUSH bs=CreateSolidBrush(RGB(100,160,220)); FillRect(hdc,&sd,bs); DeleteObject(bs);
            EndPaint(hWnd,&ps); return 0;
        }
        case WM_TIMER: if(wParam==1) InvalidateRect(hWnd,NULL,FALSE); break;
    }
    return DefWindowProcW(hWnd,msg,wParam,lParam);
}

// ---------- Desktop ----------
static LRESULT CALLBACK DesktopProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg){
        case WM_MOUSEMOVE: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; int hit=-1;
            RECT ic0={20,20,100,110}; RECT ic1={20,130,100,220};
            if (PtInRect(&ic0,pt)) hit=0; else if (PtInRect(&ic1,pt)) hit=1;
            if (hit!=g_hoverIcon){g_hoverIcon=hit; InvalidateRect(hWnd,NULL,FALSE);} break;
        }
        case WM_LBUTTONDBLCLK: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; RECT ic0={20,20,100,110}; RECT ic1={20,130,100,220};
            if (PtInRect(&ic0,pt)) OpenComputer(); else if (PtInRect(&ic1,pt)) OpenRecycle(); else if (g_startOpen) HideStartMenu(); break;
        }
        case WM_LBUTTONDOWN: if (g_startOpen) HideStartMenu(); break;
        case WM_RBUTTONUP: {
            POINT pt={GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; POINT sp=pt; ClientToScreen(hWnd,&sp);
            RECT ic0={20,20,100,110}; RECT ic1={20,130,100,220};
            if (PtInRect(&ic0,pt)) PopupIconMenu(sp.x,sp.y,0); else if (PtInRect(&ic1,pt)) PopupIconMenu(sp.x,sp.y,1); else PopupWallpaperMenu(sp.x,sp.y); return 0;
        }
        case WM_DISPLAYCHANGE: case WM_SETTINGCHANGE: RepositionAll(); break;
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc);
            // Wallpaper Win7 biru (gradient, tanpa gambar)
            TRIVERTEX v[2]={}; v[0].x=0;v[0].y=0;v[0].Red=0x2000;v[0].Green=0x5000;v[0].Blue=0xA000;v[0].Alpha=0;
            v[1].x=rc.right;v[1].y=rc.bottom;v[1].Red=0x0000;v[1].Green=0x2000;v[1].Blue=0x6000;v[1].Alpha=0;
            GRADIENT_RECT gr={0,1}; GradientFill(hdc,v,2,&gr,1,GRADIENT_FILL_RECT_V);
            SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBig);
            TextOutW(hdc,rc.right-260,rc.bottom/2-60,L"Windows 7",9);
            RECT ic0={20,20,100,110}; if(g_hoverIcon==0) FillRect(hdc,&ic0,g_brHover);
            SelectObject(hdc,g_hFont); SetTextColor(hdc,RGB(255,255,255)); TextOutW(hdc,30,30,L"[PC]",4); TextOutW(hdc,22,80,L"Computer",8);
            RECT ic1={20,130,100,220}; if(g_hoverIcon==1) FillRect(hdc,&ic1,g_brHover);
            TextOutW(hdc,30,140,L"[BIN]",5); TextOutW(hdc,22,190,L"Recycle Bin",11);
            EndPaint(hWnd,&ps); return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); break;
    }
    return DefWindowProcW(hWnd,msg,wParam,lParam);
}

// ---------- Panel logic + Run ----------
static BOOL IsOtherShellRunning() {
    HWND hProgman=FindWindowW(L"Progman",NULL); if (hProgman && hProgman!=g_hDesktop) return TRUE;
    HWND hWine=FindWindowW(L"Wine Desktop",NULL); if (hWine) return TRUE;
    return FALSE;
}
static BOOL IsOurShellRunning() {
    HANDLE h=CreateMutexW(NULL,FALSE,L"ExplorerPlusPlus_Shell_Mutex");
    if (GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(h); return TRUE;}
    return FALSE;
}
extern "C" __declspec(dllexport) BOOL Desktop_Create() {
    if (g_shellRunning) return TRUE;
    g_hInst=GetModuleHandleW(L"desktop.dll"); if(!g_hInst) g_hInst=GetModuleHandleW(NULL);
    GdiplusStartupInput si; GdiplusStartup(&g_gdiplusToken,&si,NULL); InitCommonControls();
    g_hFont=CreateFontW(16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Tahoma");
    g_hFontBold=CreateFontW(16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Tahoma");
    g_hFontBig=CreateFontW(36,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    g_brDesktop=CreateSolidBrush(RGB(0,80,160)); g_brTaskbar=CreateSolidBrush(RGB(20,40,80));
    g_brHover=CreateSolidBrush(RGB(140,190,240)); g_brMenu=CreateSolidBrush(RGB(245,245,245)); g_brWhite=CreateSolidBrush(RGB(255,255,255));
    g_shellRunning=TRUE; return TRUE;
}
extern "C" __declspec(dllexport) void Desktop_Destroy() {
    HideStartMenu();
    if (g_hStartMenu) DestroyWindow(g_hStartMenu);
    if (g_hTaskbar) DestroyWindow(g_hTaskbar);
    if (g_hDesktop) DestroyWindow(g_hDesktop);
    if (g_hFont) DeleteObject(g_hFont); if (g_hFontBold) DeleteObject(g_hFontBold); if (g_hFontBig) DeleteObject(g_hFontBig);
    if (g_brDesktop) DeleteObject(g_brDesktop); if (g_brTaskbar) DeleteObject(g_brTaskbar);
    if (g_brHover) DeleteObject(g_brHover); if (g_brMenu) DeleteObject(g_brMenu); if (g_brWhite) DeleteObject(g_brWhite);
    if (g_gdiplusToken) GdiplusShutdown(g_gdiplusToken); g_shellRunning=FALSE;
}
extern "C" __declspec(dllexport) int Desktop_RunShell() {
    if (IsOurShellRunning()) return 2;
    if (IsOtherShellRunning()) {
        int r=MessageBoxW(NULL,L"Sudah ada Shell yang berjalan (Wine / Windows / shell lain).\nMau GANTI dengan shell kita, atau TETAP pakai shell yang ada?\n\nYes = Ganti dengan shell kita\nNo = Tetap pakai shell yang ada, hanya buka file manager",L"Explorer++ Shell",MB_YESNO|MB_ICONQUESTION);
        if (r!=IDYES) return 1;
    }
    Desktop_Create();
    RECT wa; GetWorkAreaRect(&wa);
    int wx=wa.left, wy=wa.top, sw=wa.right-wa.left, sh=wa.bottom-wa.top;
    WNDCLASSW wc={}; wc.lpfnWndProc=DesktopProc; wc.hInstance=g_hInst; wc.lpszClassName=L"ExplorerPlusDesktop"; wc.hbrBackground=g_brDesktop; wc.hCursor=LoadCursorW(NULL,IDC_ARROW); wc.style=CS_DBLCLKS; RegisterClassW(&wc);
    g_hDesktop=CreateWindowExW(WS_EX_TOOLWINDOW,L"ExplorerPlusDesktop",L"Desktop",WS_POPUP|WS_VISIBLE,wx,wy,sw,sh,NULL,NULL,g_hInst,NULL);
    if (!g_hDesktop) return 1;
    WNDCLASSW wct={}; wct.lpfnWndProc=TaskbarProc; wct.hInstance=g_hInst; wct.lpszClassName=L"ExplorerPlusTaskbar"; wct.hbrBackground=g_brTaskbar; wct.hCursor=LoadCursorW(NULL,IDC_ARROW); RegisterClassW(&wct);
    g_hTaskbar=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"ExplorerPlusTaskbar",L"Taskbar",WS_POPUP|WS_VISIBLE,wx,wy+sh-40,sw,40,NULL,NULL,g_hInst,NULL);
    SetWindowPos(g_hTaskbar,HWND_TOPMOST,wx,wy+sh-40,sw,40,SWP_SHOWWINDOW); SetTimer(g_hTaskbar,1,30000,NULL);
    WNDCLASSW wcs={}; wcs.lpfnWndProc=StartMenuProc; wcs.hInstance=g_hInst; wcs.lpszClassName=L"ExplorerPlusStartMenu"; wcs.hbrBackground=g_brMenu; wcs.hCursor=LoadCursorW(NULL,IDC_ARROW); RegisterClassW(&wcs);
    g_hStartMenu=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"ExplorerPlusStartMenu",L"Start Menu",WS_POPUP,wx,wy+sh-40-460,400,460,NULL,NULL,g_hInst,NULL);
    MSG msg; while(GetMessageW(&msg,NULL,0,0)){TranslateMessage(&msg); DispatchMessageW(&msg);}
    return 0;
}
