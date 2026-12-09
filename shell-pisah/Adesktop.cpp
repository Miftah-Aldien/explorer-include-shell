// desktop.cpp - SEMUA urusan shell ada di sini, bukan di explorer.exe.
// explorer.exe hanya: perintah file manager -> file manager, perintah shell -> panggil Desktop_RunShell() di sini.
// Desktop_RunShell(): cek panel kita (Mif) -> cek panel lain (Wine/Windows) -> tanya Ganti/Tetap -> buat panel.
// Pengembangan shell ke depan CUKUP ubah file ini saja.

// desktop.dll - Shell Win7-like untuk Explorer++ / Wine 8
// Dibaca dari registry seperti Win7 asli, bukan hardcoded.
// Registry: HKCU\Control Panel\Desktop\Wallpaper, WallpaperStyle, TileWallpaper
//            HKCU\Control Panel\Colors\Background
// Export: Desktop_Create, Desktop_Destroy
#define UNICODE
#define _UNICODE
// JANGAN definisikan WIN32_LEAN_AND_MEAN di sini - bikin GdiplusBitmap.h error C2143 propid
#include <windows.h>
#include <ole2.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <stdio.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "msimg32.lib") // GradientFill di PaintTaskbar
#pragma comment(lib, "advapi32.lib") // RegOpenKeyExW / RegQueryValueExW / RegCloseKey
using namespace Gdiplus;

static HINSTANCE g_hInst = NULL;
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) { if (reason==DLL_PROCESS_ATTACH) g_hInst=h; return TRUE; }
static HWND g_hDesktop = NULL, g_hTaskbar = NULL, g_hStartMenu = NULL, g_hOrb = NULL, g_hClock = NULL, g_hSearch = NULL;
static HBITMAP g_hWall = NULL;
static int g_wallStyle = 2; // 0=center 2=stretch 6=fit 10=fill
static COLORREF g_bgColor = RGB(0, 90, 160);
static ULONG_PTR g_gdiplusToken = 0;
static HFONT g_hFont = NULL, g_hFontBold = NULL;
static wchar_t g_wallPath[MAX_PATH] = L"";

// ---- Registry : baca setting desktop seperti Win7 ----
static void LoadDesktopSettings() {
    HKEY hk; DWORD type=0, sz=sizeof(g_wallPath);
    g_wallPath[0]=0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &hk)==ERROR_SUCCESS) {
        RegQueryValueExW(hk, L"Wallpaper", NULL, &type, (LPBYTE)g_wallPath, &sz);
        wchar_t buf[16]=L""; DWORD s2=sizeof(buf);
        if (RegQueryValueExW(hk, L"WallpaperStyle", NULL, &type, (LPBYTE)buf, &s2)==ERROR_SUCCESS) g_wallStyle=_wtoi(buf);
        RegCloseKey(hk);
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Colors", 0, KEY_READ, &hk)==ERROR_SUCCESS) {
        wchar_t col[64]=L""; DWORD s3=sizeof(col);
        if (RegQueryValueExW(hk, L"Background", NULL, &type, (LPBYTE)col, &s3)==ERROR_SUCCESS) {
            int r=0,g=0,b=0; swscanf(col, L"%d %d %d", &r,&g,&b); g_bgColor=RGB(r,g,b);
        }
        RegCloseKey(hk);
    }
    // Expand %SystemRoot% dll di path wallpaper Wine/Win7
    if (g_wallPath[0]) { wchar_t exp[MAX_PATH]; ExpandEnvironmentStringsW(g_wallPath, exp, MAX_PATH); wcscpy_s(g_wallPath, exp); }
    // Muat bitmap wallpaper (BMP/JPG/PNG via GDI+)
    if (g_wallPath[0] && PathFileExistsW(g_wallPath)) {
        Bitmap bmp(g_wallPath);
        if (bmp.GetLastStatus()==Ok) { bmp.GetHBITMAP(NULL, &g_hWall); }
    }
    // Fallback: cari win7.jpg di lokasi umum Wine/Win7
    if (!g_hWall) {
        const wchar_t* cand[] = {
            L"C:\\Windows\\Web\\Wallpaper\\Windows\\img0.jpg",
            L"C:\\Windows\\Web\\Wallpaper\\Windows\\win7.jpg",
            L"C:\\windows\\web\\wallpaper\\windows\\img0.jpg",
            L"Z:\\mnt\\sda1\\Windows\\Web\\Wallpaper\\Windows\\img0.jpg",
        };
        for (int i=0;i<4;i++) if (PathFileExistsW(cand[i])) { Bitmap bmp(cand[i]); if (bmp.GetLastStatus()==Ok) { bmp.GetHBITMAP(NULL, &g_hWall); wcscpy_s(g_wallPath, cand[i]); break; } }
    }
}

