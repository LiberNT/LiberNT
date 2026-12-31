/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waiting for a pipe by its name or an alias finds that pipe and no other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/npfs/main.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/create.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/fsctrl.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/waitsup.c"
#include <hostrt.h>

PNP_VCB NpVcb;
static NP_VCB Vcb;
static NP_DCB Dcb;
static NP_FCB Fcb;
static NP_CCB Ccb;
static FILE_OBJECT RootFile;
static UNICODE_STRING TargetName = RTL_CONSTANT_STRING(L"\\TARGET");
static NPFS_ALIAS Alias = { NULL, &TargetName, RTL_CONSTANT_STRING(L"SECOND") };
static NPFS_ALIAS LongAlias = { NULL, &TargetName, RTL_CONSTANT_STRING(L"LONGERALIAS") };
static ULONG Completed;
static struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
} Request;
static union
{
    FILE_PIPE_WAIT_FOR_BUFFER Wait;
    UCHAR Bytes[64];
} Buffer;

NODE_TYPE_CODE NTAPI NpDecodeFileObject(PFILE_OBJECT FileObject, PVOID *PrimaryContext, PNP_CCB *Result,
                                        PULONG NamedPipeEnd)
{
    (void)PrimaryContext; (void)Result; (void)NamedPipeEnd;
    HOST_CHECK(FileObject == &RootFile);
    return NPFS_NTC_ROOT_DCB;
}

PNP_FCB NTAPI NpFindPrefix(PUNICODE_STRING Name, ULONG CaseInsensitiveIndex, PUNICODE_STRING Prefix)
{
    UNICODE_STRING Head = *Name;

    RtlZeroMemory(Prefix, sizeof(*Prefix));
    Head.Length = min(Head.Length, Fcb.FullName.Length);
    if (!RtlEqualUnicodeString(&Head, &Fcb.FullName, CaseInsensitiveIndex != 0))
        return (PNP_FCB)&Dcb;
    if (Name->Length > Head.Length)
    {
        if (Name->Buffer[Head.Length / sizeof(WCHAR)] != OBJ_NAME_PATH_SEPARATOR)
            return (PNP_FCB)&Dcb;
        Prefix->Buffer = Name->Buffer + Head.Length / sizeof(WCHAR) + 1;
        Prefix->Length = Prefix->MaximumLength = Name->Length - Head.Length - sizeof(WCHAR);
    }
    return &Fcb;
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    (void)Boost;
    HOST_CHECK(Irp == &Request.Irp);
    Completed++;
}

static NTSTATUS StartWaitLength(PCWSTR Name, ULONG Length)
{
    PIO_STACK_LOCATION Stack = &Request.Stack[1];

    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Completed = 0;
    Buffer.Wait.NameLength = Length;
    RtlCopyMemory(Buffer.Wait.Name, Name, Buffer.Wait.NameLength);
    Request.Irp.StackCount = 2;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = Stack;
    Request.Irp.AssociatedIrp.SystemBuffer = &Buffer;
    Stack->FileObject = &RootFile;
    Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Buffer);
    return NpWaitForNamedPipe(NULL, &Request.Irp);
}

static NTSTATUS StartWait(PCWSTR Name)
{
    return StartWaitLength(Name, (ULONG)(wcslen(Name) * sizeof(WCHAR)));
}

