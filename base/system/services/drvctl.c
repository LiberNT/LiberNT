/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start, stop and query driver services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "services.h"
#include <ndk/iofuncs.h>

#define NDEBUG
#include <debug.h>

static DWORD
ScmRequestDriver(
    _In_ PCWSTR Name,
    _In_ BOOL Load)
{
    static const WCHAR Root[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";
    WCHAR Buffer[ARRAYSIZE(Root) + MAX_SERVICE_NAME_LENGTH];
    UNICODE_STRING Key;
    ULONG Privilege = SE_LOAD_DRIVER_PRIVILEGE;
    PVOID PrivilegeState;
    NTSTATUS Status;

    ASSERT(Name != NULL);
    RtlInitEmptyUnicodeString(&Key, Buffer, sizeof(Buffer));
    Status = RtlAppendUnicodeToString(&Key, Root);
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeToString(&Key, Name);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    ASSERT(Key.Length % sizeof(WCHAR) == 0);
    ASSERT(Key.Length <= Key.MaximumLength);
    Status = RtlAcquirePrivilege(&Privilege, 1, 0, &PrivilegeState);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SERVICES: Cannot acquire driver-%s privilege, Status = 0x%08lx\n",
                Load ? "loading" : "unloading", Status);
        return RtlNtStatusToDosError(Status);
    }

    ASSERT(PrivilegeState != NULL);
    Status = Load ? NtLoadDriver(&Key) : NtUnloadDriver(&Key);
    RtlReleasePrivilege(PrivilegeState);
    if (!Load && Status == STATUS_INVALID_DEVICE_REQUEST)
        return ERROR_INVALID_SERVICE_CONTROL;
    return RtlNtStatusToDosError(Status);
}

static NTSTATUS
ScmFindDriver(
    _In_ HANDLE Directory,
    _In_ PCUNICODE_STRING Name,
    _Out_ PBOOL Present)
{
    POBJECT_DIRECTORY_INFORMATION Entries, Entry;
    ULONG Size = 4096, Context;
    NTSTATUS Status;

    *Present = FALSE;
    for (;;)
    {
        Entries = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Entries)
            return STATUS_NO_MEMORY;

        /* Restart with room for one snapshot if the directory did not fit. */
        Context = 0;
        Status = NtQueryDirectoryObject(Directory, Entries, Size, FALSE, TRUE, &Context, NULL);
        if (Status == STATUS_SUCCESS)
        {
            for (Entry = Entries; Entry->Name.Buffer; ++Entry)
            {
                if (RtlEqualUnicodeString(Name, &Entry->Name, TRUE))
                {
                    *Present = TRUE;
                    break;
                }
            }
        }
        HeapFree(GetProcessHeap(), 0, Entries);
        if (Status != STATUS_MORE_ENTRIES)
            return Status == STATUS_NO_MORE_ENTRIES ? STATUS_SUCCESS : Status;
        if (Size > MAXULONG / 2)
            return STATUS_NO_MEMORY;
        Size *= 2;
    }
}

static VOID
ScmSetDriverStatus(
    _Inout_ PSERVICE Service,
    _In_ DWORD State,
    _In_ DWORD ExitCode)
{
    SERVICE_STATUS *Status = &Service->Status;
    DWORD Previous = Status->dwCurrentState;

    ASSERT(State == SERVICE_RUNNING || State == SERVICE_STOPPED || State == SERVICE_STOP_PENDING);
    ASSERT(State == SERVICE_STOPPED || ExitCode == ERROR_SUCCESS);
    EnterCriticalSection(&ScmStatusChangeLock);
    Status->dwCurrentState = State;
    Status->dwControlsAccepted = State == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0;
    Status->dwWin32ExitCode = ExitCode;
    Status->dwServiceSpecificExitCode = 0;
    Status->dwCheckPoint = 0;
    Status->dwWaitHint = 0;
    LeaveCriticalSection(&ScmStatusChangeLock);
    if (State != Previous)
        ScmNotifyServiceStatus(Service);
}

