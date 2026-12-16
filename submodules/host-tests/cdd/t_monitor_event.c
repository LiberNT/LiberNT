/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The event of a new monitor is kept until its mode could be set
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

static GRAPHICS_DEVICE Device;
static PDEVOBJ Pdev;
static MDEVOBJ Mdev;
static SERVERINFO ServerInfo;
static USER_SESSION Session;
static VIDEO_MODE_INFORMATION DriverMode;
static ULONG FailedQueries, ShortAnswers, FailedChanges, Queries, Changes, Wakes;
static BOOL NewEvent;
static PVOID Cursor = &Cursor;

PMDEVOBJ gpmdev = &Mdev;
PSERVERINFO gpsi = &ServerInfo;
PUSER_SESSION gpDisplaySession = &Session;
HDC hSystemBM;

VOID FASTCALL UserWakeDesktopThread(PUSER_SESSION p) { Wakes++; }
PGRAPHICS_DEVICE NTAPI EngpFindGraphicsDevice(PUNICODE_STRING Name, ULONG Index) { return Name != NULL || Index == 0 ? &Device : NULL; }
NTSTATUS EngpUpdateGraphicsDeviceList(VOID) { return STATUS_SUCCESS; }
VOID NTAPI PDEVOBJ_vRefreshModeList(PPDEVOBJ ppdev) { }

PPDEVOBJ NTAPI
EngpGetPDEV(PUNICODE_STRING Name)
{
    Pdev.cPdevRefs++;
    return &Pdev;
}

VOID NTAPI
PDEVOBJ_vRelease(PPDEVOBJ ppdev)
{
    HOST_CHECK(ppdev->cPdevRefs > 1);
    ppdev->cPdevRefs--;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    HOST_CHECK(Code == IOCTL_VIDEO_QUERY_CURRENT_MODE && OutSize == sizeof(DriverMode));
    Queries++;
    *Returned = 0;
    if (NewEvent)
    {
        NewEvent = FALSE;
        Device.lMonitorEvent = 1;
        UserQueueDisplayConfigurationUpdate();
    }
    if (FailedQueries != 0)
    {
        FailedQueries--;
        return ERROR_INVALID_PARAMETER;
    }
    if (ShortAnswers != 0)
    {
        ShortAnswers--;
        return ERROR_SUCCESS;
    }
    *(PVIDEO_MODE_INFORMATION)Out = DriverMode;
    *Returned = sizeof(DriverMode);
    return ERROR_SUCCESS;
}

BOOL
LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW Requested, PDEVMODEW *Selected, BOOL Closest)
{
    if (FailedChanges != 0)
    {
        FailedChanges--;
        return FALSE;
    }
    *Selected = ExAllocatePoolWithTag(PagedPool, sizeof(DEVMODEW), GDITAG_DEVMODE);
    **Selected = *Requested;
    return TRUE;
}

BOOL NTAPI
PDEVOBJ_bSwitchMode(PPDEVOBJ ppdev, PDEVMODEW pdm)
{
    Changes++;
    return TRUE;
}

PCURICON_OBJECT FASTCALL
UserSetCursor(PCURICON_OBJECT New, BOOL ForceChange)
{
    PVOID Old = Cursor;

    Cursor = New;
    return Old;
}

