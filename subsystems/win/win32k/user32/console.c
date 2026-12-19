/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The calls csrss and the console host make into the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winternl.h>

NTSTATUS WINAPI NtUserConsoleControl(ULONG Command, PVOID ConsoleInformation, ULONG ConsoleInformationLength);
HDESK WINAPI NtUserGetThreadDesktop(DWORD ThreadId);

NTSTATUS
WINAPI
ConsoleControl(
    _In_ ULONG Command,
    _In_reads_bytes_(ConsoleInformationLength) PVOID ConsoleInformation,
    _In_ ULONG ConsoleInformationLength)
{
    return NtUserConsoleControl(Command, ConsoleInformation, ConsoleInformationLength);
}

BOOL
WINAPI
ClientThreadSetup(VOID)
{
    NtUserGetThreadDesktop(GetCurrentThreadId());
    return NtCurrentTeb()->Win32ThreadInfo != NULL;
}
