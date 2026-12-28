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

static ULONG Moves, ReleasedDisconnected;
static BOOL FailMove, NoDisconnected;
static PDEVOBJ ParkedPdev;
/* Displays with settings that put them on the desktop */
static BOOL Saved[DISPLAY_COUNT];

PPDEVOBJ gppdevDetached;
BOOLEAN gbConsoleSession = TRUE;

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
    ParkedPdev.pGraphicsDevice->StateFlags &= ~(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE);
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

BOOL NTAPI PDEVOBJ_bReturnToDetachedDisplay(PPDEVOBJ ppdev) { return FALSE; }
VOID NTAPI PDEVOBJ_vReleaseDetachedDisplay(VOID) { gppdevDetached = NULL; }

/* The desktop is on one display; the sources of the others are on, so their devices list modes */
static VOID StartOnOnly(ULONG Only)
{
    ULONG i;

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
}

/* A display that cannot take the desktop does not extend the disconnected one either */
static VOID TestSavedCannot(VOID)
{
    StartOnOnly(0);
    Saved[1] = TRUE;
    FailMove = TRUE;
    Remove(1, 4);
    HOST_CHECK_MSG(RunPasses() <= 5, "updates go on without end while no display can take the desktop");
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

/* A desktop on several displays whose devices all go at once */
static VOID TestAllOfSeveral(ULONG Displays)
{
    StartOnOnly(0);
    StartDesktop(Displays);
    Devices[DISCONNECTED].DeviceObject = NULL;
    Devices[DISCONNECTED].szWinDeviceName[0] = 0;
    Moves = 0;
    Remove(7, 0);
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
    HOST_CHECK(UserSetDisplayTopology(Only == 0 ? SDC_TOPOLOGY_INTERNAL : SDC_TOPOLOGY_EXTERNAL, TRUE, FALSE) == ERROR_SUCCESS);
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

int main(void)
{
    ULONG i;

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
    TestReturn("the second comes back", 1, FALSE);
    TestReturn("the third comes back", 2, FALSE);
    TestReturn("the second comes back, its source off", 1, TRUE);
    TestPreferred();
    TestSavedPosition();
    TestSavedCannot();
    TestParkedGone();
    TestChangeMeanwhile();
    TestAllOfSeveral(2);
    TestAllOfSeveral(3);
    TestOthersJoined(2);
    TestOthersJoined(3);
    TestNoDisconnected();
    for (i = 0; i < 4; i++)
        TestRemovedAfterTopology(2 + (i >> 1), i & 1);
    return HOST_CHECK_DONE();
}
