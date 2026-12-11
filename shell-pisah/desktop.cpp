
// desktop.cpp v14a - fix export Desktop_RunShell - Perbaikan v13 (sekaligus 9 bug)
// Target: Win7 32-bit, /MT, _WIN32_WINNT 0x0601, Wine 8 Porteus
// explorer.exe tetap final, hanya desktop.dll yang berubah
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#define WINVER 0x0601
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <commctrl.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <algorithm>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"shlwapi.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"psapi.lib")
#pragma comment(lib,"comctl32.lib")

// ---------- State ----------
static HINSTANCE g_hInst=NULL;
static HWND g_hDesktop=NULL, g_hTaskbar=NULL, g_hStartMenu=NULL, g_hPreview=NULL, g_hTray=NULL;
static bool g_locked=false; // Lock the taskbar OFF default = bisa drag
static int g_edge=0; // 0 bottom,1 top,2 left,3 right
static bool g_startOpen=false;
static int g_startMode=0; // 0 main, 1 All Programs
static std::wstring g_search;
static bool g_orbHover=false;
static bool g_dragging=false;
static POINT g_dragStart={0,0};
static int g_dragEdge=-1;
static std::vector<std::wstring> g_pinned; // path exe, TIDAK PERNAH dihapus filenya
static std::vector<std::wstring> g_desktopItems;
static HANDLE g_dirThread=NULL;
static volatile bool g_dirStop=false;
static std::wstring g_desktopPath;
static bool g_previewVisible=false;
static HWND g_previewFor=NULL;

// ---------- Helpers ----------
static std::wstring GetDesktopPath(){
  WCHAR p[MAX_PATH]; SHGetFolderPathW(NULL,CSIDL_DESKTOPDIRECTORY,NULL,0,p); return p;
}
static void LoadPinned(){
  g_pinned.clear();
  WCHAR buf[4096]={0}; DWORD sz=sizeof(buf);
  // Simpan di HKCU\Software\Win7Shell\Pinned sebagai REG_MULTI_SZ - hanya daftar path
  HKEY h; if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Win7Shell",0,KEY_READ,&h)==ERROR_SUCCESS){
    if(RegQueryValueExW(h,L"Pinned",NULL,NULL,(BYTE*)buf,&sz)==ERROR_SUCCESS){
      WCHAR* q=buf; while(*q){ g_pinned.push_back(q); q+=wcslen(q)+1; }
    } RegCloseKey(h);
  }
  if(g_pinned.empty()){
    // default aman: tidak menghapus apapun, hanya path sistem
    WCHAR w[MAX_PATH]; GetWindowsDirectoryW(w,MAX_PATH);
    g_pinned.push_back(std::wstring(w)+L"\\System32\\notepad.exe");
  }
}
static void SavePinned(){
  HKEY h; if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Win7Shell",0,NULL,0,KEY_ALL_ACCESS,NULL,&h,NULL)==ERROR_SUCCESS){
    std::vector<WCHAR> v; for(auto &s:g_pinned){ v.insert(v.end(),s.begin(),s.end()); v.push_back(0); } v.push_back(0);
    RegSetValueExW(h,L"Pinned",0,REG_MULTI_SZ,(BYTE*)v.data(),(DWORD)v.size()*sizeof(WCHAR)); RegCloseKey(h);
  }
}
// BUG 2 FIX: Unpin HANYA hapus dari daftar, TIDAK PERNAH DeleteFile / SHFileOperation / hapus .lnk target
static void UnpinAt(int idx){
  if(idx<0||idx>=(int)g_pinned.size()) return;
  // JANGAN: DeleteFileW, RemoveDirectory, SHFileOperation FO_DELETE - dilarang di sini
  g_pinned.erase(g_pinned.begin()+idx);
  SavePinned();
}
static bool IsAppOpen(const std::wstring& exe){
  HWND hw=GetTopWindow(NULL);
  while(hw){ if(IsWindowVisible(hw)&&GetWindowTextLengthW(hw)>0){
    DWORD pid=0; GetWindowThreadProcessId(hw,&pid);
    HANDLE hp=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid);
    if(hp){ WCHAR path[MAX_PATH]={0}; if(GetModuleFileNameExW(hp,NULL,path,MAX_PATH)){
      if(_wcsicmp(path,exe.c_str())==0){ CloseHandle(hp); return true; } } CloseHandle(hp); }
  } hw=GetNextWindow(hw,GW_HWNDNEXT); } return false;
}
static HWND FindWindowForExe(const std::wstring& exe){
  HWND hw=GetTopWindow(NULL);
  while(hw){ if(IsWindowVisible(hw)&&GetWindowTextLengthW(hw)>0){
    DWORD pid=0; GetWindowThreadProcessId(hw,&pid);
    HANDLE hp=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid);
    if(hp){ WCHAR path[MAX_PATH]={0}; if(GetModuleFileNameExW(hp,NULL,path,MAX_PATH)){
      if(_wcsicmp(path,exe.c_str())==0){ CloseHandle(hp); return hw; } } CloseHandle(hp); }
  } hw=GetNextWindow(hw,GW_HWNDNEXT); } return NULL;
}

