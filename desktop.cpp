// ============================================================
// desktop.cpp - Desktop Windows 7 dari nol, KOMPREHENSIF, 1 FILE
// Kontrak: explorer.exe (FINAL) memanggil Desktop_RunShell()
// Target: Windows 7, 32-bit (x86), /MT, UNICODE
// Build: cl /LD /EHsc /MT ... desktop.cpp
//        /link ... user32.lib gdi32.lib shell32.lib ole32.lib
//        shlwapi.lib psapi.lib comctl32.lib gdiplus.lib msimg32.lib advapi32.lib
//
// ATURAN FILE INI (agar tidak gagal build lagi):
//  1. windows.h PALING ATAS, sebelum apa pun -> LPARAM/HWND/WPARAM dikenal.
//  2. Hanya API yang header + lib-nya sudah jelas.
//     TIDAK ADA: API sesi / API daya,
//     lambda penangkap untuk EnumWindows.
//  3. AppendMenu selalu 4 argumen.
//  4. EnumWindows pakai fungsi static, data lewat LPARAM.
// ============================================================
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <psapi.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// ------------------------------------------------------------
// Konstanta
// ------------------------------------------------------------
#define IDT_CLOCK        1
#define IDT_REFRESH      2
#define IDC_START        1001
#define IDC_SHOWDESKTOP  1002
#define IDC_DESKTOPLIST  1003
#define IDM_OPEN         2001
#define IDM_REFRESH      2002
#define IDM_SHUTDOWN     2003
#define IDM_RESTART      2004
#define IDM_LOGOFF       2005
#define IDM_LOCK         2006
#define IDM_COMPUTER     2010
#define IDM_RECYCLE       2011
#define IDM_NOTEPAD      2020
#define IDM_TASKMGR      2021
#define IDM_EXPLORER     2022
#define IDM_ALLPROGRAMS  2030
#define WM_TASKBTN_BASE  (WM_USER + 100)
#define TASKBAR_H        40
#define STARTMENU_W      380
#define STARTMENU_H      440

// ------------------------------------------------------------
// Global
// ------------------------------------------------------------
static HINSTANCE g_hInst = NULL;
static HWND g_hDesktop = NULL;
static HWND g_hTaskbar = NULL;
static HWND g_hStartBtn = NULL;
static HWND g_hClock = NULL;
static HWND g_hStartMenu = NULL;
static HWND g_hDesktopList = NULL;
static HBRUSH g_brTaskbar = NULL;
static HBRUSH g_brDesktop = NULL;
static HBRUSH g_brStartMenu = NULL;
static HFONT g_hFont = NULL;
static HFONT g_hFontBold = NULL;
static COLORREF g_colTaskbar = RGB(28, 52, 84);
static COLORREF g_colStartMenu = RGB(240, 244, 248);
static BOOL g_startOpen = FALSE;
static BOOL g_showDesktopState = FALSE;
static wchar_t g_desktopPath[MAX_PATH] = L"";
static wchar_t g_startSearch[256] = L"";

// Daftar window untuk task button (maks 64, cukup untuk Win7 32-bit)
struct TaskItem { HWND hwnd; wchar_t title[128]; HICON hIcon; };
static TaskItem g_tasks[64];
static int g_taskCount = 0;

