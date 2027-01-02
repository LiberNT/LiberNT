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
#define W32K_SHELL_HOOKS_ASKED 8

typedef struct _W32K_SHELL_HOOK_WINDOW
{
    LIST_ENTRY Link;
    PW32K_WINDOW Window;
} W32K_SHELL_HOOK_WINDOW, *PW32K_SHELL_HOOK_WINDOW;

typedef struct _W32K_SHELL_HOOK_SESSION
{
    LIST_ENTRY W32kShellHookWindows;
    RTL_ATOM W32kShellHookMessage;
} W32K_SHELL_HOOK_SESSION;

static
VOID
NTAPI
W32kInitializeShellHookSession(
    _Inout_ PVOID Part)
{
    W32K_SHELL_HOOK_SESSION *Session = Part;

    InitializeListHead(&Session->W32kShellHookWindows);
}

W32K_DEFINE_SESSION_PART(W32kShellHookSession, W32K_SHELL_HOOK_SESSION, W32kInitializeShellHookSession);

#define W32kShellHookSessionOf() W32K_FULL_SESSION(W32kShellHookSession, W32K_SHELL_HOOK_SESSION)
#define W32kShellHookWindows (W32kShellHookSessionOf()->W32kShellHookWindows)
#define W32kShellHookMessage (W32kShellHookSessionOf()->W32kShellHookMessage)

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

/* FIXME: full screen is a visible window covering its monitor; the test Windows applies is not measured */
BOOLEAN
W32kIsFullScreenWindow(
    _In_ PW32K_WINDOW Window)
{
    RECT Monitor;
    RECT Work;

    ASSERT(W32kIsUserLocked());

    if (!(Window->Style & WS_VISIBLE) || (Window->Style & WS_MINIMIZE))
        return FALSE;
    W32kGetMonitorRectsLocked(&Window->WindowRect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
    return Window->WindowRect.left <= Monitor.left && Window->WindowRect.top <= Monitor.top &&
           Window->WindowRect.right >= Monitor.right && Window->WindowRect.bottom >= Monitor.bottom;
}

VOID
W32kShellNotifyActivated(
    _In_ PW32K_WINDOW Window)
{
    BOOLEAN FullScreen;

    ASSERT(W32kIsUserLockedExclusive());

    FullScreen = W32kIsFullScreenWindow(Window);
    W32kShellNotifyWindow(Window, HSHELL_WINDOWACTIVATED, FullScreen, FullScreen);
}

static
VOID
W32kPostShellHookWindows(
    _In_ PW32K_DESKTOP Desktop,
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
        if (Hook->Window->Desktop != Desktop || Hook->Window->Thread == NULL)
            continue;
        W32kPostMessage(W32kThreadQueue(Hook->Window->Thread), W32kWindowHandle(Hook->Window), W32kShellHookMessage,
                        (WPARAM)(Code | (HighBit ? HSHELL_HIGHBIT : 0)), WindowLParam);
    }
}

/* The Start menu keys: pressed on the input desktop, with or without a window there */
VOID
W32kShellTaskList(VOID)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: HSHELL_TASKMAN to the WH_SHELL hooks, whose TRUE keeps the task list away */
    if (Desktop != NULL)
        W32kPostShellHookWindows(Desktop, HSHELL_TASKMAN, 0, FALSE);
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

    W32kPostShellHookWindows(Window->Desktop, Code, WindowLParam, HighBit);
    W32kThreadLock(Window, &Lock);
    W32kCallHooks(WH_SHELL, Code, HookWParam, HookLParam, NULL, 0, NULL, 0);
    W32kThreadUnlock(&Lock);
}

/* The first shell window that knows the button of the window answers */
BOOLEAN
W32kAskShellMinimizeRect(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Timeout,
    _Out_ PRECT Rect)
{
    HWND Asked[W32K_SHELL_HOOKS_ASKED];
    HWND Handle = W32kWindowHandle(Window);
    PW32K_SHELL_HOOK_WINDOW Hook;
    PLIST_ENTRY Entry;
    BOOLEAN Success;
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kShellHookWindows.Flink; Entry != &W32kShellHookWindows && Count < ARRAYSIZE(Asked);
         Entry = Entry->Flink)
    {
        Hook = CONTAINING_RECORD(Entry, W32K_SHELL_HOOK_WINDOW, Link);
        ASSERT(Hook->Window != NULL);
        if (Hook->Window->Desktop == Window->Desktop && Hook->Window != Window)
            Asked[Count++] = W32kWindowHandle(Hook->Window);
    }
    for (Index = 0; Index < Count; Index++)
    {
        RtlZeroMemory(Rect, sizeof(*Rect));
        if (W32kSendMessageTimeout(Asked[Index], W32K_WM_KLUDGEMINRECT, (WPARAM)Handle, (LPARAM)Rect, SMTO_ABORTIFHUNG,
                                   Timeout, &Success) != 0 && Success)
        {
            return TRUE;
        }
    }
    RtlZeroMemory(Rect, sizeof(*Rect));
    return FALSE;
}

/* The focus window of the input queue hears of the change, whichever attached thread selected the layout */
static
PW32K_WINDOW
W32kLayoutChangeWindow(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Input = W32kThreadInput(W32Thread);
    if (Input == NULL)
        return NULL;
    Window = (PW32K_WINDOW)Input->Focus;
    if (W32kWindowAlive(Window))
        return Window;
    Window = (PW32K_WINDOW)Input->Active;
    return W32kWindowAlive(Window) ? Window : NULL;
}

