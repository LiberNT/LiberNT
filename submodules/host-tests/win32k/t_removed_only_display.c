/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A desktop on one display moves to another display when the device of that one is removed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

/* The last one is the disconnected display, which has no device */
#define DISPLAY_COUNT 4
#define DISCONNECTED 3
#define EngDeviceIoControl DriverIoControl
#define EngpIsDisplayAttached NeverAttached
#define PDEVOBJ_bAttachDisplay AttachDisplay
#include "win32k_displays.h"
#undef EngDeviceIoControl
#undef EngpIsDisplayAttached
#undef PDEVOBJ_bAttachDisplay
#include <pthread.h>

static ULONG Moves, Returns, ReleasedDisconnected;
static BOOL FailMove, NoDisconnected;
static PDEVOBJ ParkedPdev;
/* Displays with settings that put them on the desktop */
static BOOL Saved[DISPLAY_COUNT];

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;

/* The names of the devices decide, as in the driver */
NTSTATUS NTAPI D3dkmtQueryDisplayDeviceSource(PCWSTR DeviceName, LUID *AdapterLuid, ULONG *VidPnSourceId)
{
    RtlZeroMemory(AdapterLuid, sizeof(*AdapterLuid));
    if (DeviceName[0] == 0)
        return STATUS_NOT_FOUND;
    *VidPnSourceId = DeviceName[wcslen(DeviceName) - 1] - L'0';
    return STATUS_SUCCESS;
}

/* No display has settings in the registry */
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }

BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE pGraphicsDevice) { return Saved[IndexOfDevice(pGraphicsDevice)]; }

/* The driver announces a display change when a source starts or stops driving an output */
DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    BOOL WasOn;
    DWORD Error;

    *Returned = 0;
    if (Device == NULL)
        return ERROR_INVALID_HANDLE;
    WasOn = SourceOn[IndexOfDevice(Device)];
    Error = DriverIoControl(Device, Code, In, InSize, Out, OutSize, Returned);
    if (WasOn != SourceOn[IndexOfDevice(Device)])
    {
        InterlockedExchange(&((PGRAPHICS_DEVICE)Device)->lMonitorEvent, 1);
        UserQueueDisplayConfigurationUpdate();
    }
    return Error;
}

PGRAPHICS_DEVICE NTAPI EngpGetDisconnectedGraphicsDevice(VOID)
{
    if (NoDisconnected)
        return NULL;
    _swprintf(Devices[DISCONNECTED].szWinDeviceName, L"\\\\.\\DISPLAY%u", DISCONNECTED + 1);
    SourceOn[DISCONNECTED] = TRUE;
    return &Devices[DISCONNECTED];
}

BOOLEAN EngpIsDisconnectedGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice) { return pGraphicsDevice->DeviceObject == NULL; }

VOID NTAPI EngpReleaseDisconnectedGraphicsDevice(VOID)
{
    if (DesktopDisplay(DISCONNECTED) != NULL)
        return;
    HOST_CHECK(gppdevDetached == NULL);
    ReleasedDisconnected += Devices[DISCONNECTED].szWinDeviceName[0] != 0;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
}

BOOL NTAPI PDEVOBJ_bMoveToDisplay(PPDEVOBJ ppdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    HOST_CHECK(ppdev == &GlobalPdev && gpmdev->cDev == 1 && gppdevDetached == NULL);
    HOST_CHECK(pGraphicsDevice != ppdev->pGraphicsDevice);
    HOST_CHECK(pGraphicsDevice->DeviceObject == NULL || SourceOn[IndexOfDevice(pGraphicsDevice)]);
    HOST_CHECK(!Removed[IndexOfDevice(pGraphicsDevice)]);
    if (FailMove && pGraphicsDevice->DeviceObject != NULL)
        return FALSE;
    Moves++;
    ParkedPdev.pGraphicsDevice = ppdev->pGraphicsDevice;
    ParkedPdev.pGraphicsDevice->StateFlags &= ~DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    ppdev->pGraphicsDevice = pGraphicsDevice;
    SetMode(ppdev, pdm);
    gppdevDetached = &ParkedPdev;
    return TRUE;
}

BOOL NTAPI PDEVOBJ_bAttachDisplay(PMDEVOBJ *ppmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm, PPDEVOBJ *pppdevDisplay)
{
    if (FailMove && Removed[IndexOfDevice(GlobalPdev.pGraphicsDevice)])
        return FALSE;
    return AttachDisplay(ppmdev, pGraphicsDevice, pdm, pppdevDisplay);
}

