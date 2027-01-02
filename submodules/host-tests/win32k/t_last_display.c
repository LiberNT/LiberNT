/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop leaves its only display device for a display in memory and comes back to a real one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/displayout.c"
#include "session.h"
#include <string.h>

#define DEVICES 4

typedef struct _HOST_DEVICE
{
    BOOLEAN Present;
    BOOLEAN Monitor;
    W32K_PDEV *Open;
} HOST_DEVICE;

static HOST_DEVICE Devices[DEVICES];
static W32K_PDEV *Desktop[W32K_MAX_MONITORS];
static ULONG DesktopCount, LockDepth, Joins, Leaves, Timers, Changes;
static BOOLEAN JoinFails;

ULONG __cdecl DbgPrint(PCSTR Format, ...) { (VOID)Format; return 0; }
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { (VOID)Type; (VOID)Tag; return calloc(1, Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag) { (VOID)Tag; free(Pool); }
KIRQL NTAPI KeGetCurrentIrql(VOID) { return PASSIVE_LEVEL; }
VOID NTAPI KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN State) { (VOID)Event; (VOID)Type; (VOID)State; }
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { (VOID)Event; (VOID)Increment; (VOID)Wait; return 0; }
VOID NTAPI KeInitializeTimer(PKTIMER Timer) { (VOID)Timer; }
VOID NTAPI KeInitializeDpc(PRKDPC Dpc, PKDEFERRED_ROUTINE Routine, PVOID Context) { (VOID)Dpc; (VOID)Routine; (VOID)Context; }
BOOLEAN NTAPI KeCancelTimer(PKTIMER Timer) { (VOID)Timer; return FALSE; }
BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, PKDPC Dpc) { (VOID)Timer; (VOID)Due; (VOID)Dpc; Timers++; return FALSE; }

HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return (HSEMAPHORE)&LockDepth; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Lock) { (VOID)Lock; LockDepth++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Lock) { (VOID)Lock; HOST_CHECK(LockDepth != 0); LockDepth--; }
BOOL APIENTRY EngIsSemaphoreOwnedByCurrentThread(HSEMAPHORE Lock) { (VOID)Lock; return LockDepth != 0; }

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return FALSE; }
BOOLEAN W32kSessionOwnsConsole(VOID) { return TRUE; }
PLONG W32kMapAdapterCounter(VOID) { return NULL; }
VOID W32kWatchDisplayDevices(PW32K_DISPLAY_SIGNALS Signals) { (VOID)Signals; }
VOID NTAPI W32kRefreshComposition(VOID) { }
VOID W32kCountDisplayChange(VOID) { Changes++; }
VOID W32kFinishLayoutChange(PW32K_LAYOUT_CHANGE Change) { HOST_CHECK(LockDepth == 0); free(Change->Old); Change->Old = NULL; }
LONG W32kEngChangePdevMode(PW32K_PDEV Pdev, const DEVMODEW *Mode) { (VOID)Pdev; (VOID)Mode; return DISP_CHANGE_SUCCESSFUL; }
VOID W32kInitDisplayMode(PW32K_PDEV Pdev, PDEVMODEW Mode) { (VOID)Pdev; memset(Mode, 0, sizeof(*Mode)); Mode->dmSize = sizeof(*Mode); }
VOID W32kCurrentDisplaySettings(PW32K_DISPLAY_SNAPSHOT Snapshot, PDEVMODEW Mode) { (VOID)Snapshot; Mode->dmPelsWidth = 1024; Mode->dmPelsHeight = 768; Mode->dmBitsPerPel = 32; }
BOOLEAN W32kQueryDriverMode(PW32K_PDEV Pdev, PDEVMODEW Mode) { (VOID)Pdev; (VOID)Mode; return FALSE; }
VOID W32kPdevSize(PW32K_PDEV Pdev, PLONG Width, PLONG Height) { (VOID)Pdev; *Width = 1024; *Height = 768; }
BOOLEAN W32kStoredDisplayMode(PW32K_PDEV Pdev, PDEVMODEW Mode) { (VOID)Mode; return Pdev->DeviceNumber < DEVICES; }
BOOLEAN W32kStoredDisplayAttach(ULONG Number, PBOOLEAN Attached) { HOST_CHECK(Number < DEVICES); *Attached = Number == 0; return TRUE; }

BOOLEAN W32kIsDisplayDevicePresent(ULONG Number) { return Number < DEVICES && Devices[Number].Present; }
BOOLEAN W32kSourceHasMonitor(PW32K_PDEV Pdev) { return Pdev->DeviceNumber < DEVICES && Devices[Pdev->DeviceNumber].Monitor; }

BOOLEAN W32kQueryOtherDisplayDevice(const ULONG *Known, ULONG Count, ULONG Index, PULONG Number)
{
    ULONG Scan;

    for (*Number = 0; *Number < DEVICES; ++*Number)
    {
        for (Scan = 0; Scan < Count && Known[Scan] != *Number; Scan++)
            ;
        if (Scan == Count && Devices[*Number].Present && Index-- == 0)
            return TRUE;
    }
    return FALSE;
}

static W32K_PDEV *NewPdev(ULONG Number)
{
    W32K_PDEV *Pdev = calloc(1, sizeof(*Pdev));

    HOST_CHECK(Number == W32K_DISCONNECTED_DISPLAY || Number < DEVICES);
    Pdev->DeviceNumber = Number;
    Pdev->Watched = Number < DEVICES;
    Pdev->HadMonitor = W32kSourceHasMonitor(Pdev);
    return Pdev;
}

