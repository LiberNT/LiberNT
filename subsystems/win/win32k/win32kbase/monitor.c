/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Monitors: the HMONITOR of each display, its rectangles and EnumDisplayMonitors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engp.h"
#include <ndk/kefuncs.h>
#include <ntddvdeo.h>
#include <ntstrsafe.h>
#include <d3dkmthk.h>
#include <libernt/displayrotate.h>
#include "dxgk/wddm_bridge.h"

#define W32K_TAG_DISPLAY_MODES 'jK3W'
#define W32K_TAG_DISPLAY_CHANGE 'DK3W'

C_ASSERT(W32K_MONITOR_DEFAULT_PRIMARY == MONITOR_DEFAULTTOPRIMARY);
C_ASSERT(W32K_MONITOR_DEFAULT_NEAREST == MONITOR_DEFAULTTONEAREST);

typedef struct _W32K_MONITOR
{
    W32K_USER_OBJECT Header;
    PW32K_PDEV Pdev;
    ULONG Cascaded;
    LONG ScaleStep;
} W32K_MONITOR, *PW32K_MONITOR;

/* What a display that left the desktop had, for its return in the same session */
typedef struct _W32K_DISPLAY_MEMORY
{
    BOOLEAN Known;
    LONG ScaleStep;
    ULONG Width;
    ULONG Height;
    ULONG BitsPerPixel;
    ULONG Frequency;
    ULONG Orientation;
    /* The size before the first change of its mode, 0 until then */
    ULONG StartWidth;
    ULONG StartHeight;
} W32K_DISPLAY_MEMORY, *PW32K_DISPLAY_MEMORY;

typedef struct _W32K_MONITOR_SESSION
{
    PW32K_MONITOR W32kMonitors[W32K_MAX_MONITORS];
    W32K_MONITOR_VIEW W32kMonitorViews[W32K_MAX_MONITORS];
    ULONG W32kMonitorCount;
    BOOLEAN W32kScalesOfDefaultUser;
    W32K_DISPLAY_MEMORY W32kDisplayMemory[W32K_MAX_DEVICE_NUMBER + 1];
} W32K_MONITOR_SESSION;

W32K_DEFINE_SESSION_PART(W32kMonitorSession, W32K_MONITOR_SESSION, NULL);

#define W32kMonitorSessionOf() W32K_BASE_SESSION(W32kMonitorSession, W32K_MONITOR_SESSION)
#define W32kMonitors (W32kMonitorSessionOf()->W32kMonitors)
#define W32kMonitorViews (W32kMonitorSessionOf()->W32kMonitorViews)
#define W32kMonitorCount (W32kMonitorSessionOf()->W32kMonitorCount)
#define W32kScalesOfDefaultUser (W32kMonitorSessionOf()->W32kScalesOfDefaultUser)
#define W32kDisplayMemory (W32kMonitorSessionOf()->W32kDisplayMemory)

static
BOOLEAN
W32kIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *A,
    _In_ const RECT *B)
{
    Result->left = max(A->left, B->left);
    Result->top = max(A->top, B->top);
    Result->right = min(A->right, B->right);
    Result->bottom = min(A->bottom, B->bottom);
    if (Result->left < Result->right && Result->top < Result->bottom)
        return TRUE;
    Result->left = Result->top = Result->right = Result->bottom = 0;
    return FALSE;
}

VOID
W32kPdevSize(
    _In_ PW32K_PDEV Pdev,
    _Out_ PLONG Width,
    _Out_ PLONG Height)
{
    if (Pdev->GdiInfo.ulHorzRes != 0 && Pdev->GdiInfo.ulVertRes != 0)
    {
        *Width = (LONG)Pdev->GdiInfo.ulHorzRes;
        *Height = (LONG)Pdev->GdiInfo.ulVertRes;
        return;
    }
    *Width = (LONG)Pdev->DevMode.dmPelsWidth;
    *Height = (LONG)Pdev->DevMode.dmPelsHeight;
}

#define W32K_MIN_SCALED_LINES 600
#define W32K_EDID_BLOCK 128

static const USHORT W32kScaleDpis[] = { 96, 120, 144, 168, 192, 216, 240, 288, 336, 384, 432, 480 };

/* The scale steps of a monitor count from the recommended one, the system DPI; a larger scale is offered while the
 * screen keeps 600 lines. A step outside that range is kept as it was asked for and takes the nearest scale. */
static
ULONG
W32kMonitorScaleRange(
    _In_ const RECT *Monitor,
    _Out_ PLONG Smallest,
    _Out_ PLONG Largest)
{
    ULONG SystemDpi = W32kGetSystemDpi();
    ULONG Height = (ULONG)max(Monitor->bottom - Monitor->top, 0);
    ULONG Recommended = 0;
    ULONG Last = 0;

    while (Recommended + 1 < RTL_NUMBER_OF(W32kScaleDpis) && W32kScaleDpis[Recommended + 1] <= SystemDpi)
        Recommended++;
    while (Last + 1 < RTL_NUMBER_OF(W32kScaleDpis) &&
           (ULONGLONG)Height * USER_DEFAULT_SCREEN_DPI / W32kScaleDpis[Last + 1] >= W32K_MIN_SCALED_LINES)
    {
        Last++;
    }
    Last = max(Last, Recommended);
    *Smallest = -(LONG)Recommended;
    *Largest = (LONG)(Last - Recommended);
    ASSERT(*Smallest <= 0);
    ASSERT(*Largest >= 0);
    return Recommended;
}

static
VOID
W32kUpdateMonitorDpiLocked(
    _In_ ULONG Index)
{
    LONG Smallest;
    LONG Largest;
    ULONG Recommended;
    LONG Step;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < W32kMonitorCount);

    Recommended = W32kMonitorScaleRange(&W32kMonitorViews[Index].Monitor, &Smallest, &Largest);
    Step = max(min(W32kMonitors[Index]->ScaleStep, Largest), Smallest);
    ASSERT((LONG)Recommended + Step >= 0);
    ASSERT((LONG)Recommended + Step < (LONG)RTL_NUMBER_OF(W32kScaleDpis));
    W32kMonitorViews[Index].Dpi = W32kScaleDpis[(LONG)Recommended + Step];
}

static PDEVICE_OBJECT W32kReferenceMonitorDevice(_In_ PW32K_PDEV Pdev, _In_ ULONG Index, _Out_ PULONG StateFlags);

/* The base block of the EDID the monitor device keeps in the registry, else the one its target reports */
static
BOOLEAN
W32kReadMonitorEdid(
    _In_ PW32K_PDEV Pdev,
    _In_ PCWSTR Device,
    _Out_writes_bytes_(W32K_EDID_BLOCK) PUCHAR Edid)
{
    static const UCHAR Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"EDID");
    PKEY_VALUE_PARTIAL_INFORMATION Info = NULL;
    RXGK_TARGET_INFO_PACKET Target;
    PDEVICE_OBJECT Monitor;
    BOOLEAN Found = FALSE;
    ULONG StateFlags;
    ULONG Length = 0;
    ULONG Source;
    LUID Adapter;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();
    C_ASSERT(sizeof(Target.Edid) == W32K_EDID_BLOCK);

    if (W32kIsStubDisplay(Pdev))
        return FALSE;
    Monitor = W32kReferenceMonitorDevice(Pdev, 0, &StateFlags);
    if (Monitor != NULL)
    {
        Status = IoOpenDeviceRegistryKey(Monitor, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key);
        if (NT_SUCCESS(Status))
        {
            Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, NULL, 0, &Length);
            if ((Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW) && Length != 0)
                Info = ExAllocatePoolWithTag(PagedPool, Length, W32K_TAG_DISPLAY_CHANGE);
            if (Info != NULL)
            {
                Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, Length, &Length);
                if (NT_SUCCESS(Status) && Info->Type == REG_BINARY && Info->DataLength >= W32K_EDID_BLOCK &&
                    RtlEqualMemory(Info->Data, Header, sizeof(Header)))
                {
                    RtlCopyMemory(Edid, Info->Data, W32K_EDID_BLOCK);
                    Found = TRUE;
                }
                ExFreePoolWithTag(Info, W32K_TAG_DISPLAY_CHANGE);
            }
            ZwClose(Key);
        }
        ObDereferenceObject(Monitor);
    }
    if (Found)
        return TRUE;
    Status = WddmBridgeQueryDisplayTarget(Device, &Adapter, &Source, &Target);
    if (!NT_SUCCESS(Status) || Target.Size == 0 || !(Target.Flags & RXGK_TARGET_INFO_CONNECTED) ||
        !(Target.Flags & RXGK_TARGET_INFO_EDID))
    {
        return FALSE;
    }
    RtlCopyMemory(Edid, Target.Edid, W32K_EDID_BLOCK);
    return TRUE;
}

/* The key of a monitor's scale in the user's settings: the model, serial number and date of its EDID, then its display */
static
VOID
W32kMonitorScaleName(
    _In_ PW32K_PDEV Pdev,
    _In_ PCWSTR Device,
    _Out_writes_(Count) PWCHAR Name,
    _In_ SIZE_T Count)
{
    UCHAR Edid[W32K_EDID_BLOCK];
    PCWSTR Display = wcsrchr(Device, L'\\') != NULL ? wcsrchr(Device, L'\\') + 1 : Device;
    ULONG Maker;
    NTSTATUS Status;

    PAGED_CODE();

    if (!W32kReadMonitorEdid(Pdev, Device, Edid))
    {
        Status = RtlStringCchPrintfW(Name, Count, L"NOEDID^%ws", Display);
    }
    else
    {
        Maker = ((ULONG)Edid[8] << 8) | Edid[9];
        Status = RtlStringCchPrintfW(Name, Count, L"%wc%wc%wc%04X%lu_%02X_%04X_%02X^%ws",
                                     L'@' + ((Maker >> 10) & 0x1F), L'@' + ((Maker >> 5) & 0x1F), L'@' + (Maker & 0x1F),
                                     Edid[10] | (Edid[11] << 8),
                                     Edid[12] | ((ULONG)Edid[13] << 8) | ((ULONG)Edid[14] << 16) | ((ULONG)Edid[15] << 24),
                                     Edid[16], 1990 + Edid[17], Edid[23], Display);
    }
    ASSERT(NT_SUCCESS(Status));
}

/* The scales the user chose, read once the user is known; a display without a choice has the recommended scale */
VOID
W32kLoadMonitorScales(
    _In_ BOOLEAN DefaultUser)
{
    WCHAR Name[W32K_SCALE_NAME_CHARS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Empty = { 0 };
    ULONG Index;
    LONG Step;

    PAGED_CODE();

    W32kLockTopology();
    W32kScalesOfDefaultUser = DefaultUser;
    for (Index = 0; W32kSnapshotDisplay(&Empty, Index, &Snapshot); Index++)
    {
        W32kMonitorScaleName(Snapshot.Pdev, Snapshot.Device, Name, RTL_NUMBER_OF(Name));
        Step = W32kLoadMonitorScale(DefaultUser, Name);
        W32kEnterUserExclusive();
        ASSERT(Index < W32kMonitorCount);
        ASSERT(W32kMonitors[Index]->Pdev == Snapshot.Pdev);
        W32kMonitors[Index]->ScaleStep = Step;
        W32kUpdateMonitorDpiLocked(Index);
        W32kLeaveUser();
        W32kCloseDisplaySnapshot(&Snapshot);
    }
    W32kUnlockTopology();
}

/* Moves a point between the monitors onto the nearest one */
VOID
W32kMovePointToMonitorLocked(
    _Inout_ PPOINT Point)
{
    RECT Probe = { Point->x, Point->y, Point->x, Point->y };
    const RECT *Bounds;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, &Probe, W32K_MONITOR_DEFAULT_NEAREST);
    if (Index == W32K_NO_MONITOR)
        return;
    ASSERT(Index < W32kMonitorCount);
    Bounds = &W32kMonitorViews[Index].Monitor;
    ASSERT(Bounds->left < Bounds->right);
    ASSERT(Bounds->top < Bounds->bottom);
    Point->x = min(max(Point->x, Bounds->left), Bounds->right - 1);
    Point->y = min(max(Point->y, Bounds->top), Bounds->bottom - 1);
}

BOOLEAN
W32kGetDisplayScale(
    _In_ PW32K_PDEV Pdev,
    _Out_ PLONG Smallest,
    _Out_ PLONG Current,
    _Out_ PLONG Largest)
{
    BOOLEAN Found = FALSE;
    ULONG Index;

    PAGED_CODE();

    *Smallest = *Current = *Largest = 0;
    W32kEnterUserShared();
    for (Index = 0; Index < W32kMonitorCount && !Found; Index++)
    {
        if (W32kMonitors[Index]->Pdev != Pdev)
            continue;
        W32kMonitorScaleRange(&W32kMonitorViews[Index].Monitor, Smallest, Largest);
        *Current = W32kMonitors[Index]->ScaleStep;
        Found = TRUE;
    }
    W32kLeaveUser();
    return Found;
}

NTSTATUS
W32kCreateMonitors(VOID)
{
    PW32K_PDEV Pdevs[W32K_MAX_MONITORS];
    PW32K_MONITOR_VIEW View;
    PW32K_MONITOR Monitor;
    HANDLE Handle;
    ULONG Count, Index;
    LONG Width, Height, Left, Top, NextLeft = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    Count = W32kQueryDisplayPdevs(Pdevs, RTL_NUMBER_OF(Pdevs));
    W32kEnterUserExclusive();
    ASSERT(W32kMonitorCount == 0);
    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(Pdevs[Index] != NULL);
        Monitor = W32kCreateUserObject(W32kUserMonitor, sizeof(*Monitor), NULL, &Handle);
        if (Monitor == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        ASSERT(W32kIsHandleValue(Handle));
        Monitor->Pdev = Pdevs[Index];

        W32kAcquireDynamicModeChangeLockShared();
        W32kPdevSize(Pdevs[Index], &Width, &Height);
        if (Index == 0)
        {
            Left = 0;
            Top = 0;
        }
        else if (Pdevs[Index]->DevMode.dmFields & DM_POSITION)
        {
            Left = Pdevs[Index]->DevMode.dmPosition.x;
            Top = Pdevs[Index]->DevMode.dmPosition.y;
        }
        else
        {
            /* FIXME: a display with no configured position is placed right of the previous ones */
            Left = NextLeft;
            Top = 0;
        }
        W32kReleaseDynamicModeChangeLockShared();

        View = &W32kMonitorViews[W32kMonitorCount];
        RtlZeroMemory(View, sizeof(*View));
        View->Handle = HandleToULong(Handle);
        View->Flags = Index == 0 ? W32K_MONITOR_PRIMARY : 0;
        View->Monitor.left = Left;
        View->Monitor.top = Top;
        View->Monitor.right = Left + Width;
        View->Monitor.bottom = Top + Height;
        View->Work = View->Monitor;
        C_ASSERT(RTL_NUMBER_OF(View->Device) == CCHDEVICENAME);
        Status = W32kDisplayName(Pdevs[Index], View->Device);
        ASSERT(NT_SUCCESS(Status));
        NextLeft = max(NextLeft, View->Monitor.right);
        W32kMonitors[W32kMonitorCount++] = Monitor;
        W32kUpdateMonitorDpiLocked(W32kMonitorCount - 1);
    }
    ASSERT(W32kMonitorCount <= W32K_MAX_MONITORS);
    ASSERT(W32kMonitorCount == 0 || (W32kMonitorViews[0].Flags & W32K_MONITOR_PRIMARY));
    W32kLeaveUser();
    W32kLoadMonitorScales(TRUE);
    return Status;
}