// ------------------------------------------------------------
// Forward
// ------------------------------------------------------------
static LRESULT CALLBACK DesktopWndProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK TaskbarWndProc(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK StartMenuWndProc(HWND, UINT, WPARAM, LPARAM);
static BOOL CALLBACK EnumTaskWindowsProc(HWND hwnd, LPARAM lParam);
static void RefreshTaskButtons(void);
static void ToggleStartMenu(void);
static void CloseStartMenu(void);
static void ShowStartMenu(void);
static void DoShowDesktop(void);
static void FillDesktopIcons(void);
static void OpenDesktopItem(int index);
static void BuildStartMenuContent(void);

// ------------------------------------------------------------
// Util kecil
// ------------------------------------------------------------
static HFONT MakeFont(int h, BOOL bold) {
    return CreateFontW(h, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

static void GetClockText(wchar_t* out, int cch) {
    SYSTEMTIME st; GetLocalTime(&st);
    swprintf_s(out, cch, L"%02d:%02d", st.wHour, st.wMinute);
}

static void GetDateText(wchar_t* out, int cch) {
    SYSTEMTIME st; GetLocalTime(&st);
    swprintf_s(out, cch, L"%02d/%02d/%d", st.wDay, st.wMonth, st.wYear);
}

// ------------------------------------------------------------
// EnumWindows: WAJIB fungsi static, bukan lambda [&]
// Data dikirim lewat LPARAM (pointer ke int count).
// ------------------------------------------------------------
static BOOL CALLBACK EnumTaskWindowsProc(HWND hwnd, LPARAM lParam) {
    int* pCount = (int*)lParam;
    if (hwnd == NULL) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != NULL) return TRUE;
    LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    if (hwnd == g_hDesktop || hwnd == g_hTaskbar || hwnd == g_hStartMenu) return TRUE;
    wchar_t title[128] = L"";
    GetWindowTextW(hwnd, title, 128);
    if (title[0] == L'\0') return TRUE;
    if (*pCount >= 64) return FALSE;
    TaskItem* it = &g_tasks[*pCount];
    it->hwnd = hwnd;
    wcsncpy_s(it->title, 128, title, _TRUNCATE);
    HICON hIcon = (HICON)SendMessageW(hwnd, WM_GETICON, (WPARAM)ICON_SMALL, 0);
    if (hIcon == NULL) hIcon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (hIcon == NULL) hIcon = LoadIconW(NULL, IDI_APPLICATION);
    it->hIcon = hIcon;
    (*pCount)++;
    return TRUE;
}

static void CollectTasks(void) {
    g_taskCount = 0;
    memset(g_tasks, 0, sizeof(g_tasks));
    int count = 0;
    EnumWindows(EnumTaskWindowsProc, (LPARAM)&count);
    g_taskCount = count;
}

// ------------------------------------------------------------
// Taskbar: gambar task button
// ------------------------------------------------------------
static void RefreshTaskButtons(void) {
    if (g_hTaskbar == NULL) return;
    CollectTasks();
    InvalidateRect(g_hTaskbar, NULL, TRUE);
}

static void DrawTaskButton(HDC hdc, int idx, RECT rc, BOOL active) {
    TaskItem* it = &g_tasks[idx];
    HBRUSH br = CreateSolidBrush(active ? RGB(70, 110, 160) : RGB(50, 80, 120));
    FillRect(hdc, &rc, br);
    DeleteObject(br);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(120, 160, 210));
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
    if (it->hIcon != NULL) DrawIconEx(hdc, rc.left + 4, rc.top + 6, it->hIcon, 16, 16, 0, NULL, DI_NORMAL);
    RECT trc = rc; trc.left += 24;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, it->title, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

// ------------------------------------------------------------
// Aksi sistem (pakai ExitWindowsEx + LockWorkStation)
// ------------------------------------------------------------
static void DoShutdown(void) {
    HANDLE hTok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        TOKEN_PRIVILEGES tp; memset(&tp, 0, sizeof(tp));
        tp.PrivilegeCount = 1;
        LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid);
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(hTok, FALSE, &tp, 0, NULL, NULL);
        CloseHandle(hTok);
    }
    ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCEIFHUNG, 0);
}
static void DoRestart(void) {
    HANDLE hTok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
        TOKEN_PRIVILEGES tp; memset(&tp, 0, sizeof(tp));
        tp.PrivilegeCount = 1;
        LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid);
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(hTok, FALSE, &tp, 0, NULL, NULL);
        CloseHandle(hTok);
    }
    ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, 0);
}
static void DoLogoff(void) { ExitWindowsEx(EWX_LOGOFF | EWX_FORCEIFHUNG, 0); }
static void DoLock(void) { LockWorkStation(); }

static void DoShowDesktop(void) {
    // Toggle minimize semua window top-level yang bisa di-minimize
    for (int i = 0; i < g_taskCount; i++) {
        if (g_showDesktopState) ShowWindow(g_tasks[i].hwnd, SW_RESTORE);
        else ShowWindow(g_tasks[i].hwnd, SW_MINIMIZE);
    }
    g_showDesktopState = !g_showDesktopState;
}

