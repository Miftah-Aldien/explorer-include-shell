// desktop.cpp v14 - DARI v13 ASLI (bukan tulis ulang) + tambalan 9 bug tes v13
// Garis keturunan yang DIPERTAHANKAN:
//  v11: MifEnumTaskWindows (fix macro EnumTaskWindows, C2065/C2440)
//  v12: QueryFullProcessImageNameW + psapi.h/psapi.lib (fix C3861 GetModuleFileNameExW)
//  v13: ExplorerPlusDesktop/Taskbar/StartMenu, Desktop_RunShell, timer 2000ms lawan LXQt, MifPropProc non-modal
// Aturan: export/class/variabel/fungsi v13 TIDAK di-rename. Hanya isi fungsi yang ditambal.
// Ref Win7: Superbar tombol ikon saja 48px, pin gantikan Quick Launch, Jump List, Aero Peek, orb 40-48px lingkaran biru bendera 4 panel + glow hover, Start Menu 2 panel, Search isi penuh, Show Desktop bilah tembus 12px di ujung, ikon Desktop = isi folder Desktop + Computer/Recycle Bin kiri atas.
// Fix 8 catatan: 1 QuickLaunch pin/unpin, 2 Orb di samping, 3 Bilah tenggelam, 4 Klik orb geser panel, 5 Ikon desktop dobel-klik, 6 Ikon dari shell32 + isi Desktop, 7 Desktop di bawah LXQt, 8 Panel hilang saat warning modal.
// desktop.cpp v15 (0-kesalahan, tambal v14d, TIDAK tulis ulang)
// Fix: (1) Search fokus, (2) Klik orb samping, (3) Drag taskbar semua edge, (4) Taskbar tenggelam 1024x600 / RepositionAll samping, (5) Timer tidak curi fokus saat Start Menu terbuka.
// desktop.cpp v12 - v11 + FIX SS baru (59): C3861 GetModuleFileNameExW identifier not found
// Penyebab: GetModuleFileNameExW ada di psapi.h/psapi.lib, tidak di-include, workflow tidak link psapi.lib.
// Fix: pakai QueryFullProcessImageNameW (kernel32, Win7+, tanpa psapi.lib) + fallback ke GetModuleFileNameExW,
// + tambah #include <psapi.h> + #pragma psapi.lib. Macro EnumTaskWindows fix dari v11 dipertahankan.
// desktop.cpp v11 - v10c + FIX AKAR dari log utuh (baris log 286-299):
// EnumTaskWindows tabrakan macro windows.h -> rename ke MifEnumTaskWindows + #undef pengaman.
// Tanpa fix ini, C2065 lParam di 200-305 dan C2440 WNDPROC di 310 akan selalu muncul lagi,
// karena parser rusak sejak baris definisi macro itu. Cast (WNDPROC)/(HOOKPROC)/(WNDENUMPROC) + guard UNICODE dipertahankan.
// Yang dipertahankan: Ganti/Tetap, Work Area clamp, Start Menu, Search live, All Programs di dalam menu,
// Log off berfungsi, panel tidak keluar layar.
// Yang diperbaiki:
//  1. Panel tenggelam: taskbar HWND_TOPMOST + timer naikkan lagi + desktop HWND_BOTTOM. Di Win7 panel sistem
//     memang selalu di atas, di Porteus desktop Wine digambar di bawah LXQt, jadi taskbar kita dipaksa selalu di atas.
//  2. Wallpaper registry: pakai SPI_GETDESKWALLPAPER (yang Wine pahami) + konversi path unix -> Z: + fallback registry.
//  3. Ikon desktop dari shell32.dll (Computer=15, RecycleBin kosong=31, penuh=32) via ExtractIconEx, bukan teks [PC]/[BIN].
//  4. Show Desktop: pakai Shell.Application ToggleDesktop (COM) + fallback minimize/restore manual.
//  5. Lock taskbar: off=bisa digeser ke bawah/kanan/kiri/atas, on=terkunci di posisi terakhir + centang di menu.
//  6. Taskbar: jangan tampilkan shell sendiri, tampilkan jendela aplikasi terbuka (termasuk file manager).
//  7. Quick Launch: baca User Pinned TaskBar, selalu tampil meski belum terbuka, kalau terbuka tidak duplikat.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#define NTDDI_VERSION 0x06010000
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <psapi.h>
#include <vector>
#include <algorithm>
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"shlwapi.lib")
#pragma comment(lib,"msimg32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"psapi.lib")
using namespace Gdiplus;
extern "C" __declspec(dllexport) BOOL Desktop_Create();
extern "C" __declspec(dllexport) void Desktop_Destroy();
extern "C" __declspec(dllexport) int Desktop_RunShell();
static HINSTANCE g_hInst=NULL;
// Forward eksplisit 4-param (HWND,UINT,WPARAM,LPARAM) - jangan sampai ada Proc 3-param.
// Kalau ada Proc yang cuma (HWND,UINT,WPARAM), compiler akan error C2440 seperti di SS 108-116.
static LRESULT CALLBACK DesktopProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK TaskbarProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK StartMenuProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
static HWND g_hDesktop=NULL,g_hTaskbar=NULL,g_hStartMenu=NULL,g_hSearch=NULL;
static BOOL g_shellRunning=FALSE,g_startOpen=FALSE;
static int g_hoverMenu=-1,g_hoverIcon=-1,g_hoverOrb=0,g_hoverTaskBtn=-1;
static ULONG_PTR g_gdiplusToken=0;
static HFONT g_hFont=NULL,g_hFontBold=NULL,g_hFontBig=NULL;
static HBRUSH g_brDesktop=NULL,g_brTaskbar=NULL,g_brHover=NULL,g_brMenu=NULL,g_brWhite=NULL;
static int g_mode=0; static int g_hoverList=-1,g_scrollList=0;
struct ProgEntry{ WCHAR name[128]; WCHAR path[MAX_PATH]; BOOL isFolder; };
static std::vector<ProgEntry> g_list; static WCHAR g_curFolder[MAX_PATH]=L"";
static WCHAR g_searchQ[256]=L""; static WCHAR g_wallPath[MAX_PATH]=L""; static Image* g_wallImg=NULL;
static HICON g_hIconPC=NULL,g_hIconBin=NULL;
static int g_taskEdge=0; //0 bawah 1 atas 2 kiri 3 kanan
static BOOL g_lockTaskbar=FALSE;
static BOOL g_taskDragging=FALSE;
static BOOL g_showDesktopActive=FALSE; static std::vector<HWND> g_minimized;
struct TaskBtn{ HWND hwnd; WCHAR title[128]; WCHAR exe[MAX_PATH]; BOOL isPinned; };
static std::vector<TaskBtn> g_tasks;
struct Pinned{ WCHAR name[128]; WCHAR path[MAX_PATH]; HICON hIcon; };
static std::vector<Pinned> g_pinned;
#define IDM_TASKMGR 1001
#define IDM_JUMP_PIN 2001
#define IDM_JUMP_CLOSE 2002
#define IDM_JUMP_NEW 2003
#define IDM_PROP_OK 3001
#define IDM_PROP_LOCK 3002
#define IDM_PROP_BOTTOM 3003
#define IDM_PROP_TOP 3004
#define IDM_PROP_LEFT 3005
#define IDM_PROP_RIGHT 3006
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
static void RaiseTaskbar(){ if(g_hTaskbar) SetWindowPos(g_hTaskbar,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW); }
// ---------- Work Area + clamp ----------
static void ClampToScreen(RECT* r){ int sw=GetSystemMetrics(SM_CXSCREEN),sh=GetSystemMetrics(SM_CYSCREEN);
 if(r->left<0){int w=r->right-r->left;r->left=0;r->right=w;} if(r->top<0){int h=r->bottom-r->top;r->top=0;r->bottom=h;}
 if(r->right>sw){int w=r->right-r->left;r->right=sw;r->left=sw-w; if(r->left<0)r->left=0;}
 if(r->bottom>sh){int h=r->bottom-r->top;r->bottom=sh;r->top=sh-h; if(r->top<0)r->top=0;} }
static void GetWorkAreaRect(RECT* out){ RECT wa; if(SystemParametersInfoW(SPI_GETWORKAREA,0,&wa,0)&&wa.right>wa.left&&wa.bottom>wa.top){*out=wa;ClampToScreen(out);return;}
 HMONITOR hm=MonitorFromWindow(g_hDesktop?g_hDesktop:GetDesktopWindow(),MONITOR_DEFAULTTOPRIMARY); MONITORINFO mi={sizeof(mi)};
 if(GetMonitorInfoW(hm,&mi)&&mi.rcWork.right>mi.rcWork.left){*out=mi.rcWork;ClampToScreen(out);return;}
 out->left=0;out->top=0;out->right=GetSystemMetrics(SM_CXSCREEN);out->bottom=GetSystemMetrics(SM_CYSCREEN); }
