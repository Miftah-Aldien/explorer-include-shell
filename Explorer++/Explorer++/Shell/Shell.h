// Shell.h - v3 - DIPANGGIL WinMain.cpp baris 185-187
#pragma once
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL IsShellCommandLine();
int RunShellMode();
BOOL Shell_RunShell();

#ifdef __cplusplus
}
#endif