static void PaintWallpaper(HDC hdc, RECT rc) {
    // Background color dulu
    HBRUSH br = CreateSolidBrush(g_bgColor); FillRect(hdc, &rc, br); DeleteObject(br);
    if (!g_hWall) return;
    BITMAP bm; GetObject(g_hWall, sizeof(bm), &bm);
    HDC mem = CreateCompatibleDC(hdc); HBITMAP old=(HBITMAP)SelectObject(mem, g_hWall);
    int sw=rc.right-rc.left, sh=rc.bottom-rc.top;
    if (g_wallStyle==2 || g_wallStyle==10) { // Stretch / Fill
        SetStretchBltMode(hdc, HALFTONE); StretchBlt(hdc, rc.left, rc.top, sw, sh, mem, 0,0,bm.bmWidth,bm.bmHeight, SRCCOPY);
    } else if (g_wallStyle==6) { // Fit - jaga rasio
        double sx=(double)sw/bm.bmWidth, sy=(double)sh/bm.bmHeight, s=min(sx,sy);
        int dw=(int)(bm.bmWidth*s), dh=(int)(bm.bmHeight*s);
        SetStretchBltMode(hdc, HALFTONE); StretchBlt(hdc, rc.left+(sw-dw)/2, rc.top+(sh-dh)/2, dw, dh, mem, 0,0,bm.bmWidth,bm.bmHeight, SRCCOPY);
    } else { // Center
        BitBlt(hdc, rc.left+(sw-bm.bmWidth)/2, rc.top+(sh-bm.bmHeight)/2, bm.bmWidth, bm.bmHeight, mem, 0,0, SRCCOPY);
    }
    SelectObject(mem, old); DeleteDC(mem);
}

// ---- Taskbar Win7 : Aero gradient, transparan tipis ----
static void PaintTaskbar(HDC hdc, RECT rc) {
    // Aero: gradient biru gelap ke terang, transparan tipis seperti Win7 default
    TRIVERTEX v[2]; v[0].x=rc.left; v[0].y=rc.top; v[0].Red=0x1a00; v[0].Green=0x3a00; v[0].Blue=0x5a00; v[0].Alpha=0xe000;
    v[1].x=rc.right; v[1].y=rc.bottom; v[1].Red=0x0a00; v[1].Green=0x1a00; v[1].Blue=0x2a00; v[1].Alpha=0xe000;
    GRADIENT_RECT gr={0,1}; GradientFill(hdc, v, 2, &gr, 1, GRADIENT_FILL_RECT_V);
    // Garis highlight atas seperti Aero
    HPEN pen=CreatePen(PS_SOLID,1,RGB(255,255,255)); HPEN old=(HPEN)SelectObject(hdc,pen);
    MoveToEx(hdc, rc.left, rc.top, NULL); LineTo(hdc, rc.right, rc.top); SelectObject(hdc,old); DeleteObject(pen);
}

