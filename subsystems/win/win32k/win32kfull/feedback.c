/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The touch and pen feedback settings and the touch hit-testing registration of windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_FEEDBACK_BIT(Type) ((USHORT)(1U << (Type)))

C_ASSERT(FEEDBACK_GESTURE_PRESSANDTAP < 16);

static
BOOLEAN
W32kValidFeedbackType(
    _In_ FEEDBACK_TYPE Feedback)
{
    return Feedback >= FEEDBACK_TOUCH_CONTACTVISUALIZATION && Feedback <= FEEDBACK_GESTURE_PRESSANDTAP;
}

/* FIXME: the last errors of refused calls, and whether a window of another process is refused, stand in until measured */
BOOL
NTAPI
NtUserSetWindowFeedbackSetting(
    _In_ HWND Handle,
    _In_ FEEDBACK_TYPE Feedback,
    _In_ DWORD Flags,
    _In_ UINT32 Size,
    _In_reads_bytes_opt_(Size) const VOID *Configuration)
{
    PW32K_WINDOW Window;
    BOOLEAN Reset = (Configuration == NULL && Size == 0);
    BOOL Value = FALSE;
    USHORT Bit;

    PAGED_CODE();

    if (!W32kValidFeedbackType(Feedback) || Flags != 0 || (!Reset && (Configuration == NULL || Size != sizeof(BOOL))))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Reset)
    {
        _SEH2_TRY
        {
            ProbeForRead(Configuration, sizeof(BOOL), sizeof(BOOL));
            Value = *(const volatile BOOL *)Configuration;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }

    Bit = W32K_FEEDBACK_BIT(Feedback);
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Reset)
    {
        Window->FeedbackConfigured &= (USHORT)~Bit;
        Window->FeedbackEnabled &= (USHORT)~Bit;
    }
    else
    {
        Window->FeedbackConfigured |= Bit;
        if (Value)
            Window->FeedbackEnabled |= Bit;
        else
            Window->FeedbackEnabled &= (USHORT)~Bit;
    }
    ASSERT((Window->FeedbackEnabled & ~Window->FeedbackConfigured) == 0);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserGetWindowFeedbackSetting(
    _In_ HWND Handle,
    _In_ FEEDBACK_TYPE Feedback,
    _In_ DWORD Flags,
    _Inout_ UINT32 *UserSize,
    _Out_writes_bytes_opt_(*UserSize) VOID *UserConfiguration)
{
    PW32K_WINDOW Window;
    UINT32 Size;
    BOOL Value = FALSE;
    BOOLEAN Found = FALSE;
    USHORT Bit;

    PAGED_CODE();

    if (!W32kValidFeedbackType(Feedback) || (Flags & ~GWFS_INCLUDE_ANCESTORS) || UserSize == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserSize, sizeof(*UserSize), sizeof(UINT32));
        Size = *(volatile UINT32 *)UserSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Size != sizeof(BOOL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Bit = W32K_FEEDBACK_BIT(Feedback);
    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    while (Window != NULL && !(Window->Flags & W32K_WINDOW_DESKTOP))
    {
        if (Window->FeedbackConfigured & Bit)
        {
            Found = TRUE;
            Value = (Window->FeedbackEnabled & Bit) != 0;
            break;
        }
        if (!(Flags & GWFS_INCLUDE_ANCESTORS))
            break;
        Window = Window->Parent;
    }
    W32kLeaveUser();

    if (!Found)
        return FALSE;
    _SEH2_TRY
    {
        if (UserConfiguration != NULL)
        {
            ProbeForWrite(UserConfiguration, sizeof(BOOL), sizeof(BOOL));
            *(BOOL *)UserConfiguration = Value;
        }
        ProbeForWrite(UserSize, sizeof(*UserSize), sizeof(UINT32));
        *UserSize = sizeof(BOOL);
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
NtUserRegisterTouchHitTestingWindow(
    _In_ HWND Handle,
    _In_ ULONG Value)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    if (Value != TOUCH_HIT_TESTING_DEFAULT && Value != TOUCH_HIT_TESTING_CLIENT && Value != TOUCH_HIT_TESTING_NONE)
    {
        /* FIXME: the last error of an unknown value stands in until measured */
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
    /* TODO: WM_TOUCHHITTESTING to the registered windows, once touch input reaches windows */
    Window->TouchHitTesting = (UCHAR)Value;
    W32kLeaveUser();
    return TRUE;
}
