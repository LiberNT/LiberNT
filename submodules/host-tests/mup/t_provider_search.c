/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A create through MUP asks the providers one after another and is completed exactly once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/mup/mup.c"
#include "drivers/filesystems/mup/provider.c"
#include "drivers/filesystems/mup/forward.c"
#include "drivers/filesystems/mup/redirect.c"
#include <hostrt.h>

#define MINUTE 600000000ULL

typedef struct _TEST_PROVIDER
{
    DEVICE_OBJECT Device;
    FILE_OBJECT File;
    NTSTATUS Answer;
    ULONG Accepted;
    BOOLEAN Pend;
    ULONG Queries;
    PIRP Pending;
    MUP_PROVIDER Unc;
} TEST_PROVIDER;

static DRIVER_OBJECT Driver;
static TEST_PROVIDER First, Second;
static PUNICODE_PREFIX_TABLE_ENTRY Table[4];
static BOOLEAN CancelWait;
static ULONG Completions;
static NTSTATUS Completed;
static FILE_OBJECT File;
static PIRP Create;

VOID NTAPI RtlInitializeUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable)
{
}

PUNICODE_PREFIX_TABLE_ENTRY NTAPI RtlFindUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_STRING Name, ULONG Index)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Table); i++)
    {
        if (Table[i] && Table[i]->Prefix->Length <= Name->Length &&
            !memcmp(Table[i]->Prefix->Buffer, Name->Buffer, Table[i]->Prefix->Length))
            return Table[i];
    }
    return NULL;
}

BOOLEAN NTAPI RtlInsertUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_STRING Prefix, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Table) && Table[i]; i++)
        ;
    HOST_CHECK(i < RTL_NUMBER_OF(Table));
    Entry->Prefix = Prefix;
    Table[i] = Entry;
    return TRUE;
}

VOID NTAPI RtlRemoveUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Table) && Table[i] != Entry; i++)
        ;
    HOST_CHECK(i < RTL_NUMBER_OF(Table));
    Table[i] = NULL;
}

PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject)
{
    return FileObject->DeviceObject;
}

static VOID Finish(TEST_PROVIDER *Provider, NTSTATUS Status)
{
    PIRP Irp = Provider->Pending;

    Provider->Pending = NULL;
    IoSetCancelRoutine(Irp, NULL);
    Irp->IoStatus.Status = Status;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID FinishAll(VOID)
{
    if (First.Pending)
        Finish(&First, First.Answer);
    if (Second.Pending)
        Finish(&Second, Second.Answer);
}

static VOID NTAPI CancelQuery(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    Finish(CONTAINING_RECORD(DeviceObject, TEST_PROVIDER, Device), STATUS_CANCELLED);
}

/* The wait of the thread that sent the create: the providers answer while it waits, or the create is cancelled */
NTSTATUS NTAPI FsRtlCancellableWaitForSingleObject(PVOID Object, PLARGE_INTEGER Timeout, PIRP Irp)
{
    HOST_CHECK(Irp == Create);
    if (CancelWait)
        return STATUS_CANCELLED;
    FinishAll();
    return KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, NULL);
}

static NTSTATUS NTAPI QueryPath(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    TEST_PROVIDER *Provider = CONTAINING_RECORD(DeviceObject, TEST_PROVIDER, Device);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PQUERY_PATH_RESPONSE Response = Irp->UserBuffer;

    Provider->Queries++;
    HOST_CHECK(Irp->RequestorMode == KernelMode);
    if (!Provider->Unc.FileObject)
    {
        PQUERY_PATH_REQUEST_EX Request = Stack->Parameters.DeviceIoControl.Type3InputBuffer;

        HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_REDIR_QUERY_PATH_EX && !Stack->FileObject);
        HOST_CHECK(Request->PathName.Length == File.FileName.Length &&
                   !memcmp(Request->PathName.Buffer, File.FileName.Buffer, File.FileName.Length));
    }
    else
    {
        PQUERY_PATH_REQUEST Request = Stack->Parameters.DeviceIoControl.Type3InputBuffer;

        HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_REDIR_QUERY_PATH &&
                   Stack->FileObject == &Provider->File);
        HOST_CHECK(Request->PathNameLength == File.FileName.Length &&
                   !memcmp(Request->FilePathName, File.FileName.Buffer, File.FileName.Length));
        HOST_CHECK((PVOID)Response == (PVOID)Request);
    }
    Response->LengthAccepted = Provider->Accepted;
    if (Provider->Pend)
    {
        IoMarkIrpPending(Irp);
        Provider->Pending = Irp;
        IoSetCancelRoutine(Irp, CancelQuery);
        return STATUS_PENDING;
    }
    Irp->IoStatus.Status = Provider->Answer;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return Provider->Answer;
}

