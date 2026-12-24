/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the locks of npfs over its requests and when a waiter for a pipe is cancelled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/npfs/fsctrl.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/waitsup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/read.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/write.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/flushbuf.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/cleanup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/close.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/statesup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/datasup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/secursup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/readsup.c"
#undef NPFS_BUGCHECK_FILE_ID
#include "drivers/filesystems/npfs/writesup.c"
#include <hostrt.h>

PNP_VCB NpVcb;
static NP_VCB Vcb;
static NP_DCB Dcb;
static NP_FCB Fcb;
static NP_CCB Ccb;
static NP_NONPAGED_CCB NonPagedCcb;
static NODE_TYPE_CODE NodeType;
static DEVICE_OBJECT Device;
static FILE_OBJECT File, WaitFile;
static LONG WaitReferences;
static ULONG Deferred, Closed, Completed;
static struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
} Request;
static union
{
    FILE_PIPE_WAIT_FOR_BUFFER Wait;
    UCHAR Bytes[256];
} Buffer;

NODE_TYPE_CODE NTAPI NpDecodeFileObject(PFILE_OBJECT FileObject, PVOID *PrimaryContext, PNP_CCB *Result,
                                        PULONG NamedPipeEnd)
{
    if (PrimaryContext)
        *PrimaryContext = &Fcb;
    *Result = &Ccb;
    *NamedPipeEnd = FILE_PIPE_SERVER_END;
    return FileObject == &WaitFile ? NPFS_NTC_ROOT_DCB : NodeType;
}

BOOLEAN NTAPI NpDeleteEventTableEntry(PRTL_GENERIC_TABLE Table, PVOID Entry)
{
    (void)Table; (void)Entry;
    return TRUE;
}

VOID NTAPI NpCheckForNotify(PNP_DCB Directory, BOOLEAN SecondList, PLIST_ENTRY List)
{
    (void)SecondList; (void)List;
    HOST_CHECK(Directory == &Dcb);
}

VOID NTAPI NpDeleteCcb(PNP_CCB Context, PLIST_ENTRY List)
{
    (void)List;
    HOST_CHECK(Context == &Ccb && NpIsVcbLockedExclusive());
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    (void)Irp; (void)Boost;
    HOST_CHECK(Vcb.Lock == 0);
    Completed++;
}

static VOID CheckFree(const char *Case, ULONG Code)
{
    HOST_CHECK_MSG(Vcb.Lock == 0, "%s 0x%x left the volume lock at 0x%llx", Case, (unsigned)Code,
                   (unsigned long long)Vcb.Lock);
    HOST_CHECK_MSG(NonPagedCcb.Lock == 0, "%s 0x%x left the pipe lock at 0x%llx", Case, (unsigned)Code,
                   (unsigned long long)NonPagedCcb.Lock);
    HOST_CHECK(!NpIsVcbLockedExclusive());
}

static PIRP Prepare(PFILE_OBJECT FileObject, UCHAR Major)
{
    PIO_STACK_LOCATION Stack = &Request.Stack[1];

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.StackCount = 2;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = Stack;
    Request.Irp.AssociatedIrp.SystemBuffer = &Buffer;
    Stack->MajorFunction = Major;
    Stack->DeviceObject = &Device;
    Stack->FileObject = FileObject;
    return &Request.Irp;
}

static VOID CloseWaitFile(VOID)
{
    Closed++;
    NpFsdCleanup(NULL, Prepare(&WaitFile, IRP_MJ_CLEANUP));
    NpFsdClose(NULL, Prepare(&WaitFile, IRP_MJ_CLOSE));
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &WaitFile);
    return ++WaitReferences;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &WaitFile);
    if (--WaitReferences == 0)
        CloseWaitFile();
    return WaitReferences;
}

VOID NTAPI ObDereferenceObjectDeferDelete(PVOID Object)
{
    HOST_CHECK(Object == &WaitFile);
    if (--WaitReferences == 0)
        Deferred++;
}