typedef struct _W32K_NEW_MONITORS
{
    PW32K_MONITOR Monitors[W32K_MAX_MONITORS];
    W32K_MONITOR_VIEW Views[W32K_MAX_MONITORS];
    LONG Steps[W32K_MAX_MONITORS];
    BOOLEAN Created[W32K_MAX_MONITORS];
} W32K_NEW_MONITORS, *PW32K_NEW_MONITORS;

static
ULONG
W32kFindMonitorOfPdev(
    _In_ PW32K_PDEV Pdev)
{
    ULONG Index;

    ASSERT(W32kIsTopologyLocked() || W32kIsUserLocked());

    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        if (W32kMonitors[Index]->Pdev == Pdev)
            return Index;
    }
    return W32K_NO_MONITOR;
}

/* FIXME: the scale kept for a display that returns is not compared with the monitor that is on it now */
static
LONG
W32kJoinedMonitorScale(
    _In_ PW32K_PDEV Pdev)
{
    WCHAR Name[W32K_SCALE_NAME_CHARS];
    WCHAR Device[CCHDEVICENAME];
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Pdev->DeviceNumber <= W32K_MAX_DEVICE_NUMBER);

    if (W32kDisplayMemory[Pdev->DeviceNumber].Known)
        return W32kDisplayMemory[Pdev->DeviceNumber].ScaleStep;
    Status = RtlStringCbPrintfW(Device, sizeof(Device), L"\\\\.\\DISPLAY%lu", Pdev->DeviceNumber + 1);
    ASSERT(NT_SUCCESS(Status));
    W32kMonitorScaleName(Pdev, Device, Name, RTL_NUMBER_OF(Name));
    return W32kLoadMonitorScale(W32kScalesOfDefaultUser, Name);
}

static
VOID
W32kRememberMonitorLocked(
    _In_ PW32K_MONITOR Monitor)
{
    PW32K_PDEV Pdev = Monitor->Pdev;
    PW32K_DISPLAY_MEMORY Memory = &W32kDisplayMemory[Pdev->DeviceNumber];
    LONG Width;
    LONG Height;

    ASSERT(W32kIsTopologyLocked());
    ASSERT(Pdev->DeviceNumber <= W32K_MAX_DEVICE_NUMBER);

    W32kPdevSize(Pdev, &Width, &Height);
    Memory->Known = TRUE;
    Memory->ScaleStep = Monitor->ScaleStep;
    Memory->Width = (ULONG)Width;
    Memory->Height = (ULONG)Height;
    Memory->BitsPerPixel = Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes;
    Memory->Frequency = Pdev->GdiInfo.ulVRefresh;
    Memory->Orientation = (Pdev->DevMode.dmFields & DM_DISPLAYORIENTATION) ? Pdev->DevMode.dmDisplayOrientation : DMDO_DEFAULT;
}

/* The monitor keeps the insets of its work area until the shell sets the area again */
static
VOID
W32kPlaceMonitorView(
    _Inout_ PW32K_MONITOR_VIEW View,
    _In_ const RECTL *Rect)
{
    RECT Old = View->Monitor;

    View->Monitor.left = Rect->left;
    View->Monitor.top = Rect->top;
    View->Monitor.right = Rect->right;
    View->Monitor.bottom = Rect->bottom;
    View->Work.left += View->Monitor.left - Old.left;
    View->Work.top += View->Monitor.top - Old.top;
    View->Work.right += View->Monitor.right - Old.right;
    View->Work.bottom += View->Monitor.bottom - Old.bottom;
    if (!W32kIntersectRect(&View->Work, &View->Work, &View->Monitor))
        View->Work = View->Monitor;
}

/* The desktop gets these monitors, the first one the main one; displays that stay keep their HMONITOR. Nothing changes on a failure. */
NTSTATUS
W32kReplaceMonitors(
    _In_reads_(Count) PW32K_PDEV *Pdevs,
    _In_reads_(Count) const RECTL *Rects,
    _In_ ULONG Count,
    _Outptr_result_maybenull_ PW32K_OLD_MONITORS *OldMonitors)
{
    PW32K_OLD_MONITORS Before;
    PW32K_NEW_MONITORS New;
    PW32K_MONITOR_VIEW View;
    BOOLEAN Changed;
    HANDLE Handle;
    ULONG Index;
    ULONG Old;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    ASSERT(!W32kIsUserLocked());
    ASSERT(Count != 0);
    ASSERT(Count <= W32K_MAX_MONITORS);
    ASSERT(Rects[0].left == 0);
    ASSERT(Rects[0].top == 0);

    *OldMonitors = NULL;
    Before = ExAllocatePoolZero(PagedPool, sizeof(*Before), W32K_TAG_DISPLAY_CHANGE);
    if (Before == NULL)
        return STATUS_NO_MEMORY;
    New = ExAllocatePoolZero(PagedPool, sizeof(*New), W32K_TAG_DISPLAY_CHANGE);
    if (New == NULL)
    {
        ExFreePoolWithTag(Before, W32K_TAG_DISPLAY_CHANGE);
        return STATUS_NO_MEMORY;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (W32kFindMonitorOfPdev(Pdevs[Index]) == W32K_NO_MONITOR)
            New->Steps[Index] = W32kJoinedMonitorScale(Pdevs[Index]);
    }

    W32kEnterUserExclusive();
    Changed = Count != W32kMonitorCount;
    Before->Count = W32kMonitorCount;
    C_ASSERT(sizeof(Before->Views) == sizeof(W32kMonitorViews));
    RtlCopyMemory(Before->Views, W32kMonitorViews, sizeof(Before->Views));
    for (Index = 0; Index < Count; Index++)
    {
        View = &New->Views[Index];
        Old = W32kFindMonitorOfPdev(Pdevs[Index]);
        if (Old != W32K_NO_MONITOR)
        {
            New->Monitors[Index] = W32kMonitors[Old];
            *View = W32kMonitorViews[Old];
            W32kPlaceMonitorView(View, &Rects[Index]);
            if (Old != Index || !RtlEqualMemory(&View->Monitor, &W32kMonitorViews[Old].Monitor, sizeof(View->Monitor)))
                Changed = TRUE;
        }
        else
        {
            New->Monitors[Index] = W32kCreateUserObject(W32kUserMonitor, sizeof(W32K_MONITOR), NULL, &Handle);
            if (New->Monitors[Index] == NULL)
            {
                Status = STATUS_NO_MEMORY;
                break;
            }
            ASSERT(W32kIsHandleValue(Handle));
            New->Created[Index] = TRUE;
            New->Monitors[Index]->Pdev = Pdevs[Index];
            New->Monitors[Index]->ScaleStep = New->Steps[Index];
            View->Handle = HandleToULong(Handle);
            RtlCopyMemory(&View->Monitor, &Rects[Index], sizeof(View->Monitor));
            View->Work = View->Monitor;
            Status = RtlStringCbPrintfW(View->Device, sizeof(View->Device), L"\\\\.\\DISPLAY%lu",
                                       Pdevs[Index]->DeviceNumber + 1);
            ASSERT(NT_SUCCESS(Status));
            Changed = TRUE;
        }
        View->Flags = (View->Flags & ~W32K_MONITOR_PRIMARY) | (Index == 0 ? W32K_MONITOR_PRIMARY : 0);
    }
    if (!NT_SUCCESS(Status))
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (New->Created[Index])
                W32kDestroyUserObject(New->Monitors[Index]);
        }
        Changed = FALSE;
    }
    else
    {
        for (Old = 0; Old < W32kMonitorCount; Old++)
        {
            for (Index = 0; Index < Count && New->Monitors[Index] != W32kMonitors[Old]; Index++)
                ;
            if (Index < Count)
                continue;
            W32kRememberMonitorLocked(W32kMonitors[Old]);
            W32kDestroyUserObject(W32kMonitors[Old]);
        }
        C_ASSERT(sizeof(New->Monitors) == sizeof(W32kMonitors));
        C_ASSERT(sizeof(New->Views) == sizeof(W32kMonitorViews));
        RtlCopyMemory(W32kMonitors, New->Monitors, sizeof(New->Monitors));
        RtlCopyMemory(W32kMonitorViews, New->Views, sizeof(New->Views));
        W32kMonitorCount = Count;
        for (Index = 0; Index < Count; Index++)
            W32kUpdateMonitorDpiLocked(Index);
        if (W32kGetPrimaryPdev() != Pdevs[0])
            W32kSetPrimaryPdevLocked(Pdevs[0]);
        ASSERT(W32kMonitors[0]->Pdev == W32kGetPrimaryPdev());
    }
    W32kLeaveUser();
    ExFreePoolWithTag(New, W32K_TAG_DISPLAY_CHANGE);
    if (Changed)
        *OldMonitors = Before;
    else
        ExFreePoolWithTag(Before, W32K_TAG_DISPLAY_CHANGE);
    return Status;
}

/* No name, or "DISPLAY", is the main display, whichever that is; the caller dereferences the PDEV */
PW32K_PDEV
NTAPI
W32kReferenceDisplayPdev(
    _In_opt_ PCUNICODE_STRING Name,
    _Out_opt_ PBOOLEAN FollowsPrimary)
{
    UNICODE_STRING Device;
    UNICODE_STRING Display = RTL_CONSTANT_STRING(L"DISPLAY");
    PW32K_PDEV Pdev = NULL;
    BOOLEAN Primary = Name == NULL || RtlEqualUnicodeString(Name, &Display, TRUE);
    ULONG Index;

    PAGED_CODE();

    if (FollowsPrimary != NULL)
        *FollowsPrimary = Primary;
    if (Primary)
    {
        W32kAcquireDynamicModeChangeLockShared();
        Pdev = W32kGetPrimaryPdev();
        if (Pdev != NULL)
            W32kReferencePdev(Pdev);
        W32kReleaseDynamicModeChangeLockShared();
        return Pdev;
    }
    W32kEnterUserShared();
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(W32kMonitors[Index] != NULL);
        RtlInitUnicodeString(&Device, W32kMonitorViews[Index].Device);
        if (RtlEqualUnicodeString(&Device, Name, TRUE))
        {
            Pdev = W32kMonitors[Index]->Pdev;
            W32kReferencePdev(Pdev);
            break;
        }
    }
    W32kLeaveUser();
    return Pdev;
}

/* The GDI display name of the monitor under the centre of a window, empty when no monitor holds it; FALSE when the handle names no window */
BOOLEAN
NTAPI
W32kGetWindowDisplayName(
    _In_ HWND Window,
    _Out_writes_(Count) PWCHAR Device,
    _In_ ULONG Count)
{
    RECT Rect;
    RECT Centre;
    ULONG Index;
    BOOLEAN Found;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(Count != 0);

    Device[0] = UNICODE_NULL;
    if (W32kFullCallbacks.WindowScreenRect == NULL)
        return FALSE;
    W32kEnterUserShared();
    Found = W32kFullCallbacks.WindowScreenRect(Window, &Rect);
    if (Found)
    {
        Centre.left = (LONG)(((LONGLONG)Rect.left + Rect.right) / 2);
        Centre.top = (LONG)(((LONGLONG)Rect.top + Rect.bottom) / 2);
        if (Centre.left < MAXLONG && Centre.top < MAXLONG)
        {
            Centre.right = Centre.left + 1;
            Centre.bottom = Centre.top + 1;
            Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, &Centre, 0);
            if (Index != W32K_NO_MONITOR)
            {
                ASSERT(Index < W32kMonitorCount);
                RtlStringCchCopyW(Device, Count, W32kMonitorViews[Index].Device);
            }
        }
    }
    W32kLeaveUser();
    return Found;
}

/* The GDI display name of the display a device context draws on */
NTSTATUS
NTAPI
W32kGetDcDisplayName(
    _In_ HDC Dc,
    _Out_writes_(Count) PWCHAR Device,
    _In_ ULONG Count)
{
    NTSTATUS Status;
    PVOID Pdev;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(Count != 0);

    Device[0] = UNICODE_NULL;
    if (W32kFullCallbacks.DcPdev == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = W32kFullCallbacks.DcPdev(Dc, &Pdev);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Pdev != NULL);
    Status = STATUS_INVALID_HANDLE;
    W32kEnterUserShared();
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(W32kMonitors[Index] != NULL);
        if (W32kMonitors[Index]->Pdev == Pdev)
        {
            Status = RtlStringCchCopyW(Device, Count, W32kMonitorViews[Index].Device);
            break;
        }
    }
    W32kLeaveUser();
    W32kDereferencePdev(Pdev);
    return Status;
}

/* Whether a present into a window reaches the screen: occluded for a hidden, minimized or empty one */
NTSTATUS
NTAPI
W32kGetWindowPresentState(
    _In_ HWND Window)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (W32kFullCallbacks.WindowPresentState == NULL)
        return STATUS_INVALID_HANDLE;
    W32kEnterUserShared();
    Status = W32kFullCallbacks.WindowPresentState(Window);
    W32kLeaveUser();
    return Status;
}

/* The display lost what the compositor presented last, so all of it is composed again */
VOID
NTAPI
W32kRefreshComposition(VOID)
{
    PAGED_CODE();

    if (W32kFullCallbacks.CompositionRefresh == NULL)
        return;
    W32kEnterUserExclusive();
    W32kFullCallbacks.CompositionRefresh();
    W32kLeaveUser();
}

/* Whether the caller is the compositor and presents all of an output it registered, at the place of that output; no window stands for the first output */
BOOLEAN
NTAPI
W32kIsCompositorOutputPresent(
    _Inout_ HWND *Window,
    _In_ const RECT *Source,
    _In_ const RECT *Destination,
    _Out_ PULONG VidPnSourceId)
{
    BOOLEAN Whole;

    PAGED_CODE();

    *VidPnSourceId = 0;
    if (W32kFullCallbacks.GpuOutputPresent == NULL)
        return FALSE;
    W32kEnterUserShared();
    Whole = W32kFullCallbacks.GpuOutputPresent(Window, Source, Destination, VidPnSourceId);
    W32kLeaveUser();
    return Whole;
}

ULONG
W32kGetMonitorCountLocked(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kMonitorCount;
}

BOOLEAN
W32kGetPrimaryMonitorLocked(
    _Out_ PRECT Monitor,
    _Out_ PRECT Work)
{
    ASSERT(W32kIsUserLocked());

    if (W32kMonitorCount == 0)
    {
        RtlZeroMemory(Monitor, sizeof(*Monitor));
        RtlZeroMemory(Work, sizeof(*Work));
        return FALSE;
    }
    ASSERT(W32kMonitorViews[0].Flags & W32K_MONITOR_PRIMARY);
    *Monitor = W32kMonitorViews[0].Monitor;
    *Work = W32kMonitorViews[0].Work;
    return TRUE;
}

BOOLEAN
NTAPI
W32kGetMonitorRectsLocked(
    _In_ const RECT *Rect,
    _In_ ULONG Flags,
    _Out_ PRECT Monitor,
    _Out_ PRECT Work)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Rect, Flags);
    if (Index == W32K_NO_MONITOR)
    {
        RtlZeroMemory(Monitor, sizeof(*Monitor));
        RtlZeroMemory(Work, sizeof(*Work));
        return FALSE;
    }
    ASSERT(Index < W32kMonitorCount);
    *Monitor = W32kMonitorViews[Index].Monitor;
    *Work = W32kMonitorViews[Index].Work;
    return TRUE;
}