static void PaintOrb(HDC hdc, RECT rc, BOOL hot) {
    // Orb Win7: lingkaran dengan logo 4 warna, glow saat hover
    HDC mem=CreateCompatibleDC(hdc); HBITMAP bmp=CreateCompatibleBitmap(hdc, rc.right-rc.left, rc.bottom-rc.top);
    HBITMAP old=(HBITMAP)SelectObject(mem,bmp);
    // Lingkaran dasar
    HBRUSH b=CreateSolidBrush(hot?RGB(90,160,220):RGB(50,110,170)); HPEN p=CreatePen(PS_SOLID,1,RGB(200,230,255));
    SelectObject(mem,b); SelectObject(mem,p); Ellipse(mem, 2,2, rc.right-rc.left-2, rc.bottom-rc.top-2);
    // 4 kotak logo Windows (merah hijau biru kuning)
    int cx=(rc.right-rc.left)/2, cy=(rc.bottom-rc.top)/2, s=7;
    HBRUSH c1=CreateSolidBrush(RGB(240,80,60)), c2=CreateSolidBrush(RGB(120,190,60)), c3=CreateSolidBrush(RGB(60,140,240)), c4=CreateSolidBrush(RGB(250,200,40));
    RECT r1={cx-s,cy-s,cx-1,cy-1}, r2={cx+1,cy-s,cx+s,cy-1}, r3={cx-s,cy+1,cx-1,cy+s}, r4={cx+1,cy+1,cx+s,cy+s};
    FillRect(mem,&r1,c1); FillRect(mem,&r2,c2); FillRect(mem,&r3,c3); FillRect(mem,&r4,c4);
    DeleteObject(c1); DeleteObject(c2); DeleteObject(c3); DeleteObject(c4); DeleteObject(b); DeleteObject(p);
    BitBlt(hdc, rc.left, rc.top, rc.right-rc.left, rc.bottom-rc.top, mem, 0,0, SRCCOPY);
    SelectObject(mem,old); DeleteObject(bmp); DeleteDC(mem);
}

static LRESULT CALLBACK StartMenuProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m==WM_PAINT) { PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc);
        // Panel putih Win7: kiri putih, kanan biru muda
        FillRect(hdc,&rc,(HBRUSH)GetStockObject(WHITE_BRUSH));
        RECT right={rc.right-170,0,rc.right,rc.bottom}; HBRUSH rb=CreateSolidBrush(RGB(210,230,250)); FillRect(hdc,&right,rb); DeleteObject(rb);
        SetBkMode(hdc, TRANSPARENT); SelectObject(hdc, g_hFontBold);
        TextOutW(hdc, 16, 12, L"All Programs", 12);
        SelectObject(hdc, g_hFont);
        TextOutW(hdc, 16, 40, L"Computer", 8); TextOutW(hdc, 16, 64, L"Documents", 9);
        TextOutW(hdc, 16, 88, L"Pictures", 8); TextOutW(hdc, 16, 112, L"Control Panel", 13);
        // Kotak search
        RECT sr={16, rc.bottom-48, rc.right-190, rc.bottom-22}; DrawEdge(hdc,&sr,EDGE_SUNKEN,BF_RECT);
        TextOutW(hdc, 22, rc.bottom-42, L"Search programs and files", 25);
        // Kanan: user
        SelectObject(hdc, g_hFontBold); TextOutW(hdc, rc.right-160, 16, L"User", 4);
        SelectObject(hdc, g_hFont); TextOutW(hdc, rc.right-160, 40, L"Documents", 9);
        TextOutW(hdc, rc.right-160, 64, L"Pictures", 8); TextOutW(hdc, rc.right-160, 88, L"Music", 5);
        EndPaint(h,&ps); return 0; }
    if (m==WM_LBUTTONDOWN) { // Klik item -> buka Explorer++ file manager
        int y=HIWORD(l); const wchar_t* target=NULL;
        if (y>=40 && y<60) target=L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"; // Computer
        else if (y>=112 && y<132) target=L"::{21EC2020-3AEA-1069-A2DD-08002B30309D}"; // Control Panel
        if (target) { wchar_t cmd[MAX_PATH]; wsprintfW(cmd, L"Explorer++.exe \"%s\"", target); WinExec("Explorer++.exe", SW_SHOW); }
        ShowWindow(h, SW_HIDE); return 0; }
    if (m==WM_KILLFOCUS) { ShowWindow(h, SW_HIDE); return 0; }
    return DefWindowProcW(h,m,w,l);
}

