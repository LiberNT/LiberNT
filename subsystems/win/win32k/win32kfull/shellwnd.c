/*
 * Shell windows of a desktop
 *
 * Copyright 1993, 1994 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"

static
PW32K_DESKTOP_INFO
W32kCurrentDesktopInfo(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    if (W32Thread == NULL || W32Thread->Desktop == NULL)
        return NULL;
    return W32Thread->Desktop->Info;
}

BOOLEAN
W32kIsShellWindow(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (Window->Desktop == NULL || Window->Desktop->Info == NULL)
        return FALSE;
    return Window->Desktop->Info->ShellWindow == HandleToULong(W32kWindowHandle(Window));
}

VOID
W32kShellWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_DESKTOP_INFO Info;
    ULONG Handle = HandleToULong(W32kWindowHandle(Window));

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Desktop == NULL || Window->Desktop->Info == NULL)
        return;
    Info = Window->Desktop->Info;
    if (Info->ShellWindow == Handle)
        WriteULongRelease(&Info->ShellWindow, 0);
    if (Info->ShellListView == Handle)
        WriteULongRelease(&Info->ShellListView, 0);
    if (Info->ProgmanWindow == Handle)
        WriteULongRelease(&Info->ProgmanWindow, 0);
    if (Info->TaskmanWindow == Handle)
        WriteULongRelease(&Info->TaskmanWindow, 0);
}

static
VOID
W32kMoveToBottom(
    _In_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;

    W32kThreadLock(Window, &Lock);
    W32kSetWindowPos(Window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    W32kThreadUnlock(&Lock);
}

BOOL
NTAPI
NtUserSetShellWindowEx(
    _In_ HWND ShellHandle,
    _In_opt_ HWND ListViewHandle)
{
    W32K_THREAD_LOCK ShellLock;
    PW32K_DESKTOP_INFO Info;
    PW32K_WINDOW ListView = NULL;
    PW32K_WINDOW Shell;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Info = W32kCurrentDesktopInfo();
    Shell = W32kValidateWindow(ShellHandle);
    if (ListViewHandle != NULL)
        ListView = W32kValidateWindow(ListViewHandle);
    if (Shell == NULL || (ListViewHandle != NULL && ListView == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* TODO: refuse a shell window of another desktop than the caller's */
    if (Info == NULL || Info->ShellWindow != 0 || (Shell->ExStyle & WS_EX_TOPMOST) ||
        (ListView != NULL && ListView != Shell && (ListView->ExStyle & WS_EX_TOPMOST)))
    {
        W32kLeaveUser();
        return FALSE;
    }

    W32kThreadLock(Shell, &ShellLock);
    if (ListView != NULL && ListView != Shell)
        W32kMoveToBottom(ListView);
    if (W32kWindowAlive(Shell))
        W32kMoveToBottom(Shell);
    if (!W32kWindowAlive(Shell) || Info->ShellWindow != 0)
    {
        W32kThreadUnlock(&ShellLock);
        W32kLeaveUser();
        return FALSE;
    }
    WriteULongRelease(&Info->ShellListView,
                      (ListView != NULL && W32kWindowAlive(ListView)) ? HandleToULong(W32kWindowHandle(ListView)) : 0);
    WriteULongRelease(&Info->ShellWindow, HandleToULong(W32kWindowHandle(Shell)));
    W32kThreadUnlock(&ShellLock);
    W32kLeaveUser();
    return TRUE;
}

static
HWND
W32kSetDesktopShellField(
    _In_opt_ HWND Handle,
    _In_ BOOLEAN Taskman)
{
    PW32K_DESKTOP_INFO Info;
    PW32K_WINDOW Window = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Info = W32kCurrentDesktopInfo();
    if (Handle != NULL)
        Window = W32kValidateWindow(Handle);
    if (Info == NULL || (Handle != NULL && Window == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    WriteULongRelease(Taskman ? &Info->TaskmanWindow : &Info->ProgmanWindow,
                      (Window != NULL) ? HandleToULong(W32kWindowHandle(Window)) : 0);
    W32kLeaveUser();
    return Handle;
}

HWND
NTAPI
NtUserSetProgmanWindow(
    _In_opt_ HWND Handle)
{
    return W32kSetDesktopShellField(Handle, FALSE);
}

HWND
NTAPI
NtUserSetTaskmanWindow(
    _In_opt_ HWND Handle)
{
    return W32kSetDesktopShellField(Handle, TRUE);
}
