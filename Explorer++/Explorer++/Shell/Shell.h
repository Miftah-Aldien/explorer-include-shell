// Shell Win7 untuk Explorer++ 1.4.0 (target: explorer.exe)
// Ditambahkan ke source Explorer++ 1.4.0.2299 (32-bit), tanpa mengubah File Manager-nya.
// Kalau explorer.exe dijalankan dengan /desktop=shell -> RunShellMode()
// Kalau tanpa arg itu -> Explorer++ biasa.
#pragma once
int RunShellMode();
bool IsShellCommandLine(const wchar_t *cmd);
