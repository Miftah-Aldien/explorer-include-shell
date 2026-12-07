#!/bin/sh
# pasang-explorer.sh — pasang explorer.exe hasil build ke Wine
set -e
if [ "$(id -u)" != "0" ]; then echo "Jalankan sebagai root"; exit 1; fi
if [ ! -f "./explorer.exe" ]; then echo "explorer.exe tidak ketemu di folder ini"; exit 1; fi
mkdir -p /mnt/sdb1/Data/backup-wine-ori
cp -v /usr/lib/wine/i386-windows/explorer.exe /mnt/sdb1/Data/backup-wine-ori/explorer.exe.wine-ori.bak
cp -v ./explorer.exe /usr/lib/wine/i386-windows/explorer.exe
chmod 644 /usr/lib/wine/i386-windows/explorer.exe
for PREFIX in /opt/guest/.wine /opt/root/.wine; do
  if [ -d "$PREFIX" ]; then
    OWNER=$(stat -c %U "$PREFIX" 2>/dev/null || echo root)
    su "$OWNER" -c "WINEPREFIX=$PREFIX wine reg add 'HKCU\\Software\\Wine\\DllOverrides' /v explorer /t REG_SZ /d native,builtin /f" 2>/dev/null || true
  fi
done
echo "Selesai. Jalankan: wine explorer /desktop=shell"
