/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An RDBSS read that cannot map its buffer fails, and a read that is posted gives the FCB back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static int FcbHeld;
static ULONG SharedOwners;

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

VOID NTAPI RxInitializeLowIoContext(PRX_CONTEXT RxContext, ULONG Operation, PLOWIO_CONTEXT LowIoContext)
{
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

static ULONG FcbState;
static LONGLONG Offset;

static NTSTATUS Read(ULONG ContextFlags)
{
    static NET_ROOT NetRoot;
    static MINIRDR_DISPATCH Dispatch;
    static SRV_OPEN SrvOpen;
    static FCB Fcb;
    static FOBX Fobx;
    static ERESOURCE Resource;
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
    Fcb.CachedNetRootType = NET_ROOT_DISK;
    Fcb.MRxDispatch = &Dispatch;
    Fcb.NetRoot = &NetRoot;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Stack.FileObject = &FileObject;
    Stack.Parameters.Read.Length = 512;
    Stack.Parameters.Read.ByteOffset.QuadPart = Offset;
    Irp.Flags = IRP_NOCACHE;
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
    return HOST_CHECK_DONE();
}