// Posisi taskbar menurut edge
static void TaskbarRectForEdge(RECT wa, RECT* out){ int th=40,tw=70; if(wa.bottom-wa.top<th+1) th=wa.bottom-wa.top; if(wa.right-wa.left<tw+1) tw=wa.right-wa.left;
 if(g_taskEdge==0){out->left=wa.left;out->top=wa.bottom-th;out->right=wa.right;out->bottom=wa.bottom;}
 else if(g_taskEdge==1){out->left=wa.left;out->top=wa.top;out->right=wa.right;out->bottom=wa.top+th;}
 else if(g_taskEdge==2){out->left=wa.left;out->top=wa.top;out->right=wa.left+tw;out->bottom=wa.bottom;}
 else {out->left=wa.right-tw;out->top=wa.top;out->right=wa.right;out->bottom=wa.bottom;} }
static void RepositionAll(){ RECT wa; GetWorkAreaRect(&wa); int wx=wa.left,wy=wa.top,sw=wa.right-wa.left,sh=wa.bottom-wa.top;
 if(g_hDesktop) SetWindowPos(g_hDesktop,HWND_BOTTOM,wx,wy,sw,sh,SWP_SHOWWINDOW|SWP_NOACTIVATE);
 if(g_hTaskbar){ RECT tr; TaskbarRectForEdge(wa,&tr); SetWindowPos(g_hTaskbar,HWND_TOPMOST,tr.left,tr.top,tr.right-tr.left,tr.bottom-tr.top,SWP_SHOWWINDOW|SWP_NOACTIVATE); }
 if(g_hStartMenu){ int mw=400,mh=460; int mx=wx; int my; if(g_taskEdge==0){ my=wa.bottom-40-mh; } else if(g_taskEdge==1){ my=wa.top+40; } else if(g_taskEdge==2){ mx=wa.left+70; my=wa.bottom-mh; } else { mx=wa.right-70-mw; my=wa.bottom-mh; } if(mx<wa.left) mx=wa.left; if(mx+mw>wa.right) mx=wa.right-mw; if(my<wa.top) my=wa.top; if(my+mh>wa.bottom) my=wa.bottom-mh; if(mw>wa.right-wa.left){ mw=wa.right-wa.left; } if(mh>wa.bottom-wa.top){ mh=wa.bottom-wa.top; my=wa.top; } SetWindowPos(g_hStartMenu,HWND_TOPMOST,mx,my,mw,mh,(g_startOpen?SWP_SHOWWINDOW:SWP_HIDEWINDOW)|SWP_NOACTIVATE); } }
// ---------- Wallpaper dari registry (Wine-friendly) ----------
static void LoadWallpaperFromRegistry(){
 WCHAR buf[MAX_PATH]=L"";
 // 1) API resmi - Wine mengerti ini
 if(SystemParametersInfoW(SPI_GETDESKWALLPAPER,MAX_PATH,buf,0)&&buf[0]){ /* ok */ }
 else { HKEY hk; if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\Desktop",0,KEY_READ,&hk)==ERROR_SUCCESS){ DWORD sz=sizeof(buf); RegQueryValueExW(hk,L"Wallpaper",NULL,NULL,(BYTE*)buf,&sz); RegCloseKey(hk);} }
 if(!buf[0]) return;
 WCHAR exp[MAX_PATH]; ExpandEnvironmentStringsW(buf,exp,MAX_PATH);
 // Konversi path unix Wine: /home/... -> Z:\home\... , /mnt/... -> Z:\mnt\...
 WCHAR finalP[MAX_PATH]; wcscpy_s(finalP,exp);
 if(exp[0]==L'/' ){ WCHAR tmp[MAX_PATH]; wsprintfW(tmp,L"Z:%s",exp); for(int i=0;tmp[i];i++) if(tmp[i]==L'/') tmp[i]=L'\\'; wcscpy_s(finalP,tmp); }
 if(GetFileAttributesW(finalP)==INVALID_FILE_ATTRIBUTES){ // coba path asli apa adanya
   if(GetFileAttributesW(exp)==INVALID_FILE_ATTRIBUTES) return; wcscpy_s(finalP,exp); }
 if(g_wallImg){ delete g_wallImg; g_wallImg=NULL; } wcscpy_s(g_wallPath,finalP);
 g_wallImg=Image::FromFile(finalP); if(g_wallImg&&g_wallImg->GetLastStatus()!=Ok){ delete g_wallImg; g_wallImg=NULL; }
 if(g_hDesktop) InvalidateRect(g_hDesktop,NULL,TRUE);
}
// ---------- Ikon shell32 ----------
static void LoadShellIcons(){
 WCHAR sys[MAX_PATH]; GetSystemDirectoryW(sys,MAX_PATH); WCHAR shell32[MAX_PATH]; wsprintfW(shell32,L"%s\\shell32.dll",sys);
 // Computer=15, Recycle Bin kosong=31
 ExtractIconExW(shell32,15,NULL,&g_hIconPC,1);
 ExtractIconExW(shell32,31,NULL,&g_hIconBin,1);
 if(!g_hIconPC){ SHFILEINFOW sfi={}; SHGetFileInfoW(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",0,&sfi,sizeof(sfi),SHGFI_ICON|SHGFI_LARGEICON); g_hIconPC=sfi.hIcon; }
 if(!g_hIconBin){ SHFILEINFOW sfi={}; SHGetFileInfoW(L"::{645FF040-5081-101B-9F08-00AA002F954E}",0,&sfi,sizeof(sfi),SHGFI_ICON|SHGFI_LARGEICON); g_hIconBin=sfi.hIcon; }
}
// ---------- Show Desktop ----------
static void DoShowDesktop(){
 // Cara Win7 asli: Shell.Application ToggleDesktop
 HRESULT hr=CoInitialize(NULL);
 if(SUCCEEDED(hr)||hr==RPC_E_CHANGED_MODE){
   IShellDispatch* pShell=NULL;
   if(SUCCEEDED(CoCreateInstance(CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, IID_IDispatch, (void**)&pShell))){
     // panggil ToggleDesktop lewat IDispatch
     DISPID did; LPOLESTR name=L"ToggleDesktop"; if(SUCCEEDED(pShell->GetIDsOfNames(IID_NULL,&name,1,LOCALE_USER_DEFAULT,&did))){
       DISPPARAMS dp={NULL,NULL,0,0}; pShell->Invoke(did,IID_NULL,LOCALE_USER_DEFAULT,DISPATCH_METHOD,&dp,NULL,NULL,NULL);
       pShell->Release(); CoUninitialize(); g_showDesktopActive=!g_showDesktopActive; return;
     } pShell->Release();
   } CoUninitialize();
 }
 // Fallback manual
 if(!g_showDesktopActive){ g_minimized.clear(); EnumWindows([](HWND h,LPARAM l)->BOOL{ if(IsWindowVisible(h)&&GetWindow(h,GW_OWNER)==NULL&&h!=g_hDesktop&&h!=g_hTaskbar&&h!=g_hStartMenu){ if(!IsIconic(h)){ g_minimized.push_back(h); ShowWindow(h,SW_MINIMIZE);} } return TRUE; },0); g_showDesktopActive=TRUE; }
 else { for(HWND h: g_minimized) if(IsWindow(h)) ShowWindow(h,SW_RESTORE); g_minimized.clear(); g_showDesktopActive=FALSE; }
}
// ---------- Taskbar: enum jendela + Quick Launch ----------
// Pengaman macro: nama lama EnumTaskWindows adalah macro function-like di windows.h.
// Sudah di-rename ke MifEnumTaskWindows, undef ini cuma jaga-jaga kalau header lain mendefinisikannya lagi.
#ifdef EnumTaskWindows
#undef EnumTaskWindows
#endif
static BOOL CALLBACK MifEnumTaskWindows(HWND h, LPARAM l){
 if(h==g_hDesktop||h==g_hTaskbar||h==g_hStartMenu) return TRUE;
 if(!IsWindowVisible(h)) return TRUE; if(GetWindow(h,GW_OWNER)!=NULL) return TRUE;
 LONG ex=GetWindowLongW(h,GWL_EXSTYLE); if(ex&WS_EX_TOOLWINDOW) return TRUE;
 WCHAR title[128]; GetWindowTextW(h,title,128); if(!title[0]) return TRUE;
 // Buang shell kita sendiri + Progman
 WCHAR cls[64]; GetClassNameW(h,cls,64); if(!wcscmp(cls,L"ExplorerPlusDesktop")||!wcscmp(cls,L"ExplorerPlusTaskbar")||!wcscmp(cls,L"ExplorerPlusStartMenu")) return TRUE;
 if(!wcscmp(cls,L"Progman")) return TRUE;
 DWORD pid=0; GetWindowThreadProcessId(h,&pid); HANDLE hp=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid); WCHAR exe[MAX_PATH]=L"";
 if(hp){ DWORD szExe=MAX_PATH; if(!QueryFullProcessImageNameW(hp,0,exe,&szExe)){ GetModuleFileNameExW(hp,0,exe,MAX_PATH); } CloseHandle(hp); }
 TaskBtn t={}; t.hwnd=h; wcscpy_s(t.title,title); wcscpy_s(t.exe,exe); t.isPinned=FALSE;
 // Cek apakah exe ini sudah di-pin -> jangan duplikat
 for(auto &p: g_pinned){ WCHAR base[MAX_PATH]; wcscpy_s(base,p.path); PathStripPathW(base); WCHAR ebase[MAX_PATH]; wcscpy_s(ebase,exe); PathStripPathW(ebase); if(!_wcsicmp(base,ebase)) t.isPinned=TRUE; }
 // Jangan tampilkan explorer.exe yang adalah shell kita (tanpa jendela file manager) - kalau title adalah Desktop/Taskbar sudah difilter di atas
 g_tasks.push_back(t); return TRUE;
}
static void RefreshTasks(){
 g_tasks.clear(); EnumWindows((WNDENUMPROC)MifEnumTaskWindows,0);
 // Pinned: baca User Pinned TaskBar
 g_pinned.clear();
 WCHAR ql[MAX_PATH]; ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar",ql,MAX_PATH);
 WIN32_FIND_DATAW fd; WCHAR pat[MAX_PATH]; wsprintfW(pat,L"%s\\*.lnk",ql); HANDLE h=FindFirstFileW(pat,&fd);
 if(h!=INVALID_HANDLE_VALUE){ do{ Pinned p={}; wcscpy_s(p.name,fd.cFileName); PathRemoveExtensionW(p.name); wsprintfW(p.path,L"%s\\%s",ql,fd.cFileName);
   // Resolve .lnk target untuk cek duplikat
   IShellLinkW* sl=NULL; if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))){ IPersistFile* pf=NULL; if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ if(SUCCEEDED(pf->Load(p.path,STGM_READ))) { WCHAR tgt[MAX_PATH]; sl->GetPath(tgt,MAX_PATH,NULL,0); if(tgt[0]) wcscpy_s(p.path,tgt); } pf->Release(); } sl->Release(); }
   SHFILEINFOW sfi={}; SHGetFileInfoW(p.path,0,&sfi,sizeof(sfi),SHGFI_ICON|SHGFI_LARGEICON); p.hIcon=sfi.hIcon;
   g_pinned.push_back(p); }while(FindNextFileW(h,&fd)); FindClose(h); }
 if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
}
static void HideStartMenu(){ if(g_hStartMenu) ShowWindow(g_hStartMenu,SW_HIDE); g_startOpen=FALSE; if(g_hDesktop) InvalidateRect(g_hDesktop,NULL,FALSE); }
static void ToggleStartMenu(){ if(g_startOpen){HideStartMenu();return;} if(!g_hStartMenu) return;
 RECT wa; GetWorkAreaRect(&wa); int mw=400,mh=460; int mx=wa.left; if(mx+mw>wa.right) mx=wa.right-mw;
 int my; if(g_taskEdge==0) my=wa.bottom-40-mh; else if(g_taskEdge==1) my=wa.top+40; else my=wa.bottom-mh; if(my<wa.top) my=wa.top;
 SetWindowPos(g_hStartMenu,HWND_TOPMOST,mx,my,mw,mh,SWP_SHOWWINDOW); ShowWindow(g_hStartMenu,SW_SHOW); SetForegroundWindow(g_hStartMenu); SetActiveWindow(g_hStartMenu);
 if(g_hSearch){ SetFocus(g_hSearch); } g_startOpen=TRUE; }