// ------------------------------------------------------------
// Desktop icons: isi dari folder Desktop user + 2 ikon sistem
// ------------------------------------------------------------
static void FillDesktopIcons(void) {
    if (g_hDesktopList == NULL) return;
    SendMessageW(g_hDesktopList, LB_RESETCONTENT, 0, 0);
    SendMessageW(g_hDesktopList, LB_ADDSTRING, 0, (LPARAM)L"Computer");
    SendMessageW(g_hDesktopList, LB_ADDSTRING, 0, (LPARAM)L"Recycle Bin");
    if (g_desktopPath[0] != L'\0') {
        wchar_t pat[MAX_PATH]; swprintf_s(pat, MAX_PATH, L"%s\\*", g_desktopPath);
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                SendMessageW(g_hDesktopList, LB_ADDSTRING, 0, (LPARAM)fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
}

static void OpenDesktopItem(int index) {
    wchar_t name[256] = L"";
    if (SendMessageW(g_hDesktopList, LB_GETTEXT, (WPARAM)index, (LPARAM)name) == LB_ERR) return;
    if (wcscmp(name, L"Computer") == 0) {
        ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NULL, SW_SHOWNORMAL);
        return;
    }
    if (wcscmp(name, L"Recycle Bin") == 0) {
        ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}", NULL, SW_SHOWNORMAL);
        return;
    }
    wchar_t full[MAX_PATH]; swprintf_s(full, MAX_PATH, L"%s\\%s", g_desktopPath, name);
    ShellExecuteW(NULL, L"open", full, NULL, NULL, SW_SHOWNORMAL);
}

// ------------------------------------------------------------
// Start Menu
// ------------------------------------------------------------
static void BuildStartMenuContent(void) {
    // Start Menu digambar di WM_PAINT StartMenuWndProc.
    // Fungsi ini hanya memastikan search kosong saat dibuka.
    g_startSearch[0] = L'\0';
}

static void ShowStartMenu(void) {
    if (g_hStartMenu == NULL) return;
    BuildStartMenuContent();
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int x = 0;
    int y = sh - TASKBAR_H - STARTMENU_H;
    if (y < 0) y = 0;
    (void)sw;
    SetWindowPos(g_hStartMenu, HWND_TOPMOST, x, y, STARTMENU_W, STARTMENU_H, SWP_SHOWWINDOW);
    g_startOpen = TRUE;
    SetFocus(g_hStartMenu);
}
static void CloseStartMenu(void) {
    if (g_hStartMenu == NULL) return;
    ShowWindow(g_hStartMenu, SW_HIDE);
    g_startOpen = FALSE;
}
static void ToggleStartMenu(void) {
    if (g_startOpen) CloseStartMenu(); else ShowStartMenu();
}

static void StartMenuCommand(int id) {
    CloseStartMenu();
    switch (id) {
        case IDM_COMPUTER:
            ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NULL, SW_SHOWNORMAL);
            break;
        case IDM_RECYCLE:
            ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{645FF040-5081-101B-9F08-00AA002F954E}", NULL, SW_SHOWNORMAL);
            break;
        case IDM_NOTEPAD: ShellExecuteW(NULL, L"open", L"notepad.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_TASKMGR: ShellExecuteW(NULL, L"open", L"taskmgr.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_EXPLORER: ShellExecuteW(NULL, L"open", L"explorer.exe", NULL, NULL, SW_SHOWNORMAL); break;
        case IDM_SHUTDOWN: DoShutdown(); break;
        case IDM_RESTART: DoRestart(); break;
        case IDM_LOGOFF: DoLogoff(); break;
        case IDM_LOCK: DoLock(); break;
        default: break;
    }
}

