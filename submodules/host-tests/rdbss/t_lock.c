/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RDBSS keeps a file free for its other users while a lock waits, and loses no request that may not wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static int FcbHeld, HeldAtServer, Posted, Submitted, Dropped;
static BOOLEAN Busy;
static NTSTATUS Answer;
static PERESOURCE GivenResource;

NTSTATUS __RxAcquireFcb(PFCB Fcb, PRX_CONTEXT RxContext, ULONG Mode, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    if (Busy)
        return STATUS_LOCK_NOT_GRANTED;
    FcbHeld++;
    return STATUS_SUCCESS;
}

VOID __RxReleaseFcb(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld--;
}

VOID NTAPI RxDereferenceAndDeleteRxContext_Real(PRX_CONTEXT RxContext) { Dropped++; }
VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue) { Posted++; }

VOID NTAPI RxInitializeLowIoContext(PRX_CONTEXT RxContext, ULONG Operation, PLOWIO_CONTEXT LowIoContext)
{
    LowIoContext->Operation = Operation;
}

NTSTATUS NTAPI RxLowIoSubmit(PRX_CONTEXT RxContext, PIRP Irp, PFCB Fcb, PLOWIO_COMPLETION_ROUTINE Completion)
{
    Submitted++;
    HeldAtServer = FcbHeld;
    GivenResource = RxContext->LowIoContext.Resource;
    HOST_CHECK(RxContext->LowIoContext.ParamsFor.Locks.ByteOffset == 5 && RxContext->LowIoContext.ParamsFor.Locks.Length == 7);
    return Answer;
}

static RX_CONTEXT Context;

static NTSTATUS Request(UCHAR Major, UCHAR Minor, UCHAR Flags, PRX_DISPATCH Routine)
{
    static NET_ROOT NetRoot;
    static ERESOURCE Resource;
    static FCB Fcb;
    static FOBX Fobx;
    static FILE_OBJECT FileObject;
    static RDBSS_DEVICE_OBJECT Device;
    static LARGE_INTEGER Length = { .QuadPart = 7 };
    static WCHAR Name[] = { '\\', 'f' };
    static struct { IRP Irp; IO_STACK_LOCATION Stack; } Packet;

    FcbHeld = HeldAtServer = Posted = Submitted = Dropped = 0;
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Packet, sizeof(Packet));
    RxFileSystemDeviceObject = &Device;
    RtlZeroMemory(&Device, sizeof(Device));
    InitializeListHead(&Device.OverflowQueue[CriticalWorkQueue]);
    KeInitializeSpinLock(&Device.OverflowQueueSpinLock);
    Fcb.Header.NodeTypeCode = RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb.Header.Resource = &Resource;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    FileObject.FileName.Buffer = Name;
    FileObject.FileName.Length = FileObject.FileName.MaximumLength = sizeof(Name);
    Packet.Stack.MajorFunction = Major;
    Packet.Stack.MinorFunction = Minor;
    Packet.Stack.Flags = Flags;
    Packet.Stack.FileObject = &FileObject;
    if (Major == IRP_MJ_LOCK_CONTROL)
    {
        Packet.Stack.Parameters.LockControl.ByteOffset.QuadPart = 5;
        Packet.Stack.Parameters.LockControl.Length = &Length;
    }
    Packet.Irp.Tail.Overlay.CurrentStackLocation = &Packet.Stack;
    Context.CurrentIrp = &Packet.Irp;
    Context.CurrentIrpSp = &Packet.Stack;
    Context.MajorFunction = Major;
    Context.MinorFunction = Minor;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    return Routine(&Context, &Packet.Irp);
}

static NTSTATUS Lock(UCHAR Minor, UCHAR Flags)
{
    return Request(IRP_MJ_LOCK_CONTROL, Minor, Flags, RxCommonLockControl);
}

int main(void)
{
    static const UCHAR Kinds[] = { 0, SL_EXCLUSIVE_LOCK };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        /* the owner of the range writes, unlocks and closes meanwhile, and needs the file for that */
        Answer = STATUS_SUCCESS;
        HOST_CHECK(Lock(IRP_MN_LOCK, Kinds[i]) == STATUS_SUCCESS && Submitted == 1);
        HOST_CHECK_MSG(HeldAtServer == 0, "a lock of kind %u waits with the file held", Kinds[i]);
        HOST_CHECK(FcbHeld == 0 && Dropped == 0);
        Answer = STATUS_PENDING;
        HOST_CHECK(Lock(IRP_MN_LOCK, Kinds[i]) == STATUS_PENDING && Submitted == 1);
        HOST_CHECK_MSG(HeldAtServer == 0 && FcbHeld == 0 && GivenResource == NULL, "the file is held for a lock that is to come");
        HOST_CHECK_MSG(Dropped == 1, "the request keeps %d references", 2 - Dropped);

        Answer = STATUS_LOCK_NOT_GRANTED;
        HOST_CHECK(Lock(IRP_MN_LOCK, Kinds[i] | SL_FAIL_IMMEDIATELY) == STATUS_LOCK_NOT_GRANTED);
        HOST_CHECK(Submitted == 1 && HeldAtServer == 1 && FcbHeld == 0 && Dropped == 0);
    }
    Answer = STATUS_SUCCESS;
    HOST_CHECK(Lock(IRP_MN_UNLOCK_SINGLE, 0) == STATUS_SUCCESS && Submitted == 1 && HeldAtServer == 1 && FcbHeld == 0);

    /* a file in use: whoever may not wait is answered later, by a thread that may */
    Busy = TRUE;
    HOST_CHECK(Lock(IRP_MN_LOCK, SL_FAIL_IMMEDIATELY) == STATUS_PENDING && Submitted == 0);
    HOST_CHECK_MSG(Posted == 1, "nobody works on the lock");
    HOST_CHECK(Lock(IRP_MN_UNLOCK_SINGLE, 0) == STATUS_PENDING && Submitted == 0);
    HOST_CHECK_MSG(Posted == 1, "nobody works on the unlock");
    HOST_CHECK(Request(IRP_MJ_FLUSH_BUFFERS, 0, 0, RxCommonFlushBuffers) == STATUS_PENDING);
    HOST_CHECK_MSG(Posted == 1, "nobody works on the flush");
    return HOST_CHECK_DONE();
}