static
ULONG
W32kCurrentOrientation(
    _In_ PW32K_PDEV Pdev)
{
    return (Pdev->DevMode.dmFields & DM_DISPLAYORIENTATION) ? Pdev->DevMode.dmDisplayOrientation : DMDO_DEFAULT;
}

static
ULONG
W32kTurnOfMonitor(
    _In_ ULONG Index)
{
    ULONG Turn;

    ASSERT(W32kIsUserLocked());
    ASSERT(Index < W32kMonitorCount);

    W32kAcquireDynamicModeChangeLockShared();
    Turn = W32kCurrentOrientation(W32kMonitors[Index]->Pdev);
    W32kReleaseDynamicModeChangeLockShared();
    ASSERT(Turn <= DISPLAY_TURN_MASK);
    return Turn & DISPLAY_TURN_MASK;
}

/* The number of displays on the desktop, and the DMDO_ value of each, two bits a display */
ULONG
NTAPI
W32kGetDisplayTurnsLocked(
    _Out_ PULONG Turns)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    *Turns = 0;
    for (Index = 0; Index < min(W32kMonitorCount, sizeof(*Turns) * 4); Index++)
        *Turns |= W32kTurnOfMonitor(Index) << (2 * Index);
    return W32kMonitorCount;
}

ULONG
NTAPI
W32kGetDisplayTurnLocked(
    _In_ PCWSTR Device)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        if (wcscmp(W32kMonitorViews[Index].Device, Device) == 0)
            return W32kTurnOfMonitor(Index);
    }
    return DMDO_DEFAULT;
}

/* The rectangle of a display's monitor while the display is on the desktop */
BOOLEAN
NTAPI
W32kFindDisplayRectLocked(
    _In_ PCWSTR Device,
    _Out_ PRECT Monitor)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        if (wcscmp(W32kMonitorViews[Index].Device, Device) != 0)
            continue;
        *Monitor = W32kMonitorViews[Index].Monitor;
        return TRUE;
    }
    RtlZeroMemory(Monitor, sizeof(*Monitor));
    return FALSE;
}

ULONG
NTAPI
W32kQueryMonitorAreas(
    _Out_writes_(Max) PRECT Monitors,
    _Out_writes_(Max) PRECT Work,
    _In_ ULONG Max)
{
    ULONG Count = min(W32kMonitorCount, Max);
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Index < Count; Index++)
    {
        Monitors[Index] = W32kMonitorViews[Index].Monitor;
        Work[Index] = W32kMonitorViews[Index].Work;
    }
    return Count;
}

/* Each window at the default place stands one step further down and right, within a quarter of the work area. The two
 * steps kept free to the right are those of the system DPI for a scaled program too. */
LONG
NTAPI
W32kNextCascadeOffset(
    _In_ const RECT *Rect,
    _In_ ULONG Flags,
    _In_ LONG Step,
    _In_ ULONG VirtualDpi)
{
    LONG Free = W32kGetSystemMetric(SM_CYSIZE) + W32kGetSystemMetric(SM_CYFRAME);
    PW32K_MONITOR Monitor;
    RECT Work;
    ULONG Index;
    LONG Offset;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Step > 0);

    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Rect, Flags);
    if (Index == W32K_NO_MONITOR)
        return 0;
    ASSERT(Index < W32kMonitorCount);
    Monitor = W32kMonitors[Index];
    ASSERT(Monitor != NULL);
    Work = W32kMonitorViews[Index].Work;
    if (VirtualDpi != 0)
        W32kDpiRectToLogical(&Work, VirtualDpi);
    Monitor->Cascaded++;
    Offset = (LONG)Monitor->Cascaded * Step;
    if (Offset + 2 * Free > (Work.right - Work.left) / 4 || Offset > (Work.bottom - Work.top) / 4)
    {
        Offset = Step;
        Monitor->Cascaded = 0;
    }
    return Offset;
}

BOOLEAN
NTAPI
W32kGetMonitorHandleRectsLocked(
    _In_ HMONITOR Monitor,
    _Out_ PRECT Rect,
    _Out_ PRECT Work)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        if (W32kMonitorViews[Index].Handle == HandleToULong(Monitor))
        {
            *Rect = W32kMonitorViews[Index].Monitor;
            *Work = W32kMonitorViews[Index].Work;
            return TRUE;
        }
    }
    RtlZeroMemory(Rect, sizeof(*Rect));
    RtlZeroMemory(Work, sizeof(*Work));
    return FALSE;
}

/* The DPI of a monitor, or the system DPI for NULL or a handle that names no monitor */
ULONG
NTAPI
W32kGetMonitorDpiLocked(
    _In_opt_ HMONITOR Monitor)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    if (Monitor != NULL)
    {
        for (Index = 0; Index < W32kMonitorCount; Index++)
        {
            if (W32kMonitorViews[Index].Handle == HandleToULong(Monitor))
                return W32kMonitorViews[Index].Dpi;
        }
    }
    return W32kGetSystemDpi();
}

/* The DPI of the monitor a rectangle is on, or nearest to */
ULONG
NTAPI
W32kGetRectDpiLocked(
    _In_ const RECT *Rect)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Rect, MONITOR_DEFAULTTONEAREST);
    if (Index == W32K_NO_MONITOR)
        return W32kGetSystemDpi();
    ASSERT(Index < W32kMonitorCount);
    ASSERT(W32kMonitorViews[Index].Dpi >= USER_DEFAULT_SCREEN_DPI);
    return W32kMonitorViews[Index].Dpi;
}

VOID
NTAPI
W32kGetVirtualScreenLocked(
    _Out_ PRECT Rect)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Rect, sizeof(*Rect));
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        const RECT *Monitor = &W32kMonitorViews[Index].Monitor;

        if (Index == 0)
        {
            *Rect = *Monitor;
            continue;
        }
        Rect->left = min(Rect->left, Monitor->left);
        Rect->top = min(Rect->top, Monitor->top);
        Rect->right = max(Rect->right, Monitor->right);
        Rect->bottom = max(Rect->bottom, Monitor->bottom);
    }
}

BOOLEAN
W32kSetMonitorWorkAreaLocked(
    _In_ const RECT *Work)
{
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    /* FIXME: a rectangle outside every monitor sets the work area of the primary monitor */
    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Work, MONITOR_DEFAULTTOPRIMARY);
    if (Index == W32K_NO_MONITOR)
        return FALSE;
    ASSERT(Index < W32kMonitorCount);
    W32kMonitorViews[Index].Work = *Work;
    return TRUE;
}

VOID
W32kPublishMonitorsLocked(
    _Inout_ PW32K_USER_SYSTEM_INFO System)
{
    W32K_MONITOR_VIEW Empty;
    RECT Virtual;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kMonitorCount <= RTL_NUMBER_OF(System->Monitors));

    RtlZeroMemory(&Empty, sizeof(Empty));
    for (Index = 0; Index < RTL_NUMBER_OF(System->Monitors); Index++)
    {
        RtlCopyMemory((PVOID)&System->Monitors[Index], Index < W32kMonitorCount ? &W32kMonitorViews[Index] : &Empty,
                      sizeof(Empty));
    }
    W32kGetVirtualScreenLocked(&Virtual);
    WriteULongNoFence(&System->MonitorCount, W32kMonitorCount);
    if (W32kMonitorCount != 0)
    {
        System->PrimaryMonitor = W32kMonitorViews[0].Monitor;
        System->WorkArea = W32kMonitorViews[0].Work;
    }
    else
    {
        RtlZeroMemory(&System->PrimaryMonitor, sizeof(System->PrimaryMonitor));
        RtlZeroMemory(&System->WorkArea, sizeof(System->WorkArea));
    }
    System->VirtualScreen = Virtual;
}

/* FIXME: the failure for an HDEV no monitor uses is not measured; ERROR_INVALID_PARAMETER stands in */
BOOL
NTAPI
NtUserGetHDevName(
    _In_ HDEV Device,
    _Out_writes_(CCHDEVICENAME) PWSTR UserName)
{
    WCHAR Name[CCHDEVICENAME];
    BOOLEAN Found = FALSE;
    ULONG Index;

    PAGED_CODE();
    C_ASSERT(sizeof(((PW32K_MONITOR_VIEW)NULL)->Device) == sizeof(Name));

    if (Device == NULL || UserName == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    ASSERT(W32kMonitorCount <= W32K_MAX_MONITORS);
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(W32kMonitors[Index] != NULL);
        if ((HDEV)W32kMonitors[Index]->Pdev != Device)
            continue;
        RtlCopyMemory(Name, W32kMonitorViews[Index].Device, sizeof(Name));
        Found = TRUE;
        break;
    }
    W32kLeaveUser();
    if (!Found)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    ASSERT(wcsnlen(Name, RTL_NUMBER_OF(Name)) < RTL_NUMBER_OF(Name));
    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
            ProbeForWrite(UserName, sizeof(Name), sizeof(WCHAR));
        RtlCopyMemory(UserName, Name, sizeof(Name));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = FALSE;
    }
    _SEH2_END;
    if (!Found)
        W32kSetLastError(ERROR_NOACCESS);
    return Found;
}

BOOL
NTAPI
NtUserEnumDisplayMonitors(
    _In_opt_ HDC Dc,
    _In_opt_ LPCRECT UserRect,
    _In_ MONITORENUMPROC Proc,
    _In_ LPARAM LParam)
{
    W32K_ENUM_MONITOR_PARAMS Params;
    HANDLE Handles[W32K_MAX_MONITORS];
    RECT Rects[W32K_MAX_MONITORS];
    POINT Origin = { 0, 0 };
    RECT Limit = { MINLONG, MINLONG, MAXLONG, MAXLONG };
    RECT Rect;
    PVOID Output;
    ULONG OutputLength, Count = 0, Index, Dpi;
    BOOL Result = TRUE;
    NTSTATUS Status;

    PAGED_CODE();

    if (PsIsSystemThread(PsGetCurrentThread()))
        return FALSE;
    if (Dc != NULL)
    {
        if (W32kFullCallbacks.GetDcEnumClip == NULL || !W32kFullCallbacks.GetDcEnumClip(Dc, &Origin, &Limit))
            return FALSE;
    }
    if (UserRect != NULL)
    {
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            if (ExGetPreviousMode() != KernelMode)
                ProbeForRead((PVOID)UserRect, sizeof(RECT), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
        if (!W32kIntersectRect(&Limit, &Limit, &Rect))
            return TRUE;
    }

    W32kEnterUserShared();
    if (W32kMonitorCount == 0)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* The rectangle and the DC of an unaware caller are in logical pixels already */
    Dpi = W32kFullCallbacks.CallerVirtualDpi != NULL ? W32kFullCallbacks.CallerVirtualDpi() : 0;
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(HandleToULong(W32kMonitors[Index]->Header.Handle) == W32kMonitorViews[Index].Handle);
        Rect = W32kMonitorViews[Index].Monitor;
        if (Dpi != 0)
            W32kDpiRectToLogical(&Rect, Dpi);
        Rect.left -= Origin.x;
        Rect.top -= Origin.y;
        Rect.right -= Origin.x;
        Rect.bottom -= Origin.y;
        if (!W32kIntersectRect(&Rects[Count], &Rect, &Limit))
            continue;
        Handles[Count++] = W32kMonitors[Index]->Header.Handle;
    }
    W32kLeaveUser();
    ASSERT(Count <= RTL_NUMBER_OF(Handles));

    for (Index = 0; Index < Count && Result; Index++)
    {
        Params.Proc = (ULONG_PTR)Proc;
        Params.Monitor = Handles[Index];
        Params.Dc = Dc;
        Params.Rect = Rects[Index];
        Params.LParam = LParam;
        Status = KeUserModeCallback(W32kCallbackEnumDisplayMonitor, &Params, sizeof(Params), &Output, &OutputLength);
        if (!NT_SUCCESS(Status) || OutputLength != sizeof(BOOL) || Output == NULL)
        {
            Result = FALSE;
            break;
        }
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(BOOL), sizeof(ULONG));
            Result = *(volatile BOOL *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}

#define W32K_DISPLAY_NAME_CHARS 64
#define W32K_DISPLAY_SETTINGS_FIELDS (DM_DISPLAYORIENTATION | DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | \
                                      DM_DISPLAYFLAGS | DM_DISPLAYFREQUENCY | DM_POSITION)

C_ASSERT(RTL_FIELD_SIZE(W32K_DISPLAY_PATH, Device) == RTL_FIELD_SIZE(W32K_DISPLAY_SNAPSHOT, Device));