static NTSTATUS NTAPI CreateCompleted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    Completions++;
    Completed = Irp->IoStatus.Status;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The completion routine keeps the first completion; one more runs to the end and marks the packet */
static ULONG CreateCompletions(VOID)
{
    return Completions + (Create->Type != IO_TYPE_IRP);
}

static VOID Open(PCSTR Name)
{
    static IO_SECURITY_CONTEXT Security;
    PIO_STACK_LOCATION Stack;
    USHORT i;

    memset(&File, 0, sizeof(File));
    File.FileName.Length = File.FileName.MaximumLength = (USHORT)(strlen(Name) * sizeof(WCHAR));
    File.FileName.Buffer = ExAllocatePoolWithTag(PagedPool, File.FileName.Length + 1, 'tseT');
    for (i = 0; Name[i]; i++)
        File.FileName.Buffer[i] = Name[i];
    Create = HostAllocateIrp(2);
    IoSetCompletionRoutine(Create, CreateCompleted, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Create);
    Stack = IoGetCurrentIrpStackLocation(Create);
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = &File;
    Stack->Parameters.Create.SecurityContext = &Security;
    First.Queries = Second.Queries = 0;
    Completions = 0;
    Completed = STATUS_PENDING;
}

static VOID Close(VOID)
{
    HOST_CHECK(First.Unc.References >= 1 && Second.Unc.References >= 1);
    ExFreePoolWithTag(File.FileName.Buffer, 0);
    free(Create);
}

static VOID Send(VOID)
{
    NTSTATUS Status = MupCreate(Create);

    FinishAll();
    HOST_CHECK(Status == STATUS_PENDING || Status == Completed);
}

static VOID Check(PCSTR What, NTSTATUS Status, ULONG FirstQueries, ULONG SecondQueries)
{
    HOST_CHECK_MSG(CreateCompletions() == 1 && Completed == Status, "%s: completed %u times with %#x, not once with %#x", What,
                   (unsigned)CreateCompletions(), (unsigned)Completed, (unsigned)Status);
    HOST_CHECK_MSG(First.Queries == FirstQueries && Second.Queries == SecondQueries,
                   "%s: asked the providers %u and %u times, not %u and %u", What, (unsigned)First.Queries,
                   (unsigned)Second.Queries, (unsigned)FirstQueries, (unsigned)SecondQueries);
    HOST_CHECK_MSG(HostObjectReferences == 0, "%s: %d object references left", What, (int)HostObjectReferences);
}

static VOID CheckOpen(PCSTR What, PCSTR Name, NTSTATUS Status, ULONG FirstQueries, ULONG SecondQueries)
{
    Open(Name);
    Send();
    Check(What, Status, FirstQueries, SecondQueries);
    Close();
}

static VOID CheckReroute(PCSTR What, PCSTR Name, PCSTR Target, ULONG FirstQueries, ULONG SecondQueries)
{
    USHORT i;

    Open(Name);
    Send();
    Check(What, STATUS_REPARSE, FirstQueries, SecondQueries);
    HOST_CHECK(Create->IoStatus.Information == IO_REPARSE);
    for (i = 0; Target[i] && i < File.FileName.Length / sizeof(WCHAR) && File.FileName.Buffer[i] == (WCHAR)Target[i]; i++)
        ;
    HOST_CHECK_MSG(!Target[i] && i == File.FileName.Length / sizeof(WCHAR), "%s: not sent to %s", What, Target);
    Close();
}

static VOID Answer(TEST_PROVIDER *Provider, NTSTATUS Status, ULONG Accepted, BOOLEAN Pend)
{
    Provider->Answer = Status;
    Provider->Accepted = Accepted * sizeof(WCHAR);
    Provider->Pend = Pend;
}

static VOID Register(TEST_PROVIDER *Provider, PWSTR Name, ULONG Order, BOOLEAN Extended)
{
    Provider->Device.DriverObject = &Driver;
    Provider->Device.StackSize = 1;
    Provider->File.DeviceObject = &Provider->Device;
    RtlInitUnicodeString(&Provider->Unc.DeviceName, Name);
    Provider->Unc.References = 2;
    Provider->Unc.State = MupProviderRegistered;
    Provider->Unc.Order = Order;
    Provider->Unc.DeviceObject = &Provider->Device;
    Provider->Unc.FileObject = Extended ? NULL : &Provider->File;
    InsertTailList(&MupProviderList, &Provider->Unc.Links);
}