static LRESULT CALLBACK TaskbarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m==WM_PAINT) { PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc); PaintTaskbar(hdc,rc); EndPaint(h,&ps); return 0; }
    if (m==WM_TIMER && w==1) { // Update jam tiap detik
        SYSTEMTIME st; GetLocalTime(&st); wchar_t buf[16]; wsprintfW(buf, L"%02d:%02d", st.wHour, st.wMinute); SetWindowTextW(g_hClock, buf); return 0; }
    if (m==WM_COMMAND && LOWORD(w)==100) { // Orb diklik -> Start Menu di atas orb
        RECT tr; GetWindowRect(h,&tr); RECT sr; GetWindowRect(g_hStartMenu,&sr);
        int mw=sr.right-sr.left, mh=sr.bottom-sr.top;
        SetWindowPos(g_hStartMenu, HWND_TOPMOST, 4, tr.top-mh-2, mw, mh, SWP_SHOWWINDOW);
        SetForegroundWindow(g_hStartMenu); return 0; }
    if (m==WM_COMMAND && LOWORD(w)==101) { // Show Desktop
        ShowWindow(g_hDesktop, SW_MINIMIZE); return 0; }
    return DefWindowProcW(h,m,w,l);
}

static LRESULT CALLBACK DesktopProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m==WM_PAINT) { PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc); PaintWallpaper(hdc,rc); EndPaint(h,&ps); return 0; }
    if (m==WM_ERASEBKGND) { HDC hdc=(HDC)w; RECT rc; GetClientRect(h,&rc); PaintWallpaper(hdc,rc); return 1; }
    if (m==WM_LBUTTONDBLCLK) { // Double-click desktop -> buka Computer di Explorer++
        WinExec("Explorer++.exe", SW_SHOW); return 0; }
    if (m==WM_DISPLAYCHANGE) { LoadDesktopSettings(); InvalidateRect(h,NULL,TRUE); return 0; }
    return DefWindowProcW(h,m,w,l);
}

