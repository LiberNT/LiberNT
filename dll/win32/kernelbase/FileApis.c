/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Code page of 8-bit file names and redirection of the system directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"

#include "FileApis.h"

static volatile LONG FileApisAreOem;

BOOL
WINAPI
AreFileApisANSI(VOID)
{
    return !ReadNoFence(&FileApisAreOem);
}

VOID
WINAPI
SetFileApisToANSI(VOID)
{
    WriteNoFence(&FileApisAreOem, FALSE);
}

VOID
WINAPI
SetFileApisToOEM(VOID)
{
    WriteNoFence(&FileApisAreOem, TRUE);
}

/* The caller frees the name with RtlFreeHeap */
PWSTR
FileApisNameToUnicode(
    _In_opt_ PCSTR Text)
{
    UNICODE_STRING Name;
    ANSI_STRING String;
    NTSTATUS Status = RtlInitAnsiStringEx(&String, Text);

    if (NT_SUCCESS(Status))
    {
        Status = AreFileApisANSI() ? RtlAnsiStringToUnicodeString(&Name, &String, TRUE)
                                   : RtlOemStringToUnicodeString(&Name, &String, TRUE);
    }
    if (NT_SUCCESS(Status))
        return Name.Buffer;
    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(Status);
    return NULL;
}

static
BOOL
ReturnStatus(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(Status);
    return FALSE;
}

BOOL
WINAPI
Wow64DisableWow64FsRedirection(
    PVOID *OldValue)
{
    return ReturnStatus(RtlWow64EnableFsRedirectionEx(TRUE, (PULONG)OldValue));
}

BOOL
WINAPI
Wow64RevertWow64FsRedirection(
    PVOID OlValue)
{
    return ReturnStatus(RtlWow64EnableFsRedirectionEx(PtrToUlong(OlValue), (PULONG)&OlValue));
}

BOOLEAN
WINAPI
Wow64EnableWow64FsRedirection(
    BOOLEAN Wow64FsEnableRedirection)
{
    return ReturnStatus(RtlWow64EnableFsRedirection(Wow64FsEnableRedirection)) != FALSE;
}