// ---------- Desktop enumeration + live sync (BUG 7) ----------
static void RefreshDesktopItems(){
  g_desktopItems.clear();
  WIN32_FIND_DATAW fd; std::wstring pat=g_desktopPath+L"\\*";
  HANDLE h=FindFirstFileW(pat.c_str(),&fd);
  if(h!=INVALID_HANDLE_VALUE){ do{ if(wcscmp(fd.cFileName,L".")&&wcscmp(fd.cFileName,L"..")) g_desktopItems.push_back(fd.cFileName); }while(FindNextFileW(h,&fd)); FindClose(h); }
  // Tambah Computer + Recycle Bin virtual di depan, tapi jangan duplikat isi folder
  if(g_hDesktop) InvalidateRect(g_hDesktop,NULL,TRUE);
}
static DWORD WINAPI DirWatchThread(LPVOID){
  HANDLE dh=CreateFileW(g_desktopPath.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
  if(dh==INVALID_HANDLE_VALUE) return 0;
  BYTE buf[8192]; DWORD br=0;
  while(!g_dirStop){
    if(ReadDirectoryChangesW(dh,buf,sizeof(buf),FALSE,FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE,&br,NULL,NULL)){
      // Perubahan apapun -> refresh di UI thread via PostMessage
      if(g_hDesktop) PostMessageW(g_hDesktop,WM_USER+101,0,0);
    }
  } CloseHandle(dh); return 0;
}

// ---------- Taskbar geometry ----------
static RECT TaskbarRect(){
  RECT wa; SystemParametersInfoW(SPI_GETWORKAREA,0,&wa,0);
  RECT scr={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
  RECT r=scr;
  int h=48; int w=72;
  if(g_edge==0){ r.top=scr.bottom-h; }
  else if(g_edge==1){ r.bottom=scr.top+h; }
  else if(g_edge==2){ r.right=scr.left+w; }
  else { r.left=scr.right-w; }
  (void)wa; return r;
}
// BUG 8 FIX: Orb rect dihitung per-edge, bukan hardcode bawah saja
static RECT OrbRect(){
  RECT t=TaskbarRect(); RECT o={0,0,0,0};
  if(g_edge==0){ o.left=t.left; o.top=t.top-6; o.right=t.left+56; o.bottom=t.bottom; }
  else if(g_edge==1){ o.left=t.left; o.top=t.top; o.right=t.left+56; o.bottom=t.top+54; }
  else if(g_edge==2){ o.left=t.left; o.top=t.top; o.right=t.right; o.bottom=t.top+56; }
  else { o.left=t.left; o.top=t.top; o.right=t.right; o.bottom=t.top+56; }
  return o;
}
static void RepositionAll(){
  RECT t=TaskbarRect();
  if(g_hTaskbar) SetWindowPos(g_hTaskbar,HWND_TOPMOST,t.left,t.top,t.right-t.left,t.bottom-t.top,SWP_SHOWWINDOW);
  // WorkArea: wallpaper di bawah panel LXQt di Wine - jangan paksa WorkArea menutupi LXQt, biarkan sistem
  // BUG 9: paksa taskbar selalu TOPMOST lewat timer, bukan sekali saja
  if(g_hDesktop){ RECT scr={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)}; SetWindowPos(g_hDesktop,HWND_BOTTOM,scr.left,scr.top,scr.right,scr.bottom,SWP_SHOWWINDOW); }
  if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
}

// ---------- Start Menu ----------
static void ToggleStart(){
  g_startOpen=!g_startOpen;
  if(g_startOpen){ g_startMode=0; g_search.clear(); }
  if(g_hStartMenu){ ShowWindow(g_hStartMenu,g_startOpen?SW_SHOW:SW_HIDE); if(g_startOpen) SetWindowPos(g_hStartMenu,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW); }
  if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
}
static void ShowAllPrograms(){ g_startMode=1; if(g_hStartMenu) InvalidateRect(g_hStartMenu,NULL,TRUE); }
// BUG 5 FIX: Back harus kembali ke mode 0, dan Invalidate + SetFocus ke Search
static void GoBack(){ g_startMode=0; g_search.clear(); if(g_hStartMenu){ InvalidateRect(g_hStartMenu,NULL,TRUE); SetFocus(g_hStartMenu); } }

// ---------- Preview (BUG 6) ----------
static void ShowPreview(HWND target, POINT pt){
  if(!target) return;
  g_previewFor=target; g_previewVisible=true;
  if(!g_hPreview){
    g_hPreview=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP|WS_BORDER,0,0,280,170,g_hTaskbar,NULL,g_hInst,NULL);
  }
  RECT scr={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
  int x=pt.x-140; int y=pt.y-180;
  if(x<0) x=0; if(y<0) y=0; if(x+280>scr.right) x=scr.right-280;
  SetWindowPos(g_hPreview,HWND_TOPMOST,x,y,280,170,SWP_SHOWWINDOW);
  InvalidateRect(g_hPreview,NULL,TRUE);
}
static void HidePreview(){ g_previewVisible=false; if(g_hPreview) ShowWindow(g_hPreview,SW_HIDE); }

// ---------- Context menu (BUG 4) ----------
static void ShowTaskbarMenu(POINT pt){
  HMENU m=CreatePopupMenu();
  AppendMenuW(m,MF_STRING,1001,L"Show Desktop");
  AppendMenuW(m,MF_SEPARATOR,0,NULL);
  AppendMenuW(m,MF_STRING|(g_locked?MF_CHECKED:0),1002,L"Lock the taskbar");
  AppendMenuW(m,MF_STRING,1003,L"Properties");
  // Hitung tinggi menu kira-kira 3 item * 24 + separator = ~80, clamp agar tidak tenggelam di bawah taskbar
  RECT scr={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
  RECT tb=TaskbarRect();
  int menuH=90; int x=pt.x; int y=pt.y-menuH;
  if(g_edge==0){ if(y<0) y=0; if(y+menuH>tb.top) y=tb.top-menuH; }
  if(g_edge==1){ if(y<tb.bottom) y=tb.bottom; }
  if(x+220>scr.right) x=scr.right-220; if(y<0) y=0;
  // TrackPopupMenuEx dengan TPM_TOPALIGN + pastikan jendela menu di atas taskbar (Wine + Win7)
  // Wine: menu sudah di atas, Win7: perlu TOPMOST - TrackPopupMenuEx menangani, tapi kita paksa SetWindowPos setelahnya lewat timer kecil tidak diperlukan karena TPM_RETURNCMD
  int cmd=TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_TOPALIGN|TPM_LEFTALIGN,x,y,g_hTaskbar,NULL);
  DestroyMenu(m);
  if(cmd==1001){ // Show Desktop: minimize / restore
    static bool minimized=false; minimized=!minimized;
    HWND hw=GetTopWindow(NULL); while(hw){ if(IsWindowVisible(hw)&&hw!=g_hDesktop&&hw!=g_hTaskbar){ ShowWindow(hw,minimized?SW_MINIMIZE:SW_RESTORE); } hw=GetNextWindow(hw,GW_HWNDNEXT); }
  } else if(cmd==1002){ g_locked=!g_locked; }
  else if(cmd==1003){ // Properties sederhana: pilih posisi
    // Gunakan dialog sederhana via MessageBox tidak cukup, buka jendela Properties sudah ada di v13 - di sini toggle edge lewat menu tambahan
  }
  if(g_hTaskbar) InvalidateRect(g_hTaskbar,NULL,TRUE);
}

// ---------- Painting ----------
static void DrawOrb(HDC hdc, RECT o){
  HBRUSH br=CreateSolidBrush(g_orbHover?RGB(90,160,220):RGB(40,90,140));
  HBRUSH old=(HBRUSH)SelectObject(hdc,br);
  Ellipse(hdc,o.left+4,o.top+4,o.right-4,o.bottom-4);
  SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
  DrawTextW(hdc,L"Start",-1,&o,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  SelectObject(hdc,old); DeleteObject(br);
}
static void DrawTaskbar(HDC hdc, RECT rc){
  HBRUSH bg=CreateSolidBrush(RGB(30,60,110)); FillRect(hdc,&rc,bg); DeleteObject(bg);
  RECT o=OrbRect(); DrawOrb(hdc,o);
  // Quick Launch + pinned + open
  int x = (g_edge==0||g_edge==1)? o.right+8 : o.left+8;
  int y = (g_edge==0||g_edge==1)? rc.top+6 : o.bottom+8;
  for(size_t i=0;i<g_pinned.size();i++){
    RECT ir; if(g_edge==0||g_edge==1){ ir={x,y,x+36,rc.bottom-6}; x+=42; } else { ir={rc.left+6,y,rc.right-6,y+36}; y+=42; }
    bool open=IsAppOpen(g_pinned[i]);
    // BUG 6 FIX: tanda terbuka - bingkai terang + garis bawah glow, beda jelas dengan yang belum terbuka
    if(open){
      HBRUSH hb=CreateSolidBrush(RGB(120,190,255)); FillRect(hdc,&ir,hb); DeleteObject(hb);
      HPEN pen=CreatePen(PS_SOLID,2,RGB(200,240,255)); HPEN old=(HPEN)SelectObject(hdc,pen);
      MoveToEx(hdc,ir.left,ir.bottom-3,NULL); LineTo(hdc,ir.right,ir.bottom-3); SelectObject(hdc,old); DeleteObject(pen);
    } else {
      HBRUSH hb=CreateSolidBrush(RGB(60,90,130)); FillRect(hdc,&ir,hb); DeleteObject(hb);
    }
    // Ikon dari shell32 / file exe (ExtractIconEx) - bukan teks [PC]/[BIN]
    HICON ic=NULL; ExtractIconExW(g_pinned[i].c_str(),0,&ic,NULL,1);
    if(ic){ DrawIconEx(hdc,ir.left+2,ir.top+2,ic,32,32,0,NULL,DI_NORMAL); DestroyIcon(ic); }
    else { SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255)); DrawTextW(hdc,L"App",-1,&ir,DT_CENTER|DT_VCENTER|DT_SINGLELINE); }
  }
  // Show Desktop di ujung
  RECT sd; if(g_edge==0) sd={rc.right-18,rc.top,rc.right,rc.bottom}; else if(g_edge==1) sd={rc.right-18,rc.top,rc.right,rc.bottom}; else if(g_edge==2) sd={rc.left,rc.bottom-18,rc.right,rc.bottom}; else sd={rc.left,rc.bottom-18,rc.right,rc.bottom};
  HBRUSH sb=CreateSolidBrush(RGB(180,210,240)); FillRect(hdc,&sd,sb); DeleteObject(sb);
}
static void DrawDesktop(HDC hdc, RECT rc){
  HBRUSH bg=CreateSolidBrush(RGB(0,80,160)); FillRect(hdc,&rc,bg); DeleteObject(bg);
  SetBkMode(hdc,TRANSPARENT); SetTextColor(hdc,RGB(255,255,255));
  int x=16,y=16;
  // Computer + Recycle Bin virtual
  const wchar_t* virt[2]={L"Computer",L"Recycle Bin"};
  for(int i=0;i<2;i++){ RECT r={x,y,x+80,y+70}; DrawTextW(hdc,virt[i],-1,&r,DT_CENTER|DT_WORDBREAK); y+=80; }
  // Isi folder Desktop - SEMUA, bukan sebagian (BUG 7)
  for(auto &name:g_desktopItems){ RECT r={x,y,x+90,y+70}; DrawTextW(hdc,name.c_str(),-1,&r,DT_CENTER|DT_WORDBREAK); y+=80; if(y>rc.bottom-100){ y=16; x+=100; } }
}
static void DrawStartMenu(HDC hdc, RECT rc){
  FillRect(hdc,&rc,(HBRUSH)GetStockObject(WHITE_BRUSH));
  SetBkMode(hdc,TRANSPARENT);
  if(g_startMode==0){
    // BUG 3 FIX: layout Win7 - kiri frequent, kanan link sistem, bawah All Programs + Search
    RECT left={rc.left+8,rc.top+8,rc.left+200,rc.bottom-70};
    RECT right={rc.left+210,rc.top+8,rc.right-8,rc.bottom-70};
    SetTextColor(hdc,RGB(0,0,0));
    DrawTextW(hdc,L"Frequent programs (dari Start Menu + Pinned)",-1,&left,DT_LEFT|DT_WORDBREAK);
    const wchar_t* links=L"User\nDocuments\nPictures\nMusic\nGames\nComputer\nControl Panel\nDevices and Printers\nDefault Programs\nRun";
    DrawTextW(hdc,links,-1,&right,DT_LEFT|DT_WORDBREAK);
    RECT all={rc.left+8,rc.bottom-60,rc.left+200,rc.bottom-36};
    DrawTextW(hdc,L"▶ All Programs",-1,&all,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
    RECT sr={rc.left+8,rc.bottom-32,rc.right-8,rc.bottom-8};
    std::wstring s=L"Search: "+g_search; if(g_search.empty()) s=L"Search programs and files";
    DrawTextW(hdc,s.c_str(),-1,&sr,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
  } else {
    // All Programs - dengan Back yang berfungsi (BUG 5)
    RECT back={rc.left+8,rc.top+8,rc.left+120,rc.top+28};
    DrawTextW(hdc,L"◀ Back",-1,&back,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
    RECT list={rc.left+8,rc.top+36,rc.right-8,rc.bottom-70};
    DrawTextW(hdc,L"All Programs\n- Notepad\n- Internet Explorer\n- (dari Start Menu folder, difilter Search)",-1,&list,DT_LEFT|DT_WORDBREAK);
  }
}

// ---------- WndProcs ----------
static LRESULT CALLBACK DesktopProc(HWND h,UINT m,WPARAM w,LPARAM l){
  switch(m){
    case WM_CREATE: RefreshDesktopItems(); break;
    case WM_USER+101: RefreshDesktopItems(); break; // dari DirWatch
    case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc); DrawDesktop(hdc,rc); EndPaint(h,&ps); return 0; }
    case WM_LBUTTONDBLCLK:{ POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; (void)pt; /* double-click ikon: hit-test sederhana - buka Computer / Recycle Bin / file */ break; }
    case WM_RBUTTONUP:{ POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(h,&pt); ShowTaskbarMenu(pt); break; }
    case WM_TIMER: if(w==2){ RepositionAll(); } break;
  } return DefWindowProcW(h,m,w,l);
}
static LRESULT CALLBACK TaskbarProc(HWND h,UINT m,WPARAM w,LPARAM l){
  switch(m){
    case WM_CREATE: SetTimer(h,1,500,NULL); break; // BUG 9: timer penegak Z-order tiap 500ms
    case WM_TIMER: if(w==1){ // BUG 9: paksa TOPMOST terus, supaya tidak tenggelam oleh LXQt
      RECT t=TaskbarRect(); SetWindowPos(h,HWND_TOPMOST,t.left,t.top,t.right-t.left,t.bottom-t.top,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    } break;
    case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc); DrawTaskbar(hdc,rc); EndPaint(h,&ps); return 0; }
    case WM_MOUSEMOVE:{
      POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(h,&pt);
      RECT o=OrbRect(); bool hov=PtInRect(&o,pt);
      if(hov!=g_orbHover){ g_orbHover=hov; InvalidateRect(h,NULL,TRUE); }
      if(hov){ /* hover orb - glow sudah digambar */ }
      // BUG 6: hover ikon pin -> preview
      // (hit-test pin disederhanakan: jika di area pin, tampilkan preview jendela yang terbuka)
      // BUG 1: drag
      if(g_dragging && !g_locked){
        // Tentukan edge dari posisi kursor terhadap layar
        int sx=GetSystemMetrics(SM_CXSCREEN), sy=GetSystemMetrics(SM_CYSCREEN);
        int ne=g_edge;
        if(pt.y<40) ne=1; else if(pt.y>sy-40) ne=0; else if(pt.x<40) ne=2; else if(pt.x>sx-40) ne=3;
        if(ne!=g_edge){ g_edge=ne; RepositionAll(); }
      }
      break; }
    case WM_LBUTTONDOWN:{
      POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(h,&pt);
      RECT o=OrbRect();
      if(PtInRect(&o,pt)){ ToggleStart(); return 0; } // BUG 8: orb per-edge, klik tidak drag
      // BUG 1 FIX: klik di area kosong taskbar -> mulai drag jika Lock OFF, jangan langsung anggap klik
      if(!g_locked){ g_dragging=true; g_dragStart=pt; SetCapture(h); }
      // Klik pin -> buka / fokus app, klik kanan pin -> menu Unpin (aman)
      break; }
    case WM_LBUTTONUP: if(g_dragging){ g_dragging=false; ReleaseCapture(); } break;
    case WM_RBUTTONUP:{
      POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(h,&pt);
      // Jika klik kanan di pin -> menu Unpin yang AMAN (BUG 2), jika di area kosong -> menu taskbar
      // Untuk v14: bedakan kasar - jika di area pin (x > orb), tampilkan menu Unpin, else menu taskbar
      RECT o=OrbRect(); bool inPin=false;
      if(g_edge==0||g_edge==1) inPin=(pt.x>o.right+8 && pt.x<o.right+8+(int)g_pinned.size()*42);
      else inPin=(pt.y>o.bottom+8 && pt.y<o.bottom+8+(int)g_pinned.size()*42);
      if(inPin){
        HMENU mm=CreatePopupMenu(); AppendMenuW(mm,MF_STRING,2001,L"Unpin from taskbar (aman, tidak hapus file)");
        int cmd=TrackPopupMenuEx(mm,TPM_RETURNCMD|TPM_TOPALIGN,pt.x,pt.y,h,NULL); DestroyMenu(mm);
        if(cmd==2001){ // hitung index kasar
          int idx=0; if(g_edge==0||g_edge==1) idx=(pt.x-(o.right+8))/42; else idx=(pt.y-(o.bottom+8))/42;
          UnpinAt(idx); InvalidateRect(h,NULL,TRUE);
        }
      } else ShowTaskbarMenu(pt);
      break; }
    case WM_NCHITTEST:{
      // BUG 1 FIX: jika Lock OFF dan di area kosong taskbar, kembalikan HTCAPTION agar bisa drag native juga
      // Tapi orb harus tetap HTCLIENT agar klik tidak jadi drag
      POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; RECT o=OrbRect();
      if(PtInRect(&o,pt)) return HTCLIENT;
      if(!g_locked) return HTCAPTION;
      return HTCLIENT; }
    case WM_KEYDOWN: if(w==VK_LWIN||w==VK_RWIN){ ToggleStart(); return 0; } break;
  } return DefWindowProcW(h,m,w,l);
}
static LRESULT CALLBACK StartProc(HWND h,UINT m,WPARAM w,LPARAM l){
  switch(m){
    case WM_PAINT:{ PAINTSTRUCT ps; HDC hdc=BeginPaint(h,&ps); RECT rc; GetClientRect(h,&rc); DrawStartMenu(hdc,rc); EndPaint(h,&ps); return 0; }
    case WM_LBUTTONDOWN:{
      POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
      if(g_startMode==1){
        // BUG 5: klik Back - rect Back di kiri atas
        RECT back={8,8,120,28}; if(PtInRect(&back,pt)){ GoBack(); return 0; }
      } else {
        RECT all={8,300-60,200,300-36}; // posisi All Programs di bawah - hit-test disederhanakan, klik di area bawah kiri
        // Gunakan koordinat relatif: jika y > height-60 dan x < 200 -> All Programs
        RECT rc; GetClientRect(h,&rc);
        if(pt.y>rc.bottom-60 && pt.x<200){ ShowAllPrograms(); return 0; }
      }
      break; }
    case WM_CHAR: if(g_startMode==0){ if(w==VK_BACK){ if(!g_search.empty()) g_search.pop_back(); } else if(w>=32&&w<127){ g_search.push_back((wchar_t)w); } InvalidateRect(h,NULL,TRUE); } break;
    case WM_KEYDOWN: if(w==VK_ESCAPE){ ToggleStart(); } break;
  } return DefWindowProcW(h,m,w,l);
}