/* Threads that share the foreground input: only the owner of the focus or active window reads the keyboard */
BOOLEAN
W32kOwnsKeyboardInput(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    if (Input == NULL || Input != W32kGetForegroundInputQueue())
        return FALSE;
    Window = (PW32K_WINDOW)(Input->Focus != NULL ? Input->Focus : Input->Active);
    return Window == NULL || Window->Thread == W32Thread;
}

/* A layout with an identifier of its own names its language in the low word */
static
ULONG
W32kLayoutCodePage(
    _In_ HKL Layout)
{
    W32K_LANGUAGE_PARAMS Params;
    ULONG CodePage = 0;
    ULONG OutputLength;
    NTSTATUS Status;
    PVOID Output;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Params.Language = (HIWORD((ULONG_PTR)Layout) & 0x8000) ? LOWORD((ULONG_PTR)Layout) : HIWORD((ULONG_PTR)Layout);
    Status = W32kCallClient(W32kCallbackLanguageCodePage, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (NT_SUCCESS(Status) && Output != NULL && OutputLength == sizeof(ULONG))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(ULONG), sizeof(UCHAR));
            RtlCopyMemory(&CodePage, Output, sizeof(CodePage));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            CodePage = 0;
        }
        _SEH2_END;
    }
    return CodePage != 0 ? CodePage : NlsAnsiCodePage;
}

/* FIXME: the shell hook reports the window that gets WM_INPUTLANGCHANGE; which window Windows reports is not measured */
VOID
NTAPI
W32kKeyboardLayoutChanged(
    _In_ PW32K_THREAD W32Thread,
    _In_ HKL Layout,
    _In_ BOOLEAN Activated,
    _In_ BOOLEAN ForProcess,
    _In_ BOOLEAN TellShell)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    PW32K_WINDOW Window;
    CHARSETINFO Charset;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    if (Activated && ForProcess && W32kIsImeDisabled(W32Thread))
    {
        if (W32Thread == W32kGetCurrentThread())
            W32kSendImeLayout(W32Thread, W32K_IME_INTERNAL_HKL_ACTIVATE, Layout);
        return;
    }
    if (Activated && W32kOwnsKeyboardInput(W32Thread))
        W32kSetForegroundLayout(Layout);
    if (Activated && Foreground != NULL && Foreground->Thread != NULL && Foreground->Thread->Process == W32Thread->Process)
        W32kSetNewThreadLayout(Layout);
    Window = W32kLayoutChangeWindow(W32Thread);
    if (Window != NULL)
        W32kThreadLock(Window, &Lock);
    if (Activated && W32Thread == W32kGetCurrentThread())
        W32kSendImeLayout(W32Thread, W32K_IME_INTERNAL_HKL_ACTIVATE, Layout);
    if (Activated && Window != NULL && W32kWindowAlive(Window) && W32Thread == W32kGetCurrentThread())
    {
        RtlZeroMemory(&Charset, sizeof(Charset));
        translate_charset_info((DWORD *)(ULONG_PTR)W32kLayoutCodePage(Layout), &Charset, TCI_SRCCODEPAGE);
        if (W32kWindowAlive(Window))
            W32kSendMessage(Window, WM_INPUTLANGCHANGE, Charset.ciCharset, (LPARAM)Layout, FALSE);
    }
    if (TellShell)
    {
        W32kCallHooks(WH_SHELL, HSHELL_LANGUAGE, (WPARAM)W32kWindowHandle(W32kWindowAlive(Window) ? Window : NULL),
                      (LPARAM)Layout, NULL, 0, NULL, 0);
    }
    if (Window != NULL)
        W32kThreadUnlock(&Lock);
}

VOID
NTAPI
W32kKeyboardLayoutLeaving(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ HKL Layout)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    if (W32Thread == W32kGetCurrentThread())
        W32kSendImeLayout(W32Thread, W32K_IME_INTERNAL_HKL_DEACTIVATE, Layout);
}

/* An exiting thread can no longer run shell hooks, so its task windows are only reported to the shell hook windows */
VOID
W32kShellThreadWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Window->Flags & (W32K_WINDOW_DESTROYING | W32K_WINDOW_KERNEL_DESTROYED)) && W32kIsTaskWindow(Window))
        W32kPostShellHookWindows(Window->Desktop, HSHELL_WINDOWDESTROYED, (LPARAM)W32kWindowHandle(Window), FALSE);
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
    W32K_THREAD_LOCK ListViewLock;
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
    if (ListView != NULL)
        W32kThreadLock(ListView, &ListViewLock);
    if (ListView != NULL && ListView != Shell)
        W32kMoveToBottom(ListView);
    if (W32kWindowAlive(Shell))
        W32kMoveToBottom(Shell);
    if (!W32kWindowAlive(Shell) || Info->ShellWindow != 0)
    {
        if (ListView != NULL)
            W32kThreadUnlock(&ListViewLock);
        W32kThreadUnlock(&ShellLock);
        W32kLeaveUser();
        return FALSE;
    }
    WriteULongRelease(&Info->ShellListView,
                      (ListView != NULL && W32kWindowAlive(ListView)) ? HandleToULong(W32kWindowHandle(ListView)) : 0);
    WriteULongRelease(&Info->ShellWindow, HandleToULong(W32kWindowHandle(Shell)));
    if (W32kGetInputDesktop() != NULL && Shell->Desktop->WindowStation == W32kGetInputDesktop()->WindowStation)
        W32kReleaseBootDisplay();
    if (ListView != NULL)
        W32kThreadUnlock(&ListViewLock);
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
