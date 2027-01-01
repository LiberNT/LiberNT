#pragma once

/* Monitor object */
UINT IntGetMonitorsFromRect(LPCRECTL, HMONITOR *, PRECTL, DWORD, DWORD);

typedef struct _MONITOR
{
    HEAD head;
    struct _MONITOR* pMonitorNext;
    union
    {
        DWORD   dwMONFlags;
        struct
        {
            DWORD   IsVisible: 1;
            DWORD   IsPalette: 1;
            DWORD   IsPrimary: 1; /* Whether this is the primary monitor */
        };
    };
    RECT    rcMonitor;
    RECT    rcWork;
    HRGN    hrgnMonitor;
    SHORT   cFullScreen;
    SHORT   cWndStack;
    HDEV    hDev;
    UINT    Dpi;
} MONITOR, *PMONITOR;

NTSTATUS NTAPI UserAttachMonitor(IN HDEV hDev);
NTSTATUS NTAPI UserDetachMonitor(HDEV hDev);
NTSTATUS NTAPI UserUpdateMonitorSize(IN HDEV hDev);
NTSTATUS NTAPI UserSetMonitorDevice(IN HDEV hDevOld, IN HDEV hDevNew);
VOID NTAPI UserSetPrimaryMonitor(IN HDEV hDev);
PMONITOR NTAPI UserGetMonitorObject(IN HMONITOR);
HMONITOR FASTCALL IntGetMonitorFromRect(_In_ LPCRECTL pRect, _In_ DWORD dwFlags);
PMONITOR NTAPI UserGetPrimaryMonitor(VOID);
PMONITOR NTAPI UserGetMonitorFromHDev(HDEV hDev);
PMONITOR NTAPI UserMonitorFromRect(PRECTL,DWORD);
PMONITOR FASTCALL UserMonitorFromPoint(POINT,DWORD);
UINT NTAPI UserGetMonitorRects(PRECTL,UINT);
UINT NTAPI UserGetMonitorWorkRects(PRECT,PRECT,UINT);
BOOL NTAPI UserGetSnapWorkArea(POINT,LONG,PRECT);
PMONITOR NTAPI UserMonitorFromDevice(PCWSTR,const RECT*);
VOID NTAPI UserLoadMonitorDpis(VOID);
BOOL NTAPI UserSetMonitorDpi(PMONITOR,UINT);

/* EOF */
