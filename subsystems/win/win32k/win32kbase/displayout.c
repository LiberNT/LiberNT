/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The displays of the desktop: which are on it, in what mode and where
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engp.h"
#include <ntddvdeo.h>
#include "multilayout.h"
#include "dxgk/wddm_bridge.h"

#define W32K_TAG_DISPLAY_LAYOUT 'lK3W'

C_ASSERT(W32K_MAX_MONITORS == MULTI_LAYOUT_MAX_DISPLAYS);
C_ASSERT(W32K_MAX_DEVICE_NUMBER < RTL_BITS_OF(LONG64));

/* The layout a set of connected displays had when a monitor of it was unplugged */
typedef struct _W32K_REMEMBERED_LAYOUT
{
    ULONG64 OnDesktop;
    ULONG64 KeptOff;
    W32K_DISPLAY_LAYOUT Layout;
} W32K_REMEMBERED_LAYOUT, *PW32K_REMEMBERED_LAYOUT;

#define W32K_REMEMBERED_LAYOUTS 8

typedef struct _W32K_DISPLAY_LAYOUT_SESSION
{
    /* Held while the displays of the desktop change, before the user lock and the mode change lock */
    HSEMAPHORE W32kTopologyLock;
    PW32K_DISPLAY_SIGNALS W32kDisplaySignals;
    /* The displays that were taken off the desktop and stay off, one bit each */
    ULONG64 W32kDisplaysKeptOff;
    PW32K_REMEMBERED_LAYOUT W32kRememberedLayouts[W32K_REMEMBERED_LAYOUTS];
    ULONG W32kNextRememberedLayout;
} W32K_DISPLAY_LAYOUT_SESSION;

W32K_DEFINE_SESSION_PART(W32kDisplayLayoutSession, W32K_DISPLAY_LAYOUT_SESSION, NULL);

#define W32kDisplayLayoutSessionOf() W32K_BASE_SESSION(W32kDisplayLayoutSession, W32K_DISPLAY_LAYOUT_SESSION)
#define W32kTopologyLock (W32kDisplayLayoutSessionOf()->W32kTopologyLock)
#define W32kDisplaySignals (W32kDisplayLayoutSessionOf()->W32kDisplaySignals)
#define W32kDisplaysKeptOff (W32kDisplayLayoutSessionOf()->W32kDisplaysKeptOff)
#define W32kRememberedLayouts (W32kDisplayLayoutSessionOf()->W32kRememberedLayouts)
#define W32kNextRememberedLayout (W32kDisplayLayoutSessionOf()->W32kNextRememberedLayout)

static
VOID
NTAPI
W32kUnpluggedWaitIsOver(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    PW32K_DISPLAY_SIGNALS Signals = Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    ASSERT(Signals != NULL);

    if (InterlockedCompareExchange(&Signals->Unplugged, W32kUnpluggedOver, W32kUnpluggedWaits) == W32kUnpluggedWaits)
        W32kSignalDisplayScan(Signals);
}

NTSTATUS
W32kInitializeDisplayLayout(VOID)
{
    PW32K_DISPLAY_SIGNALS Signals;

    PAGED_CODE();
    ASSERT(W32kTopologyLock == NULL);
    ASSERT(W32kDisplaySignals == NULL);

    W32kTopologyLock = EngCreateSemaphore();
    if (W32kTopologyLock == NULL)
        return STATUS_NO_MEMORY;
    Signals = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Signals), W32K_TAG_DISPLAY_LAYOUT);
    if (Signals == NULL)
        return STATUS_NO_MEMORY;
    KeInitializeEvent(&Signals->Wake, SynchronizationEvent, FALSE);
    KeInitializeTimer(&Signals->UnpluggedTimer);
    KeInitializeDpc(&Signals->UnpluggedDpc, W32kUnpluggedWaitIsOver, Signals);
    W32kDisplaySignals = Signals;
    return STATUS_SUCCESS;
}

VOID
W32kStartWatchingDisplays(VOID)
{
    PAGED_CODE();
    ASSERT(W32kDisplaySignals != NULL);
    ASSERT(W32kDisplaySignals->Adapters == NULL);
    W32kDisplaySignals->Adapters = W32kMapAdapterCounter();
    W32kWatchDisplayDevices(W32kDisplaySignals);
}

VOID
W32kLockTopology(VOID)
{
    PAGED_CODE();
    ASSERT(W32kTopologyLock != NULL);
    ASSERT(!W32kIsUserLocked() || W32kIsTopologyLocked());
    EngAcquireSemaphore(W32kTopologyLock);
}

VOID
W32kUnlockTopology(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    EngReleaseSemaphore(W32kTopologyLock);
}

BOOLEAN
W32kIsTopologyLocked(VOID)
{
    return EngIsSemaphoreOwnedByCurrentThread(W32kTopologyLock) != FALSE;
}