static
NTSTATUS
W32kCaptureDisplayName(
    _In_opt_ PUNICODE_STRING UserName,
    _Out_writes_(W32K_DISPLAY_NAME_CHARS) PWCHAR Buffer,
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlInitEmptyUnicodeString(Name, Buffer, W32K_DISPLAY_NAME_CHARS * sizeof(WCHAR));
    if (UserName == NULL)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForRead(UserName, sizeof(*UserName), sizeof(ULONG));
        Captured = *UserName;
        if (Captured.Length != 0)
        {
            if (Captured.Length % sizeof(WCHAR) != 0 || Captured.Length > Name->MaximumLength)
                _SEH2_YIELD(return STATUS_OBJECT_NAME_NOT_FOUND);
            ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
            RtlCopyMemory(Buffer, Captured.Buffer, Captured.Length);
            Name->Length = Captured.Length;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ASSERT(Name->Length <= Name->MaximumLength);
    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    return Status;
}

/* The display named by a "\\.\DISPLAYn" name, or by index when the name is empty; closed with W32kCloseDisplaySnapshot */
BOOLEAN
W32kSnapshotDisplay(
    _In_ PCUNICODE_STRING Name,
    _In_ ULONG Index,
    _Out_ PW32K_DISPLAY_SNAPSHOT Snapshot)
{
    UNICODE_STRING Device;
    ULONG Slot;

    PAGED_CODE();

    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    W32kEnterUserShared();
    Slot = W32K_NO_MONITOR;
    if (Name->Length == 0)
    {
        if (Index < W32kMonitorCount)
            Slot = Index;
    }
    else
    {
        for (Index = 0; Index < W32kMonitorCount; Index++)
        {
            RtlInitUnicodeString(&Device, W32kMonitorViews[Index].Device);
            if (RtlEqualUnicodeString(&Device, Name, TRUE))
            {
                Slot = Index;
                break;
            }
        }
    }
    if (Slot != W32K_NO_MONITOR)
    {
        ASSERT(Slot < W32kMonitorCount);
        ASSERT(W32kMonitors[Slot] != NULL);
        Snapshot->Pdev = W32kMonitors[Slot]->Pdev;
        W32kReferencePdev(Snapshot->Pdev);
        Snapshot->DeviceFile = Snapshot->Pdev->DeviceFile;
        ASSERT((Snapshot->DeviceFile == NULL) == W32kIsStubDisplay(Snapshot->Pdev));
        if (Snapshot->DeviceFile != NULL)
            ObReferenceObject(Snapshot->DeviceFile);
        Snapshot->Monitor = W32kMonitorViews[Slot].Monitor;
        Snapshot->Flags = W32kMonitorViews[Slot].Flags;
        RtlCopyMemory(Snapshot->Device, W32kMonitorViews[Slot].Device, sizeof(Snapshot->Device));
        Snapshot->Device[RTL_NUMBER_OF(Snapshot->Device) - 1] = UNICODE_NULL;
    }
    W32kLeaveUser();
    return Snapshot->Pdev != NULL;
}

/* A display that is not on the desktop, by name, or by index after those that are when the name is empty */
static
BOOLEAN
W32kFindDetachedDisplay(
    _In_ PCUNICODE_STRING Name,
    _In_ ULONG Index,
    _Out_ PULONG Number,
    _Out_writes_(Count) PWCHAR Device,
    _In_ ULONG Count)
{
    ULONG Desktop[W32K_MAX_MONITORS];
    UNICODE_STRING DeviceName;
    ULONG DesktopCount;
    ULONG Slot;
    NTSTATUS Status;

    PAGED_CODE();

    *Number = 0;
    if (!W32kSessionOwnsConsole())
        return FALSE;
    W32kEnterUserShared();
    DesktopCount = W32kMonitorCount;
    ASSERT(DesktopCount <= RTL_NUMBER_OF(Desktop));
    for (Slot = 0; Slot < DesktopCount; Slot++)
        Desktop[Slot] = W32kMonitors[Slot]->Pdev->DeviceNumber;
    W32kLeaveUser();

    if (Name->Length == 0 && Index < DesktopCount)
        return FALSE;
    Slot = Name->Length == 0 ? Index - DesktopCount : 0;
    while (W32kQueryOtherDisplayDevice(Desktop, DesktopCount, Slot++, Number))
    {
        Status = RtlStringCchPrintfW(Device, Count, L"\\\\.\\DISPLAY%lu", *Number + 1);
        ASSERT(NT_SUCCESS(Status));
        if (Name->Length == 0)
            return TRUE;
        RtlInitUnicodeString(&DeviceName, Device);
        if (RtlEqualUnicodeString(&DeviceName, Name, TRUE))
            return TRUE;
    }
    return FALSE;
}

/* Closed with W32kCloseDisplaySnapshot */
static
BOOLEAN
W32kOpenDisplaySnapshot(
    _In_ PCUNICODE_STRING Name,
    _Out_ PW32K_DISPLAY_SNAPSHOT Snapshot)
{
    ULONG Number;

    PAGED_CODE();

    if (W32kSnapshotDisplay(Name, 0, Snapshot))
        return TRUE;
    if (Name->Length == 0 ||
        !W32kFindDetachedDisplay(Name, 0, &Number, Snapshot->Device, RTL_NUMBER_OF(Snapshot->Device)))
    {
        return FALSE;
    }
    Snapshot->Pdev = W32kOpenDetachedPdev(Number);
    Snapshot->Detached = Snapshot->Pdev != NULL;
    return Snapshot->Detached;
}

VOID
W32kCloseDisplaySnapshot(
    _Inout_ PW32K_DISPLAY_SNAPSHOT Snapshot)
{
    PAGED_CODE();
    ASSERT(Snapshot->Pdev != NULL);
    if (Snapshot->Detached)
    {
        ASSERT(Snapshot->DeviceFile == NULL);
        W32kCloseDetachedPdev(Snapshot->Pdev);
    }
    else
    {
        ASSERT((Snapshot->DeviceFile == NULL) == W32kIsStubDisplay(Snapshot->Pdev));
        if (Snapshot->DeviceFile != NULL)
            ObDereferenceObject(Snapshot->DeviceFile);
        W32kDereferencePdev(Snapshot->Pdev);
    }
    Snapshot->DeviceFile = NULL;
    Snapshot->Pdev = NULL;
}

static
NTSTATUS
W32kQueryKeyValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Type,
    _Out_writes_bytes_(Size) PVOID Data,
    _In_ ULONG Size,
    _Out_ PULONG Length)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 512];
    } Info;
    UNICODE_STRING ValueName;
    ULONG Returned;
    NTSTATUS Status;

    PAGED_CODE();

    *Length = 0;
    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Info, sizeof(Info), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Info.Value.Type != Type || Info.Value.DataLength > Size)
        return STATUS_OBJECT_TYPE_MISMATCH;
    RtlCopyMemory(Data, Info.Value.Data, Info.Value.DataLength);
    *Length = Info.Value.DataLength;
    return STATUS_SUCCESS;
}

/* The registry key of a display device, the value HARDWARE\DEVICEMAP\VIDEO holds for its \Device\VideoN */
static
NTSTATUS
W32kOpenDisplayKey(
    _In_ ULONG DeviceNumber,
    _Out_writes_(PathCount) PWCHAR Path,
    _In_ ULONG PathCount,
    _In_ ACCESS_MASK Access,
    _Out_opt_ PHANDLE Key)
{
    UNICODE_STRING MapName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    WCHAR ValueName[24];
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING KeyName;
    HANDLE MapKey;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(PathCount != 0);

    Path[0] = UNICODE_NULL;
    if (Key != NULL)
        *Key = NULL;
    Status = RtlStringCbPrintfW(ValueName, sizeof(ValueName), L"\\Device\\Video%lu", DeviceNumber);
    ASSERT(NT_SUCCESS(Status));

    InitializeObjectAttributes(&Attributes, &MapName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&MapKey, KEY_READ, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = W32kQueryKeyValue(MapKey, ValueName, REG_SZ, Path, (PathCount - 1) * sizeof(WCHAR), &Length);
    ZwClose(MapKey);
    if (!NT_SUCCESS(Status))
    {
        Path[0] = UNICODE_NULL;
        return Status;
    }
    ASSERT(Length <= (PathCount - 1) * sizeof(WCHAR));
    Path[Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (Key == NULL)
        return STATUS_SUCCESS;

    RtlInitUnicodeString(&KeyName, Path);
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwOpenKey(Key, Access, &Attributes);
}

static
VOID
W32kReadKeyString(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ ULONG Count)
{
    ULONG Length;

    PAGED_CODE();
    ASSERT(Count != 0);

    if (!NT_SUCCESS(W32kQueryKeyValue(Key, Name, REG_SZ, Buffer, (Count - 1) * sizeof(WCHAR), &Length)))
        Length = 0;
    Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
}

static
ULONG
W32kReadKeyDword(
    _In_ HANDLE Key,
    _In_ PCWSTR Name)
{
    ULONG Value = 0;
    ULONG Length;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kQueryKeyValue(Key, Name, REG_DWORD, &Value, sizeof(Value), &Length)) || Length != sizeof(Value))
        return 0;
    return Value;
}

static
VOID
W32kCopyDisplayString(
    _Out_writes_(Count) PWCHAR Target,
    _In_ ULONG Count,
    _In_ PCWSTR Source)
{
    NTSTATUS Status;

    Status = RtlStringCchCopyW(Target, Count, Source);
    ASSERT(NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW);
}

/* GUID_DEVINTERFACE_MONITOR of ntddvdeo.h */
static const GUID W32kMonitorInterface =
    { 0xe6f07b5f, 0xee97, 0x4a90, { 0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7 } };

/* The device of a monitor on the display, referenced, as the display driver lists it */
static
PDEVICE_OBJECT
W32kReferenceMonitorDevice(
    _In_ PW32K_PDEV Pdev,
    _In_ ULONG Index,
    _Out_ PULONG StateFlags)
{
    PVIDEO_MONITOR_DEVICE List = NULL;
    PDEVICE_OBJECT Found = NULL;
    ULONG Entry;
    DWORD Returned;

    PAGED_CODE();

    *StateFlags = 0;
    if (Pdev->Device == NULL ||
        EngDeviceIoControl((HANDLE)Pdev->Device, IOCTL_VIDEO_ENUM_MONITOR_PDO, NULL, 0, &List, sizeof(List),
                           &Returned) != ERROR_SUCCESS ||
        Returned != sizeof(List) || List == NULL)
    {
        return NULL;
    }
    for (Entry = 0; List[Entry].pdo != NULL; Entry++)
    {
        if (Entry == Index)
        {
            Found = (PDEVICE_OBJECT)List[Entry].pdo;
            *StateFlags = List[Entry].flag;
        }
        else
        {
            ObDereferenceObject(List[Entry].pdo);
        }
    }
    ExFreePool(List);
    return Found;
}

/* The user-mode form of the monitor's interface name */
static
VOID
W32kReadMonitorInterface(
    _In_ PDEVICE_OBJECT Device,
    _Out_writes_(Count) PWCHAR Name,
    _In_ ULONG Count)
{
    PWSTR List = NULL;

    PAGED_CODE();
    ASSERT(Count > 4);

    Name[0] = UNICODE_NULL;
    if (!NT_SUCCESS(IoGetDeviceInterfaces(&W32kMonitorInterface, Device, 0, &List)))
        return;
    ASSERT(List != NULL);
    if (List[0] != UNICODE_NULL && !NT_SUCCESS(RtlStringCchCopyW(Name, Count, List)))
        Name[0] = UNICODE_NULL;
    ExFreePool(List);
    if (Name[0] == L'\\' && Name[1] == L'?' && Name[2] == L'?' && Name[3] == L'\\')
        Name[1] = L'\\';
}

BOOLEAN
W32kMonitorInterfaceName(
    _In_ PW32K_PDEV Pdev,
    _In_ ULONG Index,
    _Out_writes_(Count) PWCHAR Name,
    _In_ ULONG Count)
{
    PDEVICE_OBJECT Device;
    ULONG StateFlags;

    PAGED_CODE();
    ASSERT(Count != 0);

    Name[0] = UNICODE_NULL;
    Device = W32kReferenceMonitorDevice(Pdev, Index, &StateFlags);
    if (Device == NULL)
        return FALSE;
    W32kReadMonitorInterface(Device, Name, Count);
    ObDereferenceObject(Device);
    return Name[0] != UNICODE_NULL;
}

static
BOOLEAN
W32kReadDeviceString(
    _In_ PDEVICE_OBJECT Device,
    _In_ DEVICE_REGISTRY_PROPERTY Property,
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ ULONG Count)
{
    ULONG Length = 0;

    PAGED_CODE();
    ASSERT(Count != 0);

    if (!NT_SUCCESS(IoGetDeviceProperty(Device, Property, (Count - 1) * sizeof(WCHAR), Buffer, &Length)))
        Length = 0;
    ASSERT(Length <= (Count - 1) * sizeof(WCHAR));
    Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return Buffer[0] != UNICODE_NULL;
}

static
VOID
W32kDescribeMonitorDevice(
    _In_ PDEVICE_OBJECT Device,
    _In_ DWORD Flags,
    _Inout_ DISPLAY_DEVICEW *Info)
{
    static const WCHAR ClassRoot[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\";
    WCHAR DriverKey[64];
    WCHAR HardwareIds[256];

    PAGED_CODE();

    W32kReadDeviceString(Device, DevicePropertyDeviceDescription, Info->DeviceString,
                         RTL_NUMBER_OF(Info->DeviceString));
    if (W32kReadDeviceString(Device, DevicePropertyDriverKeyName, DriverKey, RTL_NUMBER_OF(DriverKey)))
    {
        W32kCopyDisplayString(Info->DeviceKey, RTL_NUMBER_OF(Info->DeviceKey), ClassRoot);
        RtlStringCchCatW(Info->DeviceKey, RTL_NUMBER_OF(Info->DeviceKey), DriverKey);
    }
    if (Flags & EDD_GET_DEVICE_INTERFACE_NAME)
    {
        W32kReadMonitorInterface(Device, Info->DeviceID, RTL_NUMBER_OF(Info->DeviceID));
        return;
    }
    /* The first hardware ID, then the driver key that tells two monitors of one model apart */
    if (W32kReadDeviceString(Device, DevicePropertyHardwareID, HardwareIds, RTL_NUMBER_OF(HardwareIds)))
    {
        W32kCopyDisplayString(Info->DeviceID, RTL_NUMBER_OF(Info->DeviceID), HardwareIds);
        RtlStringCchCatW(Info->DeviceID, RTL_NUMBER_OF(Info->DeviceID), L"\\");
        RtlStringCchCatW(Info->DeviceID, RTL_NUMBER_OF(Info->DeviceID), DriverKey);
    }
}

NTSTATUS
NTAPI
NtUserEnumDisplayDevices(
    _In_opt_ PUNICODE_STRING UserDevice,
    _In_ DWORD Index,
    _Inout_ DISPLAY_DEVICEW *UserInfo,
    _In_ DWORD Flags)
{
    WCHAR NameBuffer[W32K_DISPLAY_NAME_CHARS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Name;
    DISPLAY_DEVICEW Info;
    PDEVICE_OBJECT Monitor = NULL;
    ULONG MonitorFlags = 0;
    ULONG Number;
    HANDLE Key;
    ULONG Size = 0;
    ULONG Fit;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserInfo == NULL)
        return STATUS_UNSUCCESSFUL;
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(UserInfo->cb), sizeof(ULONG));
        Size = UserInfo->cb;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    if (Size == 0)
        return STATUS_UNSUCCESSFUL;

    Status = W32kCaptureDisplayName(UserDevice, NameBuffer, &Name);
    if (!NT_SUCCESS(Status))
        return (Status == STATUS_OBJECT_NAME_NOT_FOUND) ? STATUS_UNSUCCESSFUL : Status;
    if (!W32kSessionOwnsConsole())
        return STATUS_UNSUCCESSFUL;
    if (Name.Length == 0)
    {
        if (W32kSnapshotDisplay(&Name, Index, &Snapshot))
        {
            Number = Snapshot.Pdev->DeviceNumber;
            W32kCloseDisplaySnapshot(&Snapshot);
        }
        else
        {
            if (!W32kFindDetachedDisplay(&Name, Index, &Number, Snapshot.Device, RTL_NUMBER_OF(Snapshot.Device)))
                return STATUS_UNSUCCESSFUL;
            Snapshot.Detached = TRUE;
        }
    }
    else
    {
        if (!W32kOpenDisplaySnapshot(&Name, &Snapshot))
            return STATUS_UNSUCCESSFUL;
        Number = Snapshot.Pdev->DeviceNumber;
        Monitor = W32kReferenceMonitorDevice(Snapshot.Pdev, Index, &MonitorFlags);
        W32kCloseDisplaySnapshot(&Snapshot);
        if (Monitor == NULL)
            return STATUS_UNSUCCESSFUL;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    if (Monitor != NULL)
    {
        Status = RtlStringCchPrintfW(Info.DeviceName, RTL_NUMBER_OF(Info.DeviceName), L"%ls\\Monitor%lu",
                                     Snapshot.Device, Index);
        ASSERT(NT_SUCCESS(Status));
        Info.StateFlags = MonitorFlags;
        W32kDescribeMonitorDevice(Monitor, Flags, &Info);
        ObDereferenceObject(Monitor);
    }
    else
    {
        W32kCopyDisplayString(Info.DeviceName, RTL_NUMBER_OF(Info.DeviceName), Snapshot.Device);
        if (!Snapshot.Detached)
            Info.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
        if (Snapshot.Flags & W32K_MONITOR_PRIMARY)
            Info.StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
        if (NT_SUCCESS(W32kOpenDisplayKey(Number, Info.DeviceKey, RTL_NUMBER_OF(Info.DeviceKey), KEY_READ, &Key)))
        {
            W32kReadKeyString(Key, L"Device Description", Info.DeviceString, RTL_NUMBER_OF(Info.DeviceString));
            ZwClose(Key);
        }
        if (!(Flags & EDD_GET_DEVICE_INTERFACE_NAME))
            W32kQueryDisplayHardwareId(Number, Info.DeviceID, RTL_NUMBER_OF(Info.DeviceID));
    }

    Fit = 0;
    if (Size >= FIELD_OFFSET(DISPLAY_DEVICEW, DeviceKey) + sizeof(Info.DeviceKey))
        Fit = sizeof(Info);
    else if (Size >= FIELD_OFFSET(DISPLAY_DEVICEW, DeviceID) + sizeof(Info.DeviceID))
        Fit = FIELD_OFFSET(DISPLAY_DEVICEW, DeviceKey);
    else if (Size >= FIELD_OFFSET(DISPLAY_DEVICEW, StateFlags) + sizeof(Info.StateFlags))
        Fit = FIELD_OFFSET(DISPLAY_DEVICEW, DeviceID);
    else if (Size >= FIELD_OFFSET(DISPLAY_DEVICEW, DeviceString) + sizeof(Info.DeviceString))
        Fit = FIELD_OFFSET(DISPLAY_DEVICEW, StateFlags);
    else if (Size >= FIELD_OFFSET(DISPLAY_DEVICEW, DeviceName) + sizeof(Info.DeviceName))
        Fit = FIELD_OFFSET(DISPLAY_DEVICEW, DeviceString);
    if (Fit <= FIELD_OFFSET(DISPLAY_DEVICEW, DeviceName))
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, Fit, sizeof(ULONG));
        RtlCopyMemory(UserInfo->DeviceName, Info.DeviceName, Fit - FIELD_OFFSET(DISPLAY_DEVICEW, DeviceName));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

VOID
W32kInitDisplayMode(
    _In_ PW32K_PDEV Pdev,
    _Out_ PDEVMODEW Mode)
{
    USHORT Length;

    RtlZeroMemory(Mode, sizeof(*Mode));
    Length = min(Pdev->Driver->Name.Length, (USHORT)(sizeof(Mode->dmDeviceName) - sizeof(WCHAR)));
    RtlCopyMemory(Mode->dmDeviceName, Pdev->Driver->Name.Buffer, Length);
    Mode->dmSpecVersion = DM_SPECVERSION;
    Mode->dmDriverVersion = DM_SPECVERSION;
    Mode->dmSize = FIELD_OFFSET(DEVMODEW, dmICMMethod);
    Mode->dmDriverExtra = 0;
}

VOID
W32kCurrentDisplaySettings(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _Inout_ PDEVMODEW Mode)
{
    PW32K_PDEV Pdev = Snapshot->Pdev;

    PAGED_CODE();

    Mode->dmFields = W32K_DISPLAY_SETTINGS_FIELDS;
    Mode->dmPosition.x = Snapshot->Monitor.left;
    Mode->dmPosition.y = Snapshot->Monitor.top;
    Mode->dmPelsWidth = Snapshot->Monitor.right - Snapshot->Monitor.left;
    Mode->dmPelsHeight = Snapshot->Monitor.bottom - Snapshot->Monitor.top;
    W32kAcquireDynamicModeChangeLockShared();
    Mode->dmDisplayOrientation = W32kCurrentOrientation(Pdev);
    Mode->dmBitsPerPel = Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes;
    Mode->dmDisplayFrequency = Pdev->GdiInfo.ulVRefresh;
    Mode->dmDisplayFlags = (Pdev->DevMode.dmFields & DM_DISPLAYFLAGS) ? Pdev->DevMode.dmDisplayFlags : 0;
    Mode->dmLogPixels = (WORD)Pdev->GdiInfo.ulLogPixelsX;
    if (W32kIsStubDisplay(Pdev))
        Mode->dmFields |= DM_LOGPIXELS;
    W32kReleaseDynamicModeChangeLockShared();
}

static
BOOLEAN
W32kRegistryDisplaySettings(
    _In_ PW32K_PDEV Pdev,
    _Inout_ PDEVMODEW Mode)
{
    WCHAR Path[160];
    HANDLE Key;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenDisplayKey(Pdev->DeviceNumber, Path, RTL_NUMBER_OF(Path), KEY_READ, &Key)))
        return FALSE;
    Mode->dmFields = W32K_DISPLAY_SETTINGS_FIELDS;
    Mode->dmPelsWidth = W32kReadKeyDword(Key, L"DefaultSettings.XResolution");
    Mode->dmPelsHeight = W32kReadKeyDword(Key, L"DefaultSettings.YResolution");
    Mode->dmBitsPerPel = W32kReadKeyDword(Key, L"DefaultSettings.BitsPerPel");
    Mode->dmDisplayFrequency = W32kReadKeyDword(Key, L"DefaultSettings.VRefresh");
    Mode->dmDisplayFlags = W32kReadKeyDword(Key, L"DefaultSettings.Flags");
    Mode->dmDisplayOrientation = W32kReadKeyDword(Key, L"DefaultSettings.Orientation");
    Mode->dmDisplayFixedOutput = W32kReadKeyDword(Key, L"DefaultSettings.FixedOutput");
    Mode->dmPosition.x = (LONG)W32kReadKeyDword(Key, L"Attach.RelativeX");
    Mode->dmPosition.y = (LONG)W32kReadKeyDword(Key, L"Attach.RelativeY");
    ZwClose(Key);
    return TRUE;
}

