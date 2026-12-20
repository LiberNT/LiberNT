/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Monitors: the HMONITOR of each display, its rectangles and EnumDisplayMonitors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engp.h"
#include <ndk/kefuncs.h>
#include <ntstrsafe.h>

#define W32K_TAG_DISPLAY_MODES 'jK3W'

C_ASSERT(W32K_MONITOR_DEFAULT_PRIMARY == MONITOR_DEFAULTTOPRIMARY);
C_ASSERT(W32K_MONITOR_DEFAULT_NEAREST == MONITOR_DEFAULTTONEAREST);

typedef struct _W32K_MONITOR
{
    W32K_USER_OBJECT Header;
    PW32K_PDEV Pdev;
} W32K_MONITOR, *PW32K_MONITOR;

static PW32K_MONITOR W32kMonitors[W32K_MAX_MONITORS];
static W32K_MONITOR_VIEW W32kMonitorViews[W32K_MAX_MONITORS];
static ULONG W32kMonitorCount;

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

static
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

        View = &W32kMonitorViews[W32kMonitorCount];
        RtlZeroMemory(View, sizeof(*View));
        View->Handle = HandleToULong(Handle);
        View->Flags = Index == 0 ? W32K_MONITOR_PRIMARY : 0;
        View->Monitor.left = Left;
        View->Monitor.top = Top;
        View->Monitor.right = Left + Width;
        View->Monitor.bottom = Top + Height;
        View->Work = View->Monitor;
        /* FIXME: every monitor reports the system DPI */
        View->Dpi = USER_DEFAULT_SCREEN_DPI;
        Status = RtlStringCbPrintfW(View->Device, sizeof(View->Device), L"\\\\.\\DISPLAY%lu",
                                   Pdevs[Index]->DeviceNumber + 1);
        ASSERT(NT_SUCCESS(Status));
        NextLeft = max(NextLeft, View->Monitor.right);
        W32kMonitors[W32kMonitorCount++] = Monitor;
    }
    ASSERT(W32kMonitorCount <= W32K_MAX_MONITORS);
    ASSERT(W32kMonitorCount == 0 || (W32kMonitorViews[0].Flags & W32K_MONITOR_PRIMARY));
    W32kLeaveUser();
    return Status;
}

PW32K_PDEV
NTAPI
W32kGetDisplayPdev(
    _In_opt_ PCUNICODE_STRING Name)
{
    UNICODE_STRING Device;
    UNICODE_STRING Display = RTL_CONSTANT_STRING(L"DISPLAY");
    PW32K_PDEV Pdev = NULL;
    ULONG Index;

    PAGED_CODE();
    if (Name == NULL || RtlEqualUnicodeString(Name, &Display, TRUE))
        return W32kGetPrimaryPdev();
    W32kEnterUserShared();
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(W32kMonitors[Index] != NULL);
        RtlInitUnicodeString(&Device, W32kMonitorViews[Index].Device);
        if (RtlEqualUnicodeString(&Device, Name, TRUE))
        {
            Pdev = W32kMonitors[Index]->Pdev;
            break;
        }
    }
    W32kLeaveUser();
    return Pdev;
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
    /* TODO: resize the maximized windows of the monitor to the new work area */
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
    ULONG OutputLength, Count = 0, Index;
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
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(HandleToULong(W32kMonitors[Index]->Header.Handle) == W32kMonitorViews[Index].Handle);
        Rect = W32kMonitorViews[Index].Monitor;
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

typedef struct _W32K_DISPLAY_SNAPSHOT
{
    PW32K_PDEV Pdev;
    RECT Monitor;
    ULONG Flags;
    WCHAR Device[32];
} W32K_DISPLAY_SNAPSHOT, *PW32K_DISPLAY_SNAPSHOT;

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

