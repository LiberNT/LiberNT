/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pointer devices and the queries of pointer input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_HIMETRIC_PER_INCH 2540

/* TODO: touch, pen and touchpad digitizers found by the raw input thread; until then the session has no pointer device */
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

    UNREFERENCED_PARAMETER(UserDevices);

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
    return TRUE;
}

BOOL
NTAPI
NtUserGetPointerDevice(
    _In_ HANDLE Device,
    _Out_ POINTER_DEVICE_INFO *UserDevice)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserDevice);
    return W32kNoPointerDevice(Device);
}

BOOL
NTAPI
NtUserGetPointerDeviceProperties(
    _In_ HANDLE Device,
    _Inout_ UINT32 *UserCount,
    _Out_writes_opt_(*UserCount) POINTER_DEVICE_PROPERTY *UserProperties)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(UserCount);
    UNREFERENCED_PARAMETER(UserProperties);
    return W32kNoPointerDevice(Device);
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

    if (Device != INVALID_HANDLE_VALUE)
        return W32kNoPointerDevice(Device);

    /* INVALID_HANDLE_VALUE names no device but the whole virtual screen, in HIMETRIC at the system DPI */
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

BOOL
NTAPI
NtUserGetRawPointerDeviceData(
    _In_ UINT32 PointerId,
    _In_ UINT32 HistoryCount,
    _In_ UINT32 PropertyCount,
    _In_reads_(PropertyCount) POINTER_DEVICE_PROPERTY *UserProperties,
    _Out_writes_(HistoryCount * PropertyCount) LONG *UserValues)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(HistoryCount);
    UNREFERENCED_PARAMETER(PropertyCount);
    UNREFERENCED_PARAMETER(UserProperties);
    UNREFERENCED_PARAMETER(UserValues);
    return W32kNoPointer(PointerId);
}

/* FIXME: every pointer id other than 0 reads as the mouse, as Wine answers, until pointer input exists */
BOOL
NTAPI
NtUserGetPointerType(
    _In_ UINT32 PointerId,
    _Out_ POINTER_INPUT_TYPE *UserType)
{
    PAGED_CODE();

    if (PointerId == 0 || UserType == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserType, sizeof(*UserType), sizeof(ULONG));
        *UserType = PT_MOUSE;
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
    PAGED_CODE();

    if (HistoryCount == 0 || UserTransforms == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* TODO: the transform of the consumer at the time of the last pointer message the thread retrieved, or ERROR_NO_DATA without one */
    return W32kNoPointer(PointerId);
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
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Reserved0);
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(UserEntries);
    UNREFERENCED_PARAMETER(UserPointers);
    UNREFERENCED_PARAMETER(UserInfo);
    return W32kNoPointer(PointerId);
}

BOOL
NTAPI
NtUserDiscardPointerFrameMessages(
    _In_ UINT32 PointerId)
{
    PAGED_CODE();

    /* TODO: drop the queued pointer messages of the frame of the last one retrieved for this pointer */
    return W32kNoPointer(PointerId);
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
    /* TODO: mouse input delivered to the thread as WM_POINTER messages once the pointer stack exists */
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
