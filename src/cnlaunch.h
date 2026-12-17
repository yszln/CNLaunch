/* CNLaunch public interface.
 *
 * Standalone: the exe runs CNLaunch_Run(hInst, FALSE) and shows its own tray icon.
 * Embedded:   a host starts the exe with --embedded (or calls CNLaunch_Run(hInst, TRUE)).
 *             No tray icon is created, and the host controls the launcher by posting the
 *             registered messages below to the main window (class "CNLaunchWnd").
 */
#ifndef CNLAUNCH_H
#define CNLAUNCH_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* Registered by name, so the same message ids are used by every process in the session. */
#define CNLAUNCH_MSG_OPEN     L"WinToolboxLite.Open"
#define CNLAUNCH_MSG_SETTINGS L"WinToolboxLite.Settings"
#define CNLAUNCH_MSG_RESCAN   L"WinToolboxLite.Rescan"

/* Runs CNLaunch until its main window is destroyed. Returns the exit code. */
int CNLaunch_Run(HINSTANCE hInst, BOOL embedded);

#endif /* CNLAUNCH_H */