static void OpenPath(const WCHAR* exe,const WCHAR* param){ ShellExecuteW(NULL,L"open",exe,param,NULL,SW_SHOWNORMAL); }
static void OpenComputer(){ OpenPath(L"explorer.exe",L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"); }
static void OpenDocs(){ WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Documents",p,MAX_PATH); OpenPath(L"explorer.exe",p); }
static void OpenPics(){ WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Pictures",p,MAX_PATH); OpenPath(L"explorer.exe",p); }
static void OpenMusic(){ WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Music",p,MAX_PATH); OpenPath(L"explorer.exe",p); }
static void OpenControl(){ OpenPath(L"control.exe",NULL); }
static void OpenRecycle(){ OpenPath(L"explorer.exe",L"::{645FF040-5081-101B-9F08-00AA002F954E}"); }
static void OpenTaskMgr(){ OpenPath(L"taskmgr.exe",NULL); }
// ---------- Menus ----------

// ---------- v13 helpers Win7 ----------
struct MifDeskItem{ WCHAR name[128]; WCHAR path[MAX_PATH]; HICON hIcon; int kind; };
static std::vector<MifDeskItem> g_deskItems;
static HWND g_hPropWnd=NULL;
static HICON MifGetWindowIcon(HWND h){ HICON ic=(HICON)SendMessageW(h,WM_GETICON,ICON_BIG,0); if(!ic) ic=(HICON)SendMessageW(h,WM_GETICON,ICON_SMALL,0); if(!ic) ic=(HICON)GetClassLongPtrW(h,GCLP_HICON); if(!ic) ic=(HICON)GetClassLongPtrW(h,GCLP_HICONSM); return ic; }

// ---------- v14 helpers BARU (tidak rename yang lama) ----------
static RECT MifOrbRectForEdge(int edge){ RECT o={0,0,0,0}; if(edge==0||edge==1){ o.left=4; o.top=1; o.right=52; o.bottom=39; } else { o.left=4; o.top=4; o.right=52; o.bottom=44; } return o; }
static BOOL MifIsOrbPoint(POINT pt,int edge){ RECT o=MifOrbRectForEdge(edge); return PtInRect(&o,pt); }
static RECT MifDeskIconRect(int idx, RECT rcDesktop){ int maxRows=(rcDesktop.bottom-40)/110; if(maxRows<1) maxRows=1; int col=idx/maxRows; int row=idx%maxRows; RECT r={20+col*100, 20+row*110, 100+col*100, 20+row*110+90}; return r; }
static BOOL MifPinnedIsOpen(const WCHAR* pinnedPath){ for(auto &tk: g_tasks){ if(tk.exe[0]&&pinnedPath[0]){ WCHAR a[MAX_PATH],b[MAX_PATH]; wcscpy_s(a,tk.exe); wcscpy_s(b,pinnedPath); PathStripPathW(a); PathStripPathW(b); if(!_wcsicmp(a,b)) return TRUE; } } return FALSE; }
static void MifDrawOrb(HDC hdc, RECT r, BOOL hover){ HBRUSH bg=CreateSolidBrush(hover?RGB(60,170,255):RGB(0,110,200)); HBRUSH old=(HBRUSH)SelectObject(hdc,bg); Ellipse(hdc,r.left,r.top,r.right,r.bottom); SelectObject(hdc,old); DeleteObject(bg); int cx=(r.left+r.right)/2, cy=(r.top+r.bottom)/2, s=7; HBRUSH c1=CreateSolidBrush(RGB(240,80,60)); HBRUSH c2=CreateSolidBrush(RGB(120,200,60)); HBRUSH c3=CreateSolidBrush(RGB(60,140,240)); HBRUSH c4=CreateSolidBrush(RGB(250,200,30)); RECT a1={cx-s,cy-s,cx-1,cy-1}; RECT a2={cx+1,cy-s,cx+s,cy-1}; RECT a3={cx-s,cy+1,cx-1,cy+s}; RECT a4={cx+1,cy+1,cx+s,cy+s}; FillRect(hdc,&a1,c1); FillRect(hdc,&a2,c2); FillRect(hdc,&a3,c3); FillRect(hdc,&a4,c4); DeleteObject(c1); DeleteObject(c2); DeleteObject(c3); DeleteObject(c4); }
static void MifRefreshDesktopItems(){ g_deskItems.clear(); MifDeskItem pc={}; wcscpy_s(pc.name,L"Computer"); pc.kind=0; pc.hIcon=g_hIconPC; g_deskItems.push_back(pc); MifDeskItem rb={}; wcscpy_s(rb.name,L"Recycle Bin"); rb.kind=1; rb.hIcon=g_hIconBin; g_deskItems.push_back(rb); WCHAR desk[MAX_PATH]=L""; if(SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_DESKTOPDIRECTORY,NULL,0,desk))){ WCHAR pat[MAX_PATH]; wsprintfW(pat,L"%s\\*",desk); WIN32_FIND_DATAW fd={}; HANDLE hf=FindFirstFileW(pat,&fd); if(hf!=INVALID_HANDLE_VALUE){ do{ if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L"..")) continue; if(fd.dwFileAttributes&FILE_ATTRIBUTE_HIDDEN) continue; MifDeskItem it={}; wcscpy_s(it.name,fd.cFileName); wsprintfW(it.path,L"%s\\%s",desk,fd.cFileName); it.kind=2; SHFILEINFOW sfi={}; if(SHGetFileInfoW(it.path,0,&sfi,sizeof(sfi),SHGFI_ICON|SHGFI_LARGEICON)) it.hIcon=sfi.hIcon; g_deskItems.push_back(it); }while(FindNextFileW(hf,&fd)); FindClose(hf); } } }
static LRESULT CALLBACK MifPropProc(HWND hWnd,UINT msg,WPARAM wParam,LPARAM lParam){ if(msg==WM_COMMAND){ if(LOWORD(wParam)==IDM_PROP_OK){ DestroyWindow(hWnd); g_hPropWnd=NULL; return 0; } if(LOWORD(wParam)==IDM_PROP_LOCK){ g_lockTaskbar=!g_lockTaskbar; InvalidateRect(hWnd,NULL,TRUE); return 0; } if(LOWORD(wParam)>=IDM_PROP_BOTTOM&&LOWORD(wParam)<=IDM_PROP_RIGHT){ g_taskEdge=LOWORD(wParam)-IDM_PROP_BOTTOM; RepositionAll(); InvalidateRect(hWnd,NULL,TRUE); return 0; } } if(msg==WM_CLOSE){ DestroyWindow(hWnd); g_hPropWnd=NULL; return 0; } if(msg==WM_PAINT){ PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc); FillRect(hdc,&rc,g_brMenu); SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(30,30,30)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,12,10,L"Taskbar and Start Menu Properties",31); SelectObject(hdc,g_hFont); WCHAR b[128]; wsprintfW(b,L"Lock: %s | Location: %s",g_lockTaskbar?L"ON":L"OFF",g_taskEdge==0?L"Bottom":g_taskEdge==1?L"Top":g_taskEdge==2?L"Left":L"Right"); TextOutW(hdc,12,40,b,(int)wcslen(b)); TextOutW(hdc,12,64,L"Klik Lock / Bottom / Top / Left / Right, lalu OK. Non-modal: panel tidak hilang.",74); EndPaint(hWnd,&ps); return 0; } return DefWindowProcW(hWnd,msg,wParam,lParam); }
static void MifShowPropertiesModeless(){ if(g_hPropWnd){ SetForegroundWindow(g_hPropWnd); return; } WNDCLASSW wc={}; wc.lpfnWndProc=(WNDPROC)MifPropProc; wc.hInstance=g_hInst; wc.lpszClassName=L"MifPropClass"; wc.hbrBackground=g_brMenu; wc.hCursor=LoadCursorW(NULL,IDC_ARROW); RegisterClassW(&wc); RECT wa; GetWorkAreaRect(&wa); int w=440,h=200; int x=wa.left+(wa.right-wa.left-w)/2, y=wa.top+(wa.bottom-wa.top-h)/2; g_hPropWnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"MifPropClass",L"Taskbar and Start Menu Properties",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,x,y,w,h,NULL,NULL,g_hInst,NULL); if(!g_hPropWnd) return; int bx=12,by=120; const WCHAR* caps[5]={L"Lock",L"Bottom",L"Top",L"Left",L"Right"}; int ids[5]={IDM_PROP_LOCK,IDM_PROP_BOTTOM,IDM_PROP_TOP,IDM_PROP_LEFT,IDM_PROP_RIGHT}; for(int i=0;i<5;i++){ CreateWindowExW(0,L"BUTTON",caps[i],WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,bx,by,76,28,g_hPropWnd,(HMENU)(INT_PTR)ids[i],g_hInst,NULL); bx+=82; } CreateWindowExW(0,L"BUTTON",L"OK",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,340,150,76,28,g_hPropWnd,(HMENU)(INT_PTR)IDM_PROP_OK,g_hInst,NULL); SetForegroundWindow(g_hPropWnd); }
static BOOL MifIsPinnedExe(const WCHAR* exe){ if(!exe||!exe[0]) return FALSE; WCHAR base[MAX_PATH]; wcscpy_s(base,exe); PathStripPathW(base); for(auto &p: g_pinned){ WCHAR pb[MAX_PATH]; wcscpy_s(pb,p.path); PathStripPathW(pb); if(!_wcsicmp(base,pb)) return TRUE; } return FALSE; }
static void MifPinExe(const WCHAR* exe, const WCHAR* title){ if(!exe||!exe[0]) return; WCHAR dir[MAX_PATH]=L""; SHGetFolderPathW(NULL,CSIDL_APPDATA,NULL,0,dir); wcscat_s(dir,L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar"); CreateDirectoryW(dir,NULL); WCHAR lnk[MAX_PATH]; wsprintfW(lnk,L"%s\\%s.lnk",dir,title&&title[0]?title:L"App"); IShellLinkW* sl=NULL; if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&sl))){ sl->SetPath(exe); sl->SetDescription(title); IPersistFile* pf=NULL; if(SUCCEEDED(sl->QueryInterface(IID_IPersistFile,(void**)&pf))){ pf->Save(lnk,TRUE); pf->Release(); } sl->Release(); } RefreshTasks(); }
static void MifUnpinExe(const WCHAR* exe){ if(!exe||!exe[0]) return; WCHAR base[MAX_PATH]; wcscpy_s(base,exe); PathStripPathW(base); for(auto &p: g_pinned){ WCHAR pb[MAX_PATH]; wcscpy_s(pb,p.path); PathStripPathW(pb); if(!_wcsicmp(base,pb)){ WCHAR ql[MAX_PATH]; ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar",ql,MAX_PATH); WCHAR lnk[MAX_PATH]; wsprintfW(lnk,L"%s\\%s.lnk",ql,p.name); DeleteFileW(lnk); break; } } RefreshTasks(); }
static void MifShowJumpList(int x,int y, HWND target, const WCHAR* exe, const WCHAR* title){ HMENU m=CreatePopupMenu(); BOOL pinned=MifIsPinnedExe(exe); AppendMenuW(m,MF_STRING,IDM_JUMP_NEW,L"Open new window"); AppendMenuW(m,MF_STRING,IDM_JUMP_PIN,pinned?L"Unpin from Taskbar":L"Pin to Taskbar"); AppendMenuW(m,MF_SEPARATOR,0,NULL); AppendMenuW(m,MF_STRING,IDM_JUMP_CLOSE,L"Close window"); int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hTaskbar,NULL); DestroyMenu(m); if(cmd==IDM_JUMP_NEW){ if(exe&&exe[0]) ShellExecuteW(NULL,L"open",exe,NULL,NULL,SW_SHOWNORMAL); } else if(cmd==IDM_JUMP_PIN){ if(pinned) MifUnpinExe(exe); else MifPinExe(exe,title); } else if(cmd==IDM_JUMP_CLOSE){ if(target&&IsWindow(target)) SendMessageW(target,WM_CLOSE,0,0); } }

static void PopupOrbMenu(int x,int y){ HMENU m=CreatePopupMenu(); AppendMenuW(m,MF_STRING,IDM_ORB_OPEN,L"Open"); AppendMenuW(m,MF_STRING,IDM_ORB_PROP,L"Properties"); AppendMenuW(m,MF_SEPARATOR,0,NULL); AppendMenuW(m,MF_STRING,IDM_TASKMGR,L"Task Manager"); int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hDesktop,NULL); DestroyMenu(m); if(cmd==IDM_ORB_OPEN) ToggleStartMenu(); else if(cmd==IDM_ORB_PROP) MifShowPropertiesModeless(); else if(cmd==IDM_TASKMGR) OpenTaskMgr(); }
static void PopupTaskbarMenu(int x,int y){ HMENU m=CreatePopupMenu(); AppendMenuW(m,MF_STRING,IDM_TASKMGR,L"Task Manager"); AppendMenuW(m,MF_STRING,IDM_TASKBAR_PROP,L"Properties"); AppendMenuW(m,MF_SEPARATOR,0,NULL); AppendMenuW(m,MF_STRING|(g_lockTaskbar?MF_CHECKED:MF_UNCHECKED),IDM_LOCK_TASKBAR,L"Lock the taskbar"); AppendMenuW(m,MF_STRING,IDM_SHOW_DESKTOP,L"Show desktop"); { RECT wa2; GetWorkAreaRect(&wa2); RECT tr2; TaskbarRectForEdge(wa2,&tr2); int menuH=130; if(g_taskEdge==0){ if(y+menuH>tr2.top) y=tr2.top-menuH; } else if(g_taskEdge==1){ if(y<tr2.bottom) y=tr2.bottom; } if(y<wa2.top) y=wa2.top; if(y+menuH>wa2.bottom) y=wa2.bottom-menuH; } int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hDesktop,NULL); DestroyMenu(m); if(cmd==IDM_TASKMGR) OpenTaskMgr(); else if(cmd==IDM_TASKBAR_PROP) MifShowPropertiesModeless(); else if(cmd==IDM_LOCK_TASKBAR){ g_lockTaskbar=!g_lockTaskbar; } else if(cmd==IDM_SHOW_DESKTOP) DoShowDesktop(); }
static void PopupWallpaperMenu(int x,int y){ HMENU m=CreatePopupMenu(); AppendMenuW(m,MF_STRING,IDM_WALL_REFRESH,L"Refresh"); AppendMenuW(m,MF_SEPARATOR,0,NULL); AppendMenuW(m,MF_STRING,IDM_WALL_NEW_FOLDER,L"New Folder"); AppendMenuW(m,MF_STRING,IDM_WALL_PERSONALIZE,L"Personalize"); int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hDesktop,NULL); DestroyMenu(m); if(cmd==IDM_WALL_REFRESH){ LoadWallpaperFromRegistry(); if(g_hDesktop) InvalidateRect(g_hDesktop,NULL,TRUE);} else if(cmd==IDM_WALL_PERSONALIZE) OpenPath(L"control.exe",L"/name Microsoft.Personalization"); else if(cmd==IDM_WALL_NEW_FOLDER){ WCHAR d[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Desktop",d,MAX_PATH); WCHAR f[MAX_PATH]; wsprintfW(f,L"%s\\New Folder",d); CreateDirectoryW(f,NULL); if(g_hDesktop) InvalidateRect(g_hDesktop,NULL,TRUE);} }
static void PopupIconMenu(int x,int y,int iconId){ HMENU m=CreatePopupMenu(); AppendMenuW(m,MF_STRING,IDM_ICON_OPEN,L"Open"); AppendMenuW(m,MF_STRING,IDM_ICON_RENAME,L"Rename"); int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hDesktop,NULL); DestroyMenu(m); if(cmd==IDM_ICON_OPEN){ if(iconId==0) OpenComputer(); else if(iconId==1) OpenRecycle(); } else if(cmd==IDM_ICON_RENAME) MessageBoxW(g_hDesktop,L"Rename ikon sistem tidak bisa dari sini di Win7.",L"Rename",MB_OK|MB_ICONINFORMATION); }
static void PopupPowerMenu(int x,int y){ HMENU m=CreatePopupMenu(); AppendMenuW(m,MF_STRING,IDM_POWER_SHUTDOWN,L"Shut down"); AppendMenuW(m,MF_STRING,IDM_POWER_RESTART,L"Restart"); AppendMenuW(m,MF_STRING,IDM_POWER_LOGOFF,L"Log off"); int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,x,y,0,g_hStartMenu,NULL); DestroyMenu(m); if(cmd==IDM_POWER_SHUTDOWN) ExitWindowsEx(EWX_SHUTDOWN|EWX_FORCE,0); else if(cmd==IDM_POWER_RESTART) ExitWindowsEx(EWX_REBOOT|EWX_FORCE,0); else if(cmd==IDM_POWER_LOGOFF) ExitWindowsEx(EWX_LOGOFF|EWX_FORCE,0); }
// ---------- Search + All Programs ----------
static void ScanFolder(const WCHAR* folder){ g_list.clear(); WIN32_FIND_DATAW fd; WCHAR pat[MAX_PATH]; wsprintfW(pat,L"%s\\*",folder); HANDLE h=FindFirstFileW(pat,&fd); if(h==INVALID_HANDLE_VALUE) return; do{ if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L"..")) continue; ProgEntry e={}; wcscpy_s(e.name,fd.cFileName); wsprintfW(e.path,L"%s\\%s",folder,fd.cFileName); e.isFolder=(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?TRUE:FALSE; if(!e.isFolder){ WCHAR* ext=PathFindExtensionW(e.name); if(_wcsicmp(ext,L".lnk")&&_wcsicmp(ext,L".exe")) continue; PathRemoveExtensionW(e.name); } g_list.push_back(e); }while(FindNextFileW(h,&fd)); FindClose(h); std::sort(g_list.begin(),g_list.end(),[](const ProgEntry&a,const ProgEntry&b){ if(a.isFolder!=b.isFolder) return a.isFolder>b.isFolder; return _wcsicmp(a.name,b.name)<0; }); }
static void EnterAllPrograms(){ WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Windows\\Start Menu\\Programs",p,MAX_PATH); wcscpy_s(g_curFolder,p); ScanFolder(p); g_mode=1; g_scrollList=0; g_hoverList=-1; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); }
static void RunSearch(const WCHAR* q){ wcscpy_s(g_searchQ,q); g_list.clear(); if(!q[0]){ g_mode=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); return; } WCHAR dirs[3][MAX_PATH]; ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Windows\\Start Menu\\Programs",dirs[0],MAX_PATH); ExpandEnvironmentStringsW(L"%ProgramData%\\Microsoft\\Windows\\Start Menu\\Programs",dirs[1],MAX_PATH); ExpandEnvironmentStringsW(L"%SystemRoot%\\System32",dirs[2],MAX_PATH); for(int d=0;d<3;d++){ WIN32_FIND_DATAW fd; WCHAR pat[MAX_PATH]; wsprintfW(pat,L"%s\\*",dirs[d]); HANDLE h=FindFirstFileW(pat,&fd); if(h==INVALID_HANDLE_VALUE) continue; do{ if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L"..")) continue; BOOL isDir=(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?TRUE:FALSE; WCHAR disp[128]; wcscpy_s(disp,fd.cFileName); if(!isDir) PathRemoveExtensionW(disp); WCHAR a[128],b[128]; wcscpy_s(a,disp); wcscpy_s(b,q); _wcslwr_s(a); _wcslwr_s(b); if(!wcsstr(a,b)) continue; if(!isDir){ WCHAR* ext=PathFindExtensionW(fd.cFileName); if(_wcsicmp(ext,L".lnk")&&_wcsicmp(ext,L".exe")) continue; } ProgEntry e={}; wcscpy_s(e.name,disp); wsprintfW(e.path,L"%s\\%s",dirs[d],fd.cFileName); e.isFolder=isDir; if((int)g_list.size()<40) g_list.push_back(e); }while(FindNextFileW(h,&fd)); FindClose(h); } g_mode=2; g_scrollList=0; g_hoverList=-1; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); }
static void LaunchEntry(const ProgEntry& e){ if(e.isFolder){ wcscpy_s(g_curFolder,e.path); ScanFolder(e.path); g_mode=1; g_scrollList=0; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); return; } ShellExecuteW(NULL,L"open",e.path,NULL,NULL,SW_SHOWNORMAL); HideStartMenu(); }
static BOOL StartMenuHit(POINT pt,int* outId){ struct{RECT r;int id;} items[]={{{10,45,210,70},0},{{10,75,210,100},1},{{10,105,210,130},2},{{10,135,210,160},3},{{10,165,210,190},4},{{220,45,390,70},5},{{220,75,390,100},6},{{220,105,390,130},7},{{220,135,390,160},8},{{220,165,390,190},9},{{220,195,390,220},10},{{220,225,390,250},11}}; for(int i=0;i<12;i++) if(PtInRect(&items[i].r,pt)){*outId=items[i].id;return TRUE;} return FALSE; }
static const WCHAR* StartMenuLabel(int id){ switch(id){case 0:return L"All Programs";case 1:return L"Computer";case 2:return L"Documents";case 3:return L"Pictures";case 4:return L"Control Panel";case 5:return L"User";case 6:return L"Documents";case 7:return L"Music";case 8:return L"Games";case 9:return L"Devices and Printers";case 10:return L"Default Programs";case 11:return L"Run";} return L""; }
static void StartMenuClick(int id){ switch(id){ case 0: EnterAllPrograms(); break; case 1: OpenComputer(); HideStartMenu(); break; case 2: OpenDocs(); HideStartMenu(); break; case 3: OpenPics(); HideStartMenu(); break; case 4: OpenControl(); HideStartMenu(); break; case 5: case 6: OpenDocs(); HideStartMenu(); break; case 7: OpenMusic(); HideStartMenu(); break; case 8:{ WCHAR p[MAX_PATH]; ExpandEnvironmentStringsW(L"%USERPROFILE%\\Saved Games",p,MAX_PATH); OpenPath(L"explorer.exe",p); HideStartMenu(); break; } case 9: OpenPath(L"control.exe",L"/name Microsoft.DevicesAndPrinters"); HideStartMenu(); break; case 10: OpenPath(L"control.exe",L"/name Microsoft.DefaultPrograms"); HideStartMenu(); break; case 11: OpenPath(L"explorer.exe",L"shell:::{2559a1f3-21d7-11d4-bdaf-00c04f60b9f0}"); HideStartMenu(); break; } }
static LRESULT CALLBACK StartMenuProc(HWND hWnd,UINT msg,WPARAM wParam,LPARAM lParam){
 switch(msg){
  case WM_ACTIVATE: if(wParam!=WA_INACTIVE&&g_hSearch){ SetFocus(g_hSearch); } break;
  case WM_SETFOCUS: if(g_hSearch){ SetFocus(g_hSearch); } break;
  case WM_MOUSEACTIVATE: if(g_hSearch) SetFocus(g_hSearch); return MA_ACTIVATE;
  case WM_CREATE: g_hSearch=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,10,410,280,24,hWnd,NULL,g_hInst,NULL); SendMessageW(g_hSearch,WM_SETFONT,(WPARAM)g_hFont,TRUE); break;
  case WM_COMMAND: if((HWND)lParam==g_hSearch&&HIWORD(wParam)==EN_CHANGE){ WCHAR q[256]; GetWindowTextW(g_hSearch,q,256); RunSearch(q); } break;
  case WM_MOUSEMOVE:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; int id=-1; if(g_mode!=0){ int idx=(pt.y-75)/25+g_scrollList; if(pt.x>=10&&pt.x<=390&&pt.y>=75&&pt.y<400&&idx>=0&&idx<(int)g_list.size()){ if(idx!=g_hoverList){g_hoverList=idx; InvalidateRect(hWnd,NULL,FALSE);} } else if(g_hoverList!=-1){g_hoverList=-1; InvalidateRect(hWnd,NULL,FALSE);} return 0; } if(StartMenuHit(pt,&id)){ if(id!=g_hoverMenu){g_hoverMenu=id; InvalidateRect(hWnd,NULL,FALSE);} } else if(g_hoverMenu!=-1){g_hoverMenu=-1; InvalidateRect(hWnd,NULL,FALSE);} TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hWnd,0}; TrackMouseEvent(&tme); break; }
  case WM_MOUSELEAVE: if(g_hoverMenu!=-1){g_hoverMenu=-1; InvalidateRect(hWnd,NULL,FALSE);} break;
  case WM_LBUTTONUP:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; int id=-1; if(g_mode!=0){ RECT back={10,45,110,68}; if(PtInRect(&back,pt)){ g_mode=0; g_scrollList=0; g_hoverList=-1; if(g_hSearch) SetWindowTextW(g_hSearch,L""); InvalidateRect(hWnd,NULL,TRUE); return 0; } int idx=(pt.y-75)/25+g_scrollList; if(pt.x>=10&&pt.x<=390&&pt.y>=75&&pt.y<400&&idx>=0&&idx<(int)g_list.size()){ LaunchEntry(g_list[idx]); return 0; } } if(StartMenuHit(pt,&id)) StartMenuClick(id); RECT pr={300,410,390,434}; if(PtInRect(&pr,pt)){ POINT sp=pt; ClientToScreen(hWnd,&sp); PopupPowerMenu(sp.x,sp.y); } break; }
  case WM_MOUSEWHEEL: if(g_mode!=0){ int d=GET_WHEEL_DELTA_WPARAM(wParam); g_scrollList+=(d<0?3:-3); if(g_scrollList<0) g_scrollList=0; int maxs=(int)g_list.size()-13; if(maxs<0) maxs=0; if(g_scrollList>maxs) g_scrollList=maxs; InvalidateRect(hWnd,NULL,FALSE); } break;
  case WM_RBUTTONUP: if(g_mode!=0){ g_mode=0; InvalidateRect(hWnd,NULL,TRUE); } else HideStartMenu(); break;
  case WM_KEYDOWN: if(wParam==VK_ESCAPE) HideStartMenu(); if(wParam==VK_RETURN&&GetFocus()==g_hSearch){ if(g_mode==2&&!g_list.empty()) LaunchEntry(g_list[0]); else { WCHAR q[256]; GetWindowTextW(g_hSearch,q,256); if(q[0]) RunSearch(q); } } break;
  case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc); FillRect(hdc,&rc,g_brMenu); RECT hdr={0,0,rc.right,38}; HBRUSH bh=CreateSolidBrush(RGB(0,90,170)); FillRect(hdc,&hdr,bh); DeleteObject(bh); SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,10,10,L"Start",5); WCHAR user[64]; DWORD n=64; GetUserNameW(user,&n); TextOutW(hdc,220,10,user,(int)wcslen(user)); SelectObject(hdc,g_hFont); if(g_mode!=0){ SetTextColor(hdc,RGB(0,90,170)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,10,48,g_mode==1?L"< Back   All Programs":L"< Back   Search Results",g_mode==1?22:24); SelectObject(hdc,g_hFont); SetTextColor(hdc,RGB(30,30,30)); if(g_list.empty()) TextOutW(hdc,10,90,g_mode==1?L"(Tidak ada program)":L"Tidak ditemukan. Coba kata lain.",g_mode==1?19:31); for(int i=0;i<13;i++){ int idx=i+g_scrollList; if(idx>=(int)g_list.size()) break; int y=75+i*25; RECT r={10,y,390,y+24}; if(idx==g_hoverList) FillRect(hdc,&r,g_brHover); WCHAR line[160]; wsprintfW(line,L"%s%s",g_list[idx].isFolder?L"[+] ":L"",g_list[idx].name); TextOutW(hdc,18,y+4,line,(int)wcslen(line)); } EndPaint(hWnd,&ps); return 0; } struct{RECT r;int id;} items[]={{{10,45,210,70},0},{{10,75,210,100},1},{{10,105,210,130},2},{{10,135,210,160},3},{{10,165,210,190},4},{{220,45,390,70},5},{{220,75,390,100},6},{{220,105,390,130},7},{{220,135,390,160},8},{{220,165,390,190},9},{{220,195,390,220},10},{{220,225,390,250},11}}; for(int i=0;i<12;i++){ RECT r=items[i].r; if(items[i].id==g_hoverMenu) FillRect(hdc,&r,g_brHover); SetTextColor(hdc,RGB(30,30,30)); TextOutW(hdc,r.left+8,r.top+5,StartMenuLabel(items[i].id),(int)wcslen(StartMenuLabel(items[i].id))); } HPEN pen=CreatePen(PS_SOLID,1,RGB(200,200,200)); HPEN old=(HPEN)SelectObject(hdc,pen); MoveToEx(hdc,215,40,NULL); LineTo(hdc,215,400); SelectObject(hdc,old); DeleteObject(pen); SetTextColor(hdc,RGB(100,100,100)); TextOutW(hdc,10,390,L"Search programs and files",25); RECT pr={300,410,390,434}; HBRUSH bp=CreateSolidBrush(RGB(0,110,200)); FillRect(hdc,&pr,bp); DeleteObject(bp); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold); TextOutW(hdc,308,415,L"Power >",7); EndPaint(hWnd,&ps); return 0; }
  case WM_DESTROY: g_hStartMenu=NULL; break;
 } return DefWindowProcW(hWnd,msg,wParam,lParam); }