PKEVENT
NTAPI
W32kDisplayChangeEvent(VOID)
{
    ASSERT(W32kDisplaySignals != NULL);
    return &W32kDisplaySignals->Wake;
}

VOID
W32kSignalDisplayScan(
    _Inout_ PW32K_DISPLAY_SIGNALS Signals)
{
    InterlockedExchange(&Signals->Scan, TRUE);
    KeSetEvent(&Signals->Wake, IO_NO_INCREMENT, FALSE);
}

VOID
W32kForgetDisplayChange(
    _In_ ULONG Number)
{
    ASSERT(Number <= W32K_MAX_DEVICE_NUMBER);
    InterlockedAnd64(&W32kDisplaySignals->Changed, ~(LONG64)(1ULL << Number));
}

/* The graphics kernel calls in the session's process, with its own locks held: the raw input thread does the work */
VOID
NTAPI
W32kDisplayCallout(
    _In_ PVOID Params)
{
    PVIDEO_WIN32K_CALLBACKS_PARAMS Callout = Params;
    PW32K_DISPLAY_SIGNALS Signals = W32kDisplaySignals;
    ULONG_PTR Cookie;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Callout == NULL)
        return;
    ASSERT(Signals != NULL);
    switch (Callout->CalloutType)
    {
        case VideoDxgkMonitorEventCallout:
            Cookie = (ULONG_PTR)Callout->PhysDisp;
            ASSERT(Cookie <= W32K_MAX_DEVICE_NUMBER + 1);
            if (Cookie != 0 && Cookie <= W32K_MAX_DEVICE_NUMBER + 1)
                InterlockedOr64(&Signals->Changed, (LONG64)(1ULL << (Cookie - 1)));
            InterlockedExchange(&Signals->Scan, TRUE);
            break;

        case VideoFindAdapterCallout:
            if (Callout->Param)
                InterlockedExchange(&Signals->Repaint, TRUE);
            break;

        case VideoRepaintDesktop:
            InterlockedExchange(&Signals->Repaint, TRUE);
            break;

        default:
            /* TODO: the other callouts */
            Callout->Status = STATUS_NOT_IMPLEMENTED;
            return;
    }
    KeSetEvent(&Signals->Wake, IO_NO_INCREMENT, FALSE);
    Callout->Status = STATUS_SUCCESS;
}

VOID
W32kKeepDisplayOff(
    _In_ ULONG Number,
    _In_ BOOLEAN Off)
{
    ASSERT(W32kIsTopologyLocked());
    ASSERT(Number <= W32K_MAX_DEVICE_NUMBER);

    if (Off)
        W32kDisplaysKeptOff |= 1ULL << Number;
    else
        W32kDisplaysKeptOff &= ~(1ULL << Number);
}

/* The displays on the desktop, the main one first, with their modes and places */
PW32K_DISPLAY_LAYOUT
W32kCaptureDisplayLayout(VOID)
{
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Empty = { 0 };
    PW32K_DISPLAY_LAYOUT Layout;
    PW32K_LAYOUT_DISPLAY Display;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), W32K_TAG_DISPLAY_LAYOUT);
    if (Layout == NULL)
        return NULL;
    while (Layout->Count < RTL_NUMBER_OF(Layout->Displays) && W32kSnapshotDisplay(&Empty, Layout->Count, &Snapshot))
    {
        Display = &Layout->Displays[Layout->Count++];
        Display->Number = Snapshot.Pdev->DeviceNumber;
        Display->Place = TRUE;
        W32kInitDisplayMode(Snapshot.Pdev, &Display->Mode);
        W32kCurrentDisplaySettings(&Snapshot, &Display->Mode);
        W32kCloseDisplaySnapshot(&Snapshot);
    }
    if (Layout->Count == 0)
    {
        W32kFreeDisplayLayout(Layout);
        return NULL;
    }
    return Layout;
}

VOID
W32kFreeDisplayLayout(
    _In_ PW32K_DISPLAY_LAYOUT Layout)
{
    PAGED_CODE();
    ExFreePoolWithTag(Layout, W32K_TAG_DISPLAY_LAYOUT);
}

/* The number of displays when the layout does not have it */
ULONG
W32kFindLayoutDisplay(
    _In_ const W32K_DISPLAY_LAYOUT *Layout,
    _In_ ULONG Number)
{
    ULONG Index;

    ASSERT(Layout->Count <= RTL_NUMBER_OF(Layout->Displays));
    for (Index = 0; Index < Layout->Count; Index++)
    {
        if (Layout->Displays[Index].Number == Number)
            break;
    }
    return Index;
}

VOID
W32kRemoveLayoutDisplay(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ ULONG Index)
{
    ASSERT(Index < Layout->Count);

    Layout->Count--;
    RtlMoveMemory(&Layout->Displays[Index], &Layout->Displays[Index + 1],
                  (Layout->Count - Index) * sizeof(Layout->Displays[0]));
}

