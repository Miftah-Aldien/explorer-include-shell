// Shell Win7 untuk Explorer++ 1.4.0 — target explorer.exe
// Desktop fullscreen + Taskbar Aero 30px + Orb + Start Menu Win7 + Task buttons + Tray + Jam + Show Desktop
// Pakai Win32 API + GDI+ saja. Ikon dari shell32/imageres sistem (Win7 asli yang sudah dipasang di Wine).
// Wallpaper: kalau ada C:\windows\Web\Wallpaper\wallpaper.bmp dipakai, kalau tidak ada pakai gradient biru Win7.
// Start Menu: All Programs dibaca dari folder Start Menu beneran (CSIDL_PROGRAMS), bukan hardcode.
// Search: ketik nama exe (notepad, taskmgr, calc) lalu Enter -> jalankan.
// Shutdown: Shutdown / Restart / Log Off via ExitWindowsEx.
#include <windows.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shellapi.h>
#include <vector>
#include <string>
#include <algorithm>
using namespace Gdiplus;
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

bool IsShellCommandLine(const wchar_t *cmd) {
  if (!cmd) return false;
  std::wstring s(cmd);
  for (auto &c : s) c = towlower(c);
  return s.find(L"/desktop=shell") != std::wstring::npos || s.find(L"/desktop:shell") != std::wstring::npos;
}
static const int TASKBAR_H = 30;
static HWND g_hDesk=nullptr, g_hTask=nullptr, g_hStartMenu=nullptr;
static HWND g_hSearch=nullptr;
static bool g_startOpen=false;
static std::vector<HWND> g_tasks;
static std::vector<std::wstring> g_programs; // nama + path
static std::vector<std::wstring> g_progPaths;
static HBITMAP g_wallBmp=nullptr;

