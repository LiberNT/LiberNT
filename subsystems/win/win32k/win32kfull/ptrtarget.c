/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Global redirection targets of pointer input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

C_ASSERT(PT_TOUCHPAD - PT_TOUCH + 1 == RTL_NUMBER_OF(((PW32K_FULL_DESKTOP)NULL)->PointerTargets));

static
BOOLEAN
W32kProcessHasUIAccess(
    _In_ PEPROCESS Process)
{
    PACCESS_TOKEN Token;
    PULONG UIAccess = NULL;
    BOOLEAN Granted;
    NTSTATUS Status;

    PAGED_CODE();

    Token = PsReferencePrimaryToken(Process);
    if (Token == NULL)
        return FALSE;
    Status = SeQueryInformationToken(Token, TokenUIAccess, (PVOID *)&UIAccess);
    PsDereferencePrimaryToken(Token);
    if (!NT_SUCCESS(Status))
        return FALSE;
    ASSERT(UIAccess != NULL);
    Granted = *UIAccess != 0;
    ExFreePool(UIAccess);
    return Granted;
}

VOID
W32kPointerTargetWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_FULL_DESKTOP FullDesktop;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Desktop == NULL)
        return;
    FullDesktop = W32kFullDesktop(Window->Desktop);
    if (FullDesktop == NULL)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(FullDesktop->PointerTargets); Index++)
    {
        if (FullDesktop->PointerTargets[Index] == Window)
        {
            FullDesktop->PointerTargets[Index] = NULL;
            FullDesktop->PointerTargetObserve[Index] = FALSE;
        }
    }
}

/* FIXME: one service carries Register, Unregister and their Ex forms; the Register and Observe arguments stand in until measured */
/* TODO: redirect, or with Observe copy, the pointer input of the type to the registered window */
BOOL
NTAPI
NtUserRegisterPointerInputTarget(
    _In_ HWND Handle,
    _In_ POINTER_INPUT_TYPE Type,
    _In_ BOOL Register,
    _In_ BOOL Observe)
{
    PW32K_FULL_DESKTOP FullDesktop;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    ULONG Index;

    PAGED_CODE();

    if (Type < PT_TOUCH || Type > PT_TOUCHPAD)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Index = (ULONG)(Type - PT_TOUCH);
    W32Thread = W32kGetCurrentThread();
    if (Register && (W32Thread == NULL || !W32kProcessHasUIAccess(PsGetCurrentProcess())))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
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
    if (Window->Thread != W32Thread || Window->Desktop == NULL || W32kFullDesktop(Window->Desktop) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    FullDesktop = W32kFullDesktop(Window->Desktop);
    ASSERT(Index < RTL_NUMBER_OF(FullDesktop->PointerTargets));
    if (Register)
    {
        if (FullDesktop->PointerTargets[Index] != NULL && FullDesktop->PointerTargets[Index] != Window)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        FullDesktop->PointerTargets[Index] = Window;
        FullDesktop->PointerTargetObserve[Index] = Observe ? TRUE : FALSE;
    }
    else if (FullDesktop->PointerTargets[Index] == Window)
    {
        FullDesktop->PointerTargets[Index] = NULL;
        FullDesktop->PointerTargetObserve[Index] = FALSE;
    }
    W32kLeaveUser();
    return TRUE;
}