BOOL NTAPI PDEVOBJ_bReturnToDetachedDisplay(PPDEVOBJ ppdev)
{
    ppdev->pGraphicsDevice->StateFlags &= ~(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
    ppdev->pGraphicsDevice = gppdevDetached->pGraphicsDevice;
    ppdev->pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;
    gppdevDetached = NULL;
    Returns++;
    return TRUE;
}
VOID NTAPI PDEVOBJ_vReleaseDetachedDisplay(VOID) { gppdevDetached = NULL; }

static VOID ForgetLayouts(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(gapDisplayLayouts); i++)
    {
        if (gapDisplayLayouts[i] != NULL)
            ExFreePoolWithTag(gapDisplayLayouts[i], USERTAG_DISPLAYINFO);
        gapDisplayLayouts[i] = NULL;
    }
    giNextDisplayLayout = 0;
}

/* The desktop is on one display; the sources of the others are on, so their devices list modes */
static VOID StartOnOnly(ULONG Only)
{
    ULONG i;

    ForgetLayouts();
    StartDesktop(1);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
    Moves = ReleasedDisconnected = 0;
    FailMove = NoDisconnected = FALSE;
    RtlZeroMemory(Saved, sizeof(Saved));
    Unlocked = NULL;
    gppdevDetached = NULL;
    EngpSetPrimaryGraphicsDevice(&Devices[Only]);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        SourceOn[i] = TRUE;
        DriverModes[i].VisScreenWidth = Modes[i][0].dmPelsWidth;
        DriverModes[i].VisScreenHeight = Modes[i][0].dmPelsHeight;
        DriverModes[i].Frequency = 60;
        Devices[i].bSourceOff = Devices[i].bSourceOnToJoin = FALSE;
        Devices[i].StateFlags &= ~DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    }
    Devices[Only].StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    GlobalPdev.pGraphicsDevice = &Devices[Only];
}

static VOID CheckOn(const char *Case, ULONG Expected)
{
    ULONG i;

    HOST_CHECK_MSG(gUserDisplayDetachPending == 0, "%s: the removal is still pending", Case);
    HOST_CHECK_MSG(gUserDisplayConfigurationPending == 0, "%s: an update is still pending", Case);
    HOST_CHECK_MSG(gpmdev->cDev == 1, "%s: %u displays on the desktop", Case, gpmdev->cDev);
    HOST_CHECK_MSG(gppdevDetached == NULL, "%s: a display is still parked", Case);
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        HOST_CHECK_MSG((DesktopDisplay(i) != NULL) == (i == Expected), "%s: display %u is %s the desktop", Case, i, DesktopDisplay(i) ? "on" : "off");
        HOST_CHECK_MSG(!!(Devices[i].StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) == (i == Expected), "%s: flags of display %u", Case, i);
        HOST_CHECK_MSG(!!(Devices[i].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) == (i == Expected), "%s: main display %u", Case, i);
    }
    HOST_CHECK_MSG(gpmdev->ppdevGlobal->pdmwDev->dmPosition.x == 0 && gpmdev->ppdevGlobal->pdmwDev->dmPosition.y == 0,
                   "%s: the only display is not at the origin", Case);
    CheckNothingHeld();
}

/* The driver announces the sources that go on or off, and each announcement asks for another pass */
static ULONG RunPasses(VOID)
{
    ULONG Passes;

    for (Passes = 0; (gUserDisplayDetachPending != 0 || gUserDisplayConfigurationPending != 0) && Passes < 20; Passes++)
        co_UserProcessDisplayConfigurationUpdate();
    return Passes;
}

static VOID Remove(ULONG RemovedMask, ULONG NoMonitorMask)
{
    ULONG i;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        Removed[i] = (RemovedMask >> i) & 1;
        Lost[i] = (NoMonitorMask >> i) & 1;
    }
    if (gpmdev->cDev == 1)
        gUserDisplayDetachPending = 1;
    gUserDisplayConfigurationPending = 1;
}

static VOID Run(const char *Case, ULONG Only, ULONG RemovedMask, ULONG NoMonitorMask, ULONG Expected)
{
    StartOnOnly(Only);
    Remove(RemovedMask, NoMonitorMask);
    HOST_CHECK_MSG(RunPasses() <= 4, "%s: updates go on without end", Case);
    CheckOn(Case, Expected);
    HOST_CHECK_MSG(Moves == (Only != Expected), "%s: %u moves", Case, Moves);
}

