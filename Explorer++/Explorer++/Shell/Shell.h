// Shell.h - v4 - SAMAKAN dengan WinMain.cpp baris 185
// WinMain.cpp sudah ada: #include "Shell/Shell.h" (baris 11)
// WinMain.cpp manggil: IsShellCommandLine(GetCommandLineW()) -> 1 argumen LPCWSTR
#pragma once
#include <windows.h>

BOOL IsShellCommandLine(LPCWSTR pszCommandLine);
int RunShellMode();
BOOL Shell_RunShell();
