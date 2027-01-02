/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explorer process host: desktop thread, shell services, autostart and taskbar preferences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern HINSTANCE hExplorerInstance;
extern HANDLE hProcessHeap;
extern HKEY hkExplorer;

HANDLE DesktopCreateWindow(ITrayWindow *Tray);
VOID DesktopDestroyShellWindow(HANDLE Desktop);

HRESULT InitShellServices(HDPA *Services);
HRESULT ShutdownShellServices(HDPA Services);

VOID Autostart_RunMachineOnce(VOID);
VOID Autostart_Begin(VOID);

/* The registry value that keeps the place of the taskbar, in the form Windows gives it */
typedef struct _TASKBAR_PLACEMENT
{
    DWORD cbSize;
    LONG Reserved;
    union
    {
        DWORD Flags;
        struct
        {
            DWORD HidesItself : 1;
            DWORD StaysOnTop : 1;
            DWORD SmallStartIcons : 1;
            DWORD NoClock : 1;
        };
    };
    DWORD Position;
    SIZE Size;
    RECT Bounds;
} TASKBAR_PLACEMENT;

C_ASSERT(sizeof(TASKBAR_PLACEMENT) == 40);

struct TaskbarSettings
{
    TASKBAR_PLACEMENT Placement;
    BOOL ClockSeconds, DateFirst;
    BOOL DesktopButton;
    BOOL GroupButtons, SmallButtons;
    BOOL HideIdleIcons;
    BOOL Locked;

    BOOL Load();
    BOOL Save();

    BOOL UseCompactTrayIcons() const { return SmallButtons; }
};

extern TaskbarSettings g_TaskbarSettings;
