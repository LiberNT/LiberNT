/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The touch capability, touch input and gesture services of windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TOUCH_FLAGS (TWF_FINETOUCH | TWF_WANTPALM)
#define W32K_GESTURE_PAN_FLAGS \
    (GC_PAN | GC_PAN_WITH_SINGLE_FINGER_VERTICALLY | GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY | GC_PAN_WITH_GUTTER | \
     GC_PAN_WITH_INERTIA)

C_ASSERT(GID_PRESSANDTAP - GID_ZOOM + 1 == W32K_GESTURE_COUNT);
C_ASSERT(W32K_GESTURE_COUNT <= 8);
C_ASSERT((W32K_TOUCH_CAPABLE & W32K_TOUCH_FLAGS) == 0);

static
UCHAR
W32kGestureMask(
    _In_ DWORD Id)
{
    ASSERT(Id >= GID_ZOOM && Id <= GID_PRESSANDTAP);

    switch (Id)
    {
        case GID_ZOOM:
            return GC_ZOOM;
        case GID_PAN:
            return W32K_GESTURE_PAN_FLAGS;
        case GID_ROTATE:
            return GC_ROTATE;
        case GID_TWOFINGERTAP:
            return GC_TWOFINGERTAP;
        default:
            return GC_PRESSANDTAP;
    }
}

static
BOOLEAN
W32kGestureIdValid(
    _In_ DWORD Id)
{
    return Id >= GID_ZOOM && Id <= GID_PRESSANDTAP;
}

/* FIXME: the configuration of a window that never set one stands in until measured: every gesture with every flag */
static
UCHAR
W32kGestureFlags(
    _In_ PW32K_WINDOW Window,
    _In_ DWORD Id,
    _In_ BOOLEAN Ancestors)
{
    ULONG Index = Id - GID_ZOOM;
    UCHAR Bit = (UCHAR)(1U << Index);

    ASSERT(W32kIsUserLocked());
    ASSERT(W32kGestureIdValid(Id));

    while (Window != NULL && !(Window->Flags & W32K_WINDOW_DESKTOP))
    {
        if (Window->GestureConfigured & Bit)
        {
            ASSERT((Window->GestureFlags[Index] & ~W32kGestureMask(Id)) == 0);
            return Window->GestureFlags[Index];
        }
        if (!Ancestors)
            break;
        Window = Window->Parent;
    }
    return W32kGestureMask(Id);
}

static
PGESTURECONFIG
W32kCaptureGestureConfigs(
    _In_reads_(Count) const GESTURECONFIG *Configs,
    _In_ UINT Count)
{
    PGESTURECONFIG Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Count != 0);
    ASSERT(Count <= GESTURECONFIGMAXCOUNT);

    Captured = ExAllocatePoolWithTag(PagedPool, Count * sizeof(GESTURECONFIG), W32K_TAG_FULL);
    if (Captured == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    _SEH2_TRY
    {
        ProbeForRead(Configs, Count * sizeof(GESTURECONFIG), sizeof(DWORD));
        RtlCopyMemory(Captured, Configs, Count * sizeof(GESTURECONFIG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Captured, W32K_TAG_FULL);
        W32kSetLastNtError(Status);
        return NULL;
    }
    return Captured;
}

/* FIXME: the flags refused and their last error stand in until measured */
BOOL
NTAPI
NtUserModifyWindowTouchCapability(
    _In_ HWND Handle,
    _In_ ULONG Set,
    _In_ ULONG Clear)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    if (((Set | Clear) & ~(W32K_TOUCH_CAPABLE | W32K_TOUCH_FLAGS)) != 0 || (Set & Clear) != 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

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
    Window->TouchFlags = (Window->TouchFlags | Set) & ~Clear;
    ASSERT((Window->TouchFlags & ~(W32K_TOUCH_CAPABLE | W32K_TOUCH_FLAGS)) == 0);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserIsTouchWindow(
    _In_ HWND Handle,
    _Out_opt_ PULONG UserFlags)
{
    PW32K_WINDOW Window;
    PW32K_THREAD W32Thread;
    ULONG Flags;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL || W32Thread->Desktop != Window->Desktop)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Flags = Window->TouchFlags;
    W32kLeaveUser();

    if (!(Flags & W32K_TOUCH_CAPABLE))
        return FALSE;
    if (UserFlags != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserFlags, sizeof(*UserFlags), sizeof(ULONG));
            *UserFlags = Flags & W32K_TOUCH_FLAGS;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetTouchInputInfo(
    _In_ HTOUCHINPUT TouchInput,
    _In_ UINT Count,
    _Out_writes_(Count) PTOUCHINPUT Inputs,
    _In_ INT Size)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(TouchInput);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Inputs);

    if (Size != sizeof(TOUCHINPUT))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* TODO: no touch input source makes touch input handles yet, so none is valid */
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL
NTAPI
NtUserGetGestureInfo(
    _In_ HGESTUREINFO GestureInfo,
    _Inout_ PGESTUREINFO UserInfo)
{
    UINT Size;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(GestureInfo);

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(UserInfo->cbSize), sizeof(UINT));
        Size = *(volatile UINT *)&UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Size != sizeof(GESTUREINFO))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* TODO: no gesture recognizer makes gesture information handles yet, so none is valid */
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

