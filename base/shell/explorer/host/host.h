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

enum TrayIconsMode
{
    TIM_Default,
    TIM_NeverCompact,
    TIM_AlwaysCompact,
    TIM_Max = TIM_AlwaysCompact
};

typedef struct _TASKBAR_PLACEMENT
{
    DWORD cbSize;
    LONG Reserved;
    union
    {
        DWORD dwFlags;
        struct
        {
            DWORD AutoHide : 1;
            DWORD AlwaysOnTop : 1;
            DWORD SmSmallIcons : 1;
            DWORD HideClock : 1;
        };
    };
    DWORD Position;
    SIZE Size;
    RECT Rect;
} TASKBAR_PLACEMENT;

C_ASSERT(sizeof(TASKBAR_PLACEMENT) == 40);

enum
{
    TASKBAR_GLOM_ALWAYS = 0,
    TASKBAR_GLOM_WHEN_FULL = 1,
    TASKBAR_GLOM_NEVER = 2
};

struct TaskbarSettings
{
    BOOL bLock;
    DWORD dwGlomLevel;
    DWORD dwMMGlomLevel;
    BOOL bShowSeconds;
    BOOL bPreferDate;
    BOOL bHideInactiveIcons;
    BOOL bSmallIcons;
    TrayIconsMode eCompactTrayIcons;
    BOOL bShowDesktopButton;
    TASKBAR_PLACEMENT sr;

    BOOL Load();
    BOOL Save();

    BOOL UseCompactTrayIcons() const
    {
        if (eCompactTrayIcons == TIM_NeverCompact)
            return FALSE;
        if (eCompactTrayIcons == TIM_AlwaysCompact)
            return TRUE;
        return bSmallIcons;
    }
};

extern TaskbarSettings g_TaskbarSettings;