static
PW32K_PDEV
W32kFindPdevOfNumber(
    _In_reads_(Count) PW32K_PDEV *Pdevs,
    _In_ ULONG Count,
    _In_ ULONG Number)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Pdevs[Index]->DeviceNumber == Number)
            return Pdevs[Index];
    }
    return NULL;
}

static
BOOLEAN
W32kIsSameMode(
    _In_ const DEVMODEW *Mode,
    _In_ const DEVMODEW *Current)
{
    return Mode->dmPelsWidth == Current->dmPelsWidth && Mode->dmPelsHeight == Current->dmPelsHeight &&
           Mode->dmBitsPerPel == Current->dmBitsPerPel && Mode->dmDisplayOrientation == Current->dmDisplayOrientation &&
           (Mode->dmDisplayFrequency == Current->dmDisplayFrequency || Mode->dmDisplayFrequency <= 1 ||
            Current->dmDisplayFrequency == 0);
}

/* The main display is at the origin and the others keep their place beside it, without gaps or overlaps */
static
VOID
W32kPlaceDisplays(
    _In_ const W32K_DISPLAY_LAYOUT *Layout,
    _In_reads_(Layout->Count) PW32K_PDEV *Pdevs,
    _Out_writes_(Layout->Count) PRECTL Rects)
{
    RECTL Placed[W32K_MAX_MONITORS];
    const W32K_LAYOUT_DISPLAY *Display;
    POINTL Origin = { 0, 0 };
    POINTL Position;
    ULONG PlacedCount = 0;
    ULONG Index;
    LONG Width;
    LONG Height;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    if (Layout->Displays[0].Place)
        Origin = Layout->Displays[0].Mode.dmPosition;
    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        W32kPdevSize(Pdevs[Index], &Width, &Height);
        RtlZeroMemory(&Rects[Index], sizeof(Rects[Index]));
        if (Index != 0 && !Display->Place)
        {
            Rects[Index].right = Width;
            Rects[Index].bottom = Height;
            continue;
        }
        if (Index != 0)
        {
            Rects[Index].left = Display->Mode.dmPosition.x - Origin.x;
            Rects[Index].top = Display->Mode.dmPosition.y - Origin.y;
        }
        Rects[Index].right = Rects[Index].left + Width;
        Rects[Index].bottom = Rects[Index].top + Height;
        Placed[PlacedCount++] = Rects[Index];
    }
    for (Index = 1; Index < Layout->Count; Index++)
    {
        if (Layout->Displays[Index].Place)
            continue;
        MultiLayoutPlaceNew(Placed, PlacedCount, Rects[Index].right, Rects[Index].bottom, FALSE, &Position);
        MultiLayoutMoveTo(&Rects[Index], Position.x, Position.y);
        Placed[PlacedCount++] = Rects[Index];
    }
    if (!MultiLayoutValid(Rects, Layout->Count))
        MultiLayoutClose(Rects, Layout->Count);
    ASSERT(Rects[0].left == 0);
    ASSERT(Rects[0].top == 0);
}

/*
 * Every change of the desktop's displays comes through here: displays join, take
 * their modes, become the monitors of the desktop, and only then do the others
 * leave. A failure puts back what was done. The caller tells the windows, once,
 * after it let go of the topology lock.
 */
