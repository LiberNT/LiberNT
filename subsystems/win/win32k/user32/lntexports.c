/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user32.dll exports Windows has beyond those of the Wine sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"

typedef struct _USER32_LPK_HOOKS
{
    PVOID LpkTabbedTextOut;
    PVOID LpkPSMTextOut;
    PVOID LpkDrawTextEx;
    PVOID LpkEditControl;
} USER32_LPK_HOOKS, *PUSER32_LPK_HOOKS;

USER32_LPK_HOOKS User32LpkHooks;

/* FIXME: the text and edit control code does not call the hooks installed here */
VOID
WINAPI
InitializeLpkHooks(
    _In_ const USER32_LPK_HOOKS *Hooks)
{
    if (Hooks == NULL)
        return;
    User32LpkHooks = *Hooks;
}

BOOL
WINAPI
IsServerSideWindow(
    _In_opt_ HWND Window)
{
    if (!NtUserIsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return FALSE;
}