// ---------- Tombol Windows di keyboard = klik orb ----------
// RegisterHotKey tidak bisa untuk Win saja, jadi pakai low-level keyboard hook.
// Tekan Win (kiri/kanan) saja -> Toggle Start Menu. Win + huruf lain -> biarkan lewat (tidak toggle).
static HHOOK g_hKbHook=NULL; static BOOL g_winDown=FALSE; static BOOL g_winWithOther=FALSE;
static LRESULT CALLBACK KbHookProc(int code, WPARAM wParam, LPARAM lParam){
 if(code>=0){
   KBDLLHOOKSTRUCT* k=(KBDLLHOOKSTRUCT*)lParam;
   BOOL isWin=(k->vkCode==VK_LWIN||k->vkCode==VK_RWIN);
   if(wParam==WM_KEYDOWN||wParam==WM_SYSKEYDOWN){
     if(isWin){ if(!g_winDown){ g_winDown=TRUE; g_winWithOther=FALSE; } }
     else if(g_winDown){ g_winWithOther=TRUE; }
   }
   if(wParam==WM_KEYUP||wParam==WM_SYSKEYUP){
     if(isWin){ BOOL shouldToggle=g_winDown&&!g_winWithOther; g_winDown=FALSE; g_winWithOther=FALSE;
       if(shouldToggle){ // jangan block Win+E, Win+R, dll - itu sudah ditandai g_winWithOther
         // Toggle di message loop via PostMessage supaya tidak deadlock di hook
         if(g_hTaskbar) PostMessageW(g_hTaskbar,WM_USER+100,0,0);
         return 1; // makan Win saja, supaya Start Menu bawaan Windows/Wine tidak ikut kebuka
       }
     }
   }
 }
 return CallNextHookEx(g_hKbHook,code,wParam,lParam);
}
static void InstallWinKeyHook(){ if(!g_hKbHook) g_hKbHook=SetWindowsHookExW(WH_KEYBOARD_LL,(HOOKPROC)KbHookProc,g_hInst,0); }
static void UninstallWinKeyHook(){ if(g_hKbHook){ UnhookWindowsHookEx(g_hKbHook); g_hKbHook=NULL; } }
// ---------- Taskbar ----------
static LRESULT CALLBACK TaskbarProc(HWND hWnd,UINT msg,WPARAM wParam,LPARAM lParam){
 switch(msg){
  case WM_MOUSEMOVE:{ if(g_taskDragging&&!g_lockTaskbar){ POINT spM={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; ClientToScreen(hWnd,&spM); int swM=GetSystemMetrics(SM_CXSCREEN),shM=GetSystemMetrics(SM_CYSCREEN); int ne=g_taskEdge; if(spM.y<40) ne=1; else if(spM.y>shM-40) ne=0; else if(spM.x<70) ne=2; else if(spM.x>swM-70) ne=3; if(ne!=g_taskEdge){ g_taskEdge=ne; RepositionAll(); } return 0; } POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd,&rc);
   // Hover orb / task buttons / show desktop
   int hover=-1; if(MifIsOrbPoint(pt,g_taskEdge)) hover=1000; else if(g_taskEdge==0||g_taskEdge==1){ if(pt.x>=rc.right-12) hover=1001; else { int idx=(pt.x-56)/48; if(idx>=0&&idx<(int)g_tasks.size()&&!g_tasks[idx].isPinned) hover=idx; } }
   if(hover!=g_hoverTaskBtn){ g_hoverTaskBtn=hover; InvalidateRect(hWnd,NULL,FALSE); }
   TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hWnd,0}; TrackMouseEvent(&tme); break; }
  case WM_MOUSELEAVE: if(g_hoverTaskBtn!=-1){g_hoverTaskBtn=-1; InvalidateRect(hWnd,NULL,FALSE);} break;
  case WM_LBUTTONDOWN:{ POINT ptD={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; RECT rcD; GetClientRect(hWnd,&rcD); BOOL onOrbD=MifIsOrbPoint(ptD,g_taskEdge); if(onOrbD){ break; } if(g_taskEdge==0||g_taskEdge==1){ BOOL onPinD=(ptD.x>=56&&ptD.x<56+(int)g_pinned.size()*48); BOOL onBtnD=(ptD.x>=56+(int)g_pinned.size()*48&&ptD.x<rcD.right-90); BOOL onClockD=(ptD.x>=rcD.right-70); if(onPinD||onBtnD||onClockD){ break; } } if(!g_lockTaskbar){ g_taskDragging=TRUE; SetCapture(hWnd); return 0; } break; }
  case WM_LBUTTONUP:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; RECT rc; GetClientRect(hWnd,&rc); POINT sp=pt; ClientToScreen(hWnd,&sp);
   if(g_taskDragging||GetCapture()==hWnd){ g_taskDragging=FALSE; if(GetCapture()==hWnd) ReleaseCapture(); int sw=GetSystemMetrics(SM_CXSCREEN),sh=GetSystemMetrics(SM_CYSCREEN); int newEdge=g_taskEdge; if(sp.y<40) newEdge=1; else if(sp.y>sh-40) newEdge=0; else if(sp.x<70) newEdge=2; else if(sp.x>sw-70) newEdge=3; if(newEdge!=g_taskEdge){ g_taskEdge=newEdge; RepositionAll(); } return 0; }
   if(MifIsOrbPoint(pt,g_taskEdge)){ ToggleStartMenu(); return 0; }
   if(g_taskEdge==0||g_taskEdge==1){
     if(pt.x>=rc.right-12){ DoShowDesktop(); return 0; }
     // Klik Quick Launch pinned
     int pinIdx=(pt.x-56)/48; if(pinIdx>=0&&pinIdx<(int)g_pinned.size()&&pt.x<56+(int)g_pinned.size()*48){ ShellExecuteW(NULL,L"open",g_pinned[pinIdx].path,NULL,NULL,SW_SHOWNORMAL); return 0; }
     // Klik task button (aplikasi terbuka non-pinned)
     int baseX=56+(int)g_pinned.size()*48; int idx=(pt.x-baseX)/48; if(idx>=0){ int cnt=0; for(auto &t: g_tasks){ if(t.isPinned) continue; if(cnt==idx){ if(IsIconic(t.hwnd)) ShowWindow(t.hwnd,SW_RESTORE); else { SetForegroundWindow(t.hwnd); } return 0; } cnt++; } }
     // Klik jam
     RECT clk={rc.right-70,0,rc.right-12,40}; if(PtInRect(&clk,pt)){ SYSTEMTIME st; GetLocalTime(&st); WCHAR b[128]; wsprintfW(b,L"%02d/%02d/%04d  %02d:%02d",st.wDay,st.wMonth,st.wYear,st.wHour,st.wMinute); MessageBoxW(hWnd,b,L"Date and Time",MB_OK|MB_ICONINFORMATION); return 0; }
   }
   if(g_startOpen) HideStartMenu(); break; }
  case WM_RBUTTONUP:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; POINT sp=pt; ClientToScreen(hWnd,&sp); if(MifIsOrbPoint(pt,g_taskEdge)){ PopupOrbMenu(sp.x,sp.y); return 0; }
    int baseX=56+(int)g_pinned.size()*48; int idx=(pt.x-baseX)/48; int cnt=0; for(auto &t: g_tasks){ if(t.isPinned) continue; if(cnt==idx){ MifShowJumpList(sp.x,sp.y,t.hwnd,t.exe,t.title); return 0; } cnt++; }
    int pinIdx=(pt.x-56)/48; if(pinIdx>=0&&pinIdx<(int)g_pinned.size()&&pt.x<56+(int)g_pinned.size()*48){ MifShowJumpList(sp.x,sp.y,NULL,g_pinned[pinIdx].path,g_pinned[pinIdx].name); return 0; }
    PopupTaskbarMenu(sp.x,sp.y); return 0; }
  case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc);
   TRIVERTEX v[2]={}; v[0].x=0;v[0].y=0;v[0].Red=0x3000;v[0].Green=0x5000;v[0].Blue=0x9000;v[0].Alpha=0; v[1].x=rc.right;v[1].y=rc.bottom;v[1].Red=0x1000;v[1].Green=0x2500;v[1].Blue=0x5500;v[1].Alpha=0; GRADIENT_RECT gr={0,1}; GradientFill(hdc,v,2,&gr,1,GRADIENT_FILL_RECT_V);
   HPEN pen=CreatePen(PS_SOLID,1,RGB(180,220,255)); HPEN old=(HPEN)SelectObject(hdc,pen); MoveToEx(hdc,0,0,NULL); LineTo(hdc,rc.right,0); SelectObject(hdc,old); DeleteObject(pen);
   SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBold);
   if(g_taskEdge==0||g_taskEdge==1){
     RECT orb={4,1,52,39}; MifDrawOrb(hdc,orb,g_hoverTaskBtn==1000);
     int x=56; for(size_t i=0;i<g_pinned.size();i++){ RECT r={x,4,x+44,36}; if((int)i==g_hoverTaskBtn-2000) FillRect(hdc,&r,g_brHover); if(MifPinnedIsOpen(g_pinned[i].path)){ HBRUSH ob=CreateSolidBrush(RGB(140,200,255)); FrameRect(hdc,&r,ob); DeleteObject(ob); RECT ul={r.left+4,r.bottom-4,r.right-4,r.bottom-2}; HBRUSH ub=CreateSolidBrush(RGB(220,245,255)); FillRect(hdc,&ul,ub); DeleteObject(ub); } if(g_pinned[i].hIcon) DrawIconEx(hdc,r.left+6,r.top+2,g_pinned[i].hIcon,32,32,0,NULL,DI_NORMAL); else TextOutW(hdc,r.left+4,r.top+8,g_pinned[i].name, min(6,(int)wcslen(g_pinned[i].name))); x+=48; }
     // Task buttons: hanya aplikasi terbuka yang TIDAK di-pin (pinned yang terbuka tidak duplikat)
     int bx=x; for(auto &t: g_tasks){ if(t.isPinned) continue; RECT r={bx,4,bx+44,36}; BOOL active=(GetForegroundWindow()==t.hwnd); HBRUSH ba=CreateSolidBrush(active?RGB(90,160,230):RGB(60,110,180)); FillRect(hdc,&r,ba); DeleteObject(ba); HICON ic=MifGetWindowIcon(t.hwnd); if(ic) DrawIconEx(hdc,r.left+6,r.top+2,ic,32,32,0,NULL,DI_NORMAL); else TextOutW(hdc,r.left+6,r.top+8,t.title, min(6,(int)wcslen(t.title))); bx+=48; if(bx>rc.right-90) break; }
     SYSTEMTIME st; GetLocalTime(&st); WCHAR tt[32]; wsprintfW(tt,L"%02d:%02d",st.wHour,st.wMinute); TextOutW(hdc,rc.right-60,12,tt,(int)wcslen(tt));
     RECT sd={rc.right-12,2,rc.right-2,38}; HBRUSH bs=CreateSolidBrush(g_hoverTaskBtn==1001?RGB(140,200,255):RGB(100,160,220)); FillRect(hdc,&sd,bs); DeleteObject(bs);
   } else { // edge kiri/kanan: tampil vertikal sederhana
     RECT orbV={4,4,52,44}; MifDrawOrb(hdc,orbV,g_hoverTaskBtn==1000);
   }
   EndPaint(hWnd,&ps); return 0; }
  case WM_USER+100: ToggleStartMenu(); break;
  case WM_TIMER: if(wParam==1){ InvalidateRect(hWnd,NULL,FALSE); RefreshTasks(); if(g_startOpen){ break; } // paksa taskbar tetap di atas (lawan LXQt)
    SetWindowPos(hWnd,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW); if(g_hDesktop) SetWindowPos(g_hDesktop,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); }
   if(wParam==2){ LoadWallpaperFromRegistry(); } break;
 } return DefWindowProcW(hWnd,msg,wParam,lParam); }