static VOID TestRequests(VOID)
{
    static const ULONG Codes[] =
    {
        FSCTL_PIPE_PEEK, FSCTL_PIPE_INTERNAL_WRITE, FSCTL_PIPE_TRANSCEIVE, FSCTL_PIPE_INTERNAL_TRANSCEIVE,
        FSCTL_PIPE_INTERNAL_READ_OVFLOW, FSCTL_PIPE_INTERNAL_READ, FSCTL_PIPE_QUERY_CLIENT_PROCESS,
        FSCTL_PIPE_ASSIGN_EVENT, FSCTL_PIPE_DISCONNECT, FSCTL_PIPE_LISTEN, FSCTL_PIPE_QUERY_EVENT, FSCTL_PIPE_WAIT,
        FSCTL_PIPE_IMPERSONATE, FSCTL_PIPE_SET_CLIENT_PROCESS, FSCTL_PIPE_GET_PIPE_ATTRIBUTE,
        FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE, FSCTL_PIPE_GET_HANDLE_ATTRIBUTE, FSCTL_PIPE_SET_PIPE_ATTRIBUTE,
        FSCTL_PIPE_SET_CONNECTION_ATTRIBUTE, FSCTL_PIPE_SET_HANDLE_ATTRIBUTE, 0
    };
    static const NODE_TYPE_CODE Types[] = { 0, NPFS_NTC_CCB };
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset = { 0 };
    ULONG Type, Index;
    NTSTATUS Status;
    PIRP Irp;

    for (Type = 0; Type < ARRAYSIZE(Types); Type++)
    {
        NodeType = Types[Type];
        for (Index = 0; Index < ARRAYSIZE(Codes); Index++)
        {
            Irp = Prepare(&File, IRP_MJ_FILE_SYSTEM_CONTROL);
            Request.Stack[1].Parameters.FileSystemControl.FsControlCode = Codes[Index];
            Completed = 0;
            Status = NpFsdFileSystemControl(NULL, Irp);
            CheckFree("control", Codes[Index]);
            HOST_CHECK_MSG((Status == STATUS_PENDING) == (NodeType != 0 && Codes[Index] == FSCTL_PIPE_LISTEN),
                           "control 0x%x returned 0x%x", (unsigned)Codes[Index], (unsigned)Status);
            if (Status == STATUS_PENDING)
                HOST_CHECK(IoCancelIrp(Irp));
            HOST_CHECK_MSG(Completed == 1, "control 0x%x completed %u times", (unsigned)Codes[Index],
                           (unsigned)Completed);
            CheckFree("completed control", Codes[Index]);
        }
        NpFsdRead(NULL, Prepare(&File, IRP_MJ_READ));
        CheckFree("read", Type);
        NpFsdWrite(NULL, Prepare(&File, IRP_MJ_WRITE));
        CheckFree("write", Type);
        NpFsdFlushBuffers(NULL, Prepare(&File, IRP_MJ_FLUSH_BUFFERS));
        CheckFree("flush", Type);
        NpFastRead(&File, &Offset, 1, TRUE, 0, &Buffer, &IoStatus, NULL);
        CheckFree("fast read", Type);
        NpFastWrite(&File, &Offset, 1, TRUE, 0, &Buffer, &IoStatus, NULL);
        CheckFree("fast write", Type);
    }
}

static VOID TestCancelledData(UCHAR Major)
{
    PIRP Irp = Prepare(&File, Major);
    PNP_DATA_QUEUE Queue = &Ccb.DataQueue[Major == IRP_MJ_READ ? FILE_PIPE_INBOUND : FILE_PIPE_OUTBOUND];

    Irp->UserBuffer = &Buffer;
    if (Major == IRP_MJ_READ)
        Request.Stack[1].Parameters.Read.Length = 16;
    else
        Request.Stack[1].Parameters.Write.Length = 16;
    Ccb.NamedPipeState = FILE_PIPE_CONNECTED_STATE;
    Queue->Quota = 0;
    Completed = 0;
    HOST_CHECK((Major == IRP_MJ_READ ? NpFsdRead(NULL, Irp) : NpFsdWrite(NULL, Irp)) == STATUS_PENDING);
    CheckFree("pending data", Major);
    HOST_CHECK(Completed == 0 && Queue->EntriesInQueue == 1);
    HOST_CHECK(IoCancelIrp(Irp));
    CheckFree("cancelled data", Major);
    HOST_CHECK(Completed == 1 && Queue->EntriesInQueue == 0);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_CANCELLED);
    Ccb.NamedPipeState = FILE_PIPE_DISCONNECTED_STATE;
}

