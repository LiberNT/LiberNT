/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A kernel-mode caller in a session process names the driver service from memory only it maps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/drvobj.c"
#include <hostrt.h>

#define SERVICE L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\cdd"

ERESOURCE IopDriverLoadResource;
const LUID SeLoadDriverPrivilege = { SE_LOAD_DRIVER_PRIVILEGE, 0 };

static ULONG64 SessionProcess[0x20];
static ULONG64 SystemProcess[0x20];
static PEPROCESS Current;
static WCHAR SessionName[] = SERVICE;
static const WCHAR Expected[] = SERVICE;
static PWORK_QUEUE_ITEM Queued;
static ULONG QueuedCount, WaitCount, OpenCount;
static WCHAR OpenedName[128];
static USHORT OpenedLength;
static PEPROCESS OpenedIn;

static VOID
SwitchTo(PEPROCESS Process)
{
    Current = Process;
    KeGetCurrentThread()->ApcState.Process = (PKPROCESS)Process;
}

PEPROCESS
NTAPI
IoGetCurrentProcess(VOID)
{
    return Current;
}

BOOLEAN
NTAPI
SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    HOST_CHECK(PrivilegeValue.LowPart == SE_LOAD_DRIVER_PRIVILEGE && PrivilegeValue.HighPart == 0);
    HOST_CHECK(PreviousMode == KernelMode);
    return TRUE;
}

VOID
NTAPI
ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    HOST_CHECK(Queued == NULL);
    Queued = WorkItem;
    QueuedCount++;
}

NTSTATUS
NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PWORK_QUEUE_ITEM Item = Queued;
    PEPROCESS Caller = Current;

    (void)Object; (void)WaitReason; (void)WaitMode; (void)Alertable; (void)Timeout;
    WaitCount++;
    if (Item == NULL)
        return STATUS_SUCCESS;

    /* The worker runs in the System process, which does not map the caller's session */
    Queued = NULL;
    RtlFillMemory(SessionName, sizeof(SessionName), 0xCC);
    SwitchTo((PEPROCESS)SystemProcess);
    Item->WorkerRoutine(Item->Parameter);
    SwitchTo(Caller);
    RtlCopyMemory(SessionName, Expected, sizeof(Expected));
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    PUNICODE_STRING Name = ObjectAttributes->ObjectName;

    (void)DesiredAccess;
    OpenCount++;
    OpenedIn = Current;
    OpenedLength = Name->Length;
    RtlZeroMemory(OpenedName, sizeof(OpenedName));
    if (Name->Length < sizeof(OpenedName))
        RtlCopyMemory(OpenedName, Name->Buffer, Name->Length);
    *KeyHandle = NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static VOID
CheckRequest(BOOLEAN Unload, BOOLEAN FromSession)
{
    const char *What = Unload ? "an unload" : "a load";
    const char *Where = FromSession ? "a session process" : "the System process";
    UNICODE_STRING Name;
    ULONG Queues = QueuedCount, Opens = OpenCount;
    ULONG Live = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    SwitchTo(FromSession ? (PEPROCESS)SessionProcess : (PEPROCESS)SystemProcess);
    Name.Buffer = SessionName;
    Name.Length = sizeof(SessionName) - sizeof(WCHAR);
    Name.MaximumLength = sizeof(SessionName);
    OpenedIn = NULL;

    Status = Unload ? NtUnloadDriver(&Name) : NtLoadDriver(&Name);
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%s from %s: 0x%08X", What, Where, Status);
    HOST_CHECK_MSG(QueuedCount == Queues + (FromSession ? 1 : 0), "%s from %s queues %u work items", What, Where, QueuedCount - Queues);
    HOST_CHECK(OpenCount == Opens + 1);
    HOST_CHECK_MSG(OpenedIn == (PEPROCESS)SystemProcess, "%s from %s opens the service key in another process", What, Where);
    HOST_CHECK_MSG(OpenedLength == sizeof(Expected) - sizeof(WCHAR), "%s from %s names %u bytes", What, Where, OpenedLength);
    HOST_CHECK_MSG(memcmp(OpenedName, Expected, sizeof(Expected) - sizeof(WCHAR)) == 0,
                   "%s from %s opens the service it was given", What, Where);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Live, "%s from %s leaves %d blocks", What, Where,
                   (int)(HostPoolAllocations - HostPoolFrees - Live));
    HOST_CHECK(Current == (FromSession ? (PEPROCESS)SessionProcess : (PEPROCESS)SystemProcess));
}

static VOID
CheckNoMemory(VOID)
{
    UNICODE_STRING Name;
    ULONG Queues = QueuedCount, Opens = OpenCount;
    NTSTATUS Status;

    SwitchTo((PEPROCESS)SessionProcess);
    RtlInitUnicodeString(&Name, SessionName);
    HostPoolFailAfter = 0;
    Status = NtLoadDriver(&Name);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "a load with no pool for the name: 0x%08X", Status);
    HOST_CHECK(QueuedCount == Queues);
    HOST_CHECK(OpenCount == Opens);
}

int
main(void)
{
    PsInitialSystemProcess = (PEPROCESS)SystemProcess;
    ExInitializeResourceLite(&IopDriverLoadResource);

    CheckRequest(FALSE, TRUE);
    CheckRequest(TRUE, TRUE);
    CheckRequest(FALSE, FALSE);
    CheckRequest(TRUE, FALSE);
    CheckNoMemory();
    HOST_CHECK(WaitCount == 2);
    return HOST_CHECK_DONE();
}