// ------------------------------------------------------------
// WndProc: Start Menu
// ------------------------------------------------------------
static LRESULT CALLBACK StartMenuWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_brStartMenu);
            // Header: nama user
            RECT hr = { 12, 8, rc.right - 12, 38 };
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(30, 60, 100));
            SelectObject(hdc, g_hFontBold);
            DrawTextW(hdc, L"Start Menu", -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, g_hFont);
            // Daftar program (kiri)
            const wchar_t* items[] = { L"Computer", L"Recycle Bin", L"Notepad", L"Task Manager", L"Explorer" };
            const int ids[] = { IDM_COMPUTER, IDM_RECYCLE, IDM_NOTEPAD, IDM_TASKMGR, IDM_EXPLORER };
            for (int i = 0; i < 5; i++) {
                RECT ir = { 12, 52 + i * 34, 230, 52 + i * 34 + 30 };
                SetTextColor(hdc, RGB(20, 20, 20));
                DrawTextW(hdc, items[i], -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                (void)ids[i];
            }
            // Search box (visual)
            RECT sr = { 12, 52 + 5 * 34 + 8, 230, 52 + 5 * 34 + 38 };
            FillRect(hdc, &sr, (HBRUSH)GetStockObject(WHITE_BRUSH));
            DrawTextW(hdc, L"Search programs and files...", -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            // Kanan: shutdown / restart / logoff / lock
            const wchar_t* sysItems[] = { L"Shut down", L"Restart", L"Log off", L"Lock" };
            const int sysIds[] = { IDM_SHUTDOWN, IDM_RESTART, IDM_LOGOFF, IDM_LOCK };
            for (int i = 0; i < 4; i++) {
                RECT ir = { 250, 52 + i * 34, rc.right - 12, 52 + i * 34 + 30 };
                SetTextColor(hdc, RGB(20, 20, 20));
                DrawTextW(hdc, sysItems[i], -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                (void)sysIds[i];
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            // Klik item kiri
            if (x >= 12 && x <= 230) {
                int idx = (y - 52) / 34;
                const int ids[] = { IDM_COMPUTER, IDM_RECYCLE, IDM_NOTEPAD, IDM_TASKMGR, IDM_EXPLORER };
                if (idx >= 0 && idx < 5) { StartMenuCommand(ids[idx]); return 0; }
            }
            // Klik item kanan
            if (x >= 250) {
                int idx = (y - 52) / 34;
                const int sysIds[] = { IDM_SHUTDOWN, IDM_RESTART, IDM_LOGOFF, IDM_LOCK };
                if (idx >= 0 && idx < 4) { StartMenuCommand(sysIds[idx]); return 0; }
            }
            return 0;
        }
        case WM_KILLFOCUS: CloseStartMenu(); return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) { CloseStartMenu(); return 0; }
            break;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
// WndProc: Taskbar
// ------------------------------------------------------------
static LRESULT CALLBACK TaskbarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_brTaskbar);
            // Task buttons, mulai setelah tombol Start (lebar 110)
            int bx = 115;
            for (int i = 0; i < g_taskCount; i++) {
                RECT brc = { bx, 4, bx + 170, rc.bottom - 4 };
                HWND fg = GetForegroundWindow();
                DrawTaskButton(hdc, i, brc, (g_tasks[i].hwnd == fg));
                bx += 176;
                if (bx > rc.right - 220) break;
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            (void)y;
            if (x >= 115) {
                int idx = (x - 115) / 176;
                if (idx >= 0 && idx < g_taskCount) {
                    HWND target = g_tasks[idx].hwnd;
                    if (GetForegroundWindow() == target) ShowWindow(target, SW_MINIMIZE);
                    else { ShowWindow(target, SW_RESTORE); SetForegroundWindow(target); }
                    RefreshTaskButtons();
                    return 0;
                }
            }
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDC_START) { ToggleStartMenu(); return 0; }
            if (id == IDC_SHOWDESKTOP) { DoShowDesktop(); return 0; }
            break;
        }
        case WM_TIMER:
            if (wParam == IDT_CLOCK) {
                wchar_t buf[32]; GetClockText(buf, 32);
                if (g_hClock != NULL) SetWindowTextW(g_hClock, buf);
                return 0;
            }
            if (wParam == IDT_REFRESH) { RefreshTaskButtons(); return 0; }
            break;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