/* The display driver's mode list, as DrvGetModes gives it */
static
PDEVMODEW
W32kQueryDisplayModes(
    _In_ PW32K_PDEV Pdev,
    _Out_ PULONG Count)
{
    PFN_DrvGetModes GetModes;
    PDEVMODEW Modes;
    ULONG Size, Returned;

    PAGED_CODE();

    *Count = 0;
    GetModes = (PFN_DrvGetModes)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvGetModes);
    if (GetModes == NULL)
        return NULL;
    Size = GetModes((HANDLE)Pdev->Device, 0, NULL);
    if (Size < sizeof(DEVMODEW))
        return NULL;
    Modes = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_DISPLAY_MODES);
    if (Modes == NULL)
        return NULL;
    Returned = GetModes((HANDLE)Pdev->Device, Size, Modes);
    ASSERT(Returned <= Size);
    *Count = min(Returned, Size) / sizeof(DEVMODEW);
    if (*Count == 0)
    {
        ExFreePoolWithTag(Modes, W32K_TAG_DISPLAY_MODES);
        return NULL;
    }
    return Modes;
}

static
BOOLEAN
W32kEnumDisplayMode(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _In_ ULONG Index,
    _In_ ULONG Flags,
    _Inout_ PDEVMODEW Mode)
{
    ULONG Orientation = W32kCurrentOrientation(Snapshot->Pdev);
    PDEVMODEW Modes, Entry;
    ULONG Count, Scan;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    Modes = W32kQueryDisplayModes(Snapshot->Pdev, &Count);
    for (Scan = 0; Scan < Count; Scan++)
    {
        Entry = &Modes[Scan];
        if (!(Flags & EDS_ROTATEDMODE) && (Entry->dmFields & DM_DISPLAYORIENTATION) &&
            Entry->dmDisplayOrientation != Orientation)
            continue;
        /* TODO: without EDS_RAWMODE, leave out the modes the monitor does not support */
        if (Index-- != 0)
            continue;
        RtlCopyMemory(&Mode->dmFields, &Entry->dmFields,
                      FIELD_OFFSET(DEVMODEW, dmICMMethod) - FIELD_OFFSET(DEVMODEW, dmFields));
        Found = TRUE;
        break;
    }
    if (Modes != NULL)
        ExFreePoolWithTag(Modes, W32K_TAG_DISPLAY_MODES);
    return Found;
}

NTSTATUS
NTAPI
NtUserEnumDisplaySettings(
    _In_opt_ PUNICODE_STRING UserDevice,
    _In_ DWORD Index,
    _Inout_ DEVMODEW *UserMode,
    _In_ DWORD Flags)
{
    WCHAR NameBuffer[W32K_DISPLAY_NAME_CHARS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Name;
    DEVMODEW Mode;
    BOOLEAN Result;
    USHORT Size = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserMode, FIELD_OFFSET(DEVMODEW, dmICMMethod), sizeof(ULONG));
        Size = UserMode->dmSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Size != sizeof(DEVMODEW))
        return STATUS_BUFFER_TOO_SMALL;
    Status = W32kCaptureDisplayName(UserDevice, NameBuffer, &Name);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        return STATUS_INVALID_PARAMETER_1;
    if (!NT_SUCCESS(Status))
        return Status;
    if ((UserDevice != NULL && Name.Length == 0) || !W32kOpenDisplaySnapshot(&Name, &Snapshot))
        return STATUS_INVALID_PARAMETER_1;

    W32kInitDisplayMode(Snapshot.Pdev, &Mode);
    /* FIXME: what -3 names is not known; it gives the current settings */
    if (Index == ENUM_CURRENT_SETTINGS || Index == (DWORD)-3)
    {
        /* A display that is not on the desktop has no current mode */
        Result = !Snapshot.Detached;
        if (Result)
            W32kCurrentDisplaySettings(&Snapshot, &Mode);
    }
    else if (Index == ENUM_REGISTRY_SETTINGS)
    {
        Result = W32kRegistryDisplaySettings(Snapshot.Pdev, &Mode);
    }
    else
    {
        Result = W32kEnumDisplayMode(&Snapshot, Index, Flags, &Mode);
    }
    W32kCloseDisplaySnapshot(&Snapshot);
    if (!Result)
        return STATUS_INVALID_PARAMETER_2;
    Mode.dmSize = sizeof(DEVMODEW);

    _SEH2_TRY
    {
        ProbeForWrite(UserMode, FIELD_OFFSET(DEVMODEW, dmICMMethod), sizeof(ULONG));
        RtlCopyMemory(UserMode, &Mode, FIELD_OFFSET(DEVMODEW, dmICMMethod));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
BOOLEAN
W32kIsDetachedMode(
    _In_ const DEVMODEW *Mode)
{
    return (Mode->dmFields & (DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT)) == (DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT) &&
           Mode->dmPelsWidth == 0 && Mode->dmPelsHeight == 0;
}

BOOLEAN
W32kMatchDisplayMode(
    _In_ PW32K_PDEV Pdev,
    _Inout_ PDEVMODEW Mode)
{
    PDEVMODEW Modes, Entry;
    POINTL Position;
    ULONG Count, Index;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    Modes = W32kQueryDisplayModes(Pdev, &Count);
    for (Index = 0; Index < Count; Index++)
    {
        Entry = &Modes[Index];
        if ((Mode->dmFields & DM_BITSPERPEL) && Mode->dmBitsPerPel != 0 && Mode->dmBitsPerPel != Entry->dmBitsPerPel)
            continue;
        if ((Mode->dmFields & DM_PELSWIDTH) && Mode->dmPelsWidth != Entry->dmPelsWidth)
            continue;
        if ((Mode->dmFields & DM_PELSHEIGHT) && Mode->dmPelsHeight != Entry->dmPelsHeight)
            continue;
        if ((Mode->dmFields & DM_DISPLAYFREQUENCY) && Mode->dmDisplayFrequency != Entry->dmDisplayFrequency &&
            Mode->dmDisplayFrequency > 1 && Entry->dmDisplayFrequency != 0)
            continue;
        if ((Mode->dmFields & DM_DISPLAYORIENTATION) && Mode->dmDisplayOrientation != Entry->dmDisplayOrientation)
            continue;
        if ((Mode->dmFields & DM_DISPLAYFLAGS) && (Entry->dmFields & DM_DISPLAYFLAGS) &&
            (Mode->dmDisplayFlags & DM_INTERLACED) != (Entry->dmDisplayFlags & DM_INTERLACED))
            continue;
        if ((Mode->dmFields & DM_DISPLAYFIXEDOUTPUT) && (Entry->dmFields & DM_DISPLAYFIXEDOUTPUT) &&
            Mode->dmDisplayFixedOutput != Entry->dmDisplayFixedOutput)
            continue;
        Position = Mode->dmPosition;
        RtlCopyMemory(&Mode->dmFields, &Entry->dmFields,
                      FIELD_OFFSET(DEVMODEW, dmICMMethod) - FIELD_OFFSET(DEVMODEW, dmFields));
        Mode->dmFields |= DM_POSITION;
        Mode->dmPosition = Position;
        Found = TRUE;
        break;
    }
    if (Modes != NULL)
        ExFreePoolWithTag(Modes, W32K_TAG_DISPLAY_MODES);
    return Found;
}

/* The mode a display had when it left the desktop, else the one the registry holds for it; FALSE when it does not list that */
BOOLEAN
W32kStoredDisplayMode(
    _In_ PW32K_PDEV Pdev,
    _Out_ PDEVMODEW Mode)
{
    const W32K_DISPLAY_MEMORY *Memory;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    ASSERT(Pdev->DeviceNumber <= W32K_MAX_DEVICE_NUMBER);

    Memory = &W32kDisplayMemory[Pdev->DeviceNumber];
    if (Memory->Known)
    {
        W32kInitDisplayMode(Pdev, Mode);
        Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION;
        Mode->dmPelsWidth = Memory->Width;
        Mode->dmPelsHeight = Memory->Height;
        Mode->dmBitsPerPel = Memory->BitsPerPixel;
        Mode->dmDisplayFrequency = Memory->Frequency;
        Mode->dmDisplayOrientation = Memory->Orientation;
        if (W32kMatchDisplayMode(Pdev, Mode))
            return TRUE;
    }
    W32kInitDisplayMode(Pdev, Mode);
    return W32kRegistryDisplaySettings(Pdev, Mode) && Mode->dmPelsWidth != 0 && Mode->dmPelsHeight != 0 &&
           W32kMatchDisplayMode(Pdev, Mode);
}

/* A flagged size, depth or frequency of zero names no mode */
static
BOOLEAN
W32kFlagsZeroSetting(
    _In_ const DEVMODEW *Mode)
{
    return ((Mode->dmFields & DM_PELSWIDTH) && Mode->dmPelsWidth == 0) ||
           ((Mode->dmFields & DM_PELSHEIGHT) && Mode->dmPelsHeight == 0) ||
           ((Mode->dmFields & DM_BITSPERPEL) && Mode->dmBitsPerPel == 0) ||
           ((Mode->dmFields & DM_DISPLAYFREQUENCY) && Mode->dmDisplayFrequency == 0);
}

/* A requested DEVMODE changes a mode in the fields it flags */
static
VOID
W32kMergeDisplayMode(
    _In_ const DEVMODEW *Requested,
    _Inout_ PDEVMODEW Full)
{
    if (Requested->dmFields & DM_PELSWIDTH)
        Full->dmPelsWidth = Requested->dmPelsWidth;
    if (Requested->dmFields & DM_PELSHEIGHT)
        Full->dmPelsHeight = Requested->dmPelsHeight;
    if (Requested->dmFields & DM_BITSPERPEL)
        Full->dmBitsPerPel = Requested->dmBitsPerPel;
    if (Requested->dmFields & DM_DISPLAYFREQUENCY)
        Full->dmDisplayFrequency = Requested->dmDisplayFrequency;
    if (Requested->dmFields & DM_DISPLAYFLAGS)
        Full->dmDisplayFlags = Requested->dmDisplayFlags;
    if (Requested->dmFields & DM_DISPLAYORIENTATION)
        Full->dmDisplayOrientation = Requested->dmDisplayOrientation;
    if (Requested->dmFields & DM_POSITION)
        Full->dmPosition = Requested->dmPosition;
    if (Requested->dmFields & DM_DISPLAYFIXEDOUTPUT)
    {
        Full->dmDisplayFixedOutput = Requested->dmDisplayFixedOutput;
        Full->dmFields |= DM_DISPLAYFIXEDOUTPUT;
    }
    Full->dmFields |= Requested->dmFields & W32K_DISPLAY_SETTINGS_FIELDS;
}

/* The mode a request stands for: the registry mode without a DEVMODE, else the current mode with the fields the DEVMODE flags */
static
BOOLEAN
W32kFullDisplayMode(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _In_opt_ const DEVMODEW *Requested,
    _Out_ PDEVMODEW Full)
{
    PW32K_DISPLAY_MEMORY Memory = &W32kDisplayMemory[Snapshot->Pdev->DeviceNumber];
    BOOLEAN Sized = TRUE;
    DEVMODEW Current;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    ASSERT(Snapshot->Pdev->DeviceNumber <= W32K_MAX_DEVICE_NUMBER);

    W32kInitDisplayMode(Snapshot->Pdev, &Current);
    W32kCurrentDisplaySettings(Snapshot, &Current);
    if (Memory->StartWidth == 0)
    {
        Memory->StartWidth = Current.dmPelsWidth;
        Memory->StartHeight = Current.dmPelsHeight;
    }
    W32kInitDisplayMode(Snapshot->Pdev, Full);
    if (Requested != NULL)
    {
        ASSERT(!W32kIsDetachedMode(Requested));
        if (W32kFlagsZeroSetting(Requested))
            return FALSE;
        W32kCurrentDisplaySettings(Snapshot, Full);
        W32kMergeDisplayMode(Requested, Full);
        ASSERT((Full->dmFields & W32K_DISPLAY_SETTINGS_FIELDS) == W32K_DISPLAY_SETTINGS_FIELDS);
        if (W32kMatchDisplayMode(Snapshot->Pdev, Full))
            return TRUE;
        if ((Requested->dmFields & DM_DISPLAYORIENTATION) || !(Requested->dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)))
            return FALSE;
        /* A size that names no orientation takes any the display has it in when it does not have it in the current one */
        Full->dmFields &= ~DM_DISPLAYORIENTATION;
        return W32kMatchDisplayMode(Snapshot->Pdev, Full);
    }
    if (!W32kRegistryDisplaySettings(Snapshot->Pdev, Full))
        return FALSE;
    if ((Full->dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)) != (DM_PELSWIDTH | DM_PELSHEIGHT))
        return FALSE;
    if (!(Full->dmFields & DM_POSITION))
    {
        Full->dmPosition = Current.dmPosition;
        Full->dmFields |= DM_POSITION;
    }
    if (Full->dmPelsWidth == 0 || Full->dmPelsHeight == 0)
    {
        Sized = FALSE;
        Full->dmPelsWidth = Memory->StartWidth;
        Full->dmPelsHeight = Memory->StartHeight;
        Full->dmPosition = Current.dmPosition;
    }
    if (W32kMatchDisplayMode(Snapshot->Pdev, Full))
        return TRUE;
    if (Sized)
        return FALSE;
    Full->dmPelsWidth = Current.dmPelsWidth;
    Full->dmPelsHeight = Current.dmPelsHeight;
    return W32kMatchDisplayMode(Snapshot->Pdev, Full);
}

