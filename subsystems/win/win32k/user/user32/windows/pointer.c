/*
 * PROJECT:     ReactOS User32 - Vista+ APIs
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pointer device, auto-rotation and window arrangement queries
 * COPYRIGHT:   Adapted from corresponding Wine user32 implementations
 */

#include <user32.h>

static
BOOL
PointerTargetUnavailable(_In_ HWND hwnd)
{
    DWORD owner = GetWindowThreadProcessId(hwnd, NULL), access = 0, size;
    HANDLE token = NULL;

    if (!owner)
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }

    if (owner == GetCurrentThreadId())
    {
        if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token)
                && GetLastError() == ERROR_NO_TOKEN)
            OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token);
        if (token)
        {
            if (!GetTokenInformation(token, TokenUIAccess, &access, sizeof(access), &size))
                access = 0;
            CloseHandle(token);
        }
    }

    /* TODO: Support per-desktop pointer redirection for UIAccess callers. */
    SetLastError(access ? ERROR_CALL_NOT_IMPLEMENTED : ERROR_ACCESS_DENIED);
    return FALSE;
}

BOOL
WINAPI
RegisterPointerInputTarget(_In_ HWND hwnd, _In_ POINTER_INPUT_TYPE pointerType)
{
    UNREFERENCED_PARAMETER(pointerType);
    return PointerTargetUnavailable(hwnd);
}

BOOL
WINAPI
UnregisterPointerInputTarget(_In_ HWND hwnd, _In_ POINTER_INPUT_TYPE pointerType)
{
    UNREFERENCED_PARAMETER(pointerType);
    return PointerTargetUnavailable(hwnd);
}

static
BOOL
PointerQuery(
    _In_ UINT32 pointerId,
    _In_ ULONG pointerType,
    _In_ SIZE_T entrySize,
    _Out_ PVOID info)
{
    ULONG EntriesCount = 1, PointerCount = 1;

    if (info == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return NtUserGetPointerInfoList(pointerId, pointerType, 0, 0, entrySize, &EntriesCount, &PointerCount, info);
}

static
BOOL
PointerQueryFrame(
    _In_ UINT32 pointerId,
    _In_ ULONG pointerType,
    _In_ SIZE_T entrySize,
    _Inout_ UINT32 *pointerCount,
    _Out_ PVOID info)
{
    POINTER_TOUCH_INFO Pair[2];
    ULONG EntriesCount = 1, Count;

    if (pointerCount == NULL || (info != NULL && *pointerCount == 0))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (info == NULL)
    {
        DWORD LastError = GetLastError();

        Count = RTL_NUMBER_OF(Pair);
        if (!NtUserGetPointerInfoList(pointerId, pointerType, 0, 0, entrySize, &EntriesCount, &Count, Pair))
        {
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
                return FALSE;
            SetLastError(LastError);
        }
        *pointerCount = Count;
        return TRUE;
    }

    Count = (*pointerCount > 1) ? *pointerCount : RTL_NUMBER_OF(Pair);
    if (!NtUserGetPointerInfoList(pointerId, pointerType, 0, 0, entrySize, &EntriesCount, &Count,
                                  (*pointerCount > 1) ? info : (PVOID)Pair))
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            *pointerCount = Count;
        return FALSE;
    }

    if (*pointerCount <= 1)
    {
        if (Count > *pointerCount)
        {
            *pointerCount = Count;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        RtlCopyMemory(info, Pair, entrySize);
    }

    *pointerCount = Count;
    return TRUE;
}

static
BOOL
PointerQueryHistory(
    _In_ UINT32 pointerId,
    _In_ ULONG pointerType,
    _In_ SIZE_T entrySize,
    _Inout_ UINT32 *entriesCount,
    _Inout_ UINT32 *pointerCount,
    _Out_opt_ PVOID info)
{
    if (entriesCount == NULL || (info != NULL && *entriesCount == 0))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!PointerQueryFrame(pointerId, pointerType, entrySize, pointerCount, info))
        return FALSE;
    *entriesCount = 1;
    return TRUE;
}