/* The desktop comes back from the disconnected display to the first display that can show it */
static VOID TestReturn(const char *Case, ULONG Returning, BOOL SourceWasOff)
{
    StartOnOnly(0);
    Remove(1, 6);
    RunPasses();
    CheckOn(Case, DISCONNECTED);
    HOST_CHECK(Moves == 1 && ReleasedDisconnected == 0);

    /* An event that brings no display changes nothing */
    gUserDisplayConfigurationPending = 1;
    HOST_CHECK_MSG(RunPasses() <= 3, "%s: updates go on without end", Case);
    CheckOn(Case, DISCONNECTED);
    HOST_CHECK(Moves == 1);

    if (SourceWasOff)
    {
        SourceOn[Returning] = FALSE;
        Devices[Returning].bSourceOff = TRUE;
    }
    Lost[Returning] = FALSE;
    FailMove = TRUE;
    gUserDisplayConfigurationPending = 1;
    HOST_CHECK_MSG(RunPasses() <= 3, "%s: updates go on without end after a failed move", Case);
    CheckOn(Case, DISCONNECTED);
    FailMove = FALSE;
    gUserDisplayConfigurationPending = 1;
    HOST_CHECK_MSG(RunPasses() <= 3, "%s: updates go on without end after the return", Case);
    CheckOn(Case, Returning);
    HOST_CHECK_MSG(Moves == 2 && ReleasedDisconnected == 1, "%s: %u moves, released %u times", Case, Moves, ReleasedDisconnected);
}

/* The settings of the display that takes the desktop place it to the right of a display that went */
/* The output of the display that takes over was off: the driver announces the switch, and the desktop changes once */
static VOID TestSourceWasOff(VOID)
{
    StartOnOnly(0);
    Saved[1] = TRUE;
    SourceOn[1] = FALSE;
    Devices[1].bSourceOff = TRUE;
    Broadcasts = 0;
    Remove(1, 4);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("the display whose output was off takes over", 1);
    HOST_CHECK_MSG(Broadcasts == 1 && Devices[1].lMonitorEvent == 0, "the desktop changed %u times", Broadcasts);
}

static VOID TestSavedPosition(VOID)
{
    Modes[1][0].dmPosition.x = 1360;
    Run("a display saved to the right takes the desktop", 0, 1, 0, 1);
    TestReturn("a display saved to the right comes back", 1, FALSE);
    Modes[1][0].dmPosition.x = 0;
}

/* A display that joins the desktop by itself takes it before one without a monitor, which goes dark */
static VOID TestPreferred(VOID)
{
    StartOnOnly(0);
    Saved[2] = TRUE;
    Remove(1, 2);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("the display with a monitor is preferred", 2);

    StartOnOnly(0);
    Devices[2].bLeftThisSession = TRUE;
    Saved[1] = TRUE;
    Remove(1, 0);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("the display that was not taken off is preferred", 1);

    /* The one that was taken off comes first in the list, and its output goes off */
    StartOnOnly(0);
    Devices[1].bLeftThisSession = TRUE;
    Saved[2] = TRUE;
    Remove(1, 0);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("the first display was taken off", 2);
    HOST_CHECK_MSG(!SourceOn[1] && SourceOn[2], "the output of the display that was taken off is %s", SourceOn[1] ? "on" : "off");

    /* Two displays that stay: the second one joins the first and does not go dark in between */
    StartOnOnly(0);
    Saved[1] = Saved[2] = TRUE;
    Remove(1, 0);
    HOST_CHECK(RunPasses() <= 5);
    HOST_CHECK(DesktopDisplay(1) != NULL && DesktopDisplay(0) == NULL);
    HOST_CHECK_MSG(SourceSwitches[2] == 0, "the output of the second display is switched %u times", SourceSwitches[2]);
    CheckNothingHeld();
}

/* A display that cannot take the desktop does not extend the disconnected one either */
static VOID TestSavedCannot(VOID)
{
    StartOnOnly(0);
    Saved[1] = TRUE;
    FailMove = TRUE;
    Remove(1, 4);
    Devices[2].bLeftThisSession = TRUE;
    HOST_CHECK_MSG(RunPasses() <= 5, "updates go on without end while no display can take the desktop");
    HOST_CHECK_MSG(SourceSwitches[2] == 0, "a display that is not tried is switched");
    CheckOn("the present display cannot take the desktop", DISCONNECTED);
    FailMove = FALSE;
    gUserDisplayConfigurationPending = 1;
    HOST_CHECK(RunPasses() <= 5);
    CheckOn("the present display can take the desktop now", 1);
}