LONG
W32kApplyDisplayLayout(
    _In_ const W32K_DISPLAY_LAYOUT *Layout,
    _Out_ PW32K_LAYOUT_CHANGE Change)
{
    PW32K_PDEV OldPdevs[W32K_MAX_MONITORS];
    PW32K_PDEV Pdevs[W32K_MAX_MONITORS];
    RECTL Rects[W32K_MAX_MONITORS];
    BOOLEAN Joined[W32K_MAX_MONITORS] = { FALSE };
    BOOLEAN ModeSet[W32K_MAX_MONITORS] = { FALSE };
    const W32K_LAYOUT_DISPLAY *Display;
    PW32K_DISPLAY_LAYOUT Old;
    ULONG OldCount;
    ULONG Done;
    ULONG Index;
    LONG Result = DISP_CHANGE_SUCCESSFUL;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    ASSERT(!W32kIsUserLocked());
    ASSERT(Layout->Count != 0);
    ASSERT(Layout->Count <= RTL_NUMBER_OF(Pdevs));

    RtlZeroMemory(Change, sizeof(*Change));
    Old = W32kCaptureDisplayLayout();
    if (Old == NULL)
        return DISP_CHANGE_FAILED;
    OldCount = W32kQueryDisplayPdevs(OldPdevs, RTL_NUMBER_OF(OldPdevs));
    ASSERT(OldCount == Old->Count);
    Change->OldDepth = Old->Displays[0].Mode.dmBitsPerPel;

    for (Done = 0; Done < Layout->Count; Done++)
    {
        Display = &Layout->Displays[Done];
        Pdevs[Done] = W32kFindPdevOfNumber(OldPdevs, OldCount, Display->Number);
        if (Pdevs[Done] == NULL)
        {
            if (!NT_SUCCESS(W32kJoinPdev(Display->Number, Display->Default ? NULL : &Display->Mode, &Pdevs[Done])))
            {
                Result = DISP_CHANGE_FAILED;
                break;
            }
            Joined[Done] = TRUE;
            continue;
        }
        Index = W32kFindLayoutDisplay(Old, Display->Number);
        ASSERT(Index < Old->Count);
        if (Display->Default || (!Display->Force && W32kIsSameMode(&Display->Mode, &Old->Displays[Index].Mode)))
            continue;
        Result = W32kEngChangePdevMode(Pdevs[Done], &Display->Mode);
        if (Result != DISP_CHANGE_SUCCESSFUL)
            break;
        ModeSet[Done] = TRUE;
    }
    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        W32kPlaceDisplays(Layout, Pdevs, Rects);
        if (!NT_SUCCESS(W32kReplaceMonitors(Pdevs, Rects, Layout->Count, &Change->Old)))
            Result = DISP_CHANGE_FAILED;
    }
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        while (Done-- != 0)
        {
            Index = W32kFindLayoutDisplay(Old, Layout->Displays[Done].Number);
            if (Joined[Done])
                W32kLeavePdev(Pdevs[Done]);
            else if (ModeSet[Done] && W32kEngChangePdevMode(Pdevs[Done], &Old->Displays[Index].Mode) != DISP_CHANGE_SUCCESSFUL)
                DPRINT1("win32kbase: display %lu did not take its old mode back\n", Layout->Displays[Done].Number + 1);
        }
        ASSERT(Change->Old == NULL);
        W32kFreeDisplayLayout(Old);
        return Result;
    }
    for (Index = 0; Index < Layout->Count; Index++)
    {
        Change->ModesSet = Change->ModesSet || ModeSet[Index];
        W32kKeepDisplayOff(Layout->Displays[Index].Number, FALSE);
    }
    for (Index = 0; Index < OldCount; Index++)
    {
        if (W32kFindLayoutDisplay(Layout, OldPdevs[Index]->DeviceNumber) < Layout->Count)
            continue;
        W32kKeepDisplayOff(OldPdevs[Index]->DeviceNumber, TRUE);
        W32kLeavePdev(OldPdevs[Index]);
    }
    W32kFreeDisplayLayout(Old);
    if (Change->ModesSet || Change->Old != NULL)
        W32kCountDisplayChange();
    return DISP_CHANGE_SUCCESSFUL;
}

/* NULL when the display is in memory or its device goes away */
static
PW32K_PDEV
W32kFindRemainingDisplay(
    _In_ ULONG Number)
{
    PW32K_PDEV Pdevs[W32K_MAX_MONITORS];
    PW32K_PDEV Pdev;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    Pdev = W32kFindPdevOfNumber(Pdevs, W32kQueryDisplayPdevs(Pdevs, RTL_NUMBER_OF(Pdevs)), Number);
    ASSERT(Pdev != NULL);
    if (Number == W32K_DISCONNECTED_DISPLAY || (Pdev->Watched && !W32kIsDisplayDevicePresent(Number)))
        return NULL;
    return Pdev;
}

static
BOOLEAN
W32kIsDesktopDisplayConnected(
    _In_ ULONG Number)
{
    PW32K_PDEV Pdev;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    Pdev = W32kFindRemainingDisplay(Number);
    if (Pdev == NULL)
        return FALSE;
    if (W32kSourceHasMonitor(Pdev))
        Pdev->HadMonitor = TRUE;
    else if (Pdev->HadMonitor)
        return FALSE;
    return TRUE;
}

/* A display whose driver lists a mode can be switched to before it reports a monitor, as the one of a remote session */
static
BOOLEAN
W32kFindDisplayWithoutMonitor(
    _In_ const W32K_DISPLAY_LAYOUT *Layout,
    _Out_ PULONG Number)
{
    ULONG Desktop[W32K_MAX_MONITORS];
    PW32K_PDEV Pdev;
    DEVMODEW Mode;
    BOOLEAN Found = FALSE;
    ULONG Index;
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Index = 0; Index < Layout->Count; Index++)
        Desktop[Index] = Layout->Displays[Index].Number;
    for (Slot = 0; !Found && W32kQueryOtherDisplayDevice(Desktop, Layout->Count, Slot, Number); Slot++)
    {
        Pdev = W32kOpenDetachedPdev(*Number);
        if (Pdev == NULL)
            continue;
        RtlZeroMemory(&Mode, sizeof(Mode));
        Found = !W32kSourceHasMonitor(Pdev) && W32kStoredDisplayMode(Pdev, &Mode);
        W32kCloseDetachedPdev(Pdev);
    }
    return Found;
}