static
BOOLEAN
W32kWriteKeyDword(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Value)
{
    UNICODE_STRING ValueName;

    PAGED_CODE();
    RtlInitUnicodeString(&ValueName, Name);
    return NT_SUCCESS(ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Value, sizeof(Value)));
}

static
BOOLEAN
W32kWriteRegistryDisplaySettings(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _In_ const DEVMODEW *Mode)
{
    WCHAR Path[160];
    HANDLE Key;
    BOOLEAN Written;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenDisplayKey(Snapshot->Pdev->DeviceNumber, Path, RTL_NUMBER_OF(Path), KEY_SET_VALUE, &Key)))
        return FALSE;
    Written = W32kWriteKeyDword(Key, L"DefaultSettings.XResolution", Mode->dmPelsWidth) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.YResolution", Mode->dmPelsHeight) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.BitsPerPel", Mode->dmBitsPerPel) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.VRefresh", Mode->dmDisplayFrequency) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.Flags", Mode->dmDisplayFlags) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.Orientation", Mode->dmDisplayOrientation) &&
              W32kWriteKeyDword(Key, L"DefaultSettings.FixedOutput", Mode->dmDisplayFixedOutput) &&
              W32kWriteKeyDword(Key, L"Attach.ToDesktop", TRUE) &&
              W32kWriteKeyDword(Key, L"Attach.RelativeX", (ULONG)Mode->dmPosition.x) &&
              W32kWriteKeyDword(Key, L"Attach.RelativeY", (ULONG)Mode->dmPosition.y);
    ZwClose(Key);
    return Written;
}

/* Whether the registry has the display on the desktop; FALSE when it does not tell */
BOOLEAN
W32kStoredDisplayAttach(
    _In_ ULONG Number,
    _Out_ PBOOLEAN Attached)
{
    WCHAR Path[160];
    ULONG Value = 0;
    ULONG Length = 0;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();

    *Attached = FALSE;
    if (!NT_SUCCESS(W32kOpenDisplayKey(Number, Path, RTL_NUMBER_OF(Path), KEY_READ, &Key)))
        return FALSE;
    Status = W32kQueryKeyValue(Key, L"Attach.ToDesktop", REG_DWORD, &Value, sizeof(Value), &Length);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Length != sizeof(Value))
        return FALSE;
    *Attached = Value != 0;
    return TRUE;
}

/*
 * The desktops of the window station on the display, referenced, for a change
 * of the monitors that every one of them follows: the callbacks they get call
 * out, so the list is not walked across them.
 */
/* The desktops of one window station, or of every window station of the session */
static
ULONG
W32kSnapshotDesktopsLocked(
    _In_opt_ PW32K_WINSTA WindowStation,
    _In_ PW32K_DESKTOP Input,
    _Outptr_result_maybenull_ PW32K_DESKTOP **Desktops,
    _Out_ PW32K_DESKTOP *Fallback)
{
    PW32K_DESKTOP Desktop;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    *Desktops = NULL;
    *Fallback = NULL;
    for (Entry = W32kSession.Desktops.Flink; Entry != &W32kSession.Desktops; Entry = Entry->Flink)
        Count++;
    ASSERT(Count != 0);
    *Desktops = ExAllocatePoolWithTag(PagedPool, Count * sizeof(PW32K_DESKTOP), W32K_TAG_DISPLAY_CHANGE);
    if (*Desktops == NULL)
    {
        /* FIXME: without memory only the input desktop follows the change */
        ObReferenceObject(Input);
        *Fallback = Input;
        *Desktops = Fallback;
        return 1;
    }
    Count = 0;
    for (Entry = W32kSession.Desktops.Flink; Entry != &W32kSession.Desktops; Entry = Entry->Flink)
    {
        Desktop = CONTAINING_RECORD(Entry, W32K_DESKTOP, SessionLink);
        ASSERT(Desktop->WindowStation != NULL);
        if (Desktop->FullState == NULL || (WindowStation != NULL && Desktop->WindowStation != WindowStation))
            continue;
        ObReferenceObject(Desktop);
        (*Desktops)[Count++] = Desktop;
    }
    return Count;
}

ULONG
NTAPI
W32kSnapshotDisplayDesktopsLocked(
    _Outptr_result_maybenull_ PW32K_DESKTOP **Desktops,
    _Out_ PW32K_DESKTOP *Fallback)
{
    PW32K_DESKTOP Input = W32kGetInputDesktop();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    *Desktops = NULL;
    *Fallback = NULL;
    if (Input == NULL)
        return 0;
    ASSERT(Input->WindowStation != NULL);
    return W32kSnapshotDesktopsLocked(Input->WindowStation, Input, Desktops, Fallback);
}

VOID
NTAPI
W32kReleaseDisplayDesktops(
    _In_opt_ PW32K_DESKTOP *Desktops,
    _In_ ULONG Count,
    _In_ PW32K_DESKTOP *Fallback)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(Count == 0 || Desktops != NULL);
    ASSERT(Desktops != Fallback || Count == 1);

    for (Index = 0; Index < Count; Index++)
        ObDereferenceObject(Desktops[Index]);
    if (Desktops != NULL && Desktops != Fallback)
        ExFreePoolWithTag(Desktops, W32K_TAG_DISPLAY_CHANGE);
}

/* The monitors were replaced: the metrics and the windows of the session follow, once for the whole change */
VOID
W32kFinishLayoutChange(
    _Inout_ PW32K_LAYOUT_CHANGE Change)
{
    PW32K_DESKTOP *Desktops = NULL;
    PW32K_DESKTOP Fallback = NULL;
    PW32K_DESKTOP Input;
    PW32K_PDEV Primary;
    ULONG BitsPerPixel;
    LONG Width;
    LONG Height;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(!W32kIsTopologyLocked());
    ASSERT(!W32kIsUserLocked());

    if (!Change->ModesSet && Change->Old == NULL)
        return;
    W32kPublishSystemInfo();
    W32kEnterUserExclusive();
    Primary = W32kGetPrimaryPdev();
    ASSERT(Primary != NULL);
    W32kAcquireDynamicModeChangeLockShared();
    W32kPdevSize(Primary, &Width, &Height);
    BitsPerPixel = Primary->GdiInfo.cBitsPixel * Primary->GdiInfo.cPlanes;
    W32kReleaseDynamicModeChangeLockShared();
    W32kFitCursorToScreen();
    Count = 0;
    Input = W32kGetInputDesktop();
    if (W32kFullCallbacks.DisplayModeChanged != NULL && Input != NULL)
    {
        Count = W32kSnapshotDesktopsLocked(NULL, Input, &Desktops, &Fallback);
        for (Index = 0; Index < Count; Index++)
            W32kFullCallbacks.DisplayModeChanged(Desktops[Index], BitsPerPixel, BitsPerPixel != Change->OldDepth, (ULONG)Width,
                                                (ULONG)Height, Change->Old);
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, Count, &Fallback);
    if (Change->Old != NULL)
        ExFreePoolWithTag(Change->Old, W32K_TAG_DISPLAY_CHANGE);
    Change->Old = NULL;
}

/* The new scale holds when the call returns; the windows are told when their threads read their queues */
NTSTATUS
W32kSetDisplayScale(
    _In_ PW32K_PDEV Pdev,
    _In_ PCWSTR Device,
    _In_ LONG Step)
{
    WCHAR Name[W32K_SCALE_NAME_CHARS];
    PW32K_DESKTOP *Desktops = NULL;
    PW32K_DESKTOP Fallback = NULL;
    ULONG BitsPerPixel;
    ULONG Count;
    ULONG Index;
    LONG Width;
    LONG Height;

    PAGED_CODE();

    W32kMonitorScaleName(Pdev, Device, Name, RTL_NUMBER_OF(Name));
    if (!W32kSaveMonitorScale(Name, Step))
        return STATUS_ACCESS_DENIED;

    W32kAcquireDynamicModeChangeLockShared();
    W32kPdevSize(Pdev, &Width, &Height);
    BitsPerPixel = Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes;
    W32kReleaseDynamicModeChangeLockShared();

    W32kEnterUserExclusive();
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        if (W32kMonitors[Index]->Pdev != Pdev)
            continue;
        W32kMonitors[Index]->ScaleStep = Step;
        W32kUpdateMonitorDpiLocked(Index);
    }
    W32kLeaveUser();

    W32kPublishSystemInfo();
    W32kEnterUserExclusive();
    Count = 0;
    if (W32kFullCallbacks.DisplayScaleChanged != NULL)
    {
        Count = W32kSnapshotDisplayDesktopsLocked(&Desktops, &Fallback);
        for (Index = 0; Index < Count; Index++)
            W32kFullCallbacks.DisplayScaleChanged(Desktops[Index], BitsPerPixel);
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, Count, &Fallback);
    return STATUS_SUCCESS;
}

static
LONG
W32kStoreDisplayDetached(
    _In_ ULONG Number)
{
    WCHAR Path[160];
    BOOLEAN Written;
    HANDLE Key;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenDisplayKey(Number, Path, RTL_NUMBER_OF(Path), KEY_SET_VALUE, &Key)))
        return DISP_CHANGE_NOTUPDATED;
    Written = W32kWriteKeyDword(Key, L"Attach.ToDesktop", FALSE);
    ZwClose(Key);
    return Written ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_NOTUPDATED;
}

/* The place a new mode asks for is relative to the main display, which is always at the origin */
static
VOID
W32kMakeLayoutPrimary(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ ULONG Index)
{
    W32K_LAYOUT_DISPLAY Display;

    ASSERT(Index < Layout->Count);

    Display = Layout->Displays[Index];
    RtlMoveMemory(&Layout->Displays[1], &Layout->Displays[0], Index * sizeof(Display));
    Layout->Displays[0] = Display;
}

static
BOOLEAN
W32kIsAtOrigin(
    _In_ const DEVMODEW *Mode)
{
    return Mode->dmPosition.x == 0 && Mode->dmPosition.y == 0;
}

/* The display at the origin is the main one. The main display keeps the origin when others have it too, and when none has it. */
static
VOID
W32kFindLayoutPrimary(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout)
{
    const W32K_LAYOUT_DISPLAY *Display;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Layout->Count != 0);

    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        if (Display->Place && W32kIsAtOrigin(&Display->Mode))
            break;
    }
    if (Index != 0 && Index < Layout->Count)
        W32kMakeLayoutPrimary(Layout, Index);
}

static
LONG
W32kEditDesktopDisplay(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _In_opt_ const DEVMODEW *Requested,
    _In_ DWORD Flags)
{
    ULONG Number = Snapshot->Pdev->DeviceNumber;
    ULONG Index = W32kFindLayoutDisplay(Layout, Number);
    DEVMODEW Full;

    PAGED_CODE();
    ASSERT(Index < Layout->Count);

    if (Requested != NULL && W32kIsDetachedMode(Requested))
    {
        if (Layout->Count == 1 || ((Flags & CDS_NORESET) && !(Flags & CDS_UPDATEREGISTRY)))
            return DISP_CHANGE_BADPARAM;
        W32kRemoveLayoutDisplay(Layout, Index);
        return (Flags & CDS_UPDATEREGISTRY) ? W32kStoreDisplayDetached(Number) : DISP_CHANGE_SUCCESSFUL;
    }
    if (!W32kFullDisplayMode(Snapshot, Requested, &Full))
        return DISP_CHANGE_BADMODE;
    if ((Flags & CDS_UPDATEREGISTRY) && !W32kWriteRegistryDisplaySettings(Snapshot, &Full))
        return DISP_CHANGE_NOTUPDATED;
    Layout->Displays[Index].Mode = Full;
    Layout->Displays[Index].Force = (Flags & CDS_RESET) != 0;
    return DISP_CHANGE_SUCCESSFUL;
}

/* A display that is off the desktop joins it in the mode it had, with the fields the request flags */
static
LONG
W32kEditDetachedDisplay(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _In_opt_ const DEVMODEW *Requested,
    _In_ DWORD Flags)
{
    PW32K_LAYOUT_DISPLAY Display;
    DEVMODEW Full;

    PAGED_CODE();
    ASSERT(Snapshot->Detached);

    if (Requested != NULL && W32kIsDetachedMode(Requested))
        return (Flags & CDS_UPDATEREGISTRY) ? W32kStoreDisplayDetached(Snapshot->Pdev->DeviceNumber) : DISP_CHANGE_SUCCESSFUL;
    if (Layout->Count == RTL_NUMBER_OF(Layout->Displays) || !W32kSourceHasMonitor(Snapshot->Pdev))
        return DISP_CHANGE_FAILED;
    if (Requested != NULL && W32kFlagsZeroSetting(Requested))
        return DISP_CHANGE_BADMODE;
    if (!W32kStoredDisplayMode(Snapshot->Pdev, &Full))
        W32kInitDisplayMode(Snapshot->Pdev, &Full);
    if (Requested != NULL)
        W32kMergeDisplayMode(Requested, &Full);
    if (!W32kMatchDisplayMode(Snapshot->Pdev, &Full))
        return DISP_CHANGE_BADMODE;
    if ((Flags & CDS_UPDATEREGISTRY) && !W32kWriteRegistryDisplaySettings(Snapshot, &Full))
        return DISP_CHANGE_NOTUPDATED;
    Display = &Layout->Displays[Layout->Count++];
    RtlZeroMemory(Display, sizeof(*Display));
    Display->Number = Snapshot->Pdev->DeviceNumber;
    Display->Mode = Full;
    Display->Place = Requested != NULL && (Requested->dmFields & DM_POSITION);
    return DISP_CHANGE_SUCCESSFUL;
}

