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

#define W32K_TAG_SHELL_HOOK 'hS3W'

typedef struct _W32K_SHELL_HOOK_WINDOW
{
    LIST_ENTRY Link;
    PW32K_WINDOW Window;
} W32K_SHELL_HOOK_WINDOW, *PW32K_SHELL_HOOK_WINDOW;

static LIST_ENTRY W32kShellHookWindows = { &W32kShellHookWindows, &W32kShellHookWindows };
static RTL_ATOM W32kShellHookMessage;

static
PW32K_SHELL_HOOK_WINDOW
W32kFindShellHookWindow(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;
    PW32K_SHELL_HOOK_WINDOW Hook;

    ASSERT(W32kIsUserLocked());
    for (Entry = W32kShellHookWindows.Flink; Entry != &W32kShellHookWindows; Entry = Entry->Flink)
    {
        Hook = CONTAINING_RECORD(Entry, W32K_SHELL_HOOK_WINDOW, Link);
        if (Hook->Window == Window)
            return Hook;
    }
    return NULL;
}

BOOLEAN
W32kIsTaskWindow(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());
    if (!(W32kGetSystemMetric(SM_ARRANGE) & ARW_HIDE))
        return FALSE;
    if (Window->Desktop == NULL || Window->Desktop->Info == NULL || Window->Desktop->Info->TaskmanWindow == 0)
        return FALSE;
    if ((Window->Style & WS_CHILD) || Window->Parent == NULL || Window->Parent != W32kGetDesktopWindow(Window->Desktop))
        return FALSE;
    if (Window->ExStyle & WS_EX_APPWINDOW)
        return TRUE;
    if (Window->ExStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))
        return FALSE;
    /* TODO: a window or owner without 4.0 compatibility takes the 3.1 path instead of the owner test */
    return Window->Owner == NULL;
}

static
VOID
W32kPostShellHookWindows(
    _In_ PW32K_WINDOW Window,
    _In_ INT Code,
    _In_ LPARAM WindowLParam,
    _In_ BOOLEAN HighBit)
{
    PW32K_SHELL_HOOK_WINDOW Hook;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Code > 0);

    if (W32kShellHookMessage == 0)
        return;
    for (Entry = W32kShellHookWindows.Flink; Entry != &W32kShellHookWindows; Entry = Entry->Flink)
    {
        Hook = CONTAINING_RECORD(Entry, W32K_SHELL_HOOK_WINDOW, Link);
        ASSERT(Hook->Window != NULL);
        if (Hook->Window->Desktop != Window->Desktop || Hook->Window->Thread == NULL)
            continue;
        W32kPostMessage(W32kThreadQueue(Hook->Window->Thread), W32kWindowHandle(Hook->Window), W32kShellHookMessage,
                        (WPARAM)(Code | (HighBit ? HSHELL_HIGHBIT : 0)), WindowLParam);
    }
}

VOID
W32kShellNotify(
    _In_ PW32K_WINDOW Window,
    _In_ INT Code,
    _In_ WPARAM HookWParam,
    _In_ LPARAM HookLParam,
    _In_ LPARAM WindowLParam,
    _In_ BOOLEAN HighBit)
{
    W32K_THREAD_LOCK Lock;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Code > 0);

    W32kPostShellHookWindows(Window, Code, WindowLParam, HighBit);
    W32kThreadLock(Window, &Lock);
    W32kCallHooks(WH_SHELL, Code, HookWParam, HookLParam, NULL, 0, NULL, 0);
    W32kThreadUnlock(&Lock);
}

/* An exiting thread can no longer run shell hooks, so its task windows are only reported to the shell hook windows */
VOID
W32kShellThreadWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Window->Flags & (W32K_WINDOW_DESTROYING | W32K_WINDOW_KERNEL_DESTROYED)) && W32kIsTaskWindow(Window))
        W32kPostShellHookWindows(Window, HSHELL_WINDOWDESTROYED, (LPARAM)W32kWindowHandle(Window), FALSE);
}

static
VOID
W32kShellHookWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_SHELL_HOOK_WINDOW Hook;

    ASSERT(W32kIsUserLockedExclusive());
    Hook = W32kFindShellHookWindow(Window);
    if (Hook == NULL)
        return;
    RemoveEntryList(&Hook->Link);
    ExFreePoolWithTag(Hook, W32K_TAG_SHELL_HOOK);
}

BOOL
APIENTRY
NtUserRegisterShellHookWindow(
    _In_ HWND Handle)
{
    PW32K_SHELL_HOOK_WINDOW Hook;
    PW32K_WINDOW Window;
    NTSTATUS Status;
    RTL_ATOM Atom;

    PAGED_CODE();
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (W32kShellHookMessage == 0)
    {
        Status = RtlAddAtomToAtomTable(W32kUserAtomTable, L"SHELLHOOK", &Atom);
        if (!NT_SUCCESS(Status))
        {
            W32kLeaveUser();
            W32kSetLastNtError(Status);
            return FALSE;
        }
        W32kShellHookMessage = Atom;
    }
    if (W32kFindShellHookWindow(Window) == NULL)
    {
        Hook = ExAllocatePoolWithTag(PagedPool, sizeof(*Hook), W32K_TAG_SHELL_HOOK);
        if (Hook == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        Hook->Window = Window;
        InsertTailList(&W32kShellHookWindows, &Hook->Link);
    }
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserDeregisterShellHookWindow(
    _In_ HWND Handle)
{
    PW32K_SHELL_HOOK_WINDOW Hook;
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
    Hook = W32kFindShellHookWindow(Window);
    if (Hook == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    RemoveEntryList(&Hook->Link);
    W32kLeaveUser();
    ExFreePoolWithTag(Hook, W32K_TAG_SHELL_HOOK);
    return TRUE;
}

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

    W32kShellHookWindowGone(Window);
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
    if (Info->ShellChangeNotifyWindow == Handle)
        WriteULongRelease(&Info->ShellChangeNotifyWindow, 0);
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

HWND
NTAPI
NtUserSetProgmanWindow(
    _In_opt_ HWND Handle)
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
    WriteULongRelease(&Info->ProgmanWindow, (Window != NULL) ? HandleToULong(W32kWindowHandle(Window)) : 0);
    W32kLeaveUser();
    return Handle;
}

BOOL
NTAPI
NtUserSetTaskmanWindow(
    _In_opt_ HWND Handle)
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
        return FALSE;
    }
    if (Window != NULL && Info->TaskmanWindow != 0)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    WriteULongRelease(&Info->TaskmanWindow, (Window != NULL) ? HandleToULong(W32kWindowHandle(Window)) : 0);
    W32kLeaveUser();
    return TRUE;
}

/* TODO: post the shell change notifications win32k raises to this window */
/* FIXME: the window is kept per desktop like the Progman and Taskman windows, and a bad handle sets ERROR_INVALID_WINDOW_HANDLE; both stand in until measured */
BOOL
NTAPI
NtUserSetShellChangeNotifyHWND(
    _In_opt_ HWND Handle)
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
        return FALSE;
    }
    WriteULongRelease(&Info->ShellChangeNotifyWindow, (Window != NULL) ? HandleToULong(W32kWindowHandle(Window)) : 0);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the argument shape and the result stand in until measured */
BOOL
NTAPI
NtUserRegisterTasklist(
    _In_opt_ HWND Handle)
{
    return NtUserSetTaskmanWindow(Handle);
}
