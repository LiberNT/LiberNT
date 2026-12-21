/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The windows the shell, error reporting and the session register: BSDR, error dialogs, arrangement callouts and modern app partners
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_SYSTEM_WINDOW_SESSION
{
    HWND W32kBsdrWindow;
    ULONG_PTR W32kBsdrValue;
    HWND W32kArrangementWindow;
} W32K_SYSTEM_WINDOW_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemWindowSession, W32K_SYSTEM_WINDOW_SESSION, NULL);

#define W32kSystemWindowSessionOf() W32K_FULL_SESSION(W32kSystemWindowSession, W32K_SYSTEM_WINDOW_SESSION)
#define W32kBsdrWindow (W32kSystemWindowSessionOf()->W32kBsdrWindow)
#define W32kBsdrValue (W32kSystemWindowSessionOf()->W32kBsdrValue)
#define W32kArrangementWindow (W32kSystemWindowSessionOf()->W32kArrangementWindow)

/* FIXME: what the mark changes for the window and who may set it are not measured: the window only keeps it */
BOOL
APIENTRY
NtUserRegisterErrorReportingDialog(
    _In_ HWND Handle,
    _In_ DWORD Flags)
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
    Window->ErrorReportingDialog = Flags;
    W32kLeaveUser();
    return TRUE;
}

/* The session keeps one BSDR window; a window that is destroyed is no longer returned */
/* FIXME: the meaning of the second argument and who may register are not measured: the session only keeps it */
BOOL
APIENTRY
NtUserRegisterBSDRWindow(
    _In_opt_ HWND Handle,
    _In_ ULONG_PTR Value)
{
    PW32K_WINDOW Window = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
    }
    W32kBsdrWindow = (Window != NULL) ? W32kWindowHandle(Window) : NULL;
    W32kBsdrValue = Value;
    W32kLeaveUser();
    return TRUE;
}

HWND
APIENTRY
NtUserQueryBSDRWindow(VOID)
{
    PW32K_WINDOW Window = NULL;
    HWND Handle;

    PAGED_CODE();

    W32kEnterUserShared();
    Handle = W32kBsdrWindow;
    if (Handle != NULL)
        Window = W32kValidateWindow(Handle);
    W32kLeaveUser();
    return (Window != NULL) ? Handle : NULL;
}

/* FIXME: what the arrangement callout receives and who may register are not measured: the session keeps one window */
BOOL
APIENTRY
NtUserRegisterWindowArrangementCallout(
    _In_ HWND Handle,
    _In_ BOOL Register)
{
    PW32K_WINDOW Window;
    HWND Canonical;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Canonical = W32kWindowHandle(Window);
    if (Register)
        W32kArrangementWindow = Canonical;
    else if (W32kArrangementWindow == Canonical)
        W32kArrangementWindow = NULL;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: what pairing a window with its modern app window changes is not measured: the window only keeps the partner */
BOOL
APIENTRY
NtUserSetModernAppWindow(
    _In_ HWND Handle,
    _In_opt_ HWND PartnerHandle)
{
    PW32K_WINDOW Window, Partner = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (PartnerHandle != NULL)
        Partner = W32kValidateWindow(PartnerHandle);
    if (Window == NULL || (PartnerHandle != NULL && Partner == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window == Partner)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Window->ModernAppWindow = (Partner != NULL) ? W32kWindowHandle(Partner) : NULL;
    W32kLeaveUser();
    return TRUE;
}

HWND
APIENTRY
NtUserGetModernAppWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window, Partner = NULL;
    HWND Result = NULL;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (Window->ModernAppWindow != NULL)
        Partner = W32kValidateWindow(Window->ModernAppWindow);
    if (Partner != NULL)
        Result = W32kWindowHandle(Partner);
    W32kLeaveUser();
    return Result;
}
