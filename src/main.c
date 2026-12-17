/* Standalone entry point. The library entry is CNLaunch_Run in cnlaunch.c. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>
#include "cnlaunch.h"

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int nShow)
{
    BOOL embedded = wcsstr(GetCommandLineW(), L"--embedded") != NULL;
    (void)hPrev;
    (void)cmdLine;
    (void)nShow;
    return CNLaunch_Run(hInst, embedded);
}
