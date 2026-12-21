/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Delegated input: windows handing their pointer input to another window, and the shell's handwriting delegation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

static
BOOL
W32kSetDelegate(
    _In_ HWND SourceHandle,
    _In_opt_ HWND TargetHandle,
    _In_ BOOLEAN Handwriting)
{
    PW32K_WINDOW Source;
    HWND *Slot;

    W32kEnterUserExclusive();
    Source = W32kValidateWindow(SourceHandle);
    if (Source == NULL || (TargetHandle != NULL && W32kValidateWindow(TargetHandle) == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Source->Thread == NULL || Source->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (TargetHandle == SourceHandle)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Slot = Handwriting ? &Source->HandwritingTarget : &Source->DelegateTarget;
    if (TargetHandle == NULL && *Slot == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    *Slot = TargetHandle;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the pointer input of the source window is not handed to the target; the delegation is only kept */
/* FIXME: the arguments after the two windows are not measured */
BOOL
APIENTRY
NtUserDelegateInput(
    _In_ HWND Source,
    _In_ HWND Target,
    _In_ DWORD Flags,
    _In_opt_ PVOID Pointers,
    _In_ ULONG Count,
    _In_ DWORD Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Pointers);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Reserved);
    if (Target == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kSetDelegate(Source, Target, FALSE);
}

/* FIXME: the second argument is not measured and is ignored */
BOOL
APIENTRY
NtUserUndelegateInput(
    _In_ HWND Source,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return W32kSetDelegate(Source, NULL, FALSE);
}

/* TODO: the captured pointers are not handed to the target; the target is checked and the call accepted */
BOOL
APIENTRY
NtUserDelegateCapturePointers(
    _In_ HWND Target,
    _In_reads_opt_(Count) const UINT32 *PointerIds,
    _In_ ULONG Count)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(PointerIds);
    if (Count != 0 && PointerIds == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Window = W32kValidateWindow(Target);
    W32kLeaveUser();
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return TRUE;
}

/* TODO: no input is ever delegated to the calling thread, so there is none to handle */
BOOL
APIENTRY
NtUserHandleDelegatedInput(
    _In_ DWORD Option,
    _Inout_opt_ PMSG Message)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Option);
    UNREFERENCED_PARAMETER(Message);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: pen input over the source window is not handed to the handwriting window; the delegation is only kept */
/* FIXME: the third argument is not measured and is ignored */
BOOL
APIENTRY
NtUserShellHandwritingDelegateInput(
    _In_ HWND Source,
    _In_ HWND Target,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (Target == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kSetDelegate(Source, Target, TRUE);
}

BOOL
APIENTRY
NtUserShellHandwritingUndelegateInput(
    _In_ HWND Source,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return W32kSetDelegate(Source, NULL, TRUE);
}

/* TODO: no pen input is ever delegated to the handwriting window, so there is none to handle */
BOOL
APIENTRY
NtUserShellHandwritingHandleDelegatedInput(
    _In_ DWORD Option,
    _Inout_opt_ PMSG Message)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Option);
    UNREFERENCED_PARAMETER(Message);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: the direct manipulation hook loaded into processes that take manipulation input; there is none */
/* FIXME: the x64 argument table holds no count for this service, so the arguments are not measured */
BOOL
APIENTRY
NtUserRegisterDManipHook(
    _In_opt_ PVOID Module,
    _In_opt_ PVOID InitFunction)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(InitFunction);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the direct manipulation hook loaded into processes that take manipulation input; none is registered */
BOOL
APIENTRY
NtUserGetDManipHookInitFunction(
    _Out_opt_ PVOID *Module,
    _Out_opt_ PVOID *InitFunction)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(InitFunction);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}
