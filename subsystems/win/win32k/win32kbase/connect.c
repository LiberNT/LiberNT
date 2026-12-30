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

#define W32K_DISPLAY_START_INTERVAL (100LL * 10000LL)
#define W32K_DISPLAY_START_RETRIES 150

static
NTSTATUS
W32kCreateDirectory(
    _In_ PCWSTR Path,
    _In_opt_ HANDLE Root,
    _In_opt_ PSECURITY_DESCRIPTOR Descriptor,
    _Out_ PHANDLE Directory)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    PAGED_CODE();

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_OPENIF | OBJ_CASE_INSENSITIVE | OBJ_PERMANENT,
                               Root, Descriptor);
    return ZwCreateDirectoryObject(Directory, DIRECTORY_ALL_ACCESS, &Attributes);
}

typedef struct _W32K_DIRECTORY_ACE
{
    UCHAR Flags;
    ACCESS_MASK Mask;
    PSID Sid;
} W32K_DIRECTORY_ACE, *PW32K_DIRECTORY_ACE;

static
NTSTATUS
W32kBuildWindowStationsDacl(
    _Outptr_ PACL *Dacl)
{
    const W32K_DIRECTORY_ACE Aces[] =
    {
        { CONTAINER_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE | INHERIT_ONLY_ACE,
          WINSTA_ALL_ACCESS | STANDARD_RIGHTS_REQUIRED, SeExports->SeWorldSid },
        { CONTAINER_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE | INHERIT_ONLY_ACE,
          WINSTA_ALL_ACCESS | STANDARD_RIGHTS_REQUIRED, SeExports->SeRestrictedSid },
        { OBJECT_INHERIT_ACE | INHERIT_ONLY_ACE, GENERIC_ALL, SeExports->SeWorldSid },
        { OBJECT_INHERIT_ACE | INHERIT_ONLY_ACE, GENERIC_ALL, SeExports->SeRestrictedSid },
        { 0, DIRECTORY_QUERY | DIRECTORY_CREATE_OBJECT, SeExports->SeAliasAdminsSid },
        { 0, DIRECTORY_TRAVERSE, SeExports->SeWorldSid },
        { 0, DIRECTORY_TRAVERSE, SeExports->SeRestrictedSid },
    };
    ULONG Length = sizeof(ACL);
    ULONG Index;
    PACL Acl;
    NTSTATUS Status;

    PAGED_CODE();

    *Dacl = NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(Aces); Index++)
    {
        ASSERT(RtlValidSid(Aces[Index].Sid));
        Length += FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Aces[Index].Sid);
    }

    Acl = ExAllocatePoolWithTag(PagedPool, Length, W32K_TAG_SECURITY);
    if (Acl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlCreateAcl(Acl, Length, ACL_REVISION);
    for (Index = 0; NT_SUCCESS(Status) && Index < RTL_NUMBER_OF(Aces); Index++)
        Status = RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, Aces[Index].Flags, Aces[Index].Mask, Aces[Index].Sid);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Acl, W32K_TAG_SECURITY);
        return Status;
    }

    ASSERT(Acl->AceCount == RTL_NUMBER_OF(Aces));
    *Dacl = Acl;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCreateWindowStationsLeaf(
    _In_ PCWSTR Path,
    _In_opt_ HANDLE Root,
    _Out_ PHANDLE Directory)
{
    SECURITY_DESCRIPTOR Descriptor;
    PACL Dacl;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kBuildWindowStationsDacl(&Dacl);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(&Descriptor, SeExports->SeAliasAdminsSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Dacl, FALSE);
    if (NT_SUCCESS(Status))
        Status = W32kCreateDirectory(Path, Root, &Descriptor, Directory);

    ExFreePoolWithTag(Dacl, W32K_TAG_SECURITY);
    return Status;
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
        return W32kCreateWindowStationsLeaf(L"\\Windows\\WindowStations", NULL, Directory);

    Status = RtlStringCbPrintfW(SessionPath, sizeof(SessionPath), L"\\Sessions\\%lu", W32kSession.SessionId);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateDirectory(SessionPath, NULL, NULL, &Session);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateDirectory(L"Windows", Session, NULL, &Windows);
    ZwClose(Session);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kCreateWindowStationsLeaf(L"WindowStations", Windows, Directory);
    ZwClose(Windows);
    return Status;
}

/* FIXME: nothing announces a display adapter that starts beside the session, so it is polled for */
static
NTSTATUS
W32kWaitForDisplayDevices(VOID)
{
    LARGE_INTEGER Interval;
    ULONG Attempt;
    NTSTATUS Status;

    PAGED_CODE();

    Interval.QuadPart = -W32K_DISPLAY_START_INTERVAL;
    for (Attempt = 0;; Attempt++)
    {
        Status = W32kStartDisplayDevices();
        if (Status != STATUS_DEVICE_DOES_NOT_EXIST && Status != STATUS_OBJECT_NAME_NOT_FOUND)
            return Status;
        if (Attempt == W32K_DISPLAY_START_RETRIES)
            return Status;
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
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

    Status = W32kWaitForDisplayDevices();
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
    _In_ HANDLE PowerRequestEvent,
    _In_ HANDLE MediaChangeEvent)
{
    PW32K_PROCESS W32Process;
    PKEVENT PowerEvent;
    PKEVENT MediaEvent;
    HANDLE Directory;
    NTSTATUS Status;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
        return STATUS_ACCESS_DENIED;

    Status = ObReferenceObjectByHandle(PowerRequestEvent, EVENT_ALL_ACCESS, *ExEventObjectType, UserMode,
                                       (PVOID *)&PowerEvent, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(MediaChangeEvent, EVENT_ALL_ACCESS, *ExEventObjectType, UserMode,
                                       (PVOID *)&MediaEvent, NULL);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(PowerEvent);
        return Status;
    }

    W32kEnterUserExclusive();
    if (W32kSession.CsrProcess != NULL)
    {
        W32kLeaveUser();
        ObDereferenceObject(MediaEvent);
        ObDereferenceObject(PowerEvent);
        return STATUS_ACCESS_DENIED;
    }
    ASSERT(W32kSession.PowerRequestEvent == NULL);
    ASSERT(W32kSession.MediaChangeEvent == NULL);
    W32kSession.CsrProcess = PsGetCurrentProcess();
    W32kSession.SessionId = PsGetCurrentProcessSessionId();
    W32kSession.PowerRequestEvent = PowerEvent;
    W32kSession.MediaChangeEvent = MediaEvent;
    W32Process->Flags |= W32K_PROCESS_CSRSS | W32K_PROCESS_CONNECTED;
    W32kLeaveUser();

    Status = W32kCreateWindowStationsDirectory(&Directory);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no window stations directory: 0x%08lx\n", Status);
        W32kEnterUserExclusive();
        W32kSession.CsrProcess = NULL;
        W32kSession.PowerRequestEvent = NULL;
        W32kSession.MediaChangeEvent = NULL;
        W32Process->Flags &= ~(W32K_PROCESS_CSRSS | W32K_PROCESS_CONNECTED);
        W32kLeaveUser();
        ObDereferenceObject(MediaEvent);
        ObDereferenceObject(PowerEvent);
        return Status;
    }
    W32kSession.WindowStationsDirectory = Directory;

    /* TODO: media changes are not signalled through the session's event */
    W32kStartDisplay(W32Process);

    /* TODO: the desktop thread of the session */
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
