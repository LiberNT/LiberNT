/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file that is open several times gives everything back, in whatever order the opens are closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

#define OPENS 3

static PVOID Blocks[32];
static ULONG Allocations, Freed, Closed;

static PVOID NTAPI AllocateContext(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return calloc(1, Bytes); }
static VOID NTAPI FreeContext(PVOID Memory) { free(Memory); }

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static SRV_CALL SrvCall;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    ULONG i;

    for (i = 0; Blocks[i] != NULL; i++);
    Allocations++;
    return Blocks[i] = calloc(1, Bytes);
}

/* the next owner writes to the block at once */
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Blocks) && Blocks[i] != Memory; i++);
    HOST_CHECK_MSG(i < RTL_NUMBER_OF(Blocks), "freed a block that nobody allocated");
    if (i == RTL_NUMBER_OF(Blocks))
        return;
    if (NodeType(Memory) == RDBSS_NTC_SRVOPEN && ((PSRV_OPEN)Memory)->InternalFobx != NULL)
        ((PSRV_OPEN)Memory)->InternalFobx->Flags = 0;
    Blocks[i] = NULL;
    Allocations--;
    Freed++;
}

VOID NTAPI ExFreePool(PVOID Memory) { ExFreePoolWithTag(Memory, 0); }

PVOID NTAPI ExAllocatePool3(POOL_FLAGS Flags, SIZE_T Bytes, ULONG Tag, PCPOOL_EXTENDED_PARAMETER Parameters, ULONG Count)
{
    return ExAllocatePoolWithTag(PagedPool, Bytes, Tag);
}

NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }
VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER Header) { }
VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK FileLock) { }
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Pointers, MMFLUSH_TYPE Type) { return TRUE; }
BOOLEAN NTAPI MmForceSectionClosed(PSECTION_OBJECT_POINTERS Pointers, BOOLEAN DelayClose) { return TRUE; }

static NTSTATUS NTAPI DeallocateForFcb(PMRX_FCB Fcb) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI CloseSrvOpen(PRX_CONTEXT Context) { Closed++; return STATUS_SUCCESS; }

static VOID CheckOrder(const ULONG *Order)
{
    static const UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\dir\\file");
    IO_STACK_LOCATION Stack = { 0 };
    PSRV_OPEN SrvOpen[OPENS];
    FILE_OBJECT FileObject = { 0 };
    RX_CONTEXT Context = { 0 };
    PFOBX Fobx[OPENS];
    IRP Irp = { 0 };
    PFCB Fcb;
    ULONG i;

    Freed = Closed = 0;
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Context.Flags = RX_CONTEXT_FLAG_WAIT;
    Context.MajorFunction = IRP_MJ_CREATE;
    Context.RxDeviceObject = &Device;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Stack.FileObject = &FileObject;
    Context.Create.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Context.Create.pVNetRoot = (PMRX_V_NET_ROOT)&Share;

    RxAcquireFcbTableLockExclusive(&NetRoot.FcbTable, TRUE);
    Fcb = RxCreateNetFcb(&Context, &Irp, &Share, (PUNICODE_STRING)&Path);
    RxReleaseFcbTableLock(&NetRoot.FcbTable);
    HOST_CHECK(Fcb != NULL);
    HOST_CHECK(RxAcquireExclusiveFcb(NULL, Fcb) == STATUS_SUCCESS);
    NodeType(Fcb) = RDBSS_NTC_STORAGE_TYPE_FILE;
    for (i = 0; i < OPENS; i++)
    {
        SrvOpen[i] = RxCreateSrvOpen(&Share, Fcb);
        SrvOpen[i]->Condition = Condition_Good;
        Fobx[i] = (PFOBX)RxCreateNetFobx(&Context, (PMRX_SRV_OPEN)SrvOpen[i]);
        SrvOpen[i]->OpenCount = SrvOpen[i]->UncleanFobxCount = 1;
        Fcb->OpenCount++;
        HOST_CHECK(BooleanFlagOn(Fobx[i]->Flags, FOBX_FLAG_ENCLOSED_ALLOCATED));
    }
    HOST_CHECK(Fobx[0] == Fcb->InternalFobx && Fobx[1] == SrvOpen[1]->InternalFobx && Fobx[2] == SrvOpen[2]->InternalFobx);
    HOST_CHECK(Share.NumberOfFobxs == OPENS);

    for (i = 0; i < OPENS; i++)
    {
        SrvOpen[Order[i]]->UncleanFobxCount = 0;
        Fcb->OpenCount--;
        RxDereferenceNetFobx(Fobx[Order[i]], LHS_ExclusiveLockHeld);
        HOST_CHECK_MSG(Closed == i + 1, "%u of %u closed", (unsigned)Closed, (unsigned)i + 1);
        HOST_CHECK_MSG(Share.NumberOfFobxs == OPENS - 1 - i, "%u handles left", (unsigned)Share.NumberOfFobxs);
    }
    HOST_CHECK_MSG(Freed == OPENS - 1, "%u blocks freed", (unsigned)Freed);
    HOST_CHECK(IsListEmpty(&Fcb->SrvOpenList));
    if (!RxDereferenceAndFinalizeNetFcb(Fcb, NULL, FALSE, FALSE))
        RxReleaseFcb(NULL, Fcb);
    HOST_CHECK_MSG(Allocations == 0, "%u blocks stay allocated", (unsigned)Allocations);
    HOST_CHECK(NetRoot.NumberOfFcbs == 0 && Share.NodeReferenceCount == 2);
}

int main(void)
{
    static const ULONG Orders[][OPENS] = { { 0, 1, 2 }, { 2, 1, 0 }, { 1, 0, 2 }, { 1, 2, 0 }, { 0, 2, 1 }, { 2, 0, 1 } };
    ULONG i;

    setvbuf(stdout, NULL, _IONBF, 0);
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxDeallocateForFcb = DeallocateForFcb;
    Dispatch.MRxCloseSrvOpen = CloseSrvOpen;
    RxInitializeFcbTable(&NetRoot.FcbTable, TRUE);
    NodeType(&NetRoot) = RDBSS_NTC_NETROOT;
    NetRoot.Type = NET_ROOT_DISK;
    NetRoot.NodeReferenceCount = 2;
    NetRoot.pSrvCall = (PMRX_SRV_CALL)&SrvCall;
    SrvCall.RxDeviceObject = &Device;
    RxInitializeBufferingManager(&SrvCall);
    Device.pRdbssScavenger = &Scavenger;
    Device.Dispatch = &Dispatch;
    Device.StartStopContext.State = RDBSS_STARTED;
    InitializeListHead(&Scavenger.ClosePendingFobxsList);
    InitializeListHead(&Scavenger.FobxFinalizationList);
    KeInitializeEvent(&Scavenger.ScavengeEvent, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Scavenger.ClosePendingProcessingSyncEvent, NotificationEvent, FALSE);
    KeInitializeMutex(&RxScavengerMutex, 1);
    KeInitializeMutex(&RxSerializationMutex, 1);
    InitializeListHead(&RxActiveContexts);
    RxContextLookasideList.L.Allocate = AllocateContext;
    RxContextLookasideList.L.Free = FreeContext;
    RxContextLookasideList.L.Size = sizeof(RX_CONTEXT);
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NetRoot = &NetRoot;
    Share.NodeReferenceCount = 2;

    for (i = 0; i < RTL_NUMBER_OF(Orders); i++)
        CheckOrder(Orders[i]);
    return HOST_CHECK_DONE();
}