static
BOOL
PointerQueryOwnHistory(
    _In_ UINT32 pointerId,
    _In_ ULONG pointerType,
    _In_ SIZE_T entrySize,
    _Inout_ UINT32 *entriesCount,
    _Out_opt_ PVOID info)
{
    POINTER_TOUCH_INFO Scratch;

    if (entriesCount == NULL || (info != NULL && *entriesCount == 0))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!PointerQuery(pointerId, pointerType, entrySize, info != NULL ? info : &Scratch))
        return FALSE;
    *entriesCount = 1;
    return TRUE;
}

BOOL
WINAPI
GetPointerType(
    _In_ UINT32 pointerId,
    _Out_ POINTER_INPUT_TYPE *pointerType)
{
    POINTER_INFO Info;

    if (pointerId == 0 || pointerType == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (pointerId == 1)
    {
        *pointerType = PT_MOUSE;
        return TRUE;
    }

    if (!PointerQuery(pointerId, PT_POINTER, sizeof(Info), &Info))
        return FALSE;

    *pointerType = Info.pointerType;
    return TRUE;
}

BOOL
WINAPI
GetPointerInfo(
    _In_ UINT32 pointerId,
    _Out_ POINTER_INFO *pointerInfo)
{
    return PointerQuery(pointerId, PT_POINTER, sizeof(*pointerInfo), pointerInfo);
}

BOOL
WINAPI
GetPointerInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Out_writes_opt_(*entriesCount) POINTER_INFO *pointerInfo)
{
    return PointerQueryOwnHistory(pointerId, PT_POINTER, sizeof(*pointerInfo), entriesCount, pointerInfo);
}

BOOL
WINAPI
GetPointerFrameInfo(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_opt_(*pointerCount) POINTER_INFO *pointerInfo)
{
    return PointerQueryFrame(pointerId, PT_POINTER, sizeof(*pointerInfo), pointerCount, pointerInfo);
}

BOOL
WINAPI
GetPointerFrameInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_opt_(*entriesCount * *pointerCount) POINTER_INFO *pointerInfo)
{
    return PointerQueryHistory(pointerId, PT_POINTER, sizeof(*pointerInfo), entriesCount, pointerCount, pointerInfo);
}

BOOL
WINAPI
GetPointerTouchInfo(
    _In_ UINT32 pointerId,
    _Out_ POINTER_TOUCH_INFO *touchInfo)
{
    return PointerQuery(pointerId, PT_TOUCH, sizeof(*touchInfo), touchInfo);
}

BOOL
WINAPI
GetPointerTouchInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Out_writes_(*entriesCount) POINTER_TOUCH_INFO *touchInfo)
{
    return PointerQueryOwnHistory(pointerId, PT_TOUCH, sizeof(*touchInfo), entriesCount, touchInfo);
}

BOOL
WINAPI
GetPointerFrameTouchInfo(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_opt_(*pointerCount) POINTER_TOUCH_INFO *touchInfo)
{
    return PointerQueryFrame(pointerId, PT_TOUCH, sizeof(*touchInfo), pointerCount, touchInfo);
}

