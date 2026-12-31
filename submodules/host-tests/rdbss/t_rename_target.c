/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the open of a rename target allocates is freed when it is closed, and the share is let go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static LONG Allocations;
static ULONG Deallocated;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { Allocations++; return calloc(1, Bytes); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { Allocations--; free(Memory); }
VOID NTAPI ExFreePool(PVOID Memory) { ExFreePoolWithTag(Memory, 0); }

PVOID NTAPI ExAllocatePool3(POOL_FLAGS Flags, SIZE_T Bytes, ULONG Tag, PCPOOL_EXTENDED_PARAMETER Parameters, ULONG Count)
{
    return ExAllocatePoolWithTag(PagedPool, Bytes, Tag);
}

/* the last close frees the file while it still holds it, here as in the kernel */
NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }
VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER Header) { }

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static SRV_CALL SrvCall;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;

static NTSTATUS NTAPI DeallocateForFcb(PMRX_FCB Fcb) { Deallocated++; return STATUS_SUCCESS; }

static VOID Prepare(PRX_CONTEXT Context, PIRP Irp, PIO_STACK_LOCATION Stack, PFILE_OBJECT FileObject)
{
    NodeType(Context) = RDBSS_NTC_RX_CONTEXT;
    Context->Flags = RX_CONTEXT_FLAG_WAIT;
    Context->RxDeviceObject = &Device;
    Context->CurrentIrp = Irp;
    Context->CurrentIrpSp = Stack;
    Stack->FileObject = FileObject;
}

static VOID OpenAndClose(PCWSTR Name, ACCESS_MASK Access, BOOLEAN Cancelled)
{
    IO_SECURITY_CONTEXT Security = { 0 };
    FILE_OBJECT FileObject = { 0 };
    UNICODE_STRING Path;
    BOOLEAN Opened;
    PFCB Fcb;

    RtlInitUnicodeString(&Path, Name);
    Security.DesiredAccess = Access;
    {
        IO_STACK_LOCATION Stack = { 0 };
        RX_CONTEXT Context = { 0 };
        IRP Irp = { 0 };

        Prepare(&Context, &Irp, &Stack, &FileObject);
        Stack.Flags = SL_OPEN_TARGET_DIRECTORY;
        Stack.Parameters.Create.SecurityContext = &Security;
        Context.MajorFunction = IRP_MJ_CREATE;
        if (Cancelled)
            SetFlag(Context.Flags, RX_CONTEXT_FLAG_CANCELLED);
        Context.Create.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
        Context.Create.pVNetRoot = (PMRX_V_NET_ROOT)&Share;
        Opened = RxCreateFromNetRoot(&Context, &Path) == STATUS_SUCCESS;
        HOST_CHECK(Opened);
    }
    if (!Opened)
    {
        HOST_CHECK_MSG(Allocations == 0, "%ld blocks of a refused open stay allocated", (long)Allocations);
        HOST_CHECK(NetRoot.NumberOfFcbs == 0 && Share.NodeReferenceCount == 2);
        return;
    }
    Fcb = FileObject.FsContext;
    HOST_CHECK(Fcb != NULL && NodeType(Fcb) == RDBSS_NTC_OPENTARGETDIR_FCB);
    HOST_CHECK(Allocations == 2 && NetRoot.NumberOfFcbs == 1 && Share.NodeReferenceCount == 3);
    HOST_CHECK(RtlEqualUnicodeString(&Fcb->FcbTableEntry.Path, &Path, FALSE));
    {
        IO_STACK_LOCATION Stack = { 0 };
        RX_CONTEXT Context = { 0 };
        IRP Irp = { 0 };

        Prepare(&Context, &Irp, &Stack, &FileObject);
        Context.MajorFunction = IRP_MJ_CLOSE;
        Context.pFcb = (PMRX_FCB)Fcb;
        HOST_CHECK(RxCommonCleanup(&Context, &Irp) == STATUS_SUCCESS);
        HOST_CHECK(Allocations == 2 && Fcb->OpenCount == 1 && Fcb->UncleanCount == 0);
        HOST_CHECK(RxCommonClose(&Context, &Irp) == STATUS_SUCCESS);
    }
    HOST_CHECK_MSG(Allocations == 0, "%ld blocks stay allocated", (long)Allocations);
    HOST_CHECK_MSG(NetRoot.NumberOfFcbs == 0, "the share still counts %u files", (unsigned)NetRoot.NumberOfFcbs);
    HOST_CHECK_MSG(Share.NodeReferenceCount == 2, "%u references of the share", (unsigned)Share.NodeReferenceCount);
    HOST_CHECK(Deallocated == 1 && NetRoot.FcbTable.TableLock.ActiveCount == 0);
    Allocations = 0;
    Deallocated = 0;
    NetRoot.NumberOfFcbs = 0;
    Share.NodeReferenceCount = 2;
}

int main(void)
{
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxDeallocateForFcb = DeallocateForFcb;
    RxInitializeFcbTable(&NetRoot.FcbTable, TRUE);
    NodeType(&NetRoot) = RDBSS_NTC_NETROOT;
    NetRoot.Type = NET_ROOT_DISK;
    NetRoot.NodeReferenceCount = 2;
    NetRoot.pSrvCall = (PMRX_SRV_CALL)&SrvCall;
    InitializeListHead(&NetRoot.PurgeSyncronizationContext.ContextsAwaitingPurgeCompletion);
    SrvCall.RxDeviceObject = &Device;
    Device.pRdbssScavenger = &Scavenger;
    Device.Dispatch = &Dispatch;
    InitializeListHead(&Scavenger.ClosePendingFobxsList);
    InitializeListHead(&Scavenger.FobxFinalizationList);
    KeInitializeEvent(&Scavenger.ScavengeEvent, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Scavenger.ClosePendingProcessingSyncEvent, NotificationEvent, FALSE);
    KeInitializeMutex(&RxScavengerMutex, 1);
    KeInitializeMutex(&RxSerializationMutex, 1);
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NetRoot = &NetRoot;
    Share.NodeReferenceCount = 2;

    OpenAndClose(L"\\dir\\new", FILE_WRITE_DATA, FALSE);
    OpenAndClose(L"\\dir\\new", FILE_WRITE_DATA, FALSE);
    OpenAndClose(L"\\", FILE_ADD_SUBDIRECTORY, FALSE);
    OpenAndClose(L"\\dir\\new", FILE_WRITE_DATA, TRUE);
    OpenAndClose(L"\\dir\\new", FILE_WRITE_DATA, FALSE);
    return HOST_CHECK_DONE();
}