/* Whether the desktop stays where it is for now, as a monitor that changes its size goes away and comes back */
static
BOOLEAN
W32kWaitForUnpluggedDisplays(
    _Inout_ PW32K_DISPLAY_SIGNALS Signals,
    _In_ const W32K_DISPLAY_LAYOUT *Current,
    _In_ BOOLEAN Stays)
{
    LARGE_INTEGER Due;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Index = 0; !Stays && Index < Current->Count; Index++)
        Stays = !W32kIsDisplayDevicePresent(Current->Displays[Index].Number);
    if (Stays)
    {
        InterlockedExchange(&Signals->Unplugged, W32kPluggedIn);
        KeCancelTimer(&Signals->UnpluggedTimer);
        return FALSE;
    }
    switch (InterlockedCompareExchange(&Signals->Unplugged, W32kUnpluggedWaits, W32kPluggedIn))
    {
        case W32kPluggedIn:
            Due.QuadPart = Int32x32To64(W32K_UNPLUGGED_WAIT_MS, -10000);
            KeSetTimer(&Signals->UnpluggedTimer, Due, &Signals->UnpluggedDpc);
            return TRUE;
        case W32kUnpluggedWaits:
            return TRUE;
        default:
            InterlockedExchange(&Signals->Unplugged, W32kPluggedIn);
            return FALSE;
    }
}

/* The numbers of the displays that have a monitor, on the desktop or off it, in ascending order */
ULONG
W32kQueryConnectedDisplays(
    _In_ const W32K_DISPLAY_LAYOUT *Layout,
    _Out_writes_to_(Count, return) PULONG Numbers,
    _In_ ULONG Count)
{
    ULONG Desktop[W32K_MAX_MONITORS];
    PW32K_PDEV Pdev;
    ULONG Found = 0;
    ULONG Number;
    ULONG Index;
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Index = 0; Index < Layout->Count; Index++)
    {
        Desktop[Index] = Layout->Displays[Index].Number;
        if (Found < Count && W32kIsDesktopDisplayConnected(Desktop[Index]))
            Numbers[Found++] = Desktop[Index];
    }
    for (Slot = 0; Found < Count && W32kQueryOtherDisplayDevice(Desktop, Layout->Count, Slot, &Number); Slot++)
    {
        Pdev = W32kOpenDetachedPdev(Number);
        if (Pdev == NULL)
            continue;
        if (W32kSourceHasMonitor(Pdev))
            Numbers[Found++] = Number;
        else
            W32kKeepDisplayOff(Number, FALSE);
        W32kCloseDetachedPdev(Pdev);
    }
    for (Index = 1; Index < Found; Index++)
    {
        Number = Numbers[Index];
        for (Slot = Index; Slot != 0 && Numbers[Slot - 1] > Number; Slot--)
            Numbers[Slot] = Numbers[Slot - 1];
        Numbers[Slot] = Number;
    }
    return Found;
}

static
VOID
W32kAddLayoutDisplay(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ const W32K_DISPLAY_LAYOUT *Current,
    _In_ ULONG Number)
{
    ULONG Index = W32kFindLayoutDisplay(Current, Number);
    PW32K_LAYOUT_DISPLAY Display = &Layout->Displays[Layout->Count];

    ASSERT(Layout->Count < RTL_NUMBER_OF(Layout->Displays));

    RtlZeroMemory(Display, sizeof(*Display));
    if (Index < Current->Count)
    {
        *Display = Current->Displays[Index];
    }
    else
    {
        Display->Number = Number;
        Display->Default = TRUE;
    }
    Layout->Count++;
}

static
ULONG64
W32kLayoutDisplays(
    _In_ const W32K_DISPLAY_LAYOUT *Layout)
{
    ULONG64 Displays = 0;
    ULONG Index;

    for (Index = 0; Index < Layout->Count; Index++)
        Displays |= 1ULL << Layout->Displays[Index].Number;
    return Displays;
}

static
VOID
W32kFreeRememberedLayout(
    _In_ ULONG Slot)
{
    ASSERT(W32kIsTopologyLocked());
    ASSERT(Slot < W32K_REMEMBERED_LAYOUTS);
    ASSERT(W32kRememberedLayouts[Slot] != NULL);
    ExFreePoolWithTag(W32kRememberedLayouts[Slot], W32K_TAG_DISPLAY_LAYOUT);
    W32kRememberedLayouts[Slot] = NULL;
}