extern "C" __declspec(dllexport) BOOL Desktop_Create() {
    // Cek panel KITA saja: kalau MifProgman/MifTrayWnd sudah ada -> jangan tumpuk, tolak buat ke-2.
    // JANGAN cek Progman/Shell_TrayWnd di sini - itu milik Wine/Windows/lain, urusannya di RunShellMode (tanya Ganti/Tetap).
    if (FindWindowW(L"MifProgman", NULL) || FindWindowW(L"MifTrayWnd", NULL)) return FALSE;
    static BOOL s_created = FALSE; if (s_created) return FALSE; s_created = TRUE;
    GdiplusStartupInput in; GdiplusStartup(&g_gdiplusToken, &in, NULL);
    LoadDesktopSettings();
    g_hFont=CreateFontW(14,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    g_hFontBold=CreateFontW(14,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    int sw=GetSystemMetrics(SM_CXSCREEN), sh=GetSystemMetrics(SM_CYSCREEN);
    int taskH=30;
    WNDCLASSW wc={0}; wc.hInstance=g_hInst; wc.lpfnWndProc=DesktopProc; wc.lpszClassName=L"MifProgman"; wc.hbrBackground=NULL; wc.style=CS_DBLCLKS;
    RegisterClassW(&wc);
    // Desktop: fullscreen MINUS taskbar, jadi klik wallpaper tidak pernah menutupi taskbar
    g_hDesktop=CreateWindowExW(WS_EX_TOOLWINDOW, L"MifProgman", L"Program Manager", WS_POPUP|WS_VISIBLE, 0,0, sw, sh-taskH, NULL, NULL, g_hInst, NULL);
    // Taskbar: TOPMOST selalu, tidak bisa ketutup desktop
    WNDCLASSW tc={0}; tc.hInstance=g_hInst; tc.lpfnWndProc=TaskbarProc; tc.lpszClassName=L"MifTrayWnd";
    RegisterClassW(&tc);
    g_hTaskbar=CreateWindowExW(WS_EX_TOPMOST, L"MifTrayWnd", L"", WS_POPUP|WS_VISIBLE, 0, sh-taskH, sw, taskH, NULL, NULL, g_hInst, NULL);
    SetWindowPos(g_hTaskbar, HWND_TOPMOST, 0, sh-taskH, sw, taskH, SWP_SHOWWINDOW);
    // Orb (Start button)
    g_hOrb=CreateWindowExW(0, L"BUTTON", L"", WS_CHILD|WS_VISIBLE|BS_OWNERDRAW, 4, 0, 48, taskH, g_hTaskbar, (HMENU)100, g_hInst, NULL);
    // Jam
    g_hClock=CreateWindowExW(0, L"STATIC", L"--:--", WS_CHILD|WS_VISIBLE|SS_CENTER, sw-90, 6, 70, 18, g_hTaskbar, NULL, g_hInst, NULL);
    SendMessageW(g_hClock, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
    // Show Desktop button (kanan sekali)
    CreateWindowExW(0, L"BUTTON", L"", WS_CHILD|WS_VISIBLE, sw-18, 0, 18, taskH, g_hTaskbar, (HMENU)101, g_hInst, NULL);
    SetTimer(g_hTaskbar, 1, 1000, NULL);
    // Start Menu: POPUP + TOPMOST, posisi diatur saat orb diklik, bukan di tengah
    WNDCLASSW sm={0}; sm.hInstance=g_hInst; sm.lpfnWndProc=StartMenuProc; sm.lpszClassName=L"MifStartMenu";
    RegisterClassW(&sm);
    g_hStartMenu=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW, L"MifStartMenu", L"Start Menu", WS_POPUP, 0,0, 380, 420, NULL, NULL, g_hInst, NULL);
    // Ikon desktop: Computer + Recycle Bin (posisi dari kiri atas seperti Win7)
    CreateWindowExW(0, L"STATIC", L"Computer", WS_CHILD|WS_VISIBLE|SS_CENTER, 16, 16, 64, 48, g_hDesktop, NULL, g_hInst, NULL);
    CreateWindowExW(0, L"STATIC", L"Recycle Bin", WS_CHILD|WS_VISIBLE|SS_CENTER, 16, 80, 64, 48, g_hDesktop, NULL, g_hInst, NULL);
    return TRUE;
}
extern "C" __declspec(dllexport) BOOL Desktop_Create();
extern "C" __declspec(dllexport) void Desktop_Destroy();
extern "C" __declspec(dllexport) int Desktop_RunShell() {
    // SEMUA keputusan shell ada di sini, di desktop.dll - bukan di explorer.exe.
    // Cabang 1: panel KITA sudah ada -> jangan tumpuk, langsung buka file manager
    if (FindWindowW(L"MifProgman", NULL) || FindWindowW(L"MifTrayWnd", NULL)) {
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(NULL, exe, MAX_PATH);
        // exe di sini = explorer.exe (host), karena desktop.dll di-load oleh explorer.exe
        // Buka file manager lewat exe host: pakai ShellExecute ke exe yang sama tanpa argumen shell
        // Cara aman: ShellExecute exe host dengan argumen kosong -> file manager
        // (explorer.exe tanpa /desktop=shell akan jalan sebagai file manager biasa)
        ShellExecuteW(NULL, L"open", exe, L"", NULL, SW_SHOW);
        return 0;
    }
    // Cabang 2: panel LAIN sudah ada (Wine / Windows / panel lain berbasis Windows)
    if (FindWindowW(L"Progman", NULL) || FindWindowW(L"Shell_TrayWnd", NULL)) {
        int ans = MessageBoxW(NULL,
            L"Sudah ada shell yang berjalan (Wine / Windows / shell lain).\n\n"
            L"Mau GANTI dengan shell kita, atau TETAP pakai shell yang ada?\n\n"
            L"Ya = Ganti dengan shell kita\n"
            L"Tidak = Tetap pakai shell yang ada, hanya buka file manager",
            L"Explorer Shell - Shell sudah berjalan",
            MB_ICONQUESTION | MB_YESNO);
        if (ans != IDYES) {
            wchar_t exe[MAX_PATH]; GetModuleFileNameW(NULL, exe, MAX_PATH);
            ShellExecuteW(NULL, L"open", exe, L"", NULL, SW_SHOW);
            return 0;
        }
        // Ya = Ganti -> lanjut ke bawah, buat panel kita
    }
    // Cabang 3: belum ada panel sama sekali -> buat panel kita
    if (!Desktop_Create()) return 0; // Desktop_Create gagal -> explorer.exe lama akan tampilkan warning, yang baru cukup return
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    Desktop_Destroy();
    return 0;
}
extern "C" __declspec(dllexport) void Desktop_Destroy() {
    if (g_hWall) DeleteObject(g_hWall);
    if (g_hFont) DeleteObject(g_hFont); if (g_hFontBold) DeleteObject(g_hFontBold);
    if (g_gdiplusToken) GdiplusShutdown(g_gdiplusToken);
    DestroyWindow(g_hStartMenu); DestroyWindow(g_hTaskbar); DestroyWindow(g_hDesktop);
}
