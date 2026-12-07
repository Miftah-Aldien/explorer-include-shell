# explorer.exe — Explorer++ 1.4.0 + Shell mirip Win7

Target hasil: `explorer.exe` (bukan explorer++.exe lagi)
Source: Explorer++ 1.4.0 (version-1.4.0, commit 384c2f6, 29/01/2024) + Shell Win7 yang ditambahkan.

## Isi ZIP ini
Ini BUKAN cuma patch kecil. Ini source lengkap Explorer++ 1.4.0 yang sudah dipatch:
- `Explorer++/Explorer++/Shell/Shell.h` + `Shell.cpp` — Shell Win7 (baru)
- `Explorer++/Explorer++/WinMain.cpp` — dipatch: kalau arg `/desktop=shell` -> RunShellMode(), kalau tidak -> Explorer++ biasa
- `Explorer++/Explorer++/Explorer++.vcxproj` — dipatch: tambah Shell.cpp + TargetName jadi `explorer`
- `.github/workflows/build.yml` — build di GitHub Actions (windows-latest, MSBuild, Release Win32)

## Cara build di GitHub
1. Upload isi ZIP ini ke repo GitHub baru (jangan upload ZIP-nya, upload isi foldernya — folder `Explorer++/`, `.github/`, dll)
2. Push -> tab Actions -> Build explorer.exe -> tunggu hijau
3. Download artifact `explorer` -> dapat `explorer.exe`

## Cara pakai di Wine 8 (Porteus)
Sebagai root:
```
mkdir -p /mnt/sdb1/Data/backup-wine-ori
cp /usr/lib/wine/i386-windows/explorer.exe /mnt/sdb1/Data/backup-wine-ori/explorer.exe.wine-ori.bak
cp explorer.exe /usr/lib/wine/i386-windows/explorer.exe
chmod 644 /usr/lib/wine/i386-windows/explorer.exe
wine reg add "HKCU\Software\Wine\DllOverrides" /v explorer /t REG_SZ /d "native,builtin" /f
wine explorer /desktop=shell
```
- `explorer.exe` biasa / double-click folder -> File Manager Explorer++ 1.4.0 seperti biasa
- `explorer.exe /desktop=shell` -> Shell Win7: Desktop + Taskbar Aero 30px + Orb + Start Menu + Task buttons + Jam + Show Desktop
- Ukuran layar otomatis dari GetSystemMetrics, tidak perlu tulis 1024x600 manual
- Start Menu All Programs dibaca dari folder Start Menu beneran, Search ketik notepad/taskmgr/calc lalu Enter
- Wallpaper: kalau ada C:\windows\Web\Wallpaper\wallpaper.bmp dipakai, kalau tidak ada pakai gradient biru Win7
- Ikon dari shell32/imageres sistem (Win7 asli yang sudah dipasang), gradient dari gdiplus proxy fix yang sudah jalan

## Batalkan
```
cp /mnt/sdb1/Data/backup-wine-ori/explorer.exe.wine-ori.bak /usr/lib/wine/i386-windows/explorer.exe
```
