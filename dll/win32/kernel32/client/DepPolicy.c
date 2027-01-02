/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Data execution prevention policy and assorted process helpers
 * COPYRIGHT:   Adapted from Wine dlls/kernel32/process.c and dlls/kernelbase/debug.c
 *              Copyright 1996, 1998 Alexandre Julliard
 *              Copyright (C) 1999 Alexandre Julliard
 */

#include "k32_api.h"

NTSYSAPI
VOID
WINAPI
TpCallbackUnloadDllOnCompletion(
    _Inout_ PTP_CALLBACK_INSTANCE Instance,
    _In_ HMODULE Module);

#ifndef PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION
#define PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION 0x00000002
#endif

static
BOOL
DepFinish(
    _In_ NTSTATUS Status)
{
    if (!NT_SUCCESS(Status)) BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
SetProcessDEPPolicy(
    _In_ DWORD dwFlags)
{
#ifdef _WIN64
    UNREFERENCED_PARAMETER(dwFlags);
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
#else
    const DWORD Known = PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION | PROCESS_DEP_ENABLE;
    ULONG Options = MEM_EXECUTE_OPTION_ENABLE;

    if (dwFlags & ~Known)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* A process that turned the protection on cannot turn it off again */
    if (dwFlags & PROCESS_DEP_ENABLE)
        Options = MEM_EXECUTE_OPTION_PERMANENT | MEM_EXECUTE_OPTION_DISABLE;
    if (dwFlags & PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION)
        Options |= MEM_EXECUTE_OPTION_DISABLE_THUNK_EMULATION;

    return DepFinish(NtSetInformationProcess(NtCurrentProcess(), ProcessExecuteFlags, &Options, sizeof(Options)));
#endif
}

BOOL
WINAPI
GetProcessDEPPolicy(
    _In_ HANDLE hProcess,
    _Out_ LPDWORD lpFlags,
    _Out_ PBOOL lpPermanent)
{
    ULONG ExecuteFlags = 0;

    if (lpPermanent == NULL || lpFlags == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!DepFinish(NtQueryInformationProcess(hProcess, ProcessExecuteFlags, &ExecuteFlags, sizeof(ExecuteFlags), NULL)))
        return FALSE;

    *lpFlags = 0;
    if (!(ExecuteFlags & MEM_EXECUTE_OPTION_ENABLE))
    {
        *lpFlags |= PROCESS_DEP_ENABLE;
        if (ExecuteFlags & MEM_EXECUTE_OPTION_DISABLE_THUNK_EMULATION)
            *lpFlags |= PROCESS_DEP_DISABLE_ATL_THUNK_EMULATION;
    }

    *lpPermanent = (ExecuteFlags & MEM_EXECUTE_OPTION_PERMANENT) ? TRUE : FALSE;
    return TRUE;
}

DEP_SYSTEM_POLICY_TYPE
WINAPI
GetSystemDEPPolicy(VOID)
{
    return (DEP_SYSTEM_POLICY_TYPE)SharedUserData->NXSupportPolicy;
}

VOID
WINAPI
FlushProcessWriteBuffers(VOID)
{
    NtFlushProcessWriteBuffers();
}

VOID
WINAPI
FreeLibraryWhenCallbackReturns(
    _Inout_ PTP_CALLBACK_INSTANCE pci,
    _In_ HMODULE mod)
{
    TpCallbackUnloadDllOnCompletion(pci, mod);
}