static VOID TestCancelledWaiter(BOOLEAN LastReference)
{
    static WCHAR Path[] = L"\\pipe";
    static IRP WaitIrp;
    static IO_STACK_LOCATION WaitStack[2];
    UNICODE_STRING Name = RTL_CONSTANT_STRING(Path);
    LARGE_INTEGER Timeout;
    LIST_ENTRY List;

    RtlZeroMemory(&WaitIrp, sizeof(WaitIrp));
    WaitIrp.StackCount = 2;
    WaitIrp.CurrentLocation = 2;
    WaitIrp.Tail.Overlay.CurrentStackLocation = &WaitStack[1];
    WaitIrp.AssociatedIrp.SystemBuffer = &Buffer;
    WaitStack[1].FileObject = &WaitFile;
    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Wait.NameLength = Name.Length - sizeof(WCHAR);
    RtlCopyMemory(Buffer.Wait.Name, Path + 1, Buffer.Wait.NameLength);
    Timeout.QuadPart = -10000000;
    WaitReferences = 1;
    Deferred = Closed = 0;
    InitializeListHead(&List);

    NpAcquireExclusiveVcb();
    HOST_CHECK(NpAddWaiter(&Vcb.WaitQueue, Timeout, &WaitIrp, NULL) == STATUS_PENDING);
    HOST_CHECK(WaitReferences == 2);
    if (LastReference)
        WaitReferences--;
    HOST_CHECK(NpCancelWaiter(&Vcb.WaitQueue, &Name, STATUS_SUCCESS, &List) == STATUS_SUCCESS);
    HOST_CHECK(WaitReferences == (LastReference ? 0 : 1));
    HOST_CHECK(Closed == 0);
    HOST_CHECK(Deferred == LastReference);
    HOST_CHECK(IsListEmpty(&Vcb.WaitQueue.WaitList));
    HOST_CHECK(List.Flink == &WaitIrp.Tail.Overlay.ListEntry && List.Blink == List.Flink);
    HOST_CHECK(WaitIrp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(NpIsVcbLockedExclusive());
    NpReleaseExclusiveVcb();

    while (Deferred != 0)
    {
        Deferred--;
        CloseWaitFile();
    }
    HOST_CHECK(Closed == LastReference);
    CheckFree("cancel", LastReference);
}

int main(void)
{
    NpVcb = &Vcb;
    Vcb.NodeType = NPFS_NTC_VCB;
    ExInitializePushLock(&Vcb.Lock);
    NpInitializeWaitQueue(&Vcb.WaitQueue);
    Ccb.NodeType = NPFS_NTC_CCB;
    Ccb.Fcb = &Fcb;
    Ccb.NonPagedCcb = &NonPagedCcb;
    Ccb.NamedPipeState = FILE_PIPE_DISCONNECTED_STATE;
    ExInitializePushLock(&NonPagedCcb.Lock);
    InitializeListHead(&Ccb.IrpList);
    InitializeListHead(&Ccb.ConnectionAttributes);
    InitializeListHead(&Ccb.HandleAttributes[FILE_PIPE_CLIENT_END]);
    InitializeListHead(&Ccb.HandleAttributes[FILE_PIPE_SERVER_END]);
    NpInitializeDataQueue(&Ccb.DataQueue[FILE_PIPE_INBOUND], 4096);
    NpInitializeDataQueue(&Ccb.DataQueue[FILE_PIPE_OUTBOUND], 4096);
    Fcb.NodeType = NPFS_NTC_FCB;
    Fcb.ParentDcb = &Dcb;
    Fcb.ServerOpenCount = 1;
    Fcb.NamedPipeConfiguration = FILE_PIPE_FULL_DUPLEX;
    Fcb.FullName = (UNICODE_STRING)RTL_CONSTANT_STRING(L"\\pipe");
    InitializeListHead(&Fcb.Attributes);
    InitializeListHead(&Fcb.CcbList);
    InsertTailList(&Fcb.CcbList, &Ccb.CcbEntry);

    TestRequests();
    TestCancelledData(IRP_MJ_READ);
    TestCancelledData(IRP_MJ_WRITE);
    TestCancelledWaiter(FALSE);
    TestCancelledWaiter(TRUE);
    return HOST_CHECK_DONE();
}
