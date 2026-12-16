#pragma once
#include <windows.h>
// Deklarasi HARUS sama persis dengan definisi di shell.cpp (root).
// bool, bukan BOOL -- build gagal C2556/C2371 kalau beda.
bool IsShellCommandLine(const wchar_t* cmd);
int RunShellMode(void);