static DWORD
ScmRefreshDriver(
    _Inout_ PSERVICE Service)
{
    UNICODE_STRING Path, Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Directory;
    NTSTATUS Status;
    BOOL Present, Starting;
    DWORD State = Service->Status.dwCurrentState;

    if (!(Service->Status.dwServiceType & SERVICE_DRIVER))
        return ERROR_INVALID_SERVICE_CONTROL;
    RtlInitUnicodeString(&Path, Service->Status.dwServiceType == SERVICE_KERNEL_DRIVER ? L"\\Driver" : L"\\FileSystem");
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenDirectoryObject(&Directory, DIRECTORY_QUERY, &Attributes);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtOpenDirectoryObject(%wZ) failed, Status = 0x%08lx\n", &Path, Status);
        return RtlNtStatusToDosError(Status);
    }

    RtlInitUnicodeString(&Name, Service->lpServiceName);
    Status = ScmFindDriver(Directory, &Name, &Present);
    NtClose(Directory);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SERVICES: Cannot query %wZ for %wZ, Status = 0x%08lx\n", &Path, &Name, Status);
        return RtlNtStatusToDosError(Status);
    }

    /* A driver object can be visible before DriverEntry returns a failure. */
    EnterCriticalSection(&ScmStatusChangeLock);
    Starting = Service->bStartInProgress;
    LeaveCriticalSection(&ScmStatusChangeLock);
    if (Starting && State == SERVICE_STOPPED)
        return ERROR_SUCCESS;

    if (Present && State != SERVICE_RUNNING)
        ScmSetDriverStatus(Service, SERVICE_RUNNING, ERROR_SUCCESS);
    else if (!Present && State != SERVICE_STOPPED)
        ScmSetDriverStatus(Service, SERVICE_STOPPED, State == SERVICE_STOP_PENDING ? ERROR_SUCCESS : ERROR_GEN_FAILURE);
    return ERROR_SUCCESS;
}

DWORD
ScmStartDriver(
    _Inout_ PSERVICE Service)
{
    DWORD Error;

    ASSERT(Service != NULL);
    Error = ScmRequestDriver(Service->lpServiceName, TRUE);
    ScmLockDatabaseExclusive();
    if (Service->Status.dwServiceType & SERVICE_DRIVER)
    {
        if (Error == ERROR_SUCCESS || Error == ERROR_SERVICE_ALREADY_RUNNING)
            ScmSetDriverStatus(Service, SERVICE_RUNNING, ERROR_SUCCESS);
        else if (Service->Status.dwCurrentState == SERVICE_STOPPED &&
                 Service->Status.dwWin32ExitCode == ERROR_SERVICE_NEVER_STARTED)
            ScmSetDriverStatus(Service, SERVICE_STOPPED, Error);
    }
    ScmUnlockDatabase();
    return Error;
}

static DWORD
ScmStopDriver(
    _Inout_ PSERVICE Service)
{
    DWORD Type = Service->Status.dwServiceType;
    DWORD Error;

    if (Service->Status.dwCurrentState != SERVICE_RUNNING)
        return ERROR_INVALID_SERVICE_CONTROL;

    /* The RPC service handle holds a reference throughout the unload. */
    ScmUnlockDatabase();
    Error = ScmRequestDriver(Service->lpServiceName, FALSE);
    ScmLockDatabaseExclusive();
    if (Service->Status.dwServiceType != Type)
        return Error;

    if (Error != ERROR_SUCCESS)
    {
        if (Error == ERROR_INVALID_SERVICE_CONTROL && Service->Status.dwCurrentState == SERVICE_RUNNING)
            Service->Status.dwControlsAccepted = 0;
        return Error;
    }

    if (Service->Status.dwCurrentState == SERVICE_RUNNING)
        ScmSetDriverStatus(Service, SERVICE_STOP_PENDING, ERROR_SUCCESS);
    else if (Service->Status.dwCurrentState == SERVICE_STOPPED && Service->Status.dwWin32ExitCode == ERROR_GEN_FAILURE)
        ScmSetDriverStatus(Service, SERVICE_STOPPED, ERROR_SUCCESS);
    return ScmRefreshDriver(Service);
}

DWORD
ScmControlDriver(
    _Inout_ PSERVICE Service,
    _In_ DWORD Control,
    _Out_opt_ LPSERVICE_STATUS Result)
{
    DWORD Error;

    ASSERT(Service != NULL);
    if (Control != SERVICE_CONTROL_INTERROGATE && Control != SERVICE_CONTROL_STOP)
        return ERROR_INVALID_SERVICE_CONTROL;

    ScmLockDatabaseExclusive();
    Error = ScmRefreshDriver(Service);
    if (Error == ERROR_SUCCESS && Control == SERVICE_CONTROL_STOP)
        Error = ScmStopDriver(Service);
    if (Result)
        *Result = Service->Status;
    ScmUnlockDatabase();
    return Error;
}