static VOID TestBusyPipe(PCWSTR Name, const char *Case)
{
    UNICODE_STRING OtherName = RTL_CONSTANT_STRING(L"\\other");
    PNP_WAIT_QUEUE_ENTRY Entry;
    LIST_ENTRY List;
    NTSTATUS Status;

    Ccb.NamedPipeState = FILE_PIPE_CONNECTED_STATE;

    Status = StartWait(Name);
    HOST_CHECK_MSG(Status == STATUS_PENDING, "%s: a busy pipe returned %#x", Case, (unsigned)Status);
    if (Status != STATUS_PENDING)
        return;
    InitializeListHead(&List);
    HOST_CHECK(NpCancelWaiter(&Vcb.WaitQueue, &OtherName, STATUS_SUCCESS, &List) == STATUS_SUCCESS);
    HOST_CHECK_MSG(IsListEmpty(&List), "%s: another pipe ended the wait", Case);
    HOST_CHECK(NpCancelWaiter(&Vcb.WaitQueue, &Fcb.FullName, STATUS_SUCCESS, &List) == STATUS_SUCCESS);
    HOST_CHECK_MSG(List.Flink == &Request.Irp.Tail.Overlay.ListEntry, "%s: the free pipe left the wait", Case);
    HOST_CHECK(Request.Irp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&Vcb.WaitQueue.WaitList));

    Status = StartWait(Name);
    HOST_CHECK_MSG(Status == STATUS_PENDING, "%s: the second wait returned %#x", Case, (unsigned)Status);
    if (Status != STATUS_PENDING)
        return;
    Entry = Request.Irp.Tail.Overlay.DriverContext[1];
    HostExpireTimer(&Entry->Timer);
    HostRunDpc(&Entry->Dpc);
    HOST_CHECK_MSG(Completed == 1 && Request.Irp.IoStatus.Status == STATUS_IO_TIMEOUT,
                   "%s: the timeout completed %u waits with %#x", Case, Completed,
                   (unsigned)Request.Irp.IoStatus.Status);
    HOST_CHECK(IsListEmpty(&Vcb.WaitQueue.WaitList));
}

int main(void)
{
    static const struct
    {
        PCWSTR Name;
        const char *Case;
    } Names[] = { { L"target", "name" }, { L"second", "alias" }, { L"SeCoNd", "mixed case alias" },
                  { L"longeralias", "long alias" } };
    static const PCWSTR Missing[] = { L"absent", L"otheralias1", L"target\\sub", L"second\\sub" };
    NTSTATUS Status;
    ULONG i;

    NpVcb = &Vcb;
    NpInitializeWaitQueue(&Vcb.WaitQueue);
    NpAliasListByLength[Alias.Name.Length / sizeof(WCHAR) - MIN_INDEXED_LENGTH] = &Alias;
    NpAliasList = &LongAlias;
    Dcb.NodeType = NPFS_NTC_ROOT_DCB;
    Fcb.NodeType = NPFS_NTC_FCB;
    Fcb.FullName = (UNICODE_STRING)RTL_CONSTANT_STRING(L"\\target");
    Fcb.Timeout.QuadPart = -10000000;
    InitializeListHead(&Fcb.CcbList);
    InsertTailList(&Fcb.CcbList, &Ccb.CcbEntry);

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Fcb.ServerOpenCount = 1;
        TestBusyPipe(Names[i].Name, Names[i].Case);

        Ccb.NamedPipeState = FILE_PIPE_LISTENING_STATE;
        Status = StartWait(Names[i].Name);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a listening pipe returned %#x", Names[i].Case, (unsigned)Status);

        Fcb.ServerOpenCount = 0;
        Status = StartWait(Names[i].Name);
        HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%s: a pipe without a server returned %#x",
                       Names[i].Case, (unsigned)Status);
    }

    Fcb.ServerOpenCount = 1;
    for (i = 0; i < ARRAYSIZE(Missing); i++)
    {
        Status = StartWait(Missing[i]);
        HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "missing pipe %u returned %#x", i, (unsigned)Status);
    }
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Status = StartWaitLength(Names[i].Name, (ULONG)(wcslen(Names[i].Name) * sizeof(WCHAR)) + 1);
        HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%s: an odd length returned %#x", Names[i].Case,
                       (unsigned)Status);
    }
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u pool blocks allocated, %u freed", HostPoolAllocations,
                   HostPoolFrees);
    return HOST_CHECK_DONE();
}
