/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pointer devices and the queries of pointer input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <hidusage.h>

#define W32K_TOUCH_DEVICE_PROPERTIES 10
#define W32K_UNIT_INCH 0x33
#define W32K_EXPONENT_HUNDREDTH 14
#define W32K_MAX_RAW_PROPERTIES 4096

/* TODO: touch, pen and touchpad digitizers found by the raw input thread; until then injected touch input has the only pointer device */
/* FIXME: the last errors of a device handle or pointer id that does not exist stand in until measured */

static
BOOL
W32kNoPointerDevice(
    _In_opt_ HANDLE Device)
{
    UNREFERENCED_PARAMETER(Device);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

static
BOOL
W32kNoPointer(
    _In_ UINT32 PointerId)
{
    UNREFERENCED_PARAMETER(PointerId);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
NTAPI
NtUserGetPointerDevices(
    _Inout_ UINT32 *UserCount,
    _Out_writes_opt_(*UserCount) POINTER_DEVICE_INFO *UserDevices)
{
    PAGED_CODE();

    if (UserCount == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(UINT32));
        *UserCount = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (UserDevices != NULL)
    {
        W32kSetLastError(ERROR_SYSTEM_DEVICE_NOT_FOUND);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetPointerDevice(
    _In_ HANDLE Device,
    _Out_ POINTER_DEVICE_INFO *UserDevice)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(UserDevice);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

/* The digitizer that injected touch input comes from has a fixed set of properties, scaled to the virtual screen */
static
VOID
W32kTouchDeviceProperties(
    _Out_writes_(W32K_TOUCH_DEVICE_PROPERTIES) POINTER_DEVICE_PROPERTY *Properties)
{
    static const struct
    {
        USHORT Page;
        USHORT Usage;
        INT32 Maximum;
        BOOLEAN Physical;
    } Description[W32K_TOUCH_DEVICE_PROPERTIES] =
    {
        { HID_USAGE_PAGE_DIGITIZER, 0x51, 1, TRUE },
        { HID_USAGE_PAGE_DIGITIZER, 0x3F, 359, TRUE },
        { HID_USAGE_PAGE_DIGITIZER, 0x48, 32768, TRUE },
        { HID_USAGE_PAGE_DIGITIZER, 0x49, 32768, TRUE },
        { HID_USAGE_PAGE_DIGITIZER, 0x30, 1024, TRUE },
        { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X, 0, TRUE },
        { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y, 0, TRUE },
        { 0xFF00, 0xCF, 1, FALSE },
        { HID_USAGE_PAGE_DIGITIZER, 0x42, 1, FALSE },
        { HID_USAGE_PAGE_DIGITIZER, 0x32, 1, FALSE },
    };
    ULONG Dpi = W32kGetMonitorDpiLocked(NULL);
    INT32 Width = W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
    INT32 Height = W32kGetSystemMetric(SM_CYVIRTUALSCREEN);
    BOOLEAN Horizontal;
    ULONG Index;

    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    RtlZeroMemory(Properties, W32K_TOUCH_DEVICE_PROPERTIES * sizeof(*Properties));
    for (Index = 0; Index < W32K_TOUCH_DEVICE_PROPERTIES; Index++)
    {
        Horizontal = Description[Index].Page == HID_USAGE_PAGE_GENERIC && Description[Index].Usage == HID_USAGE_GENERIC_X;
        Properties[Index].usagePageId = Description[Index].Page;
        Properties[Index].usageId = Description[Index].Usage;
        Properties[Index].logicalMax = Description[Index].Maximum;
        if (Description[Index].Maximum == 0)
            Properties[Index].logicalMax = Horizontal ? Width : Height;
        if (!Description[Index].Physical)
            continue;
        Properties[Index].physicalMax = (INT32)((LONGLONG)(Horizontal ? Width : Height) * 100 / Dpi);
        Properties[Index].unit = W32K_UNIT_INCH;
        Properties[Index].unitExponent = W32K_EXPONENT_HUNDREDTH;
    }
}

BOOL
NTAPI
NtUserGetPointerDeviceProperties(
    _In_ HANDLE Device,
    _Inout_ UINT32 *UserCount,
    _Out_writes_opt_(*UserCount) POINTER_DEVICE_PROPERTY *UserProperties)
{
    POINTER_DEVICE_PROPERTY Properties[W32K_TOUCH_DEVICE_PROPERTIES];
    ULONG Error = ERROR_SUCCESS;

    PAGED_CODE();

    if (Device == NULL || UserCount == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Device != W32K_TOUCH_INJECTION_DEVICE)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kEnterUserShared();
    W32kTouchDeviceProperties(Properties);
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(UINT32));
        if (UserProperties != NULL && *(volatile UINT32 *)UserCount < RTL_NUMBER_OF(Properties))
        {
            Error = ERROR_INSUFFICIENT_BUFFER;
        }
        else if (UserProperties != NULL)
        {
            ProbeForWrite(UserProperties, sizeof(Properties), sizeof(ULONG));
            RtlCopyMemory(UserProperties, Properties, sizeof(Properties));
        }
        *UserCount = RTL_NUMBER_OF(Properties);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ERROR_NOACCESS;
    }
    _SEH2_END;
    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetPointerDeviceRects(
    _In_ HANDLE Device,
    _Out_ RECT *UserDeviceRect,
    _Out_ RECT *UserDisplayRect)
{
    NTSTATUS Status = STATUS_SUCCESS;
    RECT DeviceRect, DisplayRect;
    ULONG Dpi;

    PAGED_CODE();

    if (Device != INVALID_HANDLE_VALUE && Device != W32K_TOUCH_INJECTION_DEVICE)
        return W32kNoPointerDevice(Device);

    /* INVALID_HANDLE_VALUE names no device but the whole virtual screen, which injected touch covers too, in HIMETRIC at the system DPI */
    W32kEnterUserShared();
    DisplayRect.left = W32kGetSystemMetric(SM_XVIRTUALSCREEN);
    DisplayRect.top = W32kGetSystemMetric(SM_YVIRTUALSCREEN);
    DisplayRect.right = DisplayRect.left + W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
    DisplayRect.bottom = DisplayRect.top + W32kGetSystemMetric(SM_CYVIRTUALSCREEN);
    Dpi = W32kGetMonitorDpiLocked(NULL);
    W32kLeaveUser();
    ASSERT(Dpi != 0);
    ASSERT(DisplayRect.left <= DisplayRect.right);
    ASSERT(DisplayRect.top <= DisplayRect.bottom);
    /* FIXME: the display rectangle in the coordinates of the thread's DPI awareness */
    DeviceRect.left = 0;
    DeviceRect.top = 0;
    DeviceRect.right = (LONG)(((LONGLONG)DisplayRect.right - DisplayRect.left) * W32K_HIMETRIC_PER_INCH / Dpi);
    DeviceRect.bottom = (LONG)(((LONGLONG)DisplayRect.bottom - DisplayRect.top) * W32K_HIMETRIC_PER_INCH / Dpi);

    _SEH2_TRY
    {
        ProbeForWrite(UserDeviceRect, sizeof(*UserDeviceRect), sizeof(ULONG));
        ProbeForWrite(UserDisplayRect, sizeof(*UserDisplayRect), sizeof(ULONG));
        *UserDeviceRect = DeviceRect;
        *UserDisplayRect = DisplayRect;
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

BOOL
NTAPI
NtUserGetPointerDeviceCursors(
    _In_ HANDLE Device,
    _Inout_ UINT32 *UserCount,
    _Out_writes_opt_(*UserCount) POINTER_DEVICE_CURSOR_INFO *UserCursors)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserCount);
    UNREFERENCED_PARAMETER(UserCursors);
    return W32kNoPointerDevice(Device);
}

/* FIXME: a pointer has one history entry; how many a larger history count needs is not measured */
BOOL
NTAPI
NtUserGetRawPointerDeviceData(
    _In_ UINT32 PointerId,
    _In_ UINT32 HistoryCount,
    _In_ UINT32 PropertyCount,
    _In_reads_(PropertyCount) POINTER_DEVICE_PROPERTY *UserProperties,
    _Out_writes_(HistoryCount * PropertyCount) LONG *UserValues)
{
    POINTER_DEVICE_PROPERTY *Properties;
    PLONG Values;
    ULONG Error = ERROR_SUCCESS;

    PAGED_CODE();

    if (HistoryCount == 0 || PropertyCount == 0 || PropertyCount > W32K_MAX_RAW_PROPERTIES || UserProperties == NULL ||
        UserValues == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Properties = ExAllocatePoolZero(PagedPool, PropertyCount * (sizeof(*Properties) + sizeof(*Values)), W32K_TAG_FULL);
    if (Properties == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Values = (PLONG)(Properties + PropertyCount);
    _SEH2_TRY
    {
        ProbeForRead(UserProperties, PropertyCount * sizeof(*Properties), sizeof(ULONG));
        RtlCopyMemory(Properties, UserProperties, PropertyCount * sizeof(*Properties));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ERROR_NOACCESS;
    }
    _SEH2_END;
    if (Error == ERROR_SUCCESS)
    {
        W32kEnterUserShared();
        Error = W32kQueryPointerRawData(PointerId, Properties, Values, PropertyCount);
        W32kLeaveUser();
    }
    if (Error == ERROR_SUCCESS)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserValues, PropertyCount * sizeof(*Values), sizeof(ULONG));
            RtlCopyMemory(UserValues, Values, PropertyCount * sizeof(*Values));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Error = ERROR_NOACCESS;
        }
        _SEH2_END;
    }
    ExFreePoolWithTag(Properties, W32K_TAG_FULL);
    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetPointerType(
    _In_ UINT32 PointerId,
    _Out_ POINTER_INPUT_TYPE *UserType)
{
    POINTER_INPUT_TYPE Type;
    ULONG Error;

    PAGED_CODE();

    W32kEnterUserShared();
    Error = W32kQueryPointerType(PointerId, &Type);
    W32kLeaveUser();
    if (Error != ERROR_SUCCESS || UserType == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserType, sizeof(*UserType), sizeof(ULONG));
        *UserType = Type;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
NTAPI
NtUserGetPointerProprietaryId(
    _In_ UINT32 PointerId,
    _Out_ GUID *UserId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserId);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserGetPointerCursorId(
    _In_ UINT32 PointerId,
    _Out_ UINT32 *UserCursorId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserCursorId);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserGetPointerInputTransform(
    _In_ UINT32 PointerId,
    _In_ UINT32 HistoryCount,
    _Out_writes_(HistoryCount) INPUT_TRANSFORM *UserTransforms)
{
    INPUT_TRANSFORM Transform;
    ULONG Error;

    PAGED_CODE();

    /* TODO: the transforms of the moves that were merged into the message */
    if (HistoryCount == 0 || UserTransforms == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Error = W32kQueryPointerTransform(PointerId, &Transform);
    W32kLeaveUser();
    if (Error == ERROR_SUCCESS && HistoryCount != 1)
        Error = ERROR_INVALID_PARAMETER;
    if (Error == ERROR_SUCCESS)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserTransforms, sizeof(*UserTransforms), sizeof(ULONG));
            *UserTransforms = Transform;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Error = ERROR_NOACCESS;
        }
        _SEH2_END;
    }
    if (Error != ERROR_SUCCESS)
        W32kSetLastError(Error);
    return Error == ERROR_SUCCESS;
}

/* FIXME: whether a window of another thread or process is refused stands in until measured */
BOOL
NTAPI
NtUserRegisterPointerDeviceNotifications(
    _In_ HWND Handle,
    _In_ BOOL NotifyRange)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* TODO: WM_POINTERDEVICECHANGE, and with the range WM_POINTERDEVICEINRANGE and WM_POINTERDEVICEOUTOFRANGE, once pointer devices exist */
    Window->PointerDeviceNotify = NotifyRange ? W32K_POINTER_NOTIFY_RANGE : W32K_POINTER_NOTIFY_CHANGE;
    W32kLeaveUser();
    return TRUE;
}

static
SIZE_T
W32kPointerInfoSize(
    _In_ POINTER_INPUT_TYPE Type)
{
    switch (Type)
    {
        case PT_POINTER:
            return sizeof(POINTER_INFO);
        case PT_TOUCH:
        case PT_TOUCHPAD:
            return sizeof(POINTER_TOUCH_INFO);
        case PT_PEN:
            return sizeof(POINTER_PEN_INFO);
        default:
            return 0;
    }
}

/* FIXME: the two arguments after the type are taken without effect, as Wine names them, until measured */
BOOL
NTAPI
NtUserGetPointerInfoList(
    _In_ UINT32 PointerId,
    _In_ POINTER_INPUT_TYPE Type,
    _In_ UINT_PTR Reserved0,
    _In_ UINT_PTR Reserved1,
    _In_ SIZE_T Size,
    _Inout_ UINT32 *UserEntries,
    _Inout_ UINT32 *UserPointers,
    _Out_opt_ PVOID UserInfo)
{
    POINTER_TOUCH_INFO *Pointers = NULL;
    UINT32 Entries = 0;
    UINT32 Capacity = 0;
    ULONG Error = ERROR_SUCCESS;
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Reserved0);
    UNREFERENCED_PARAMETER(Reserved1);
    C_ASSERT(FIELD_OFFSET(POINTER_TOUCH_INFO, pointerInfo) == 0);
    if (UserEntries == NULL || UserPointers == NULL || Size == 0 || Size != W32kPointerInfoSize(Type))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserEntries, sizeof(*UserEntries), sizeof(UCHAR));
        ProbeForWrite(UserPointers, sizeof(*UserPointers), sizeof(UCHAR));
        Entries = *(volatile UINT32 *)UserEntries;
        Capacity = *(volatile UINT32 *)UserPointers;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ERROR_NOACCESS;
    }
    _SEH2_END;
    if (Error == ERROR_SUCCESS && UserInfo != NULL)
    {
        if (Entries == 0 || Capacity == 0)
        {
            Error = ERROR_INVALID_PARAMETER;
        }
        else
        {
            Pointers = ExAllocatePoolZero(PagedPool, MAX_TOUCH_COUNT * sizeof(*Pointers), W32K_TAG_FULL);
            if (Pointers == NULL)
                Error = ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if (Error == ERROR_SUCCESS)
    {
        W32kEnterUserShared();
        Error = W32kQueryPointerFrame(PointerId, Type, Capacity, Pointers, &Count);
        W32kLeaveUser();
    }
    if (Error == ERROR_SUCCESS || Error == ERROR_INSUFFICIENT_BUFFER)
    {
        ASSERT(Count != 0);
        ASSERT(Size <= sizeof(*Pointers));
        _SEH2_TRY
        {
            if (Error == ERROR_SUCCESS)
            {
                if (Pointers != NULL)
                {
                    ProbeForWrite(UserInfo, Count * Size, sizeof(UCHAR));
                    for (Index = 0; Index < Count; Index++)
                        RtlCopyMemory((PUCHAR)UserInfo + Index * Size, &Pointers[Index], Size);
                }
                *UserEntries = 1;
            }
            *UserPointers = Count;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Error = ERROR_NOACCESS;
        }
        _SEH2_END;
    }
    if (Pointers != NULL)
        ExFreePoolWithTag(Pointers, W32K_TAG_FULL);
    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserDiscardPointerFrameMessages(
    _In_ UINT32 PointerId)
{
    BOOLEAN Discarded;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Discarded = W32kDiscardPointerFrame(PointerId);
    W32kLeaveUser();
    return Discarded ? TRUE : W32kNoPointer(PointerId);
}

static
PW32K_QUEUE
W32kPointerThreadQueue(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return W32kThreadQueue(W32Thread);
}

BOOL
NTAPI
NtUserEnableMouseInPointerForThread(VOID)
{
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Queue = W32kPointerThreadQueue();
    if (Queue == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: pointer messages for the mouse input of windows; the input sinks of composition visuals get them */
    Queue->MouseInPointer = TRUE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserRegisterTouchPadCapable(
    _In_ BOOL Capable)
{
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Queue = W32kPointerThreadQueue();
    if (Queue == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: precision touchpad contacts delivered to the thread as WM_POINTER messages once touchpads are read */
    Queue->TouchpadCapable = Capable != FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: whether a window of another thread is refused, and the last errors, stand in until measured */
BOOL
NTAPI
NtUserRegisterTouchpadCapableWindow(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: precision touchpad contacts delivered to the window as WM_POINTER messages once touchpads are read */
    if (Enable)
        Window->Flags |= W32K_WINDOW_TOUCHPAD_CAPABLE;
    else
        Window->Flags &= ~W32K_WINDOW_TOUCHPAD_CAPABLE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the sensitivity is kept for the calling thread, which stands in for the scope Windows gives it until measured */
BOOL
NTAPI
NtUserSetMaxTouchpadSensitivity(
    _In_ BOOL MaxSensitivity)
{
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Queue = W32kPointerThreadQueue();
    if (Queue == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: the touchpad sensitivity the setting selects once touchpads are read */
    Queue->MaxTouchpadSensitivity = MaxSensitivity != FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the first argument of these device queries is taken as the pointer device handle; their shapes are not measured */
BOOL
NTAPI
NtUserGetPointerDeviceOrientation(
    _In_ HANDLE Device,
    _Out_ PULONG UserOrientation)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserOrientation);
    return W32kNoPointerDevice(Device);
}

BOOL
NTAPI
NtUserGetPointerDeviceInputSpace(
    _In_ HANDLE Device,
    _Out_ PVOID UserInputSpace)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserInputSpace);
    return W32kNoPointerDevice(Device);
}

BOOL
NTAPI
NtUserGetExtendedPointerDeviceProperty(
    _In_ HANDLE Device,
    _Inout_ PVOID UserProperty)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserProperty);
    return W32kNoPointerDevice(Device);
}

BOOL
NTAPI
NtUserGetPhysicalDeviceRect(
    _In_ HANDLE Device,
    _Out_ RECT *UserRect)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserRect);
    return W32kNoPointerDevice(Device);
}

NTSTATUS
NTAPI
NtSetPointerDeviceInputSpace(
    _In_ HANDLE Device,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    return STATUS_INVALID_PARAMETER;
}

/* FIXME: the first argument of these pointer requests is taken as the pointer id; their shapes are not measured */
BOOL
NTAPI
NtUserGetPointerFrameTimes(
    _In_ UINT32 PointerId,
    _Inout_ UINT32 *UserCount,
    _Out_opt_ PVOID UserTimes)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserCount);
    UNREFERENCED_PARAMETER(UserTimes);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserPromotePointer(
    _In_ UINT32 PointerId,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserStopAndEndInertia(
    _In_ UINT32 PointerId,
    _In_opt_ PVOID Context)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Context);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserSetManipulationInputTarget(
    _In_ UINT32 PointerId,
    _In_ UINT32 Target,
    _Out_opt_ UINT32 *UserResult,
    _In_opt_ PVOID Context,
    _Out_opt_ PVOID UserFrameTimes,
    _In_ BOOL Flag)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(UserResult);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(UserFrameTimes);
    UNREFERENCED_PARAMETER(Flag);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserHidePointerContactVisualization(
    _In_ UINT32 PointerId)
{
    PAGED_CODE();

    return W32kNoPointer(PointerId);
}

/* With no pointer device there is no pointer to promote: no id, and no primary pointer to drag */
UINT32
NTAPI
NtUserGetPointerIdForPromotion(VOID)
{
    PAGED_CODE();

    return 0;
}

BOOL
NTAPI
NtUserPromotePrimaryPointerToDrag(VOID)
{
    PAGED_CODE();

    return W32kNoPointer(0);
}