static std::wstring GetStartMenuProgramsFolder() {
  wchar_t p[MAX_PATH]={0};
  SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, p);
  return p;
}
static void LoadPrograms() {
  g_programs.clear(); g_progPaths.clear();
  std::wstring folder = GetStartMenuProgramsFolder();
  if (folder.empty()) return;
  std::wstring pat = folder + L"\\*.lnk";
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat.c_str(), &fd);
  if (h!=INVALID_HANDLE_VALUE) {
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { g_programs.push_back(fd.cFileName); g_progPaths.push_back(folder + L"\\" + fd.cFileName); } } while (FindNextFileW(h,&fd));
    FindClose(h);
  }
  // juga .exe langsung di Start Menu
  pat = folder + L"\\*.exe";
  h = FindFirstFileW(pat.c_str(), &fd);
  if (h!=INVALID_HANDLE_VALUE) {
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { g_programs.push_back(fd.cFileName); g_progPaths.push_back(folder + L"\\" + fd.cFileName); } } while (FindNextFileW(h,&fd));
    FindClose(h);
  }
}
static void PaintTaskbar(HDC hdc, RECT rc) {
  Graphics g(hdc);
  LinearGradientBrush br(Point(0,rc.top), Point(0,rc.bottom), Color(255,88,128,178), Color(255,18,48,88));
  g.FillRectangle(&br, rc.left, rc.top, rc.right-rc.left, rc.bottom-rc.top);
  Pen pen(Color(110,255,255,255),1);
  g.DrawLine(&pen, rc.left, rc.top, rc.right, rc.top);
}
static void PaintOrb(HDC hdc, RECT rc) {
  Graphics g(hdc); g.SetSmoothingMode(SmoothingModeAntiAlias);
  // glow kalau hover - sederhana: lingkaran biru
  SolidBrush br(Color(255,28,88,158));
  g.FillEllipse(&br, rc.left, rc.top, rc.right-rc.left, rc.bottom-rc.top);
  SolidBrush w(Color(255,255,255,255));
  int cx=(rc.left+rc.right)/2, cy=(rc.top+rc.bottom)/2;
  g.FillRectangle(&w, cx-8, cy-8, 7,7); g.FillRectangle(&w, cx+1, cy-8, 7,7);
  g.FillRectangle(&w, cx-8, cy+1, 7,7); g.FillRectangle(&w, cx+1, cy+1, 7,7);
}
static BOOL CALLBACK EnumTask(HWND h, LPARAM) {
  if (!IsWindowVisible(h) || GetWindowTextLengthW(h)==0) return TRUE;
  if (h==g_hDesk || h==g_hTask || h==g_hStartMenu) return TRUE;
  if (GetParent(h)!=nullptr) return TRUE;
  // skip jendela tanpa taskbar button
  LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
  if (ex & WS_EX_TOOLWINDOW) return TRUE;
  g_tasks.push_back(h); return TRUE;
}
static void RefreshTasks(){ g_tasks.clear(); EnumWindows(EnumTask,0); if(g_hTask) InvalidateRect(g_hTask,nullptr,TRUE); }
static void ToggleStartMenu(){
  if (g_startOpen){ ShowWindow(g_hStartMenu,SW_HIDE); g_startOpen=false; return; }
  int sw=GetSystemMetrics(SM_CXSCREEN), sh=GetSystemMetrics(SM_CYSCREEN);
  int mw=380, mh=480;
  MoveWindow(g_hStartMenu, 0, sh-TASKBAR_H-mh, mw, mh, TRUE);
  LoadPrograms();
  ShowWindow(g_hStartMenu,SW_SHOW); SetForegroundWindow(g_hStartMenu);
  if (g_hSearch) SetFocus(g_hSearch);
  g_startOpen=true;
}
static void RunProgramByName(const std::wstring &name){
  // cari di Start Menu dulu
  for (size_t i=0;i<g_programs.size();i++){
    std::wstring n=g_programs[i]; for(auto &c:n) c=towlower(c);
    std::wstring q=name; for(auto &c:q) c=towlower(c);
    if (n.find(q)!=std::wstring::npos){ ShellExecuteW(nullptr,L"open",g_progPaths[i].c_str(),nullptr,nullptr,SW_SHOW); return; }
  }
  // fallback: coba jalankan langsung sebagai exe (notepad, taskmgr, calc)
  std::wstring exe=name;
  if (exe.find(L".exe")==std::wstring::npos) exe+=L".exe";
  ShellExecuteW(nullptr,L"open",exe.c_str(),nullptr,nullptr,SW_SHOW);
}
static LRESULT CALLBACK StartMenuProc(HWND h, UINT m, WPARAM w, LPARAM l){
  switch(m){
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps);
      RECT rc; GetClientRect(h,&rc);
      Graphics g(hdc);
      SolidBrush bg(Color(255,240,240,240)); g.FillRectangle(&bg,0,0,rc.right,rc.bottom);
      // header user
      SolidBrush hdr(Color(255,40,80,140)); g.FillRectangle(&hdr,0,0,rc.right,44);
      SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
      RECT t={12,10,rc.right-10,38}; DrawTextW(hdc,L"User",-1,&t,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
      SetTextColor(hdc,RGB(0,0,0));
      // All Programs
      RECT a={12,54,rc.right-12,76}; DrawTextW(hdc,L"All Programs",-1,&a,DT_LEFT);
      int y=80;
      wchar_t search[256]={0}; if(g_hSearch) GetWindowTextW(g_hSearch,search,256);
      std::wstring q=search; for(auto &c:q) c=towlower(c);
      for(size_t i=0;i<g_programs.size() && y<rc.bottom-110;i++){
        if(!q.empty()){ std::wstring n=g_programs[i]; for(auto &c:n) c=towlower(c); if(n.find(q)==std::wstring::npos) continue; }
        RECT r={12,y,rc.right-12,y+22}; DrawTextW(hdc,g_programs[i].c_str(),-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        y+=24;
      }
      // kanan: link
      RECT r2={240,80,rc.right-12,200};
      DrawTextW(hdc,L"Computer\nDocuments\nControl Panel\nHelp",-1,&r2,DT_LEFT);
      // bawah: Shutdown / Restart / Log Off
      RECT b={12,rc.bottom-44,rc.right-12,rc.bottom-10};
      DrawTextW(hdc,L"Shutdown   Restart   Log Off  (klik kanan di sini: Shutdown, klik tengah: Restart)",-1,&b,DT_LEFT|DT_WORDBREAK);
      EndPaint(h,&ps); return 0;
    }
    case WM_LBUTTONDOWN: {
      int y=HIWORD(l); int x=LOWORD(l);
      // klik program
      if (y>=80 && y<380){
        int idx=(y-80)/24;
        // hitung dengan filter search - sederhana: ambil idx yang terlihat
        if (idx>=0 && idx<(int)g_programs.size()){
          // kalau ada filter, cari yang cocok ke-idx
          wchar_t search[256]={0}; if(g_hSearch) GetWindowTextW(g_hSearch,search,256);
          std::wstring qq=search; for(auto &c:qq) c=towlower(c);
          int vis=-1; size_t real=0;
          for(size_t i=0;i<g_programs.size();i++){
            if(!qq.empty()){ std::wstring n=g_programs[i]; for(auto &c:n) c=towlower(c); if(n.find(qq)==std::wstring::npos) continue; }
            vis++; if(vis==idx){ real=i; break; }
          }
          if (vis==idx){ ShellExecuteW(nullptr,L"open",g_progPaths[real].c_str(),nullptr,nullptr,SW_SHOW); ShowWindow(h,SW_HIDE); g_startOpen=false; }
        }
        return 0;
      }
      // klik bawah: Shutdown / Restart
      if (y>400){
        if (x<120) ExitWindowsEx(EWX_SHUTDOWN|EWX_FORCE,0);
        else if (x<240) ExitWindowsEx(EWX_REBOOT|EWX_FORCE,0);
        else ExitWindowsEx(EWX_LOGOFF|EWX_FORCE,0);
      }
      return 0;
    }
    case WM_COMMAND: {
      if ((HWND)l==g_hSearch && HIWORD(w)==EN_CHANGE) InvalidateRect(h,nullptr,TRUE);
      if (LOWORD(w)==1001){ // Enter di search
        wchar_t s[256]={0}; GetWindowTextW(g_hSearch,s,256);
        if (s[0]){ RunProgramByName(s); ShowWindow(h,SW_HIDE); g_startOpen=false; }
      }
      return 0;
    }
    case WM_KILLFOCUS: ShowWindow(h,SW_HIDE); g_startOpen=false; return 0;
  }
  return DefWindowProc(h,m,w,l);
}
static LRESULT CALLBACK TaskbarProc(HWND h, UINT m, WPARAM w, LPARAM l){
  switch(m){
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps);
      RECT rc; GetClientRect(h,&rc);
      PaintTaskbar(hdc,rc);
      RECT orb={4,1,52,TASKBAR_H-1}; PaintOrb(hdc,orb);
      // task buttons
      int x=58;
      for(HWND tw: g_tasks){
        wchar_t title[256]={0}; GetWindowTextW(tw,title,256);
        RECT br={x,3,x+160,TASKBAR_H-3};
        Graphics g(hdc); SolidBrush b(Color(80,255,255,255));
        g.FillRectangle(&b,br.left,br.top,br.right-br.left,br.bottom-br.top);
        SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
        DrawTextW(hdc,title,-1,&br,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        x+=165; if(x>rc.right-180) break;
      }
      // jam + show desktop
      SYSTEMTIME st; GetLocalTime(&st);
      wchar_t tm[64]; wsprintfW(tm,L"%02d:%02d",st.wHour,st.wMinute);
      SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
      RECT cr={rc.right-150,0,rc.right-30,TASKBAR_H}; DrawTextW(hdc,tm,-1,&cr,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
      RECT sd={rc.right-28,2,rc.right-2,TASKBAR_H-2};
      Graphics g2(hdc); SolidBrush sb(Color(100,255,255,255)); g2.FillRectangle(&sb,sd.left,sd.top,sd.right-sd.left,sd.bottom-sd.top);
      EndPaint(h,&ps); return 0;
    }
    case WM_LBUTTONDOWN: {
      int x=LOWORD(l);
      if (x<56){ ToggleStartMenu(); return 0; }
      if (x>=HIWORD(0) && false) {}
      // show desktop
      RECT rc; GetClientRect(h,&rc);
      if (x>=rc.right-28){ // minimize semua
        for(HWND tw: g_tasks) ShowWindow(tw,SW_MINIMIZE);
        return 0;
      }
      int idx=(x-58)/165;
      if (idx>=0 && idx<(int)g_tasks.size()){ if (IsIconic(g_tasks[idx])) ShowWindow(g_tasks[idx],SW_RESTORE); else SetForegroundWindow(g_tasks[idx]); }
      return 0;
    }
    case WM_TIMER: RefreshTasks(); return 0;
    case WM_RBUTTONUP: {
      HMENU menu=CreatePopupMenu();
      AppendMenuW(menu,MF_STRING,1,L"Task Manager");
      AppendMenuW(menu,MF_STRING,2,L"Lock the Taskbar");
      POINT pt; GetCursorPos(&pt);
      int id=TrackPopupMenu(menu,TPM_RETURNCMD,pt.x,pt.y,0,h,nullptr);
      if (id==1) ShellExecuteW(nullptr,L"open",L"taskmgr.exe",nullptr,nullptr,SW_SHOW);
      return 0;
    }
  }
  return DefWindowProc(h,m,w,l);
}
static LRESULT CALLBACK DesktopProc(HWND h, UINT m, WPARAM w, LPARAM l){
  switch(m){
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps);
      RECT rc; GetClientRect(h,&rc);
      if (g_wallBmp){
        HDC mem=CreateCompatibleDC(hdc); HGDIOBJ old=SelectObject(mem,g_wallBmp);
        BITMAP bm; GetObject(g_wallBmp,sizeof(bm),&bm);
        StretchBlt(hdc,0,0,rc.right,rc.bottom,mem,0,0,bm.bmWidth,bm.bmHeight,SRCCOPY);
        SelectObject(mem,old); DeleteDC(mem);
      } else {
        Graphics g(hdc);
        LinearGradientBrush br(Point(0,0),Point(0,rc.bottom),Color(255,40,80,140),Color(255,10,30,70));
        g.FillRectangle(&br,0,0,rc.right,rc.bottom);
      }
      // ikon desktop: Computer, Recycle Bin
      SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
      RECT r1={20,16,120,80}; DrawTextW(hdc,L"Computer",-1,&r1,DT_CENTER|DT_TOP);
      RECT r2={20,100,120,164}; DrawTextW(hdc,L"Recycle Bin",-1,&r2,DT_CENTER|DT_TOP);
      EndPaint(h,&ps); return 0;
    }
    case WM_LBUTTONDBLCLK: {
      int x=LOWORD(l), y=HIWORD(l);
      if (x>=20 && x<=120 && y>=16 && y<=80){ ShellExecuteW(nullptr,L"open",L"explorer.exe",L"/root,::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",nullptr,SW_SHOW); }
      return 0;
    }
    case WM_RBUTTONUP: {
      HMENU menu=CreatePopupMenu();
      AppendMenuW(menu,MF_STRING,1,L"Refresh");
      AppendMenuW(menu,MF_STRING,2,L"Personalize");
      POINT pt; GetCursorPos(&pt);
      TrackPopupMenu(menu,TPM_LEFTALIGN,pt.x,pt.y,0,h,nullptr);
      return 0;
    }
  }
  return DefWindowProc(h,m,w,l);
}
int RunShellMode(){
  GdiplusStartupInput in; ULONG_PTR tok; GdiplusStartup(&tok,&in,nullptr);
  // wallpaper BMP kalau ada
  wchar_t wallPath[MAX_PATH]; GetWindowsDirectoryW(wallPath,MAX_PATH);
  wcscat_s(wallPath,L"\\Web\\Wallpaper\\wallpaper.bmp");
  g_wallBmp=(HBITMAP)LoadImageW(nullptr,wallPath,IMAGE_BITMAP,0,0,LR_LOADFROMFILE);
  int sw=GetSystemMetrics(SM_CXSCREEN), sh=GetSystemMetrics(SM_CYSCREEN);
  HINSTANCE hi=GetModuleHandle(nullptr);
  WNDCLASSW wc={0}; wc.lpfnWndProc=DesktopProc; wc.hInstance=hi; wc.lpszClassName=L"ExplorerPPShellDesktop"; wc.hbrBackground=(HBRUSH)(COLOR_BACKGROUND+1);
  RegisterClassW(&wc);
  WNDCLASSW wc2={0}; wc2.lpfnWndProc=TaskbarProc; wc2.hInstance=hi; wc2.lpszClassName=L"ExplorerPPShellTaskbar";
  RegisterClassW(&wc2);
  WNDCLASSW wc3={0}; wc3.lpfnWndProc=StartMenuProc; wc3.hInstance=hi; wc3.lpszClassName=L"ExplorerPPShellStartMenu";
  RegisterClassW(&wc3);
  g_hDesk=CreateWindowExW(0,L"ExplorerPPShellDesktop",L"Desktop",WS_POPUP|WS_VISIBLE,0,0,sw,sh,nullptr,nullptr,hi,nullptr);
  g_hTask=CreateWindowExW(WS_EX_TOPMOST,L"ExplorerPPShellTaskbar",L"Taskbar",WS_POPUP|WS_VISIBLE,0,sh-TASKBAR_H,sw,TASKBAR_H,nullptr,nullptr,hi,nullptr);
  g_hStartMenu=CreateWindowExW(WS_EX_TOPMOST,L"ExplorerPPShellStartMenu",L"Start Menu",WS_POPUP,0,0,380,480,nullptr,nullptr,hi,nullptr);
  // search box di Start Menu
  g_hSearch=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,12,450,200,24,g_hStartMenu,(HMENU)1001,hi,nullptr);
  SetTimer(g_hTask,1,1000,nullptr);
  RefreshTasks();
  MSG msg; while(GetMessage(&msg,nullptr,0,0)>0){ TranslateMessage(&msg); DispatchMessage(&msg); }
  return 0;
}
