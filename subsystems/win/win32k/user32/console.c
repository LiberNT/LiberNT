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
#include <winioctl.h>
#include <winternl.h>
#include <libernt/drivers/condrv/condrvhost.h>

#define CONSOLE_CONTROL_END_TASK 7

typedef struct _CONSOLE_END_TASK
{
    HANDLE ProcessId;
    HWND Window;
    ULONG Event;
    ULONG Flags;
} CONSOLE_END_TASK;

NTSTATUS WINAPI NtUserConsoleControl(ULONG Command, PVOID ConsoleInformation, ULONG ConsoleInformationLength);
HDESK WINAPI NtUserGetThreadDesktop(DWORD ThreadId);

/* The console driver raises the control event in the client */
static
NTSTATUS
RequestConsoleEndTask(
    _In_ const CONSOLE_END_TASK *EndTask)
{
    static const UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\ConDrv\\Connection");
    OBJECT_ATTRIBUTES Attributes;
    CONDRV_END_TASK Request;
    IO_STATUS_BLOCK Iosb;
    HANDLE Connection;
    NTSTATUS Status;

    Request.ProcessId = HandleToUlong(EndTask->ProcessId);
    Request.Event = EndTask->Event;
    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)&Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&Connection, FILE_READ_PROPERTIES | FILE_WRITE_PROPERTIES | SYNCHRONIZE, &Attributes, &Iosb,
                          NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtDeviceIoControlFile(Connection, NULL, NULL, NULL, &Iosb, IOCTL_CONDRV_END_TASK, &Request,
                                   sizeof(Request), NULL, 0);
    NtClose(Connection);
    return Status;
}

NTSTATUS
WINAPI
ConsoleControl(
    _In_ ULONG Command,
    _In_reads_bytes_(ConsoleInformationLength) PVOID ConsoleInformation,
    _In_ ULONG ConsoleInformationLength)
{
    if (Command == CONSOLE_CONTROL_END_TASK)
        return RequestConsoleEndTask(ConsoleInformation);
    return NtUserConsoleControl(Command, ConsoleInformation, ConsoleInformationLength);
}

BOOL
WINAPI
ClientThreadSetup(VOID)
{
    NtUserGetThreadDesktop(GetCurrentThreadId());
    return NtCurrentTeb()->Win32ThreadInfo != NULL;
}
