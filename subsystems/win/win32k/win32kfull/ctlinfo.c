/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The combo box and list box information services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

static
PW32K_WINDOW
W32kControlServiceWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Window;
}

BOOL
NTAPI
NtUserGetComboBoxInfo(
    _In_ HWND Handle,
    _Inout_ PCOMBOBOXINFO UserInfo)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    COMBOBOXINFO Info;
    DWORD Size;
    BOOL Result;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(UserInfo->cbSize), sizeof(ULONG));
        Size = UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = Size;
    W32kEnterUserExclusive();
    Window = W32kControlServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    /* FIXME: the control is asked with CB_GETCOMBOBOXINFO, which a subclass sees; Windows reads the combo box state without a message */
    Result = (BOOL)W32kSendMessage(Window, CB_GETCOMBOBOXINFO, 0, (LPARAM)&Info, TRUE);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();

    if (!Result || Size < sizeof(Info))
        return FALSE;
    Info.cbSize = Size;
    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(Info), sizeof(ULONG));
        *UserInfo = Info;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

DWORD
NTAPI
NtUserGetListBoxInfo(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    DWORD Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kControlServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    W32kThreadLock(Window, &Lock);
    Result = (DWORD)W32kSendMessage(Window, LB_GETLISTBOXINFO, 0, 0, FALSE);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Result;
}