static VOID CheckMoveDone(VOID)
{
    HOST_CHECK(gDisplayBatch == DisplayBatchNone && gppdevDetached == NULL && gpmdev->cDev == 1);
    HOST_CHECK(GlobalPdev.pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
    HOST_CHECK(GlobalPdev.pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
}

static void *TakeOther(void *Context)
{
    UNICODE_STRING Name;
    DEVMODEW Mode;

    Mode = Modes[1][0];
    Mode.dmFields |= DM_POSITION;
    Mode.dmPosition.x = 1360;
    RtlInitUnicodeString(&Name, Devices[1].szWinDeviceName);
    HOST_CHECK(UserChangeDisplaySettings(&Name, &Mode, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    return NULL;
}

/* While the applications hear about the move, a program puts a display that got a monitor on the desktop */
static VOID TakeOtherMeanwhile(VOID)
{
    pthread_t Thread;

    Unlocked = NULL;
    CheckMoveDone();
    Lost[1] = FALSE;
    HOST_CHECK(pthread_create(&Thread, NULL, TakeOther, NULL) == 0);
    HOST_CHECK(pthread_join(Thread, NULL) == 0);
    HOST_CHECK(gpmdev->cDev == 2);
}

/* Switching one output raises an event for any display, which does not make the displays try again and again */
static VOID TestNoneCanTake(ULONG Announced)
{
    ULONG i;

    StartOnOnly(0);
    for (i = 1; i < 3; i++)
    {
        SourceOn[i] = FALSE;
        Devices[i].bSourceOff = TRUE;
    }
    FailMove = AnnounceSwitches = TRUE;
    AnnouncedDevice = Announced;
    Remove(1, 0);
    HOST_CHECK_MSG(RunPasses() <= 6, "the driver names display %u: updates go on without end while no display can take the desktop", Announced);
    CheckOn("no display can take the desktop", DISCONNECTED);
    HOST_CHECK(!SourceOn[1] && !SourceOn[2]);
    FailMove = AnnounceSwitches = FALSE;
    CheckNothingHeld();
}

/* Another display took the desktop: an event of a third one, which lists nothing yet, is still tried once more at once */
static VOID TestEventOfAnother(VOID)
{
    ULONG Before;

    StartOnOnly(0);
    SourceOn[2] = FALSE;
    Devices[2].bSourceOff = Devices[2].bLeftThisSession = TRUE;
    Remove(1, 0);
    Devices[2].lMonitorEvent = 1;
    Before = RunPasses();
    CheckOn("another display takes the desktop", 1);
    HOST_CHECK_MSG(Before == 2 && Devices[2].lMonitorEvent != 0, "%u updates, the event is %d", Before, (int)Devices[2].lMonitorEvent);
    Devices[2].lMonitorEvent = 0;
}

static VOID TestChangeMeanwhile(VOID)
{
    StartOnOnly(0);
    Remove(1, 6);
    Unlocked = TakeOtherMeanwhile;
    HOST_CHECK(RunPasses() <= 6);
    HOST_CHECK(Unlocked == NULL);
    HOST_CHECK(gpmdev->cDev == 1 && GlobalPdev.pGraphicsDevice == &Devices[1] && gppdevDetached == NULL);
    HOST_CHECK(Devices[1].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
    HOST_CHECK(ReleasedDisconnected == 1 && gUserDisplayConfigurationPending == 0);
    CheckNothingHeld();
}

/* A session shown remotely whose remote display goes together with the display that was parked for it */
static VOID TestParkedGone(VOID)
{
    StartOnOnly(1);
    ParkedPdev.pGraphicsDevice = &Devices[0];
    gppdevDetached = &ParkedPdev;
    Remove(3, 4);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("the parked display is gone too", DISCONNECTED);
}

/* The remote session asks for its own display again, whose device can be gone by then */
static VOID TestReturnToParked(BOOL Gone)
{
    LONG Result;

    StartOnOnly(1);
    ParkedPdev.pGraphicsDevice = &Devices[0];
    gppdevDetached = &ParkedPdev;
    Removed[0] = Gone;
    Returns = 0;
    Result = UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE);
    HOST_CHECK_MSG(Result == (Gone ? ERROR_GEN_FAILURE : ERROR_SUCCESS), "back to the parked display: %d", (int)Result);
    HOST_CHECK_MSG(Returns == !Gone, "the desktop is on a display that is gone");
    HOST_CHECK(DesktopDisplay(Gone ? 1 : 0) != NULL);
    gppdevDetached = NULL;
    CheckNothingHeld();
}

/* A desktop on several displays whose devices all go at once */
static VOID TestAllOfSeveral(ULONG Displays)
{
    StartOnOnly(0);
    StartDesktop(Displays);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
    Moves = 0;
    Remove(7, 0);
    co_UserProcessDisplayConfigurationUpdate();
    HOST_CHECK_MSG(gpmdev->cDev == 1 && DesktopDisplay(DISCONNECTED) != NULL, "%u removed displays stay after the update", gpmdev->cDev);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("every device of several goes", DISCONNECTED);
}

/* Other displays join after the device of the only display went and before the desktop thread hears of it */
static VOID TestOthersJoined(ULONG Displays)
{
    ULONG i;

    StartOnOnly(0);
    StartDesktop(Displays);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
    Remove(1, 0);
    gUserDisplayDetachPending = 1;
    HOST_CHECK(RunPasses() <= 4);
    HOST_CHECK_MSG(gpmdev->cDev == Displays - 1, "%u of %u other displays stay on the desktop", gpmdev->cDev, Displays - 1);
    HOST_CHECK(DesktopDisplay(0) == NULL && gppdevDetached == NULL);
    for (i = 1; i < Displays; i++)
        HOST_CHECK_MSG(DesktopDisplay(i) != NULL && SourceOn[i] && !Devices[i].bLeftThisSession, "display %u of %u left with the removed one", i, Displays);
    CheckNothingHeld();
}

/* Without memory for the disconnected display the desktop stays, and the next event tries again */
static VOID TestNoDisconnected(VOID)
{
    StartOnOnly(0);
    NoDisconnected = TRUE;
    Remove(7, 0);
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("no disconnected display", 0);
    NoDisconnected = FALSE;
    gUserDisplayConfigurationPending = 1;
    RunPasses();
    CheckOn("a disconnected display with the next event", DISCONNECTED);
}

/* SetDisplayConfig showed the desktop on the display Only alone, so the sources of the others are off */
static VOID StartTopology(ULONG Displays, ULONG Only)
{
    ULONG i;

    StartOnOnly(0);
    if (Displays == 2)
        Lost[2] = TRUE;
    if (Displays == 2)
        SourceOn[2] = FALSE;
    StartDesktop(Displays);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
    /* Of three displays, only winlogon gets the second one alone */
    LogonProcess = TRUE;
    HOST_CHECK(UserSetDisplayTopology(Only == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    LogonProcess = FALSE;
    HOST_CHECK(RunPasses() <= 4);
    CheckOn("one display only", Only);
    HOST_CHECK(gppdevDetached == NULL);
    for (i = 0; i < Displays; i++)
        HOST_CHECK_MSG(SourceOn[i] == (i == Only), "one display only: source %u", i);
    Moves = ReleasedDisconnected = 0;
}

/* The device of the display Only goes through the calls the device notification makes */
static ULONG RemoveOnly(ULONG Only, ULONG NoMonitorMask)
{
    ULONG i;

    for (i = 0; i < DISCONNECTED; i++)
        Lost[i] = (NoMonitorMask >> i) & 1;
    Removed[Only] = TRUE;
    InterlockedExchange(&Devices[Only].lMonitorEvent, 1);
    UserQueueDisplayDetach();
    UserQueueDisplayConfigurationUpdate();
    return RunPasses();
}

static VOID CheckSources(const char *Case, ULONG Mask)
{
    ULONG i;

    for (i = 0; i < DISCONNECTED; i++)
    {
        if (!Removed[i])
            HOST_CHECK_MSG(SourceOn[i] == ((Mask >> i) & 1), "%s: source %u is %s", Case, i, SourceOn[i] ? "on" : "off");
        HOST_CHECK(!Devices[i].bSourceOnToJoin);
    }
    HOST_CHECK(gpDisplayJoinThread == NULL && gDisplayBatch == DisplayBatchNone);
}

static VOID TestRemovedAfterTopology(ULONG Displays, ULONG Only)
{
    ULONG Other = 1 - Only, Absent = Displays == 2 ? 4 : 0;

    /* The connected display that the topology switched off takes the desktop */
    StartTopology(Displays, Only);
    HOST_CHECK_MSG(RemoveOnly(Only, Absent) <= 4, "a display switched off before: updates go on without end");
    CheckOn("a display switched off before takes the desktop", Other);
    CheckSources("a display switched off before takes the desktop", 1 << Other);

    /* It cannot, so it goes off again and the next event tries once more */
    StartTopology(Displays, Only);
    FailMove = TRUE;
    HOST_CHECK_MSG(RemoveOnly(Only, Absent) <= 5, "a display that cannot take the desktop: updates go on without end");
    CheckOn("a display switched off before cannot take the desktop", DISCONNECTED);
    CheckSources("a display switched off before cannot take the desktop", 0);
    FailMove = FALSE;
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 5);
    CheckOn("a display switched off before can take the desktop now", Other);
    CheckSources("a display switched off before can take the desktop now", 1 << Other);

    /* A display whose monitor is really gone is not switched on for it */
    StartTopology(Displays, Only);
    HOST_CHECK(RemoveOnly(Only, 7) <= 5);
    CheckOn("no monitor is left", DISCONNECTED);
    CheckSources("no monitor is left", 0);
    Lost[Other] = FALSE;
    InterlockedExchange(&Devices[Other].lMonitorEvent, 1);
    UserQueueDisplayConfigurationUpdate();
    HOST_CHECK(RunPasses() <= 5);
    CheckOn("a monitor comes back", Other);
    CheckSources("a monitor comes back", 1 << Other);
}

ULONG NTAPI RtlGetActiveConsoleId(VOID) { return 1; }
VOID NTAPI RtlSetActiveConsoleId(ULONG SessionId) { }
BOOLEAN NTAPI UserChangeConsoleInput(VOID) { return TRUE; }
VOID NTAPI EngpReleaseUnusedGraphicsDevices(VOID) { }
PPDEVOBJ NTAPI EngpGetDetachedPDEV(VOID) { return NULL; }
ULONG gulRemoteSessionId = MAXULONG;
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 1; }

/* The session gives the console away, from a display or from the disconnected one */
static VOID TestDetachConsole(BOOL Disconnected)
{
    StartOnOnly(0);
    if (Disconnected)
    {
        Remove(1, 6);
        RunPasses();
        CheckOn("before the console is given away", DISCONNECTED);
    }
    Moves = 0;
    HOST_CHECK(UserDetachConsole() == ERROR_SUCCESS);
    HOST_CHECK_MSG(Moves == !Disconnected, "%u moves to the disconnected display", Moves);
    HOST_CHECK(DesktopDisplay(DISCONNECTED) != NULL && gppdevDetached == NULL);
    HOST_CHECK(Devices[DISCONNECTED].StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);

    /* The displays are for the next console session now */
    RtlZeroMemory(Lost, sizeof(Lost));
    RtlZeroMemory(Removed, sizeof(Removed));
    gUserDisplayConfigurationPending = 1;
    RunPasses();
    HOST_CHECK_MSG(DesktopDisplay(DISCONNECTED) != NULL, "a session without the console takes a display");
    gbConsoleSession = TRUE;
    CheckNothingHeld();
}

/* The console is given away while there is no memory for the disconnected display */
static VOID TestDetachConsoleFails(VOID)
{
    StartOnOnly(0);
    NoDisconnected = TRUE;
    HOST_CHECK(UserDetachConsole() == ERROR_SUCCESS);
    HOST_CHECK_MSG(Moves == 0 && Returns == 0 && DesktopDisplay(0) != NULL, "the desktop left its display for none");
    HOST_CHECK(gppdevDetached == NULL && !gbConsoleSession);
    NoDisconnected = FALSE;
    gbConsoleSession = TRUE;
    CheckNothingHeld();
}

/* No desktop yet, or one whose PDEV has no device */
static VOID TestNoDesktop(VOID)
{
    PMDEVOBJ Desktop;

    StartOnOnly(0);
    Desktop = gpmdev;
    gpmdev = NULL;
    gUserDisplayDetachPending = gUserDisplayConfigurationPending = 1;
    HOST_CHECK(RunPasses() == 1);
    gpmdev = Desktop;
    GlobalPdev.pGraphicsDevice = NULL;
    gUserDisplayDetachPending = gUserDisplayConfigurationPending = 1;
    HOST_CHECK(RunPasses() == 1);
    HOST_CHECK(GlobalPdev.pGraphicsDevice == NULL && Moves == 0);
}

/* The applications hear of a change of the desktop, and only of a change */
static VOID TestNotified(VOID)
{
    StartOnOnly(0);
    gUserDisplayConfigurationPending = 1;
    RunPasses();
    HOST_CHECK_MSG(Broadcasts == 0, "%u messages without a change", Broadcasts);
    Remove(1, 6);
    RunPasses();
    HOST_CHECK_MSG(Broadcasts == 1, "%u messages after the desktop left its display", Broadcasts);
    HOST_CHECK_MSG(RemovedReleases != 0, "the removed device is not freed");
    Lost[1] = FALSE;
    gUserDisplayConfigurationPending = 1;
    RunPasses();
    CheckOn("a display comes back", 1);
    HOST_CHECK_MSG(Broadcasts == 2, "%u messages after the desktop came back", Broadcasts);
}

/* A display that is new and cannot take the desktop does not extend the disconnected one */
static VOID TestNewCannot(VOID)
{
    StartOnOnly(0);
    Remove(1, 6);
    RunPasses();
    Unarranged[1] = Saved[1] = TRUE;
    Lost[1] = FALSE;
    FailMove = TRUE;
    Devices[1].lMonitorEvent = 1;
    gUserDisplayConfigurationPending = 1;
    HOST_CHECK(RunPasses() <= 5);
    CheckOn("a new display cannot take the desktop", DISCONNECTED);
    Unarranged[1] = FALSE;
    FailMove = FALSE;
}

/* The program asks for one display while the device of another goes */
static VOID TestTopologyWithRemoved(VOID)
{
    StartOnOnly(0);
    StartDesktop(2);
    Lost[2] = TRUE;
    Removed[0] = TRUE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    HOST_CHECK_MSG(DesktopDisplay(1) != NULL && gpmdev->cDev == 1, "the desktop stays on the removed display");
    gUserDisplayConfigurationPending = 0;

    /* Both devices are gone */
    StartOnOnly(0);
    StartDesktop(2);
    Lost[2] = Lost[DISCONNECTED] = TRUE;
    Removed[0] = Removed[1] = TRUE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_GEN_FAILURE);
    HOST_CHECK(gpmdev->cDev == 2);
    gUserDisplayConfigurationPending = 0;

    /* One display, and no other has a monitor */
    StartOnOnly(0);
    Lost[1] = Lost[2] = TRUE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_GEN_FAILURE);
    HOST_CHECK(DesktopDisplay(0) != NULL);
    gUserDisplayConfigurationPending = 0;

    /* A trial does not move a remote session, and without a parked display there is nothing to do */
    StartOnOnly(1);
    ParkedPdev.pGraphicsDevice = &Devices[0];
    gppdevDetached = &ParkedPdev;
    Returns = 0;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, FALSE, FALSE) == ERROR_SUCCESS);
    HOST_CHECK_MSG(Returns == 0, "a trial moves the desktop");
    gppdevDetached = NULL;
    gbConsoleSession = FALSE;
    HOST_CHECK(UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
    HOST_CHECK(Returns == 0);
    gbConsoleSession = TRUE;
    CheckNothingHeld();
}

/* A desktop on several removed displays stays whole when none of them can leave */
static VOID TestCannotLeave(VOID)
{
    StartOnOnly(0);
    StartDesktop(2);
    Removed[0] = Removed[1] = TRUE;
    FailDetach = TRUE;
    UserLeaveRemovedDisplays();
    HOST_CHECK_MSG(gpmdev->cDev == 2 && Moves == 0, "%u displays and %u moves when no display can leave", gpmdev->cDev, Moves);
    FailDetach = FALSE;
    gUserDisplayConfigurationPending = 0;
    CheckNothingHeld();
}

/* A session without the console asks for the external display */
static VOID TestExternalWithoutConsole(BOOL Fails)
{
    StartOnOnly(0);
    Lost[2] = TRUE;
    FailMove = Fails;
    gbConsoleSession = FALSE;
    HOST_CHECK_MSG(UserSetDisplayTopology(SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == (Fails ? ERROR_GEN_FAILURE : ERROR_SUCCESS),
                   "a move that %s is reported wrong", Fails ? "fails" : "works");
    HOST_CHECK(DesktopDisplay(Fails ? 0 : 1) != NULL && Moves == (Fails ? 0 : 1));
    HOST_CHECK(Broadcasts == (Fails ? 0 : 1));
    gbConsoleSession = TRUE;
    FailMove = FALSE;
    gppdevDetached = NULL;
    gUserDisplayConfigurationPending = 0;
    CheckNothingHeld();
}

/* The display that shows the desktop is asked to go while the one of the console is parked */
static VOID TestAskedWhileParked(VOID)
{
    StartOnOnly(1);
    ParkedPdev.pGraphicsDevice = &Devices[0];
    gppdevDetached = &ParkedPdev;
    Returns = 0;
    UserQueueDisplayDetach();
    RunPasses();
    HOST_CHECK_MSG(Returns == 1 && DesktopDisplay(0) != NULL, "the desktop does not return to the parked display");
}

/* A removed device stays listed while it is in use, and the device that returned has its NT name: the path names the new one */
static VOID TestPathOfReturned(ULONG Displays, BOOL WithMode)
{
    DISPLAYCONFIG_PATH_INFO Paths[2];
    DISPLAYCONFIG_MODE_INFO Mode;
    ULONG i;

    StartOnOnly(0);
    for (i = 0; i < DISCONNECTED; i++)
        _swprintf(Devices[i].szNtDeviceName, L"\\Device\\Video%u", i == 2 ? 1 : i);
    Removed[1] = TRUE;
    RtlZeroMemory(Paths, sizeof(Paths));
    RtlZeroMemory(&Mode, sizeof(Mode));
    Mode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
    Mode.sourceMode.width = 1360;
    Mode.sourceMode.height = 765;
    Mode.sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
    Mode.sourceMode.position.x = Displays == 2 ? 1360 : 0;
    for (i = 0; i < 2; i++)
    {
        Paths[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        Paths[i].sourceInfo.id = i;
        Paths[i].sourceInfo.modeInfoIdx = i == 1 && WithMode ? 0 : DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    HOST_CHECK(UserSetSuppliedDisplayConfig(Displays, &Paths[2 - Displays], 1, &Mode, SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_APPLY) == ERROR_SUCCESS);
    HOST_CHECK_MSG(DesktopDisplay(2) != NULL && DesktopDisplay(1) == NULL && gpmdev->cDev == Displays, "%u displays, the returned one is %s",
                   (ULONG)gpmdev->cDev, DesktopDisplay(2) != NULL ? "on" : "off");
    Removed[1] = FALSE;
    for (i = 0; i < DISCONNECTED; i++)
        RtlZeroMemory(Devices[i].szNtDeviceName, sizeof(Devices[i].szNtDeviceName));
}

int main(void)
{
    ULONG i, Balance;

    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        AddMode(i, 1360, 765);
        AddMode(i, 1024, 765);
    }
    Run("the second device goes", 1, 2, 0, 0);
    Run("the first device goes", 0, 1, 0, 1);
    Run("the third device goes", 2, 4, 0, 0);
    Run("the first two devices go", 0, 3, 0, 2);
    Run("the first device goes, the second has no monitor", 0, 1, 2, 2);
    Run("no device goes", 0, 0, 0, 0);
    Run("the first device goes, no other has a monitor", 0, 1, 6, DISCONNECTED);
    Run("the third device goes, no other has a monitor", 2, 4, 3, DISCONNECTED);
    Run("every device goes", 0, 7, 0, DISCONNECTED);
    for (i = 1; i <= 2; i++)
    {
        TestPathOfReturned(i, FALSE);
        TestPathOfReturned(i, TRUE);
    }
    TestReturn("the second comes back", 1, FALSE);
    TestReturn("the third comes back", 2, FALSE);
    TestReturn("the second comes back, its source off", 1, TRUE);
    TestPreferred();
    TestSourceWasOff();
    TestSavedPosition();
    for (i = 0; i < 3; i++)
        TestNoneCanTake(i);
    TestEventOfAnother();
    TestSavedCannot();
    TestParkedGone();
    TestReturnToParked(FALSE);
    TestReturnToParked(TRUE);
    TestChangeMeanwhile();
    TestAllOfSeveral(2);
    TestAllOfSeveral(3);
    TestOthersJoined(2);
    TestOthersJoined(3);
    TestNoDisconnected();
    TestDetachConsole(FALSE);
    TestDetachConsole(TRUE);
    TestDetachConsoleFails();
    TestNoDesktop();
    TestNotified();
    TestNewCannot();
    TestTopologyWithRemoved();
    TestAskedWhileParked();
    TestCannotLeave();
    TestExternalWithoutConsole(FALSE);
    TestExternalWithoutConsole(TRUE);
    Balance = HostPoolAllocations - HostPoolFrees;
    Run("the second device goes", 1, 2, 0, 0);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Balance, "a move leaks memory");
    for (i = 0; i < 4; i++)
        TestRemovedAfterTopology(2 + (i >> 1), i & 1);
    ForgetLayouts();
    return HOST_CHECK_DONE();
}