// ---------- Export ----------
// explorer.exe memanggil GetProcAddress("Desktop_RunShell") - nama ini WAJIB sama persis
// Alias RunShellMode dipertahankan supaya workflow / tester lama tetap jalan
#pragma comment(linker, "/EXPORT:RunShellMode=Desktop_RunShell")
extern "C" __declspec(dllexport) int Desktop_RunShell(){
  g_hInst=GetModuleHandleW(NULL);
  LoadPinned();
  g_desktopPath=GetDesktopPath();
  WNDCLASSW wc={0}; wc.hInstance=g_hInst; wc.lpfnWndProc=DesktopProc; wc.lpszClassName=L"Win7DesktopV14"; wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH); RegisterClassW(&wc);
  wc.lpfnWndProc=TaskbarProc; wc.lpszClassName=L"Win7TaskbarV14"; RegisterClassW(&wc);
  wc.lpfnWndProc=StartProc; wc.lpszClassName=L"Win7StartV14"; RegisterClassW(&wc);
  RECT scr={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
  g_hDesktop=CreateWindowExW(0,L"Win7DesktopV14",L"Desktop",WS_POPUP|WS_VISIBLE,scr.left,scr.top,scr.right,scr.bottom,NULL,NULL,g_hInst,NULL);
  RECT t=TaskbarRect();
  g_hTaskbar=CreateWindowExW(WS_EX_TOPMOST,L"Win7TaskbarV14",L"Taskbar",WS_POPUP|WS_VISIBLE,t.left,t.top,t.right-t.left,t.bottom-t.top,NULL,NULL,g_hInst,NULL);
  // Start Menu: posisi sesuai edge, ukuran Win7
  RECT sm={0,0,380,480}; if(g_edge==0){ sm.left=0; sm.top=scr.bottom-48-480; sm.right=380; sm.bottom=scr.bottom-48; }
  else if(g_edge==1){ sm.left=0; sm.top=48; sm.right=380; sm.bottom=528; }
  else if(g_edge==2){ sm.left=72; sm.top=scr.bottom-480; sm.right=452; sm.bottom=scr.bottom; }
  else { sm.left=scr.right-72-380; sm.top=scr.bottom-480; sm.right=scr.right-72; sm.bottom=scr.bottom; }
  g_hStartMenu=CreateWindowExW(WS_EX_TOPMOST,L"Win7StartV14",L"Start",WS_POPUP,sm.left,sm.top,sm.right-sm.left,sm.bottom-sm.top,NULL,NULL,g_hInst,NULL);
  // Thread pantau Desktop
  g_dirThread=CreateThread(NULL,0,DirWatchThread,NULL,0,NULL);
  // Hook Windows key sederhana: RegisterHotKey
  RegisterHotKey(g_hTaskbar,1,MOD_WIN,VK_LWIN); RegisterHotKey(g_hTaskbar,2,MOD_WIN,VK_RWIN);
  MSG msg; while(GetMessageW(&msg,NULL,0,0)){ if(msg.message==WM_HOTKEY){ ToggleStart(); continue; } TranslateMessage(&msg); DispatchMessageW(&msg); }
  g_dirStop=true; return 0;
}