/* The place of the main display is not free: a display that asks for it goes to the right of the others, with CDS_SET_PRIMARY too */
static
VOID
W32kLeaveOrigin(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ ULONG Number)
{
    ULONG Index = W32kFindLayoutDisplay(Layout, Number);

    ASSERT(Layout->Count != 0);

    if (Index != 0 && Index < Layout->Count && W32kIsAtOrigin(&Layout->Displays[Index].Mode) &&
        W32kIsAtOrigin(&Layout->Displays[0].Mode))
    {
        Layout->Displays[Index].Place = FALSE;
    }
}

/* The stored places, one for each display of the layout. Of several displays at the origin the first is the main one, and the others
   go to the right as displays that were never placed. Without a display at the origin the current main display stays. */
static
VOID
W32kUseStoredPlaces(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_reads_(Layout->Count) const POINTL *Places)
{
    PW32K_LAYOUT_DISPLAY Display;
    BOOLEAN Origin;
    ULONG Main = 0;
    BOOLEAN Found = FALSE;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Layout->Count != 0);

    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        ASSERT(Display->Place);
        Origin = Places[Index].x == 0 && Places[Index].y == 0;
        if (Origin && !Found && !Display->Detached)
        {
            Found = TRUE;
            Main = Index;
        }
        else if (Origin)
        {
            Display->Place = FALSE;
        }
        Display->Mode.dmPosition = Places[Index];
    }
    if (Main != 0)
        W32kMakeLayoutPrimary(Layout, Main);
}

static
POINTL
W32kStoredDisplayPlace(
    _In_ ULONG Number)
{
    POINTL Place = { 0, 0 };
    WCHAR Path[160];
    HANDLE Key;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenDisplayKey(Number, Path, RTL_NUMBER_OF(Path), KEY_READ, &Key)))
        return Place;
    Place.x = (LONG)W32kReadKeyDword(Key, L"Attach.RelativeX");
    Place.y = (LONG)W32kReadKeyDword(Key, L"Attach.RelativeY");
    ZwClose(Key);
    return Place;
}

/* A display that is about to join has no place yet and is known to be stored on the desktop */
VOID
W32kTakeStoredPlaces(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout)
{
    POINTL Places[W32K_MAX_MONITORS];
    PW32K_LAYOUT_DISPLAY Display;
    BOOLEAN Attached;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        if (Display->Place)
            Display->Detached = W32kStoredDisplayAttach(Display->Number, &Attached) && !Attached;
        Display->Place = TRUE;
        Places[Index] = W32kStoredDisplayPlace(Display->Number);
    }
    W32kUseStoredPlaces(Layout, Places);
}

/* A session starts with the displays where they were placed last and with the same main one */
VOID
W32kRestoreDisplayPlaces(VOID)
{
    PW32K_DISPLAY_LAYOUT Layout;
    W32K_LAYOUT_CHANGE Change;

    PAGED_CODE();

    if (!W32kSessionOwnsConsole())
        return;
    W32kLockTopology();
    Layout = W32kCaptureDisplayLayout();
    if (Layout == NULL)
    {
        W32kUnlockTopology();
        return;
    }
    W32kTakeStoredPlaces(Layout);
    if (W32kApplyDisplayLayout(Layout, &Change) != DISP_CHANGE_SUCCESSFUL)
        DPRINT1("win32kbase: the displays do not take their stored places\n");
    W32kFreeDisplayLayout(Layout);
    W32kUnlockTopology();
    ASSERT(!Change.ModesSet);
    if (Change.Old != NULL)
        ExFreePoolWithTag(Change.Old, W32K_TAG_DISPLAY_CHANGE);
}

/* Every display goes back to what the registry holds for it, on the desktop or off it */
static
LONG
W32kLoadStoredLayout(
    _Inout_ PW32K_DISPLAY_LAYOUT Layout,
    _In_ DWORD Flags)
{
    ULONG Numbers[W32K_MAX_MONITORS];
    POINTL Places[W32K_MAX_MONITORS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Empty = { 0 };
    PW32K_LAYOUT_DISPLAY Display;
    BOOLEAN Attached;
    BOOLEAN Valid;
    DEVMODEW Full;
    ULONG Returning = 0;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Layout->Count != 0);

    for (Index = 0; Index < Layout->Count; Index++)
        Places[Index] = Layout->Displays[Index].Mode.dmPosition;
    Count = W32kQueryConnectedDisplays(Layout, Numbers, RTL_NUMBER_OF(Numbers));
    /* Each display is asked for once, before any leaves or joins the layout */
    for (Index = 0; Index < Count; Index++)
    {
        if (W32kFindLayoutDisplay(Layout, Numbers[Index]) == Layout->Count &&
            W32kStoredDisplayAttach(Numbers[Index], &Attached) && Attached)
        {
            Numbers[Returning++] = Numbers[Index];
        }
    }
    for (Index = 0; Index < Layout->Count; Index++)
    {
        Display = &Layout->Displays[Index];
        Display->Detached = W32kStoredDisplayAttach(Display->Number, &Attached) && !Attached;
        /* The display leaves the desktop below, so its stored mode is not needed */
        if (Index != 0 && Display->Detached)
            continue;
        if (!W32kSnapshotDisplay(&Empty, Index, &Snapshot))
            return DISP_CHANGE_FAILED;
        ASSERT(Snapshot.Pdev->DeviceNumber == Display->Number);
        Valid = W32kFullDisplayMode(&Snapshot, NULL, &Full);
        W32kCloseDisplaySnapshot(&Snapshot);
        if (!Valid)
            return DISP_CHANGE_BADMODE;
        Places[Index] = Full.dmPosition;
        Display->Mode = Full;
        Display->Force = (Flags & CDS_RESET) != 0;
    }
    for (Index = 0; Index < Returning && Layout->Count < RTL_NUMBER_OF(Layout->Displays); Index++)
    {
        ASSERT(W32kFindLayoutDisplay(Layout, Numbers[Index]) == Layout->Count);
        Places[Layout->Count] = W32kStoredDisplayPlace(Numbers[Index]);
        Display = &Layout->Displays[Layout->Count++];
        RtlZeroMemory(Display, sizeof(*Display));
        Display->Number = Numbers[Index];
        Display->Default = TRUE;
        Display->Place = TRUE;
    }
    W32kUseStoredPlaces(Layout, Places);
    for (Index = Layout->Count - 1; Index != 0; Index--)
    {
        if (Layout->Displays[Index].Detached)
            W32kRemoveLayoutDisplay(Layout, Index);
    }
    return DISP_CHANGE_SUCCESSFUL;
}

/* A display named by its GDI name, or every display back to its registry mode when the name is empty and no mode is given */
LONG
W32kChangeDisplayMode(
    _In_ PCUNICODE_STRING Name,
    _In_opt_ const DEVMODEW *Requested,
    _In_ DWORD Flags)
{
    W32K_DISPLAY_SNAPSHOT Snapshot;
    PW32K_DISPLAY_LAYOUT Layout;
    W32K_LAYOUT_CHANGE Change;
    LONG Result;

    PAGED_CODE();
    ASSERT(Requested == NULL || Requested->dmSize >= FIELD_OFFSET(DEVMODEW, dmICMMethod));

    RtlZeroMemory(&Change, sizeof(Change));
    W32kLockTopology();
    Layout = W32kCaptureDisplayLayout();
    if (Layout == NULL)
    {
        W32kUnlockTopology();
        return DISP_CHANGE_FAILED;
    }
    if (Name->Length == 0 && Requested == NULL)
    {
        Result = W32kLoadStoredLayout(Layout, Flags);
    }
    else if (Name->Length == 0 ? W32kSnapshotDisplay(Name, 0, &Snapshot) : W32kOpenDisplaySnapshot(Name, &Snapshot))
    {
        if (Snapshot.Detached)
            Result = W32kEditDetachedDisplay(Layout, &Snapshot, Requested, Flags);
        else
            Result = W32kEditDesktopDisplay(Layout, &Snapshot, Requested, Flags);
        if (Result == DISP_CHANGE_SUCCESSFUL && Requested != NULL && (Requested->dmFields & DM_POSITION))
            W32kLeaveOrigin(Layout, Snapshot.Pdev->DeviceNumber);
        W32kCloseDisplaySnapshot(&Snapshot);
    }
    else
    {
        Result = DISP_CHANGE_BADPARAM;
    }
    if (Result == DISP_CHANGE_SUCCESSFUL && !(Flags & (CDS_TEST | CDS_NORESET)))
    {
        Result = W32kApplyDisplayLayout(Layout, &Change);
        if (Result == DISP_CHANGE_SUCCESSFUL)
            W32kForgetConnectedLayout();
    }
    W32kFreeDisplayLayout(Layout);
    W32kUnlockTopology();
    W32kFinishLayoutChange(&Change);
    return Result;
}

/* The desktop is to be on these displays and on no other one. The display at the origin is the main one. */
LONG
W32kChangeDisplaySet(
    _In_reads_(Count) const W32K_DISPLAY_CHOICE *Choices,
    _In_ ULONG Count,
    _In_ DWORD Flags)
{
    W32K_DISPLAY_SNAPSHOT Snapshot;
    PW32K_DISPLAY_LAYOUT Layout;
    W32K_LAYOUT_CHANGE Change;
    UNICODE_STRING Name;
    ULONG64 Chosen = 0;
    LONG Result = DISP_CHANGE_SUCCESSFUL;
    ULONG Number;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Count != 0);
    ASSERT(Count <= W32K_MAX_MONITORS);

    RtlZeroMemory(&Change, sizeof(Change));
    W32kLockTopology();
    Layout = W32kCaptureDisplayLayout();
    if (Layout == NULL)
    {
        W32kUnlockTopology();
        return DISP_CHANGE_FAILED;
    }
    for (Index = 0; Index < Count && Result == DISP_CHANGE_SUCCESSFUL; Index++)
    {
        RtlInitUnicodeString(&Name, Choices[Index].Device);
        if (!W32kOpenDisplaySnapshot(&Name, &Snapshot))
        {
            Result = DISP_CHANGE_BADPARAM;
            break;
        }
        ASSERT(Choices[Index].Mode == NULL || !W32kIsDetachedMode(Choices[Index].Mode));
        Chosen |= 1ULL << Snapshot.Pdev->DeviceNumber;
        if (Snapshot.Detached)
            Result = W32kEditDetachedDisplay(Layout, &Snapshot, Choices[Index].Mode, Flags);
        else
            Result = W32kEditDesktopDisplay(Layout, &Snapshot, Choices[Index].Mode, Flags);
        W32kCloseDisplaySnapshot(&Snapshot);
    }
    for (Index = Layout->Count; Result == DISP_CHANGE_SUCCESSFUL && Index-- != 0;)
    {
        Number = Layout->Displays[Index].Number;
        if (Chosen & (1ULL << Number))
            continue;
        W32kRemoveLayoutDisplay(Layout, Index);
        if (Flags & CDS_UPDATEREGISTRY)
            Result = W32kStoreDisplayDetached(Number);
    }
    if (Result == DISP_CHANGE_SUCCESSFUL)
    {
        ASSERT(Layout->Count == Count);
        W32kFindLayoutPrimary(Layout);
        if (!(Flags & (CDS_TEST | CDS_NORESET)))
        {
            Result = W32kApplyDisplayLayout(Layout, &Change);
            if (Result == DISP_CHANGE_SUCCESSFUL)
                W32kForgetConnectedLayout();
        }
    }
    W32kFreeDisplayLayout(Layout);
    W32kUnlockTopology();
    W32kFinishLayoutChange(&Change);
    return Result;
}

LONG
NTAPI
NtUserChangeDisplaySettings(
    _In_opt_ PUNICODE_STRING UserDevice,
    _In_opt_ DEVMODEW *UserMode,
    _In_ DWORD Flags,
    _In_opt_ PVOID Parameter)
{
    WCHAR NameBuffer[W32K_DISPLAY_NAME_CHARS];
    UNICODE_STRING Name;
    DEVMODEW Requested;
    BOOLEAN OnInputDesktop;
    NTSTATUS Status = STATUS_SUCCESS;
    WORD Size = 0;
    WORD Extra = 0;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Parameter);
    /* TODO: CDS_VIDEOPARAMETERS and CDS_GLOBAL */

    /* FIXME: the result of a call the job restricts stands in until measured */
    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_DISPLAYSETTINGS))
        return DISP_CHANGE_FAILED;

    if ((Flags & CDS_NORESET) && !(Flags & CDS_UPDATEREGISTRY))
        return DISP_CHANGE_BADFLAGS;

    Status = W32kCaptureDisplayName(UserDevice, NameBuffer, &Name);
    if (!NT_SUCCESS(Status))
        return DISP_CHANGE_BADPARAM;
    if (UserMode != NULL)
    {
        RtlZeroMemory(&Requested, sizeof(Requested));
        _SEH2_TRY
        {
            ProbeForRead(UserMode, FIELD_OFFSET(DEVMODEW, dmFields), sizeof(WORD));
            Size = UserMode->dmSize;
            Extra = UserMode->dmDriverExtra;
            ProbeForRead(UserMode, (SIZE_T)Size + Extra, sizeof(WORD));
            RtlCopyMemory(&Requested, UserMode, min(Size, sizeof(Requested)));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return DISP_CHANGE_BADPARAM;
        if (Size < FIELD_OFFSET(DEVMODEW, dmICMMethod))
            return DISP_CHANGE_BADMODE;
        Requested.dmSize = (WORD)min(Size, sizeof(Requested));
        Requested.dmDriverExtra = 0;
    }
    if (!W32kSessionOwnsConsole())
        return DISP_CHANGE_FAILED;
    if (!(Flags & CDS_NORESET))
    {
        W32kEnterUserShared();
        OnInputDesktop = W32kIsOnInputDesktop();
        W32kLeaveUser();
        if (!OnInputDesktop)
            return DISP_CHANGE_FAILED;
    }
    return W32kChangeDisplayMode(&Name, UserMode != NULL ? &Requested : NULL, Flags);
}