BOOL
WINAPI
GetAutoRotationState(
    _Out_ PAR_STATE pState)
{
    if (pState == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pState = AR_NOT_SUPPORTED;
    return TRUE;
}

BOOL
WINAPI
GetPointerDevice(
    _In_ HANDLE device,
    _Out_ POINTER_DEVICE_INFO *pointerDevice)
{
    UNREFERENCED_PARAMETER(device);
    UNREFERENCED_PARAMETER(pointerDevice);

    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL
WINAPI
GetPointerDeviceRects(
    _In_ HANDLE device,
    _Out_ RECT *deviceRect,
    _Out_ RECT *displayRect)
{
    if (device == NULL || deviceRect == NULL || displayRect == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return NtUserGetPointerDeviceRects(device, deviceRect, displayRect);
}

BOOL
WINAPI
GetPointerFrameTouchInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_(*entriesCount * *pointerCount) POINTER_TOUCH_INFO *touchInfo)
{
    return PointerQueryHistory(pointerId, PT_TOUCH, sizeof(*touchInfo), entriesCount, pointerCount, touchInfo);
}

BOOL
WINAPI
GetPointerPenInfo(
    _In_ UINT32 pointerId,
    _Out_ POINTER_PEN_INFO *penInfo)
{
    return PointerQuery(pointerId, PT_PEN, sizeof(*penInfo), penInfo);
}

BOOL
WINAPI
GetPointerPenInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Out_writes_(*entriesCount) POINTER_PEN_INFO *penInfo)
{
    return PointerQueryOwnHistory(pointerId, PT_PEN, sizeof(*penInfo), entriesCount, penInfo);
}

BOOL
WINAPI
InitializeTouchInjection(
    _In_ UINT32 maxCount,
    _In_ DWORD dwMode)
{
    return NtUserInitializeTouchInjection(maxCount, dwMode);
}

BOOL
WINAPI
InjectTouchInput(
    _In_ UINT32 count,
    _In_reads_(count) const POINTER_TOUCH_INFO *contacts)
{
    return NtUserInjectTouchInput(count, contacts);
}

/* TODO: the messages of the other pointers of the frame */
BOOL
WINAPI
SkipPointerFrameMessages(
    _In_ UINT32 pointerId)
{
    POINTER_INFO Info;

    return GetPointerInfo(pointerId, &Info);
}

/* TODO: the cursors of a pen. The mouse and touch have none. */
BOOL
WINAPI
GetPointerCursorId(
    _In_ UINT32 pointerId,
    _Out_ UINT32 *cursorId)
{
    UNREFERENCED_PARAMETER(pointerId);
    UNREFERENCED_PARAMETER(cursorId);

    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
WINAPI
IsWindowArranged(
    _In_ HWND hwnd)
{
    if (!IsWindow(hwnd))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return FALSE;
}

BOOL
WINAPI
GetPointerFramePenInfo(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_opt_(*pointerCount) POINTER_PEN_INFO *penInfo)
{
    return PointerQueryFrame(pointerId, PT_PEN, sizeof(*penInfo), pointerCount, penInfo);
}

BOOL
WINAPI
GetPointerFramePenInfoHistory(
    _In_ UINT32 pointerId,
    _Inout_ UINT32 *entriesCount,
    _Inout_ UINT32 *pointerCount,
    _Out_writes_opt_(*entriesCount * *pointerCount) POINTER_PEN_INFO *penInfo)
{
    return PointerQueryHistory(pointerId, PT_PEN, sizeof(*penInfo), entriesCount, pointerCount, penInfo);
}

BOOL
WINAPI
GetPointerInputTransform(
    _In_ UINT32 pointerId,
    _In_ UINT32 historyCount,
    _Out_writes_(historyCount) INPUT_TRANSFORM *inputTransform)
{
    POINTER_INFO Info;

    if (historyCount == 0 || inputTransform == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetPointerInfo(pointerId, &Info))
        return FALSE;
    if (!(Info.pointerFlags & POINTER_FLAG_HASTRANSFORM))
    {
        SetLastError(ERROR_NO_DATA);
        return FALSE;
    }
    return NtUserGetPointerInputTransform(pointerId, historyCount, inputTransform);
}

#define HID_USAGE_PAGE_GENERIC 0x01
#define HID_USAGE_PAGE_DIGITIZER 0x0D
#define HID_USAGE_PAGE_VENDOR 0xFF00
#define HID_UNIT_INCH 0x33
#define HID_EXPONENT_HUNDREDTH 14

static
VOID
TouchDeviceProperty(
    _Out_ POINTER_DEVICE_PROPERTY *Property,
    _In_ USHORT Page,
    _In_ USHORT Usage,
    _In_ INT32 LogicalMax,
    _In_ INT32 PhysicalMax)
{
    Property->logicalMin = 0;
    Property->logicalMax = LogicalMax;
    Property->physicalMin = 0;
    Property->physicalMax = PhysicalMax;
    Property->unit = PhysicalMax ? HID_UNIT_INCH : 0;
    Property->unitExponent = PhysicalMax ? HID_EXPONENT_HUNDREDTH : 0;
    Property->usagePageId = Page;
    Property->usageId = Usage;
}

BOOL
WINAPI
GetPointerDeviceProperties(
    _In_ HANDLE device,
    _Inout_ UINT32 *propertyCount,
    _Out_writes_opt_(*propertyCount) POINTER_DEVICE_PROPERTY *pointerProperties)
{
    POINTER_DEVICE_PROPERTY Properties[10];
    INT32 Width, Height;
    BOOL Fits;
    HDC Screen;

    if (device == NULL || propertyCount == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (device != TOUCH_INJECTION_DEVICE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    Fits = pointerProperties != NULL && *propertyCount >= RTL_NUMBER_OF(Properties);
    if (pointerProperties != NULL && !Fits)
    {
        *propertyCount = RTL_NUMBER_OF(Properties);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    *propertyCount = RTL_NUMBER_OF(Properties);
    if (pointerProperties == NULL)
        return TRUE;

    Screen = GetDC(NULL);
    Width = GetDeviceCaps(Screen, HORZSIZE) * 1000 / 254;
    Height = GetDeviceCaps(Screen, VERTSIZE) * 1000 / 254;
    ReleaseDC(NULL, Screen);

    TouchDeviceProperty(&Properties[0], HID_USAGE_PAGE_DIGITIZER, 0x51, 1, Height);
    TouchDeviceProperty(&Properties[1], HID_USAGE_PAGE_DIGITIZER, 0x3F, 359, Height);
    TouchDeviceProperty(&Properties[2], HID_USAGE_PAGE_DIGITIZER, 0x48, 32768, Height);
    TouchDeviceProperty(&Properties[3], HID_USAGE_PAGE_DIGITIZER, 0x49, 32768, Height);
    TouchDeviceProperty(&Properties[4], HID_USAGE_PAGE_DIGITIZER, 0x30, 1024, Height);
    TouchDeviceProperty(&Properties[5], HID_USAGE_PAGE_GENERIC, 0x30, GetSystemMetrics(SM_CXVIRTUALSCREEN), Width);
    TouchDeviceProperty(&Properties[6], HID_USAGE_PAGE_GENERIC, 0x31, GetSystemMetrics(SM_CYVIRTUALSCREEN), Height);
    TouchDeviceProperty(&Properties[7], HID_USAGE_PAGE_VENDOR, 0xCF, 1, 0);
    TouchDeviceProperty(&Properties[8], HID_USAGE_PAGE_DIGITIZER, 0x42, 1, 0);
    TouchDeviceProperty(&Properties[9], HID_USAGE_PAGE_DIGITIZER, 0x32, 1, 0);
    RtlCopyMemory(pointerProperties, Properties, sizeof(Properties));
    return TRUE;
}

BOOL
WINAPI
GetRawPointerDeviceData(
    _In_ UINT32 pointerId,
    _In_ UINT32 historyCount,
    _In_ UINT32 propertiesCount,
    _In_reads_(propertiesCount) POINTER_DEVICE_PROPERTY *pProperties,
    _Out_writes_(historyCount * propertiesCount) LONG *pValues)
{
    return NtUserGetRawPointerDeviceData(pointerId, historyCount, propertiesCount, pProperties, pValues);
}

BOOL
WINAPI
RegisterTouchPadCapable(
    _In_ BOOL Capable)
{
    UNREFERENCED_PARAMETER(Capable);

    return TRUE;
}

NTSTATUS
WINAPI
User32CallDelegateProcFromKernel(PVOID Arguments, ULONG ArgumentLength)
{
    PDELEGATEPROC_CALLBACK_ARGUMENTS Common = Arguments;
    INT Result;

    if (ArgumentLength != sizeof(*Common))
        return STATUS_INFO_LENGTH_MISMATCH;

    Result = Common->Proc(&Common->Msg, Common->Context);
    return ZwCallbackReturn(&Result, sizeof(Result), STATUS_SUCCESS);
}
