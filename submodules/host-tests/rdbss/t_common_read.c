/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An RDBSS read that fails or is posted gives the FCB back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static int FcbHeld;
static ULONG SharedOwners, PagingReleased, IrpFlags = IRP_NOCACHE;

NTSTATUS __RxAcquireFcb(PFCB Fcb, PRX_CONTEXT RxContext, ULONG Mode, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld++;
    return STATUS_SUCCESS;
}

VOID __RxReleaseFcb(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld--;
}

ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource)
{
    return SharedOwners;
}

PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext)
{
    return NULL;
}

VOID NTAPI RxDereferenceAndDeleteRxContext_Real(PRX_CONTEXT RxContext)
{
}

BOOLEAN NTAPI FsRtlCheckLockForReadAccess(PFILE_LOCK FileLock, PIRP Irp)
{
    return TRUE;
}

VOID RxGetFileSizeWithLock(PFCB Fcb, PLONGLONG FileSize)
{
    *FileSize = Fcb->Header.FileSize.QuadPart;
}

/* A lock that a worker took belongs to the request from then on, so that whoever ends it can give it back */
static ERESOURCE_THREAD Owner;

VOID NTAPI ExSetResourceOwnerPointer(PERESOURCE Lock, PVOID Pointer)
{
    Owner = (ERESOURCE_THREAD)Pointer;
}

VOID __RxReleaseFcbForThread(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ERESOURCE_THREAD Thread, ULONG LineNumber, PCSTR FileName,
                             ULONG SerialNumber)
{
    HOST_CHECK_MSG(Thread == Owner, "the FCB of a queued request is released for another owner");
    FcbHeld--;
}

VOID NTAPI ExReleaseResourceForThreadLite(PERESOURCE Lock, ERESOURCE_THREAD Thread)
{
    HOST_CHECK_MSG(Thread == Owner, "the paging lock of a queued request is released for another owner");
    PagingReleased++;
}

VOID NTAPI RxInitializeLowIoContext(PRX_CONTEXT RxContext, ULONG Operation, PLOWIO_CONTEXT LowIoContext)
{
    LowIoContext->ResourceThreadId = (ERESOURCE_THREAD)&FcbHeld;
}

VOID __RxItsTheSameContext(PRX_CONTEXT RxContext, ULONG CapturedRxContextSerialNumber, ULONG Line, PCSTR File)
{
}

static ULONG Submitted;

NTSTATUS NTAPI RxLowIoSubmit(PRX_CONTEXT RxContext, PIRP Irp, PFCB Fcb, PLOWIO_COMPLETION_ROUTINE CompletionRoutine)
{
    Submitted++;
    return STATUS_LINK_FAILED;
}

VOID RxTrackPagingIoResource(PVOID Instance, ULONG Type, ULONG Line, PCSTR File)
{
}

static NTSTATUS FlushStatus;
static ULONG Flushed;

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    Flushed++;
    IoStatus->Status = FlushStatus;
}

static SECTION_OBJECT_POINTERS Section;
static PSECTION_OBJECT_POINTERS SectionPointer;
static ULONG FcbState;
static LONGLONG Offset;