/* The display named by a "\\.\DISPLAYn" name, or by index when the name is empty */
static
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
        Snapshot->Monitor = W32kMonitorViews[Slot].Monitor;
        Snapshot->Flags = W32kMonitorViews[Slot].Flags;
        RtlCopyMemory(Snapshot->Device, W32kMonitorViews[Slot].Device, sizeof(Snapshot->Device));
        Snapshot->Device[RTL_NUMBER_OF(Snapshot->Device) - 1] = UNICODE_NULL;
    }
    W32kLeaveUser();
    return Snapshot->Pdev != NULL;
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
    _In_ PW32K_PDEV Pdev,
    _Out_writes_(PathCount) PWCHAR Path,
    _In_ ULONG PathCount,
    _Out_opt_ PHANDLE Key)
{
    UNICODE_STRING MapName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    WCHAR ValueName[RTL_NUMBER_OF(Pdev->DeviceNameBuffer) + 1];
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
    if (Pdev->DeviceName.Length >= sizeof(ValueName))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ValueName, Pdev->DeviceName.Buffer, Pdev->DeviceName.Length);
    ValueName[Pdev->DeviceName.Length / sizeof(WCHAR)] = UNICODE_NULL;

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
    return ZwOpenKey(Key, KEY_READ, &Attributes);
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
    BOOLEAN Monitor = FALSE;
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
    if (Name.Length == 0)
    {
        if (!W32kSnapshotDisplay(&Name, Index, &Snapshot))
            return STATUS_UNSUCCESSFUL;
    }
    else
    {
        /* FIXME: every display has one monitor, whatever its targets */
        if (Index != 0 || !W32kSnapshotDisplay(&Name, 0, &Snapshot))
            return STATUS_UNSUCCESSFUL;
        Monitor = TRUE;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    if (Monitor)
    {
        Status = RtlStringCchPrintfW(Info.DeviceName, RTL_NUMBER_OF(Info.DeviceName), L"%ls\\Monitor0", Snapshot.Device);
        ASSERT(NT_SUCCESS(Status));
        /* FIXME: the description of the monitor's own device; the Generic PnP Monitor of monitor.inf is reported */
        W32kCopyDisplayString(Info.DeviceString, RTL_NUMBER_OF(Info.DeviceString), L"Generic PnP Monitor");
        Info.StateFlags = DISPLAY_DEVICE_ATTACHED | DISPLAY_DEVICE_ACTIVE;
        /* TODO: the monitor's device ID, its interface name for EDD_GET_DEVICE_INTERFACE_NAME, and its class key */
        UNREFERENCED_PARAMETER(Flags);
    }
    else
    {
        W32kCopyDisplayString(Info.DeviceName, RTL_NUMBER_OF(Info.DeviceName), Snapshot.Device);
        Info.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
        if (Snapshot.Flags & W32K_MONITOR_PRIMARY)
            Info.StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
        if (NT_SUCCESS(W32kOpenDisplayKey(Snapshot.Pdev, Info.DeviceKey, RTL_NUMBER_OF(Info.DeviceKey), &Key)))
        {
            W32kReadKeyString(Key, L"Device Description", Info.DeviceString, RTL_NUMBER_OF(Info.DeviceString));
            ZwClose(Key);
        }
        /* TODO: the adapter's device ID, the hardware ID of its PCI device */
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

static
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

static
ULONG
W32kCurrentOrientation(
    _In_ PW32K_PDEV Pdev)
{
    return (Pdev->DevMode.dmFields & DM_DISPLAYORIENTATION) ? Pdev->DevMode.dmDisplayOrientation : DMDO_DEFAULT;
}

static
VOID
W32kCurrentDisplaySettings(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _Inout_ PDEVMODEW Mode)
{
    PW32K_PDEV Pdev = Snapshot->Pdev;

    Mode->dmFields = W32K_DISPLAY_SETTINGS_FIELDS;
    Mode->dmPosition.x = Snapshot->Monitor.left;
    Mode->dmPosition.y = Snapshot->Monitor.top;
    Mode->dmDisplayOrientation = W32kCurrentOrientation(Pdev);
    Mode->dmPelsWidth = Snapshot->Monitor.right - Snapshot->Monitor.left;
    Mode->dmPelsHeight = Snapshot->Monitor.bottom - Snapshot->Monitor.top;
    Mode->dmBitsPerPel = Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes;
    Mode->dmDisplayFrequency = Pdev->GdiInfo.ulVRefresh;
    Mode->dmDisplayFlags = (Pdev->DevMode.dmFields & DM_DISPLAYFLAGS) ? Pdev->DevMode.dmDisplayFlags : 0;
}

static
BOOLEAN
W32kRegistryDisplaySettings(
    _In_ PW32K_DISPLAY_SNAPSHOT Snapshot,
    _Inout_ PDEVMODEW Mode)
{
    WCHAR Path[160];
    HANDLE Key;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenDisplayKey(Snapshot->Pdev, Path, RTL_NUMBER_OF(Path), &Key)))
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
    if (!Found)
        W32kSetLastError(ERROR_NO_MORE_FILES);
    return Found;
}

BOOL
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
    NTSTATUS Status;

    PAGED_CODE();

    if (UserMode == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kCaptureDisplayName(UserDevice, NameBuffer, &Name);
    if (!NT_SUCCESS(Status))
    {
        if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
            W32kSetLastNtError(Status);
        return FALSE;
    }
    if (!W32kSnapshotDisplay(&Name, 0, &Snapshot))
        return FALSE;

    W32kInitDisplayMode(Snapshot.Pdev, &Mode);
    if (Index == ENUM_CURRENT_SETTINGS)
    {
        W32kCurrentDisplaySettings(&Snapshot, &Mode);
        Result = TRUE;
    }
    else if (Index == ENUM_REGISTRY_SETTINGS)
    {
        Result = W32kRegistryDisplaySettings(&Snapshot, &Mode);
    }
    else
    {
        Result = W32kEnumDisplayMode(&Snapshot, Index, Flags, &Mode);
    }
    if (!Result)
        return FALSE;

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
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}