/* The number of slots when no layout of exactly these displays is remembered */
static
ULONG
W32kFindRememberedLayout(
    _In_ ULONG64 Connected)
{
    ULONG Slot;

    ASSERT(W32kIsTopologyLocked());

    for (Slot = 0; Slot < W32K_REMEMBERED_LAYOUTS; Slot++)
    {
        if (W32kRememberedLayouts[Slot] != NULL &&
            (W32kRememberedLayouts[Slot]->OnDesktop | W32kRememberedLayouts[Slot]->KeptOff) == Connected)
        {
            break;
        }
    }
    return Slot;
}

/*
 * A monitor of the desktop was unplugged. One display that stands in for others
 * does not replace the layout that is still to come back for the same displays.
 */
static
VOID
W32kRememberDisplayLayout(
    _In_ const W32K_DISPLAY_LAYOUT *Current,
    _In_ ULONG64 Connected)
{
    ULONG64 OnDesktop = W32kLayoutDisplays(Current);
    ULONG64 Off = Connected & ~OnDesktop;
    PW32K_REMEMBERED_LAYOUT Remembered;
    BOOLEAN Attached;
    ULONG Number;
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Number = 0; Number <= W32K_MAX_DEVICE_NUMBER; Number++)
    {
        /* One that is about to join was not kept off, so nobody arranged this set of displays yet */
        if ((Off & (1ULL << Number)) && !(W32kDisplaysKeptOff & (1ULL << Number)) &&
            W32kStoredDisplayAttach(Number, &Attached) && Attached)
        {
            Off = 0;
        }
    }
    if (Current->Count == 1 && (Off == 0 || W32kFindRememberedLayout(OnDesktop | Off) < W32K_REMEMBERED_LAYOUTS))
        return;
    Remembered = ExAllocatePoolWithTag(PagedPool, sizeof(*Remembered), W32K_TAG_DISPLAY_LAYOUT);
    if (Remembered == NULL)
        return;
    Remembered->OnDesktop = OnDesktop;
    Remembered->KeptOff = Off;
    Remembered->Layout = *Current;
    for (Slot = 0; Slot < W32K_REMEMBERED_LAYOUTS; Slot++)
    {
        if (W32kRememberedLayouts[Slot] != NULL && Current->Count > 1 && W32kRememberedLayouts[Slot]->OnDesktop == OnDesktop)
            W32kFreeRememberedLayout(Slot);
    }
    Slot = W32kFindRememberedLayout(OnDesktop | Off);
    if (Slot < W32K_REMEMBERED_LAYOUTS)
        W32kFreeRememberedLayout(Slot);
    for (Slot = 0; Slot < W32K_REMEMBERED_LAYOUTS && W32kRememberedLayouts[Slot] != NULL; Slot++)
        ;
    if (Slot == W32K_REMEMBERED_LAYOUTS)
    {
        Slot = W32kNextRememberedLayout;
        W32kNextRememberedLayout = (Slot + 1) % W32K_REMEMBERED_LAYOUTS;
        W32kFreeRememberedLayout(Slot);
    }
    ASSERT(W32kRememberedLayouts[Slot] == NULL);
    W32kRememberedLayouts[Slot] = Remembered;
}

/* What is chosen for the displays that are connected replaces what was remembered for them */
VOID
W32kForgetConnectedLayout(VOID)
{
    ULONG Numbers[W32K_MAX_MONITORS];
    PW32K_DISPLAY_LAYOUT Current;
    ULONG64 Connected = 0;
    ULONG Count;
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Slot = 0; Slot < W32K_REMEMBERED_LAYOUTS && W32kRememberedLayouts[Slot] == NULL; Slot++)
        ;
    if (Slot == W32K_REMEMBERED_LAYOUTS)
        return;
    Current = W32kCaptureDisplayLayout();
    if (Current == NULL)
        return;
    Count = W32kQueryConnectedDisplays(Current, Numbers, RTL_NUMBER_OF(Numbers));
    while (Count != 0)
        Connected |= 1ULL << Numbers[--Count];
    Slot = W32kFindRememberedLayout(Connected);
    if (Slot < W32K_REMEMBERED_LAYOUTS)
        W32kFreeRememberedLayout(Slot);
    W32kFreeDisplayLayout(Current);
}

/*
 * The same displays are connected again: a layout that kept some of them off
 * comes back whole, and displays that were on one desktop take their modes,
 * their places and the main display they had when they join it again.
 */