static NTSTATUS Read(ULONG ContextFlags)
{
    static NET_ROOT NetRoot;
    static MINIRDR_DISPATCH Dispatch;
    static SRV_OPEN SrvOpen;
    static FCB Fcb;
    static FOBX Fobx;
    static ERESOURCE Resource, PagingResource;
    static RDBSS_DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static IO_STACK_LOCATION Stack;
    static IRP Irp;
    static RX_CONTEXT Context;
    NTSTATUS Status;

    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Context, sizeof(Context));
    NetRoot.Type = NET_ROOT_DISK;
    Fcb.Header.NodeTypeCode = RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb.Header.FileSize.QuadPart = 4096;
    Fcb.Header.ValidDataLength.QuadPart = Offset != 0 ? 4096 : 0;
    Fcb.FcbState = FcbState;
    Fcb.Header.Resource = &Resource;
    Fcb.Header.PagingIoResource = &PagingResource;
    Fcb.CachedNetRootType = NET_ROOT_DISK;
    Fcb.MRxDispatch = &Dispatch;
    Fcb.NetRoot = &NetRoot;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    FileObject.SectionObjectPointer = SectionPointer;
    Stack.FileObject = &FileObject;
    Stack.Parameters.Read.Length = 512;
    Stack.Parameters.Read.ByteOffset.QuadPart = Offset;
    Irp.Flags = IrpFlags;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    KeInitializeSpinLock(&Device.OverflowQueueSpinLock);
    RxFileSystemDeviceObject = &Device;
    Context.MajorFunction = IRP_MJ_READ;
    Context.MinorFunction = IRP_MN_MDL;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.Flags = ContextFlags;
    Context.RxDeviceObject = &Device;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    FcbHeld = 0;
    _SEH2_TRY
    {
        Status = RxCommonRead(&Context, &Irp);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

int main(void)
{
    NTSTATUS Status;

    SharedOwners = 1;
    FcbState = FCB_STATE_READCACHING_ENABLED;
    Status = Read(RX_CONTEXT_FLAG_WAIT);
    FcbState = 0;
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "a read whose buffer cannot be mapped returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK_MSG(!FcbHeld && !HostQueuedWorkItems(), "a read whose buffer cannot be mapped kept the FCB %d times", FcbHeld);

    SharedOwners = 0xF001;
    Status = Read(0);
    HOST_CHECK_MSG(Status == STATUS_PENDING && HostQueuedWorkItems() == 1, "a read of an FCB with too many owners returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK_MSG(!FcbHeld, "a posted read kept the FCB %d times", FcbHeld);

    /* Another client may have written behind the end that is known here */
    SharedOwners = 1;
    Submitted = 0;
    for (Offset = 4096; Offset <= 8192; Offset += 4096)
    {
        Status = Read(RX_CONTEXT_FLAG_WAIT);
        HOST_CHECK_MSG(Status == STATUS_LINK_FAILED && Submitted == Offset / 4096,
                       "a read at %u of an uncached file returned 0x%08X, the server was asked %u times", (unsigned)Offset,
                       (unsigned)Status, (unsigned)Submitted);
        HOST_CHECK(!FcbHeld);
    }
    FcbState = FCB_STATE_READCACHING_ENABLED;
    Offset = 4096;
    Submitted = 0;
    Status = Read(RX_CONTEXT_FLAG_WAIT);
    HOST_CHECK_MSG(Status == STATUS_END_OF_FILE && Submitted == 0, "a read behind the end of a cached file returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK(!FcbHeld);

    /* What the cache still holds is written before an uncached read, and that can fail */
    FcbState = 0;
    SectionPointer = &Section;
    Submitted = 0;
    FlushStatus = STATUS_DISK_FULL;
    Status = Read(RX_CONTEXT_FLAG_WAIT);
    HOST_CHECK_MSG(Status == STATUS_DISK_FULL && Flushed == 1 && Submitted == 0, "a read whose flush failed returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK_MSG(!FcbHeld, "a read whose flush failed kept the FCB %d times", FcbHeld);
    FlushStatus = STATUS_SUCCESS;
    Status = Read(RX_CONTEXT_FLAG_WAIT);
    HOST_CHECK_MSG(Status == STATUS_LINK_FAILED && Flushed == 2 && Submitted == 1, "a read after a flush returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK_MSG(!FcbHeld, "a read after a flush kept the FCB %d times", FcbHeld);

    /* A worker reads: the locks are given back for the owner that they got */
    Status = Read(RX_CONTEXT_FLAG_WAIT | RX_CONTEXT_FLAG_IN_FSP | RX_CONTEXT_FLAG_NO_PREPOSTING_NEEDED);
    HOST_CHECK(Status == STATUS_LINK_FAILED && Owner != 0 && !FcbHeld);
    Owner = 0;
    IrpFlags = IRP_NOCACHE | IRP_PAGING_IO;
    Status = Read(RX_CONTEXT_FLAG_WAIT | RX_CONTEXT_FLAG_IN_FSP | RX_CONTEXT_FLAG_NO_PREPOSTING_NEEDED);
    HOST_CHECK(Status == STATUS_LINK_FAILED && Owner != 0 && !FcbHeld && PagingReleased == 1);
    return HOST_CHECK_DONE();
}
