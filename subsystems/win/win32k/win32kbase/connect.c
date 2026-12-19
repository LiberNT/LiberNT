/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session start by csrss and the connection of client processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include "dxgk/wddm_bridge.h"
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
W32kCreateDirectory(
    _In_ PCWSTR Path,
    _In_opt_ HANDLE Root,
    _Out_ PHANDLE Directory)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    PAGED_CODE();

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_OPENIF | OBJ_CASE_INSENSITIVE | OBJ_PERMANENT,
                               Root, NULL);
    return ZwCreateDirectoryObject(Directory, DIRECTORY_ALL_ACCESS, &Attributes);
}

static
NTSTATUS
W32kCreateWindowStationsDirectory(
    _Out_ PHANDLE Directory)
{
    WCHAR SessionPath[32];
    HANDLE Session;
    HANDLE Windows;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32kSession.SessionId == 0)
        return W32kCreateDirectory(L"\\Windows\\WindowStations", NULL, Directory);

    Status = RtlStringCbPrintfW(SessionPath, sizeof(SessionPath), L"\\Sessions\\%lu", W32kSession.SessionId);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateDirectory(SessionPath, NULL, &Session);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateDirectory(L"Windows", Session, &Windows);
    ZwClose(Session);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateDirectory(L"WindowStations", Windows, Directory);
    ZwClose(Windows);
    return Status;
}

static
NTSTATUS
W32kStartDisplay(
    _Inout_ PW32K_PROCESS CsrProcess)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = WddmBridgeInit();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no graphics kernel: 0x%08lx\n", Status);
        return Status;
    }

    Status = WddmHandOverStartSession(&CsrProcess->DxgProcess);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: the graphics kernel refused the session: 0x%08lx\n", Status);
        return Status;
    }

    Status = W32kStartDisplayDevices();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no display device started: 0x%08lx\n", Status);
        return Status;
    }
    Status = W32kCreateMonitors();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no monitor objects: 0x%08lx\n", Status);
        return Status;
    }
    W32kPublishSystemInfo();
    return Status;
}

NTSTATUS
NTAPI
NtUserInitialize(
    _In_ PW32K_SESSION_START Start)
{
    W32K_SESSION_START Captured;
    PW32K_PROCESS W32Process;
    HANDLE Directory;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
        return STATUS_ACCESS_DENIED;

    _SEH2_TRY
    {
        ProbeForRead(Start, sizeof(*Start), sizeof(ULONG));
        Captured = *Start;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;

    if (Captured.Version != W32K_CONTRACT_VERSION)
        return STATUS_REVISION_MISMATCH;

    W32kEnterUserExclusive();
    if (W32kSession.CsrProcess != NULL)
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    W32kSession.CsrProcess = PsGetCurrentProcess();
    W32kSession.SessionId = PsGetCurrentProcessSessionId();
    W32Process->Flags |= W32K_PROCESS_CSRSS | W32K_PROCESS_CONNECTED;
    W32kLeaveUser();

    Status = W32kCreateWindowStationsDirectory(&Directory);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no window stations directory: 0x%08lx\n", Status);
        W32kEnterUserExclusive();
        W32kSession.CsrProcess = NULL;
        W32Process->Flags &= ~(W32K_PROCESS_CSRSS | W32K_PROCESS_CONNECTED);
        W32kLeaveUser();
        return Status;
    }
    W32kSession.WindowStationsDirectory = Directory;

    /* TODO: the power request and media change events of the session start block */
    W32kStartDisplay(W32Process);

    /* TODO: the raw input and desktop threads of the session */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtUserProcessConnect(
    _In_ HANDLE Process,
    _Inout_updates_bytes_(Size) PW32K_CONNECT_INFO Info,
    _In_ ULONG Size)
{
    PW32K_PROCESS W32Process;
    PEPROCESS Target;
    ULONG Version;
    NTSTATUS Status;

    PAGED_CODE();

    if (Size != sizeof(W32K_CONNECT_INFO))
        return STATUS_INFO_LENGTH_MISMATCH;

    Status = ObReferenceObjectByHandle(Process, PROCESS_QUERY_LIMITED_INFORMATION, *PsProcessType, UserMode,
                                       (PVOID *)&Target, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ObDereferenceObject(Target);
    if (Target != PsGetCurrentProcess())
        return STATUS_ACCESS_DENIED;

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
        return STATUS_ACCESS_DENIED;

    _SEH2_TRY
    {
        ProbeForWrite(Info, sizeof(*Info), sizeof(ULONG));
        Version = Info->Version;
        if (Version == W32K_CONTRACT_VERSION)
        {
            Info->Flags = 0;
            Info->SessionId = W32kSession.SessionId;
            Info->Reserved = 0;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Version != W32K_CONTRACT_VERSION)
        return STATUS_REVISION_MISMATCH;

    W32kEnterUserExclusive();
    W32Process->Flags |= W32K_PROCESS_CONNECTED;
    W32kLeaveUser();
    return STATUS_SUCCESS;
}
