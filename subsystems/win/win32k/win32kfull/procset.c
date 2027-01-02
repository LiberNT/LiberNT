/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Per-process and per-thread user settings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* FIXME: the argument shapes, results and last errors of this file stand in until measured */

#include "userp.h"

static
PW32K_FULL_PROCESS
W32kCurrentFullProcessLocked(VOID)
{
    PW32K_PROCESS W32Process;

    ASSERT(W32kIsUserLockedExclusive());

    W32Process = W32kGetCurrentProcess();
    return W32Process != NULL ? W32kFullProcess(W32Process) : NULL;
}

BOOL
APIENTRY
NtUserSetProcessMousewheelRoutingMode(
    _In_ DWORD Mode)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    if (Mode > MOUSEWHEEL_ROUTING_MOUSE_POS)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    FullProcess = W32kCurrentFullProcessLocked();
    /* TODO: route the wheel of a process by its own mode instead of SPI_GETMOUSEWHEELROUTING */
    if (FullProcess != NULL)
        FullProcess->WheelRouting = Mode + 1;
    W32kLeaveUser();
    return FullProcess != NULL;
}

DWORD
APIENTRY
NtUserSetProcessInteractionFlags(
    _In_ DWORD Flags,
    _In_ DWORD Mask,
    _In_ ULONG_PTR Argument3)
{
    PW32K_FULL_PROCESS FullProcess;
    DWORD Previous = 0;

    PAGED_CODE();
    /* FIXME: the third argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument3);

    W32kEnterUserExclusive();
    FullProcess = W32kCurrentFullProcessLocked();
    if (FullProcess != NULL)
    {
        /* TODO: act on the interaction bits Windows gives meaning to */
        Previous = FullProcess->InteractionFlags;
        FullProcess->InteractionFlags = (Previous & ~Mask) | (Flags & Mask);
    }
    W32kLeaveUser();
    return Previous;
}

BOOL
APIENTRY
NtUserInheritWindowMonitor(
    _In_ HWND Handle,
    _In_opt_ HWND InheritHandle)
{
    PW32K_WINDOW Window;
    PW32K_WINDOW Inherit = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window != NULL && InheritHandle != NULL)
        Inherit = W32kValidateWindow(InheritHandle);
    if (Window == NULL || (InheritHandle != NULL && Inherit == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: place a window on the monitor of the window it inherits from when it is first shown */
    Window->InheritMonitor = InheritHandle;
    W32kLeaveUser();
    return TRUE;
}

VOID
APIENTRY
NtUserRegisterSystemThread(
    _In_ DWORD Flags)
{
    PW32K_THREAD W32Thread;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return;
    W32kEnterUserExclusive();
    /* TODO: keep a system thread out of the hung application checks */
    if (NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
        W32kThreadQueue(W32Thread)->SystemThreadFlags |= Flags | 1;
    W32kLeaveUser();
}