ULONG
W32kQueryDisplayPaths(
    _In_ BOOLEAN All,
    _Out_writes_to_(Count, return) PW32K_DISPLAY_PATH Paths,
    _In_ ULONG Count)
{
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Empty = { 0 };
    ULONG Number;
    ULONG Index;
    ULONG Slot;

    PAGED_CODE();

    if (!W32kSessionOwnsConsole())
        return 0;
    for (Index = 0; Index < Count && W32kSnapshotDisplay(&Empty, Index, &Snapshot); Index++)
    {
        RtlZeroMemory(&Paths[Index], sizeof(Paths[Index]));
        Paths[Index].Pdev = Snapshot.Pdev;
        Paths[Index].DeviceFile = Snapshot.DeviceFile;
        Paths[Index].Flags = Snapshot.Flags;
        W32kInitDisplayMode(Snapshot.Pdev, &Paths[Index].Mode);
        W32kCurrentDisplaySettings(&Snapshot, &Paths[Index].Mode);
        RtlCopyMemory(Paths[Index].Device, Snapshot.Device, sizeof(Paths[Index].Device));
    }
    for (Slot = Index; All && Index < Count && W32kFindDetachedDisplay(&Empty, Slot, &Number, Snapshot.Device, RTL_NUMBER_OF(Snapshot.Device)); Slot++)
    {
        Snapshot.Pdev = W32kOpenDetachedPdev(Number);
        if (Snapshot.Pdev == NULL)
            continue;
        if (!W32kSourceHasMonitor(Snapshot.Pdev))
        {
            W32kCloseDetachedPdev(Snapshot.Pdev);
            continue;
        }
        RtlZeroMemory(&Paths[Index], sizeof(Paths[Index]));
        Paths[Index].Pdev = Snapshot.Pdev;
        Paths[Index].Detached = TRUE;
        RtlCopyMemory(Paths[Index].Device, Snapshot.Device, sizeof(Paths[Index].Device));
        Index++;
    }
    return Index;
}

VOID
W32kReleaseDisplayPaths(
    _Inout_updates_(Count) PW32K_DISPLAY_PATH Paths,
    _In_ ULONG Count)
{
    ULONG Index;

    PAGED_CODE();

    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(Paths[Index].Pdev != NULL);
        ASSERT(Paths[Index].Detached == (Paths[Index].DeviceFile == NULL));
        if (Paths[Index].Detached)
        {
            W32kCloseDetachedPdev(Paths[Index].Pdev);
        }
        else
        {
            ObDereferenceObject(Paths[Index].DeviceFile);
            W32kDereferencePdev(Paths[Index].Pdev);
        }
        Paths[Index].DeviceFile = NULL;
        Paths[Index].Pdev = NULL;
    }
}

/* The largest mode of the display, at its highest refresh rate */
BOOLEAN
W32kPreferredDisplayMode(
    _In_ PW32K_PDEV Pdev,
    _Out_ PDEVMODEW Mode)
{
    PDEVMODEW Modes, Entry, Found = NULL;
    ULONG Count, Index;

    PAGED_CODE();

    /* FIXME: the preferred timing of the monitor's EDID is not read */
    W32kInitDisplayMode(Pdev, Mode);
    Modes = W32kQueryDisplayModes(Pdev, &Count);
    for (Index = 0; Index < Count; Index++)
    {
        Entry = &Modes[Index];
        if (Found == NULL ||
            (Entry->dmPelsWidth > Found->dmPelsWidth && Entry->dmPelsHeight >= Found->dmPelsHeight) ||
            (Entry->dmPelsHeight > Found->dmPelsHeight && Entry->dmPelsWidth >= Found->dmPelsWidth) ||
            (Entry->dmPelsWidth == Found->dmPelsWidth && Entry->dmPelsHeight == Found->dmPelsHeight &&
             Entry->dmDisplayFrequency > Found->dmDisplayFrequency))
            Found = Entry;
    }
    if (Found != NULL)
        RtlCopyMemory(&Mode->dmFields, &Found->dmFields,
                      FIELD_OFFSET(DEVMODEW, dmICMMethod) - FIELD_OFFSET(DEVMODEW, dmFields));
    if (Modes != NULL)
        ExFreePoolWithTag(Modes, W32K_TAG_DISPLAY_MODES);
    return Found != NULL;
}

/* FIXME: the argument shapes, handle values and descriptions of the physical monitor services stand in until measured */
#define W32K_MAX_PHYSICAL_MONITORS 64

typedef struct _W32K_PHYSICAL_MONITOR
{
    HANDLE ProcessId;
    WCHAR Device[32];
} W32K_PHYSICAL_MONITOR, *PW32K_PHYSICAL_MONITOR;

typedef struct _W32K_PHYSICAL_MONITOR_SESSION
{
    W32K_PHYSICAL_MONITOR W32kPhysicalMonitors[W32K_MAX_PHYSICAL_MONITORS];
} W32K_PHYSICAL_MONITOR_SESSION;

W32K_DEFINE_SESSION_PART(W32kPhysicalMonitorSession, W32K_PHYSICAL_MONITOR_SESSION, NULL);

#define W32kPhysicalMonitorSessionOf() W32K_BASE_SESSION(W32kPhysicalMonitorSession, W32K_PHYSICAL_MONITOR_SESSION)
#define W32kPhysicalMonitors (W32kPhysicalMonitorSessionOf()->W32kPhysicalMonitors)

static
PW32K_PHYSICAL_MONITOR
W32kLookupPhysicalMonitorLocked(
    _In_opt_ HANDLE Handle)
{
    ULONG_PTR Index = (ULONG_PTR)Handle;

    ASSERT(W32kIsUserLocked());

    if (Index == 0 || Index > W32K_MAX_PHYSICAL_MONITORS)
        return NULL;
    if (W32kPhysicalMonitors[Index - 1].ProcessId != PsGetCurrentProcessId())
        return NULL;
    return &W32kPhysicalMonitors[Index - 1];
}

/* The physical monitor handles of a process end with it */
VOID
W32kReleaseProcessPhysicalMonitors(
    _In_ HANDLE ProcessId)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(ProcessId != NULL);

    for (Index = 0; Index < W32K_MAX_PHYSICAL_MONITORS; Index++)
    {
        if (W32kPhysicalMonitors[Index].ProcessId == ProcessId)
            RtlZeroMemory(&W32kPhysicalMonitors[Index], sizeof(W32kPhysicalMonitors[Index]));
    }
}

static
NTSTATUS
W32kValidatePhysicalMonitor(
    _In_opt_ HANDLE Handle)
{
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserShared();
    Status = W32kLookupPhysicalMonitorLocked(Handle) != NULL ? STATUS_SUCCESS
                                                             : STATUS_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE;
    W32kLeaveUser();
    return Status;
}

NTSTATUS
APIENTRY
NtGdiGetNumberOfPhysicalMonitors(
    _In_ PUNICODE_STRING UserName,
    _Out_ PDWORD UserCount)
{
    WCHAR Buffer[W32K_DISPLAY_NAME_CHARS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Name;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureDisplayName(UserName, Buffer, &Name);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Name.Length == 0 || !W32kSnapshotDisplay(&Name, 0, &Snapshot))
        return STATUS_GRAPHICS_MONITOR_NO_LONGER_EXISTS;
    W32kCloseDisplaySnapshot(&Snapshot);
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(ULONG));
        *UserCount = 1;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
APIENTRY
NtGdiGetPhysicalMonitors(
    _In_ PUNICODE_STRING UserName,
    _In_ DWORD ArraySize,
    _Out_ PDWORD UserCount,
    _Out_writes_(ArraySize) HANDLE *UserHandles)
{
    WCHAR Buffer[W32K_DISPLAY_NAME_CHARS];
    W32K_DISPLAY_SNAPSHOT Snapshot;
    UNICODE_STRING Name;
    ULONG Index;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (ArraySize == 0)
        return STATUS_INVALID_PARAMETER;
    Status = W32kCaptureDisplayName(UserName, Buffer, &Name);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Name.Length == 0 || !W32kSnapshotDisplay(&Name, 0, &Snapshot))
        return STATUS_GRAPHICS_MONITOR_NO_LONGER_EXISTS;
    W32kCloseDisplaySnapshot(&Snapshot);
    W32kEnterUserExclusive();
    for (Index = 0; Index < W32K_MAX_PHYSICAL_MONITORS; Index++)
    {
        if (W32kPhysicalMonitors[Index].ProcessId == NULL)
        {
            W32kPhysicalMonitors[Index].ProcessId = PsGetCurrentProcessId();
            RtlCopyMemory(W32kPhysicalMonitors[Index].Device, Snapshot.Device, sizeof(Snapshot.Device));
            Handle = (HANDLE)(ULONG_PTR)(Index + 1);
            break;
        }
    }
    W32kLeaveUser();
    if (Handle == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(ULONG));
        ProbeForWrite(UserHandles, sizeof(HANDLE), sizeof(ULONG));
        *UserHandles = Handle;
        *UserCount = 1;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        W32kPhysicalMonitors[(ULONG_PTR)Handle - 1].ProcessId = NULL;
        W32kLeaveUser();
    }
    return Status;
}

NTSTATUS
APIENTRY
NtGdiDestroyPhysicalMonitor(
    _In_ HANDLE Handle)
{
    PW32K_PHYSICAL_MONITOR Monitor;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Monitor = W32kLookupPhysicalMonitorLocked(Handle);
    if (Monitor != NULL)
        RtlZeroMemory(Monitor, sizeof(*Monitor));
    W32kLeaveUser();
    return Monitor != NULL ? STATUS_SUCCESS : STATUS_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE;
}

NTSTATUS
APIENTRY
NtGdiGetPhysicalMonitorDescription(
    _In_ HANDLE Handle,
    _In_ DWORD Chars,
    _Out_writes_(Chars) PWSTR UserDescription)
{
    static const WCHAR Description[] = L"Generic PnP Monitor";
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kValidatePhysicalMonitor(Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Chars < RTL_NUMBER_OF(Description))
        return STATUS_BUFFER_TOO_SMALL;
    /* TODO: the monitor's own name from its EDID */
    _SEH2_TRY
    {
        ProbeForWrite(UserDescription, sizeof(Description), sizeof(WCHAR));
        RtlCopyMemory(UserDescription, Description, sizeof(Description));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* TODO: talk DDC/CI to the monitor through the display miniport's I2C callbacks; every request fails as on a monitor that does not answer */
static
NTSTATUS
W32kDdcciUnavailable(
    _In_ HANDLE Handle)
{
    NTSTATUS Status = W32kValidatePhysicalMonitor(Handle);

    return NT_SUCCESS(Status) ? STATUS_GRAPHICS_I2C_ERROR_TRANSMITTING_DATA : Status;
}

NTSTATUS
APIENTRY
NtGdiDDCCIGetVCPFeature(
    _In_ HANDLE Handle,
    _In_ DWORD Code,
    _Out_opt_ PVOID CodeType,
    _Out_ PDWORD CurrentValue,
    _Out_opt_ PDWORD MaximumValue)
{
    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(CodeType);
    UNREFERENCED_PARAMETER(CurrentValue);
    UNREFERENCED_PARAMETER(MaximumValue);
    return W32kDdcciUnavailable(Handle);
}

NTSTATUS
APIENTRY
NtGdiDDCCISetVCPFeature(
    _In_ HANDLE Handle,
    _In_ DWORD Code,
    _In_ DWORD Value)
{
    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(Value);
    return W32kDdcciUnavailable(Handle);
}

NTSTATUS
APIENTRY
NtGdiDDCCISaveCurrentSettings(
    _In_ HANDLE Handle)
{
    return W32kDdcciUnavailable(Handle);
}

NTSTATUS
APIENTRY
NtGdiDDCCIGetCapabilitiesStringLength(
    _In_ HANDLE Handle,
    _Out_ PDWORD Length)
{
    UNREFERENCED_PARAMETER(Length);
    return W32kDdcciUnavailable(Handle);
}

NTSTATUS
APIENTRY
NtGdiDDCCIGetCapabilitiesString(
    _In_ HANDLE Handle,
    _Out_writes_(Length) PCHAR String,
    _In_ DWORD Length)
{
    UNREFERENCED_PARAMETER(String);
    UNREFERENCED_PARAMETER(Length);
    return W32kDdcciUnavailable(Handle);
}

NTSTATUS
APIENTRY
NtGdiDDCCIGetTimingReport(
    _In_ HANDLE Handle,
    _Out_ PVOID Report)
{
    UNREFERENCED_PARAMETER(Report);
    return W32kDdcciUnavailable(Handle);
}

/* TODO: the Output Protection Manager, once a display miniport offers OPM; each request fails as with a driver without OPM */
NTSTATUS
APIENTRY
NtGdiCreateOPMProtectedOutputs(
    _In_ PUNICODE_STRING DeviceName,
    _In_ ULONG Semantics,
    _In_ DWORD ArraySize,
    _Out_ PDWORD Count,
    _Out_writes_opt_(ArraySize) HANDLE *Handles)
{
    UNREFERENCED_PARAMETER(DeviceName);
    UNREFERENCED_PARAMETER(Semantics);
    UNREFERENCED_PARAMETER(ArraySize);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Handles);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiCreateOPMProtectedOutput(
    _In_ PVOID AdapterLuid,
    _In_ ULONG TargetId,
    _In_ ULONG Semantics,
    _Out_ HANDLE *Handle)
{
    UNREFERENCED_PARAMETER(AdapterLuid);
    UNREFERENCED_PARAMETER(TargetId);
    UNREFERENCED_PARAMETER(Semantics);
    UNREFERENCED_PARAMETER(Handle);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetSuggestedOPMProtectedOutputArraySize(
    _In_ PUNICODE_STRING DeviceName,
    _Out_ PDWORD Size)
{
    UNREFERENCED_PARAMETER(DeviceName);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiDestroyOPMProtectedOutput(
    _In_ HANDLE Handle)
{
    UNREFERENCED_PARAMETER(Handle);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetOPMInformation(
    _In_ HANDLE Handle,
    _In_ PVOID Parameters,
    _Out_ PVOID Information)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Information);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetCOPPCompatibleOPMInformation(
    _In_ HANDLE Handle,
    _In_ PVOID Parameters,
    _Out_ PVOID Information)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Information);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiConfigureOPMProtectedOutput(
    _In_ HANDLE Handle,
    _In_ PVOID Parameters,
    _In_ ULONG AdditionalSize,
    _In_reads_bytes_opt_(AdditionalSize) PVOID Additional)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(AdditionalSize);
    UNREFERENCED_PARAMETER(Additional);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetOPMRandomNumber(
    _In_ HANDLE Handle,
    _Out_ PVOID RandomNumber)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(RandomNumber);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiSetOPMSigningKeyAndSequenceNumbers(
    _In_ HANDLE Handle,
    _In_ PVOID Parameters)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Parameters);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetCertificate(
    _In_ PUNICODE_STRING DeviceName,
    _In_ ULONG Type,
    _Out_writes_bytes_(Size) PBYTE Certificate,
    _In_ ULONG Size)
{
    UNREFERENCED_PARAMETER(DeviceName);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Certificate);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetCertificateSize(
    _In_ PUNICODE_STRING DeviceName,
    _In_ ULONG Type,
    _Out_ PULONG Size)
{
    UNREFERENCED_PARAMETER(DeviceName);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetCertificateByHandle(
    _In_ HANDLE Handle,
    _In_ ULONG Type,
    _Out_writes_bytes_(Size) PBYTE Certificate,
    _In_ ULONG Size)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Certificate);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetCertificateSizeByHandle(
    _In_ HANDLE Handle,
    _In_ ULONG Type,
    _Out_ PULONG Size)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_GRAPHICS_OPM_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtGdiGetPhysicalMonitorFromTarget(
    _In_opt_ PVOID Reserved1,
    _In_opt_ PVOID Reserved2,
    _In_opt_ PVOID Reserved3,
    _In_opt_ PVOID Reserved4)
{
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);
    /* TODO: measure the shape; physical monitors are handed out per display name only */
    return STATUS_NOT_SUPPORTED;
}