BOOL NTAPI PDEVOBJ_bIsScaled(PPDEVOBJ ppdev) { return FALSE; }
VOID MultiDisplayRect(PPDEVOBJ ppdev, PRECTL Rect) { RtlZeroMemory(Rect, sizeof(*Rect)); }
PPDEVOBJ MultiPrimaryDisplay(PMDEVOBJ pmdev) { return &Pdev; }
BOOL FASTCALL co_IntShowDesktop(PDESKTOP Desktop, ULONG Width, ULONG Height, BOOL bRedraw) { return TRUE; }
VOID FASTCALL UserForEachSessionDesktop(PUSER_SESSION p, VOID (FASTCALL *Callback)(PDESKTOP)) { }
BOOL FASTCALL UserSendNotifyMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) { return TRUE; }
VOID IntRestorePointerShape(VOID) { }
VOID IntCompositionOnDisplayChangeBegin(VOID) { }
VOID IntCompositionOnDisplayChangeEnd(VOID) { }
PDESKTOP FASTCALL IntGetActiveDesktop(VOID) { return NULL; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return NULL; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL NTAPI InitMetrics(VOID) { return TRUE; }
BOOL FASTCALL UserClipCursor(RECTL *Clip) { return TRUE; }
VOID FASTCALL DceResetActiveDCEs(PWND Window) { }
PMONITOR NTAPI UserMonitorFromPoint(POINTL Point, DWORD Flags) { return (PMONITOR)&Device; }
VOID FASTCALL IntUpdateMaximizedWindows(PWND Window) { }
VOID UserDpiDisplaysChanged(PWND Window) { }
VOID FASTCALL UserRedrawDesktop(VOID) { }
NTSTATUS NTAPI UserUpdateMonitorSize(HDEV hDev) { return STATUS_SUCCESS; }
VOID NTAPI UserSetPrimaryMonitor(HDEV hDev) { }
DWORD FASTCALL IntGetCharDimensions(HDC hdc, PTEXTMETRICW Metrics, PDWORD Height) { return 8; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

/* The desktop thread handles an update each time it is woken */
static VOID
Notify(BOOL Event)
{
    ULONG Turns = 0;

    if (Event)
        Device.lMonitorEvent = 1;
    UserQueueDisplayConfigurationUpdate();
    while (Wakes != 0)
    {
        Wakes = 0;
        co_UserProcessDisplayConfigurationUpdate();
        if (++Turns == 5)
            HostFail("a display change is tried without end");
    }
}

static VOID
Run(const char *Case, ULONG Failed, ULONG Short, ULONG Refused, BOOL Event, ULONG Width, ULONG Expected, BOOL Shown)
{
    PDEVMODEW Mode = ExAllocatePoolZero(PagedPool, sizeof(*Mode), GDITAG_DEVMODE);

    Mode->dmSize = sizeof(*Mode);
    Mode->dmBitsPerPel = 32;
    Mode->dmPelsWidth = 1024;
    Mode->dmPelsHeight = 600;
    Mode->dmDisplayFrequency = 60;
    if (Pdev.pdmwDev != NULL)
        ExFreePoolWithTag(Pdev.pdmwDev, GDITAG_DEVMODE);
    Pdev.pdmwDev = Mode;
    Pdev.cPdevRefs = 1;
    Pdev.pGraphicsDevice = &Device;
    Mdev.cDev = 1;
    Mdev.ppdevGlobal = &Pdev;
    Mdev.dev[0].ppdev = &Pdev;
    ServerInfo.BitCount = 32;
    wcscpy(Device.szWinDeviceName, L"\\\\.\\DISPLAY1");
    DriverMode.VisScreenWidth = Width;
    DriverMode.VisScreenHeight = 600;
    DriverMode.Frequency = 60;
    FailedQueries = Failed;
    ShortAnswers = Short;
    FailedChanges = Refused;
    NewEvent = Event;
    Queries = Changes = 0;

    Notify(TRUE);
    HOST_CHECK_MSG(Queries == Expected, "%s: the display is asked %u times, expected %u", Case, Queries, Expected);
    HOST_CHECK_MSG(Changes == (ULONG)Shown, "%s: the mode is set %u times", Case, Changes);
    HOST_CHECK_MSG(Pdev.pdmwDev->dmPelsWidth == (Shown ? Width : 1024), "%s: %u pixels wide", Case, (ULONG)Pdev.pdmwDev->dmPelsWidth);
    HOST_CHECK_MSG((Device.lMonitorEvent == 0) == (Shown || Width == 0), "%s: the event is %d", Case, (LONG)Device.lMonitorEvent);
    if (!Shown && Width != 0)
    {
        Notify(FALSE);
        HOST_CHECK_MSG(Changes == 1 && Pdev.pdmwDev->dmPelsWidth == Width, "%s: the next update brings the new mode", Case);
        HOST_CHECK_MSG(Device.lMonitorEvent == 0, "%s: the event is kept after it was applied", Case);
    }
    HOST_CHECK(gUserDisplayConfigurationPending == 0);
    HOST_CHECK(Pdev.cPdevRefs == 1 && Cursor == &Cursor);
}

int
main(void)
{
    Run("a new mode", 0, 0, 0, FALSE, 1920, 1, TRUE);
    Run("the current mode is not read once", 1, 0, 0, FALSE, 1920, 2, TRUE);
    Run("a short answer once", 0, 1, 0, FALSE, 1920, 2, TRUE);
    Run("the change is refused once", 0, 0, 1, FALSE, 1920, 2, TRUE);
    Run("the current mode is not read twice", 2, 0, 0, FALSE, 1920, 2, FALSE);
    Run("the change is refused twice", 0, 0, 2, FALSE, 1920, 2, FALSE);
    Run("a new event while the query fails", 1, 0, 0, TRUE, 1920, 2, TRUE);
    Run("the display has no mode", 0, 0, 0, FALSE, 0, 1, FALSE);

    FailedQueries = 1;
    Queries = Changes = 0;
    Notify(FALSE);
    HOST_CHECK_MSG(Queries == 1 && Changes == 0 && Device.lMonitorEvent == 0, "a display without an event is tried again");
    return HOST_CHECK_DONE();
}