static
BOOLEAN
W32kRecallDisplayLayout(
    _In_ const W32K_DISPLAY_LAYOUT *Current,
    _In_ ULONG64 Connected,
    _Inout_ PW32K_DISPLAY_LAYOUT Layout)
{
    ULONG64 OnDesktop = W32kLayoutDisplays(Current);
    ULONG Slot = W32kFindRememberedLayout(Connected);
    PW32K_REMEMBERED_LAYOUT Remembered;

    PAGED_CODE();

    if (Slot == W32K_REMEMBERED_LAYOUTS)
        return FALSE;
    Remembered = W32kRememberedLayouts[Slot];
    ASSERT(Remembered->Layout.Count != 0);
    if (Remembered->OnDesktop == OnDesktop ||
        (Remembered->KeptOff == 0 && Remembered->OnDesktop != W32kLayoutDisplays(Layout)))
    {
        return FALSE;
    }
    *Layout = Remembered->Layout;
    W32kFreeRememberedLayout(Slot);
    return TRUE;
}

/* The internal display is the first one with a monitor and every other one is external. A topology the desktop has already
 * changes nothing, unless it is to be reset. */
LONG
W32kSetDisplayTopology(
    _In_ UINT32 Topology,
    _In_ BOOLEAN Apply,
    _In_ BOOLEAN Reset)
{
    ULONG Numbers[W32K_MAX_MONITORS];
    PW32K_DISPLAY_LAYOUT Current;
    PW32K_DISPLAY_LAYOUT Layout;
    W32K_LAYOUT_CHANGE Change;
    LONG Error = ERROR_SUCCESS;
    BOOLEAN Same;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Topology == SDC_TOPOLOGY_INTERNAL || Topology == SDC_TOPOLOGY_CLONE || Topology == SDC_TOPOLOGY_EXTEND ||
           Topology == SDC_TOPOLOGY_EXTERNAL);

    RtlZeroMemory(&Change, sizeof(Change));
    W32kLockTopology();
    Current = W32kCaptureDisplayLayout();
    Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), W32K_TAG_DISPLAY_LAYOUT);
    if (Current == NULL || Layout == NULL)
    {
        Error = ERROR_GEN_FAILURE;
        goto Exit;
    }
    Count = W32kQueryConnectedDisplays(Current, Numbers, RTL_NUMBER_OF(Numbers));
    if (Count == 1 && Topology == SDC_TOPOLOGY_EXTERNAL && W32kFindDisplayWithoutMonitor(Current, &Numbers[1]))
        Count = 2;
    if (Count < 2 && Topology != SDC_TOPOLOGY_INTERNAL)
    {
        /* One display has nothing to be duplicated on, extended to or switched to */
        Error = ERROR_GEN_FAILURE;
        goto Exit;
    }
    if (Topology == SDC_TOPOLOGY_CLONE)
    {
        /* TODO: one picture on several displays */
        Error = ERROR_BAD_CONFIGURATION;
        goto Exit;
    }
    if (Count == 0)
        goto Exit;
    for (Index = Topology == SDC_TOPOLOGY_EXTERNAL ? 1 : 0; Index < (Topology == SDC_TOPOLOGY_INTERNAL ? 1 : Count); Index++)
        W32kAddLayoutDisplay(Layout, Current, Numbers[Index]);
    Same = W32kLayoutDisplays(Layout) == W32kLayoutDisplays(Current);
    for (Index = 0; Same && Reset && Index < Layout->Count; Index++)
        Layout->Displays[Index].Force = TRUE;
    if (Apply && (!Same || Reset) && W32kApplyDisplayLayout(Layout, &Change) != DISP_CHANGE_SUCCESSFUL)
        Error = ERROR_GEN_FAILURE;
    if (Apply && Error == ERROR_SUCCESS)
        W32kForgetConnectedLayout();

Exit:
    if (Layout != NULL)
        W32kFreeDisplayLayout(Layout);
    if (Current != NULL)
        W32kFreeDisplayLayout(Current);
    W32kUnlockTopology();
    W32kFinishLayoutChange(&Change);
    return Error;
}

/* A monitor that was replaced can have put its display into another mode */
static
VOID
W32kFollowDriverModes(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ ULONG64 Changed)
{
    PW32K_PDEV Pdevs[W32K_MAX_MONITORS];
    PW32K_LAYOUT_DISPLAY Display;
    PW32K_PDEV Pdev;
    DEVMODEW Mode;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    Count = W32kQueryDisplayPdevs(Pdevs, RTL_NUMBER_OF(Pdevs));
    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        Pdev = W32kFindPdevOfNumber(Pdevs, Count, Display->Number);
        if (Pdev == NULL || !(Changed & (1ULL << Display->Number)))
            continue;
        Mode = Display->Mode;
        if (W32kQueryDriverMode(Pdev, &Mode))
            Display->Mode = Mode;
    }
}