BOOL
NTAPI
NtUserGetGestureExtArgs(
    _In_ HGESTUREINFO GestureInfo,
    _In_ UINT Size,
    _Out_writes_bytes_(Size) PBYTE Arguments)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(GestureInfo);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Arguments);

    /* TODO: no gesture recognizer makes gesture information handles yet, so none is valid */
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

/* FIXME: the last errors of refused calls, flags outside a gesture's own, a want and a block of the same flag,
 * and whether a window of another process is refused stand in until measured */
BOOL
NTAPI
NtUserSetGestureConfig(
    _In_ HWND Handle,
    _In_ DWORD Reserved,
    _In_ UINT Count,
    _In_reads_(Count) const GESTURECONFIG *UserConfigs,
    _In_ UINT Size)
{
    PGESTURECONFIG Configs;
    PW32K_WINDOW Window;
    BOOLEAN Global = FALSE;
    ULONG Index;
    ULONG Id;

    PAGED_CODE();

    if (Reserved != 0 || Size != sizeof(GESTURECONFIG) || Count == 0 || Count > GESTURECONFIGMAXCOUNT ||
        UserConfigs == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Configs = W32kCaptureGestureConfigs(UserConfigs, Count);
    if (Configs == NULL)
        return FALSE;

    for (Index = 0; Index < Count; Index++)
    {
        if (Configs[Index].dwID == 0)
        {
            Global = TRUE;
            if (((Configs[Index].dwWant | Configs[Index].dwBlock) & ~GC_ALLGESTURES) != 0)
                break;
        }
        else if (!W32kGestureIdValid(Configs[Index].dwID) ||
                 ((Configs[Index].dwWant | Configs[Index].dwBlock) & ~(DWORD)W32kGestureMask(Configs[Index].dwID)) != 0)
        {
            break;
        }
    }
    if (Index != Count || (Global && Count != 1))
    {
        ExFreePoolWithTag(Configs, W32K_TAG_FULL);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Configs, W32K_TAG_FULL);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (Global)
        {
            for (Id = GID_ZOOM; Id <= GID_PRESSANDTAP; Id++)
            {
                UCHAR *Flags = &Window->GestureFlags[Id - GID_ZOOM];

                if (!(Window->GestureConfigured & (1U << (Id - GID_ZOOM))))
                    *Flags = W32kGestureMask(Id);
                if (Configs[Index].dwWant & GC_ALLGESTURES)
                    *Flags = W32kGestureMask(Id);
                if (Configs[Index].dwBlock & GC_ALLGESTURES)
                    *Flags = 0;
            }
            Window->GestureConfigured = (UCHAR)((1U << W32K_GESTURE_COUNT) - 1);
            continue;
        }
        Id = Configs[Index].dwID;
        if (!(Window->GestureConfigured & (1U << (Id - GID_ZOOM))))
            Window->GestureFlags[Id - GID_ZOOM] = W32kGestureMask(Id);
        Window->GestureFlags[Id - GID_ZOOM] =
            (UCHAR)((Window->GestureFlags[Id - GID_ZOOM] | Configs[Index].dwWant) & ~Configs[Index].dwBlock);
        Window->GestureConfigured |= (UCHAR)(1U << (Id - GID_ZOOM));
        ASSERT((Window->GestureFlags[Id - GID_ZOOM] & ~W32kGestureMask(Id)) == 0);
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Configs, W32K_TAG_FULL);
    return TRUE;
}

/* FIXME: the last errors of refused calls and the answer for the global identifier 0 stand in until measured */
BOOL
NTAPI
NtUserGetGestureConfig(
    _In_ HWND Handle,
    _In_ DWORD Reserved,
    _In_ DWORD Flags,
    _In_ PUINT UserCount,
    _Inout_updates_(*UserCount) PGESTURECONFIG UserConfigs,
    _In_ UINT Size)
{
    PGESTURECONFIG Configs;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Count = 0;
    ULONG Index;

    PAGED_CODE();

    if (Reserved != 0 || Size != sizeof(GESTURECONFIG) || (Flags & ~GCF_INCLUDE_ANCESTORS) != 0 ||
        UserCount == NULL || UserConfigs == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserCount, sizeof(*UserCount), sizeof(UINT));
        Count = *(volatile UINT *)UserCount;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Count == 0 || Count > GESTURECONFIGMAXCOUNT)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Configs = W32kCaptureGestureConfigs(UserConfigs, Count);
    if (Configs == NULL)
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        if (!W32kGestureIdValid(Configs[Index].dwID))
        {
            ExFreePoolWithTag(Configs, W32K_TAG_FULL);
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Configs, W32K_TAG_FULL);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    for (Index = 0; Index < Count; Index++)
    {
        UCHAR Enabled = W32kGestureFlags(Window, Configs[Index].dwID, (Flags & GCF_INCLUDE_ANCESTORS) != 0);

        Configs[Index].dwWant = Enabled;
        Configs[Index].dwBlock = W32kGestureMask(Configs[Index].dwID) & (UCHAR)~Enabled;
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserConfigs, Count * sizeof(GESTURECONFIG), sizeof(DWORD));
        RtlCopyMemory(UserConfigs, Configs, Count * sizeof(GESTURECONFIG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(Configs, W32K_TAG_FULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* EOF */
