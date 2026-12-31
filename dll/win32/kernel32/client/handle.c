/*
 * PROJECT:         ReactOS Win32 Base API
 * LICENSE:         See COPYING in the top level directory
 * FILE:            dll/win32/kernel32/client/handle.c
 * PURPOSE:         Object Handle Functions
 * PROGRAMMERS:     Ariadne ( ariadne@xs4all.nl)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

HANDLE
TranslateStdHandle(HANDLE hHandle)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;

    ASSERT(Parameters != NULL);

    switch (HandleToUlong(hHandle))
    {
        case STD_INPUT_HANDLE:
            return Parameters->StandardInput;

        case STD_OUTPUT_HANDLE:
            return Parameters->StandardOutput;

        case STD_ERROR_HANDLE:
            return Parameters->StandardError;

        default:
            return hHandle;
    }
}

static BOOL
BasepHandleResult(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
CloseHandle(HANDLE hObject)
{
    return BasepHandleResult(NtClose(TranslateStdHandle(hObject)));
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
DuplicateHandle(HANDLE hSourceProcessHandle, HANDLE hSourceHandle, HANDLE hTargetProcessHandle, LPHANDLE lpTargetHandle,
                DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions)
{
    return BasepHandleResult(NtDuplicateObject(hSourceProcessHandle, TranslateStdHandle(hSourceHandle), hTargetProcessHandle,
                                               lpTargetHandle, dwDesiredAccess, bInheritHandle ? OBJ_INHERIT : 0, dwOptions));
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
GetHandleInformation(HANDLE hObject, LPDWORD lpdwFlags)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Information;
    NTSTATUS Status;

    Status = NtQueryObject(TranslateStdHandle(hObject), ObjectHandleFlagInformation, &Information, sizeof(Information), NULL);
    if (NT_SUCCESS(Status))
    {
        *lpdwFlags = (Information.Inherit ? HANDLE_FLAG_INHERIT : 0) |
                     (Information.ProtectFromClose ? HANDLE_FLAG_PROTECT_FROM_CLOSE : 0);
    }
    return BasepHandleResult(Status);
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
SetHandleInformation(HANDLE hObject, DWORD dwMask, DWORD dwFlags)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Information;
    HANDLE Handle = TranslateStdHandle(hObject);
    NTSTATUS Status;

    Status = NtQueryObject(Handle, ObjectHandleFlagInformation, &Information, sizeof(Information), NULL);
    if (NT_SUCCESS(Status) && (dwMask & (HANDLE_FLAG_INHERIT | HANDLE_FLAG_PROTECT_FROM_CLOSE)))
    {
        if (dwMask & HANDLE_FLAG_INHERIT)
            Information.Inherit = (dwFlags & HANDLE_FLAG_INHERIT) != 0;
        if (dwMask & HANDLE_FLAG_PROTECT_FROM_CLOSE)
            Information.ProtectFromClose = (dwFlags & HANDLE_FLAG_PROTECT_FROM_CLOSE) != 0;
        Status = NtSetInformationObject(Handle, ObjectHandleFlagInformation, &Information, sizeof(Information));
    }
    return BasepHandleResult(Status);
}

UINT
WINAPI
SetHandleCount(UINT nCount)
{
    return nCount;
}

DWORD
WINAPI
GetHandleContext(HANDLE hObject)
{
    UNREFERENCED_PARAMETER(hObject);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

BOOL
WINAPI
SetHandleContext(HANDLE hObject, DWORD dwContext)
{
    UNREFERENCED_PARAMETER(hObject);
    UNREFERENCED_PARAMETER(dwContext);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

HANDLE
WINAPI
CreateSocketHandle(VOID)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return INVALID_HANDLE_VALUE;
}

/* EOF */