/* Runs on the raw input thread, which has the session and holds no lock */
VOID
NTAPI
W32kProcessDisplayChanges(VOID)
{
    PW32K_DISPLAY_SIGNALS Signals = W32kDisplaySignals;
    ULONG Numbers[W32K_MAX_MONITORS];
    PW32K_DISPLAY_LAYOUT Current;
    PW32K_DISPLAY_LAYOUT Layout;
    W32K_LAYOUT_CHANGE Change;
    ULONG64 Connected = 0;
    ULONG64 Changed;
    BOOLEAN Attached;
    BOOLEAN Recalled;
    ULONG Number;
    ULONG Count;
    ULONG Index;
    LONG Result;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (InterlockedExchange(&Signals->Repaint, FALSE))
        W32kRefreshComposition();
    if (!InterlockedExchange(&Signals->Scan, FALSE) || !W32kSessionOwnsConsole())
        return;

    RtlZeroMemory(&Change, sizeof(Change));
    W32kLockTopology();
    Changed = (ULONG64)InterlockedExchange64(&Signals->Changed, 0);
    Current = W32kCaptureDisplayLayout();
    Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), W32K_TAG_DISPLAY_LAYOUT);
    if (Current == NULL || Layout == NULL)
        goto Exit;
    Count = W32kQueryConnectedDisplays(Current, Numbers, RTL_NUMBER_OF(Numbers));
    for (Index = 0; Index < Count; Index++)
        Connected |= 1ULL << Numbers[Index];
    for (Index = 0; Index < Current->Count; Index++)
    {
        if (Connected & (1ULL << Current->Displays[Index].Number))
            W32kAddLayoutDisplay(Layout, Current, Current->Displays[Index].Number);
    }
    if (W32kWaitForUnpluggedDisplays(Signals, Current, Layout->Count != 0 || Count == 0))
    {
        InterlockedOr64(&Signals->Changed, (LONG64)Changed);
        Changed = 0;
        goto Exit;
    }
    if (Layout->Count != Current->Count && Count != 0 && Current->Displays[0].Number != W32K_DISCONNECTED_DISPLAY)
        W32kRememberDisplayLayout(Current, Connected);
    /* TODO: a new display extends the desktop */
    for (Index = 0; Index < Count && Layout->Count < RTL_NUMBER_OF(Layout->Displays); Index++)
    {
        if (W32kFindLayoutDisplay(Current, Numbers[Index]) < Current->Count ||
            (W32kDisplaysKeptOff & (1ULL << Numbers[Index])) ||
            !W32kStoredDisplayAttach(Numbers[Index], &Attached) || !Attached)
        {
            continue;
        }
        W32kAddLayoutDisplay(Layout, Current, Numbers[Index]);
    }
    /* The desktop is always somewhere: on a display that was off, where it is although nothing shows it, or in memory */
    if (Layout->Count == 0 && Count != 0)
        W32kAddLayoutDisplay(Layout, Current, Numbers[0]);
    for (Index = 0; Count == 0 && Index < Current->Count; Index++)
    {
        if (W32kFindRemainingDisplay(Current->Displays[Index].Number) != NULL)
            W32kAddLayoutDisplay(Layout, Current, Current->Displays[Index].Number);
    }
    if (Layout->Count == 0)
    {
        W32kAddLayoutDisplay(Layout, Current, W32kFindDisplayWithoutMonitor(Current, &Number) ? Number :
                             W32K_DISCONNECTED_DISPLAY);
    }
    Recalled = W32kRecallDisplayLayout(Current, Connected, Layout);
    W32kFollowDriverModes(Layout, Changed);
    Result = W32kApplyDisplayLayout(Layout, &Change);
    if (Result != DISP_CHANGE_SUCCESSFUL && Recalled)
    {
        /* Another monitor on the same output may lack the mode */
        for (Index = 0; Index < Layout->Count; Index++)
            Layout->Displays[Index].Default = W32kFindLayoutDisplay(Current, Layout->Displays[Index].Number) == Current->Count;
        Result = W32kApplyDisplayLayout(Layout, &Change);
    }
    if (Result != DISP_CHANGE_SUCCESSFUL)
        DPRINT1("win32kbase: the desktop does not follow its displays\n");
    /* A display that left with its monitor joins again with it, even when the monitor is back before the next scan */
    for (Index = 0; Index < Current->Count; Index++)
    {
        if (!(Connected & (1ULL << Current->Displays[Index].Number)))
            W32kKeepDisplayOff(Current->Displays[Index].Number, FALSE);
    }
    for (Index = 0; Change.Old != NULL && Index < Current->Count; Index++)
    {
        /* The displays of the layout and the monitors are in one order */
        ASSERT(Change.Old->Count == Current->Count);
        if (!(Connected & (1ULL << Current->Displays[Index].Number)))
            Change.Old->Unplugged |= 1UL << Index;
    }

Exit:
    if (Layout != NULL)
        W32kFreeDisplayLayout(Layout);
    if (Current != NULL)
        W32kFreeDisplayLayout(Current);
    W32kUnlockTopology();
    if (Change.ModesSet || Change.Old != NULL)
        W32kFinishLayoutChange(&Change);
    else if (Changed != 0)
        W32kRefreshComposition();
}