// WndProc: Desktop
// ------------------------------------------------------------
static LRESULT CALLBACK DesktopWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            // Wallpaper: pakai brush solid + gambar wallpaper jika ada
            FillRect(hdc, &rc, g_brDesktop);
            wchar_t wall[MAX_PATH] = L"";
            if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, wall, 0) && wall[0] != L'\0') {
                HBITMAP hb = (HBITMAP)LoadImageW(NULL, wall, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
                if (hb != NULL) {
                    HDC mem = CreateCompatibleDC(hdc);
                    HBITMAP old = (HBITMAP)SelectObject(mem, hb);
                    BITMAP bm; GetObjectW(hb, sizeof(bm), &bm);
                    StretchBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
                    SelectObject(mem, old);
                    DeleteDC(mem);
                    DeleteObject(hb);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            int idx = (int)SendMessageW(g_hDesktopList, LB_GETCURSEL, 0, 0);
            if (idx != LB_ERR) OpenDesktopItem(idx);
            return 0;
        }
        case WM_RBUTTONDOWN: {
            // Menu kanan desktop: AppendMenu 4 argumen, jangan 5
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, IDM_REFRESH, L"Refresh");
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(menu, MF_STRING, IDM_COMPUTER, L"Computer");
            AppendMenuW(menu, MF_STRING, IDM_NOTEPAD, L"Notepad");
            POINT pt; GetCursorPos(&pt);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(menu);
            if (cmd == IDM_REFRESH) { FillDesktopIcons(); InvalidateRect(hwnd, NULL, TRUE); }
            else if (cmd == IDM_COMPUTER || cmd == IDM_NOTEPAD) StartMenuCommand(cmd);
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_LWIN || wParam == VK_RWIN) { ToggleStartMenu(); return 0; }
            break;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------
// Bangun semua window
// ------------------------------------------------------------
static BOOL BuildShell(void) {
    // Folder Desktop user
    SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, g_desktopPath);

    g_brDesktop = CreateSolidBrush(RGB(0, 90, 140));
    g_brTaskbar = CreateSolidBrush(g_colTaskbar);
    g_brStartMenu = CreateSolidBrush(g_colStartMenu);
    g_hFont = MakeFont(15, FALSE);
    g_hFontBold = MakeFont(16, TRUE);

    // Class Desktop
    WNDCLASSEXW wc; memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = DesktopWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = g_brDesktop;
    wc.lpszClassName = L"Win7DesktopClass";
    RegisterClassExW(&wc);

    // Class Taskbar
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = TaskbarWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = g_brTaskbar;
    wc.lpszClassName = L"Win7TaskbarClass";
    RegisterClassExW(&wc);

    // Class StartMenu
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StartMenuWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = g_brStartMenu;
    wc.lpszClassName = L"Win7StartMenuClass";
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);

    // Desktop window (fullscreen, di bawah taskbar secara z-order)
    g_hDesktop = CreateWindowExW(0, L"Win7DesktopClass", L"Desktop",
        WS_POPUP | WS_VISIBLE, 0, 0, sw, sh - TASKBAR_H,
        NULL, NULL, g_hInst, NULL);
    if (g_hDesktop == NULL) return FALSE;

    // Daftar ikon desktop (listbox transparan di atas desktop)
    g_hDesktopList = CreateWindowExW(WS_EX_TRANSPARENT, L"LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | LBS_NOTIFY,
        16, 16, 220, sh - TASKBAR_H - 32,
        g_hDesktop, (HMENU)(INT_PTR)IDC_DESKTOPLIST, g_hInst, NULL);
    if (g_hDesktopList != NULL) {
        SendMessageW(g_hDesktopList, WM_SETFONT, (WPARAM)g_hFont, TRUE);
        FillDesktopIcons();
    }

    // Taskbar (bawah, selalu di atas)
    g_hTaskbar = CreateWindowExW(WS_EX_TOPMOST, L"Win7TaskbarClass", L"Taskbar",
        WS_POPUP | WS_VISIBLE, 0, sh - TASKBAR_H, sw, TASKBAR_H,
        NULL, NULL, g_hInst, NULL);
    if (g_hTaskbar == NULL) return FALSE;

    // Tombol Start (orb)
    g_hStartBtn = CreateWindowExW(0, L"BUTTON", L"Start",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        4, 2, 104, TASKBAR_H - 4,
        g_hTaskbar, (HMENU)(INT_PTR)IDC_START, g_hInst, NULL);
    if (g_hStartBtn != NULL) SendMessageW(g_hStartBtn, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);

    // Jam
    wchar_t clk[32]; GetClockText(clk, 32);
    g_hClock = CreateWindowExW(0, L"STATIC", clk,
        WS_CHILD | WS_VISIBLE | SS_CENTER,
        sw - 110, 8, 100, 24,
        g_hTaskbar, NULL, g_hInst, NULL);
    if (g_hClock != NULL) SendMessageW(g_hClock, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    // Tombol Show Desktop (ujung kanan taskbar)
    CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        sw - 16, 0, 16, TASKBAR_H,
        g_hTaskbar, (HMENU)(INT_PTR)IDC_SHOWDESKTOP, g_hInst, NULL);

    // Start Menu (hidden dulu)
    g_hStartMenu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"Win7StartMenuClass", L"Start Menu",
        WS_POPUP, 0, 0, STARTMENU_W, STARTMENU_H,
        NULL, NULL, g_hInst, NULL);
    if (g_hStartMenu == NULL) return FALSE;

    // Work area: desktop tidak tertutup taskbar
    RECT wa; wa.left = 0; wa.top = 0; wa.right = sw; wa.bottom = sh - TASKBAR_H;
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);

    SetTimer(g_hTaskbar, IDT_CLOCK, 1000, NULL);
    SetTimer(g_hTaskbar, IDT_REFRESH, 2000, NULL);
    RefreshTaskButtons();
    return TRUE;
}

// ------------------------------------------------------------
// Export: dipanggil explorer.exe
// ------------------------------------------------------------
extern "C" __declspec(dllexport) int Desktop_RunShell() {
    if (!BuildShell()) return 1;
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

// ------------------------------------------------------------
// DllMain
// ------------------------------------------------------------
BOOL APIENTRY DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
        InitCommonControls();
    }
    return TRUE;
}