static VOID TestMemory(VOID)
{
    LONG Fail;

    for (Fail = 0; Fail < 8; Fail++)
    {
        Answer(&First, STATUS_BAD_NETWORK_PATH, 0, FALSE);
        Answer(&Second, STATUS_BAD_NETWORK_PATH, 0, FALSE);
        Open("\\srv\\share\\file");
        HostPoolFailAfter = Fail;
        Send();
        if (HostPoolFailAfter >= 0)
        {
            HostPoolFailAfter = -1;
            HOST_CHECK(CreateCompletions() == 1 && Completed == STATUS_BAD_NETWORK_PATH);
        }
        else
        {
            HOST_CHECK_MSG(CreateCompletions() == 1 && Completed == STATUS_INSUFFICIENT_RESOURCES,
                           "allocation %d fails: completed %u times, last with %#x", (int)Fail, (unsigned)CreateCompletions(),
                           (unsigned)Completed);
        }
        HOST_CHECK(First.Unc.References == 2 && Second.Unc.References == 2 && HostObjectReferences == 0);
        Close();
    }
}

static VOID TestOrder(VOID)
{
    Answer(&First, STATUS_SUCCESS, 11, TRUE);
    Answer(&Second, STATUS_SUCCESS, 11, FALSE);
    CheckReroute("the first provider accepts later", "\\srv\\share1\\a", "\\Device\\First\\srv\\share1\\a", 1, 0);
    Answer(&First, STATUS_BAD_NETWORK_NAME, 0, TRUE);
    CheckReroute("the second provider accepts", "\\srv\\share2\\a", "\\Device\\Second\\srv\\share2\\a", 1, 1);
    Answer(&First, STATUS_SUCCESS, 0, FALSE);
    Answer(&Second, STATUS_SUCCESS, 0, FALSE);
    CheckOpen("nothing accepted", "\\srv\\none", STATUS_UNSUCCESSFUL, 1, 1);
    Answer(&First, STATUS_BAD_NETWORK_NAME, 0, FALSE);
    Answer(&Second, STATUS_BAD_NETWORK_PATH, 0, FALSE);
    CheckOpen("name, then path", "\\srv\\none", STATUS_BAD_NETWORK_NAME, 1, 1);
    Answer(&First, STATUS_BAD_NETWORK_PATH, 0, FALSE);
    Answer(&Second, STATUS_REDIRECTOR_NOT_STARTED, 0, FALSE);
    CheckOpen("path, then not started", "\\srv\\none", STATUS_BAD_NETWORK_PATH, 1, 1);
    Answer(&Second, STATUS_ACCESS_DENIED, 0, FALSE);
    CheckOpen("path, then denied", "\\srv\\none", STATUS_ACCESS_DENIED, 1, 1);
}

static VOID TestCancel(VOID)
{
    Answer(&First, STATUS_SUCCESS, 11, TRUE);
    Answer(&Second, STATUS_SUCCESS, 11, FALSE);
    Open("\\srv\\share3\\a");
    CancelWait = TRUE;
    MupCreate(Create);
    IoCancelIrp(Create);
    CancelWait = FALSE;
    HOST_CHECK(!First.Pending);
    Check("cancelled", STATUS_CANCELLED, 1, 0);
    FinishAll();
    Close();
}

static VOID TestKnownPrefix(VOID)
{
    Answer(&First, STATUS_BAD_NETWORK_PATH, 0, FALSE);
    Answer(&Second, STATUS_SUCCESS, 11, FALSE);
    CheckReroute("new prefix", "\\srv\\share4\\a", "\\Device\\Second\\srv\\share4\\a", 1, 1);
    CheckReroute("known prefix", "\\srv\\share4\\b", "\\Device\\Second\\srv\\share4\\b", 0, 0);
    HostSetInterruptTime(HostGetInterruptTime() + 16 * MINUTE);
    HostSetSystemTime(HostGetInterruptTime());
    CheckReroute("old prefix", "\\srv\\share4\\c", "\\Device\\Second\\srv\\share4\\c", 1, 1);

    ObReferenceObject(&Second.File);
    MupDeregisterProvider(&Second.Unc);
    CheckOpen("provider gone", "\\srv\\share4\\d", STATUS_BAD_NETWORK_PATH, 1, 0);
    HOST_CHECK(Second.Unc.References == 1 && Second.Unc.State == MupProviderKnown && !Second.Unc.FileObject);
}

static VOID TestNames(VOID)
{
    MupInvalidatePrefixTable();
    First.Unc.State = Second.Unc.State = MupProviderKnown;
    CheckOpen("no provider", "\\srv\\share", STATUS_BAD_NETWORK_PATH, 0, 0);
    CheckOpen("root", "\\", STATUS_OBJECT_NAME_INVALID, 0, 0);
}

int main(void)
{
    MupInitializeProviders();
    MupInitializeForwarding();
    MupInitializeRedirection();
    Driver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = QueryPath;
    HostSetInterruptTime(MINUTE);
    HostSetSystemTime(MINUTE);
    Register(&First, L"\\Device\\First", 1, TRUE);
    Register(&Second, L"\\Device\\Second", 2, FALSE);

    TestMemory();
    TestOrder();
    TestCancel();
    TestKnownPrefix();
    TestNames();
    return HOST_CHECK_DONE();
}