PW32K_PDEV W32kOpenDetachedPdev(ULONG Number) { return NewPdev(Number); }
VOID W32kCloseDetachedPdev(PW32K_PDEV Pdev) { free(Pdev); }

NTSTATUS W32kJoinPdev(ULONG Number, const DEVMODEW *Mode, PW32K_PDEV *Pdev)
{
    (VOID)Mode;
    HOST_CHECK_MSG(Number == W32K_DISCONNECTED_DISPLAY || Devices[Number].Present, "display %lu joins without a device", (unsigned long)Number);
    if (JoinFails)
        return STATUS_NO_MEMORY;
    Joins++;
    *Pdev = NewPdev(Number);
    return STATUS_SUCCESS;
}

VOID W32kLeavePdev(PW32K_PDEV Pdev)
{
    ULONG Index;

    for (Index = 0; Index < DesktopCount; Index++)
        HOST_CHECK_MSG(Desktop[Index] != Pdev, "a display leaves while the desktop is on it");
    Leaves++;
    free(Pdev);
}

ULONG W32kQueryDisplayPdevs(PW32K_PDEV *Pdevs, ULONG Count)
{
    HOST_CHECK(Count >= DesktopCount);
    memcpy(Pdevs, Desktop, DesktopCount * sizeof(*Pdevs));
    return DesktopCount;
}

NTSTATUS W32kReplaceMonitors(PW32K_PDEV *Pdevs, const RECTL *Rects, ULONG Count, PW32K_OLD_MONITORS *Old)
{
    HOST_CHECK(Count != 0 && Rects[0].left == 0 && Rects[0].top == 0);
    *Old = NULL;
    if (Count != DesktopCount || memcmp(Desktop, Pdevs, Count * sizeof(*Pdevs)) != 0)
    {
        *Old = calloc(1, sizeof(**Old));
        (*Old)->Count = DesktopCount;
    }
    memcpy(Desktop, Pdevs, Count * sizeof(*Pdevs));
    DesktopCount = Count;
    return STATUS_SUCCESS;
}

BOOLEAN W32kSnapshotDisplay(PCUNICODE_STRING Name, ULONG Index, PW32K_DISPLAY_SNAPSHOT Snapshot)
{
    HOST_CHECK(Name->Length == 0);
    memset(Snapshot, 0, sizeof(*Snapshot));
    if (Index < DesktopCount)
        Snapshot->Pdev = Desktop[Index];
    return Index < DesktopCount;
}

VOID W32kCloseDisplaySnapshot(PW32K_DISPLAY_SNAPSHOT Snapshot) { Snapshot->Pdev = NULL; }

static VOID Scan(ULONG Number, const char *Where)
{
    W32kSignalDisplayScan(W32kDisplaySignals);
    W32kProcessDisplayChanges();
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK_MSG(DesktopCount == 1 && Desktop[0]->DeviceNumber == Number, "%s: the desktop has %lu displays, the first is %lu instead of %lu",
                   Where, (unsigned long)DesktopCount, (unsigned long)Desktop[0]->DeviceNumber, (unsigned long)Number);
}

static VOID Start(VOID)
{
    memset(Devices, 0, sizeof(Devices));
    while (DesktopCount != 0)
        free(Desktop[--DesktopCount]);
    Devices[0].Present = Devices[0].Monitor = TRUE;
    Desktop[DesktopCount++] = NewPdev(0);
    Joins = Leaves = Timers = Changes = 0;
    JoinFails = FALSE;
}

int main(VOID)
{
    static const PCW32K_SESSION_PART Parts[] = { &W32kDisplayLayoutSessionPart };

    HostSessionState.UserState = HOST_SESSION_AREA(Parts);
    HOST_CHECK(NT_SUCCESS(W32kInitializeDisplayLayout()));

    Start();
    Scan(0, "nothing changed");
    HOST_CHECK(Joins == 0 && Leaves == 0 && Changes == 0);

    /* The device is disabled: the desktop gives it up at once, and stays in memory until something better is there */
    Devices[0].Present = FALSE;
    Scan(W32K_DISCONNECTED_DISPLAY, "the only device goes away");
    HOST_CHECK_MSG(Joins == 1 && Leaves == 1 && Timers == 0, "%lu joins, %lu leaves, %lu waits", (unsigned long)Joins, (unsigned long)Leaves, (unsigned long)Timers);
    Scan(W32K_DISCONNECTED_DISPLAY, "still none");
    HOST_CHECK(Joins == 1 && Leaves == 1 && Changes == 1);
    Devices[0].Present = TRUE;
    Scan(0, "the device is back");
    HOST_CHECK(Joins == 2 && Leaves == 2);

    /* Another card that nobody had on the desktop, with and without a monitor */
    Start();
    Devices[0].Present = FALSE;
    Devices[2].Present = TRUE;
    Scan(2, "a card without a monitor is left");
    Start();
    Devices[0].Present = FALSE;
    Scan(W32K_DISCONNECTED_DISPLAY, "the only device goes away again");
    Devices[1].Present = Devices[1].Monitor = TRUE;
    Scan(1, "another card arrives");

    /* Only the monitor is gone: the desktop keeps its device */
    Start();
    Devices[0].Monitor = FALSE;
    Scan(0, "the monitor is unplugged");
    HOST_CHECK(Joins == 0 && Leaves == 0);

    /* Without memory the desktop stays, and the removal is refused as before */
    Start();
    Devices[0].Present = FALSE;
    JoinFails = TRUE;
    Scan(0, "the display in memory cannot be made");
    JoinFails = FALSE;
    Scan(W32K_DISCONNECTED_DISPLAY, "the next scan makes it");

    return HOST_CHECK_DONE();
}
