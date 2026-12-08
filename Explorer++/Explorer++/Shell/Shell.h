// Shell.h - TIPIS FINAL v2
// Menyediakan 2 fungsi yang dipanggil WinMain.cpp (baris 185-187):
//   IsShellCommandLine() -> cek apakah perintah ini perintah shell
//   RunShellMode()       -> jalankan mode shell, lempar semua ke desktop.dll
// Plus Shell_RunShell() lama, biar yang manggil nama lama tetap jalan.
#pragma once
#include <windows.h>

BOOL IsShellCommandLine();
int RunShellMode();
BOOL Shell_RunShell();