// ---------- Desktop ----------
static LRESULT CALLBACK DesktopProc(HWND hWnd,UINT msg,WPARAM wParam,LPARAM lParam){
 switch(msg){
  case WM_CREATE: LoadShellIcons(); LoadWallpaperFromRegistry(); MifRefreshDesktopItems(); SetTimer(hWnd,7,2000,NULL); break;
  case WM_TIMER: if(wParam==7){ MifRefreshDesktopItems(); InvalidateRect(hWnd,NULL,TRUE); } break;
  case WM_MOUSEMOVE:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; RECT rcD2; GetClientRect(hWnd,&rcD2); int hit=-1; for(size_t di=0;di<g_deskItems.size();di++){ RECT ic=MifDeskIconRect((int)di,rcD2); if(PtInRect(&ic,pt)){ hit=(int)di; break; } } if(hit!=g_hoverIcon){g_hoverIcon=hit; InvalidateRect(hWnd,NULL,FALSE);} break; }
  case WM_LBUTTONDBLCLK:{ RaiseTaskbar(); SetWindowPos(hWnd,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; RECT ic0={20,20,100,110}; RECT ic1={20,130,100,220}; BOOL handledD=FALSE; for(size_t di=0;di<g_deskItems.size();di++){ RECT rcD3; GetClientRect(hWnd,&rcD3); RECT ic=MifDeskIconRect((int)di,rcD3); if(PtInRect(&ic,pt)){ if(g_deskItems[di].kind==0) OpenComputer(); else if(g_deskItems[di].kind==1) OpenRecycle(); else if(g_deskItems[di].path[0]) ShellExecuteW(NULL,L"open",g_deskItems[di].path,NULL,NULL,SW_SHOWNORMAL); handledD=TRUE; break; } } if(!handledD&&g_startOpen) HideStartMenu(); RaiseTaskbar(); break; }
  case WM_LBUTTONDOWN: RaiseTaskbar(); SetWindowPos(hWnd,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); if(g_startOpen) HideStartMenu(); RaiseTaskbar(); break;
  case WM_ACTIVATE: if(wParam!=WA_INACTIVE){ SetWindowPos(hWnd,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); RaiseTaskbar(); } break;
  case WM_MOUSEACTIVATE: RaiseTaskbar(); return MA_NOACTIVATE;
  case WM_RBUTTONUP:{ POINT pt={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; POINT sp=pt; ClientToScreen(hWnd,&sp); RECT ic0={20,20,100,110}; RECT ic1={20,130,100,220}; BOOL handledR=FALSE; for(size_t di=0;di<g_deskItems.size();di++){ RECT rcD4; GetClientRect(hWnd,&rcD4); RECT ic=MifDeskIconRect((int)di,rcD4); if(PtInRect(&ic,pt)){ PopupIconMenu(sp.x,sp.y,(int)g_deskItems[di].kind); handledR=TRUE; break; } } if(!handledR) PopupWallpaperMenu(sp.x,sp.y); return 0; }
  case WM_DISPLAYCHANGE: case WM_SETTINGCHANGE: LoadWallpaperFromRegistry(); RepositionAll(); break;
  case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(hWnd,&ps); RECT rc; GetClientRect(hWnd,&rc);
   if(g_wallImg){ Graphics g(hdc); g.DrawImage(g_wallImg,0,0,rc.right,rc.bottom); }
   if(!g_wallImg){ TRIVERTEX v[2]={}; v[0].x=0;v[0].y=0;v[0].Red=0x2000;v[0].Green=0x5000;v[0].Blue=0xA000;v[0].Alpha=0; v[1].x=rc.right;v[1].y=rc.bottom;v[1].Red=0x0000;v[1].Green=0x2000;v[1].Blue=0x6000;v[1].Alpha=0; GRADIENT_RECT gr={0,1}; GradientFill(hdc,v,2,&gr,1,GRADIENT_FILL_RECT_V); }
   SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); SelectObject(hdc,g_hFontBig); if(!g_wallImg) TextOutW(hdc,rc.right-260,rc.bottom/2-60,L"Windows 7",9);
   // Ikon dari shell32.dll
   SelectObject(hdc,g_hFont); SetTextColor(hdc,RGB(255,255,255)); for(size_t di=0;di<g_deskItems.size();di++){ RECT ic=MifDeskIconRect((int)di,rc); int iy=ic.top; if((int)di==g_hoverIcon) FillRect(hdc,&ic,g_brHover); HICON icn=g_deskItems[di].hIcon?g_deskItems[di].hIcon:(g_deskItems[di].kind==0?g_hIconPC:g_hIconBin); if(icn) DrawIconEx(hdc,ic.left+20,iy+4,icn,48,48,0,NULL,DI_NORMAL); TextOutW(hdc,ic.left+2,iy+60,g_deskItems[di].name,(int)wcslen(g_deskItems[di].name)); }
   
   EndPaint(hWnd,&ps); return 0; }
  case WM_DESTROY: PostQuitMessage(0); break;
 } return DefWindowProcW(hWnd,msg,wParam,lParam); }
static BOOL IsOtherShellRunning(){ HWND hProgman=FindWindowW(L"Progman",NULL); if(hProgman&&hProgman!=g_hDesktop) return TRUE; HWND hWine=FindWindowW(L"Wine Desktop",NULL); if(hWine) return TRUE; return FALSE; }
static BOOL IsOurShellRunning(){ HANDLE h=CreateMutexW(NULL,FALSE,L"ExplorerPlusPlus_Shell_Mutex"); if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(h); return TRUE;} return FALSE; }
extern "C" __declspec(dllexport) BOOL Desktop_Create(){ if(g_shellRunning) return TRUE; g_hInst=GetModuleHandleW(L"desktop.dll"); if(!g_hInst) g_hInst=GetModuleHandleW(NULL); GdiplusStartupInput si; GdiplusStartup(&g_gdiplusToken,&si,NULL); InitCommonControls(); g_hFont=CreateFontW(16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Tahoma"); g_hFontBold=CreateFontW(16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Tahoma"); g_hFontBig=CreateFontW(36,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI"); g_brDesktop=CreateSolidBrush(RGB(0,80,160)); g_brTaskbar=CreateSolidBrush(RGB(20,40,80)); g_brHover=CreateSolidBrush(RGB(140,190,240)); g_brMenu=CreateSolidBrush(RGB(245,245,245)); g_brWhite=CreateSolidBrush(RGB(255,255,255)); g_shellRunning=TRUE; return TRUE; }
extern "C" __declspec(dllexport) void Desktop_Destroy(){ HideStartMenu(); if(g_hStartMenu) DestroyWindow(g_hStartMenu); if(g_hTaskbar) DestroyWindow(g_hTaskbar); if(g_hDesktop) DestroyWindow(g_hDesktop); if(g_hFont) DeleteObject(g_hFont); if(g_hFontBold) DeleteObject(g_hFontBold); if(g_hFontBig) DeleteObject(g_hFontBig); if(g_brDesktop) DeleteObject(g_brDesktop); if(g_brTaskbar) DeleteObject(g_brTaskbar); if(g_brHover) DeleteObject(g_brHover); if(g_brMenu) DeleteObject(g_brMenu); if(g_brWhite) DeleteObject(g_brWhite); if(g_gdiplusToken) GdiplusShutdown(g_gdiplusToken); g_shellRunning=FALSE; }
extern "C" __declspec(dllexport) int Desktop_RunShell(){ if(IsOurShellRunning()) return 2; if(IsOtherShellRunning()){ int r=MessageBoxW(NULL,L"Sudah ada Shell yang berjalan (Wine / Windows / shell lain).\nMau GANTI dengan shell kita, atau TETAP pakai shell yang ada?\n\nYes = Ganti dengan shell kita\nNo = Tetap pakai shell yang ada, hanya buka file manager",L"Explorer++ Shell",MB_YESNO|MB_ICONQUESTION); if(r!=IDYES) return 1; } Desktop_Create(); RECT wa; GetWorkAreaRect(&wa); int wx=wa.left,wy=wa.top,sw=wa.right-wa.left,sh=wa.bottom-wa.top; WNDCLASSW wc={}; wc.lpfnWndProc=(WNDPROC)DesktopProc; wc.hInstance=g_hInst; wc.lpszClassName=L"ExplorerPlusDesktop"; wc.hbrBackground=g_brDesktop; wc.hCursor=LoadCursorW(NULL,IDC_ARROW); wc.style=CS_DBLCLKS; RegisterClassW(&wc); g_hDesktop=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"ExplorerPlusDesktop",L"Desktop",WS_POPUP|WS_VISIBLE,wx,wy,sw,sh,NULL,NULL,g_hInst,NULL); if(!g_hDesktop) return 1; SetWindowPos(g_hDesktop,HWND_BOTTOM,wx,wy,sw,sh,SWP_SHOWWINDOW|SWP_NOACTIVATE); WNDCLASSW wct={}; wct.lpfnWndProc=(WNDPROC)TaskbarProc; wct.hInstance=g_hInst; wct.lpszClassName=L"ExplorerPlusTaskbar"; wct.hbrBackground=g_brTaskbar; wct.hCursor=LoadCursorW(NULL,IDC_ARROW); RegisterClassW(&wct); RECT tr; TaskbarRectForEdge(wa,&tr); g_hTaskbar=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"ExplorerPlusTaskbar",L"Taskbar",WS_POPUP|WS_VISIBLE,tr.left,tr.top,tr.right-tr.left,tr.bottom-tr.top,NULL,NULL,g_hInst,NULL); SetWindowPos(g_hTaskbar,HWND_TOPMOST,tr.left,tr.top,tr.right-tr.left,tr.bottom-tr.top,SWP_SHOWWINDOW); SetTimer(g_hTaskbar,1,2000,NULL); SetTimer(g_hTaskbar,2,5000,NULL); WNDCLASSW wcs={}; wcs.lpfnWndProc=(WNDPROC)StartMenuProc; wcs.hInstance=g_hInst; wcs.lpszClassName=L"ExplorerPlusStartMenu"; wcs.hbrBackground=g_brMenu; wcs.hCursor=LoadCursorW(NULL,IDC_ARROW); RegisterClassW(&wcs); g_hStartMenu=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"ExplorerPlusStartMenu",L"Start Menu",WS_POPUP,wx,wy+sh-40-460,400,460,NULL,NULL,g_hInst,NULL); RefreshTasks(); InstallWinKeyHook(); MSG msg; while(GetMessageW(&msg,NULL,0,0)){TranslateMessage(&msg); DispatchMessageW(&msg);} UninstallWinKeyHook(); return 0; }
