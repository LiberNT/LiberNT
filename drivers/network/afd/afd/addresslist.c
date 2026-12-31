/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tell sockets that the list of local addresses has changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"

/* The sockets that wait for the next change. This lock is taken before the one of a socket */
static LIST_ENTRY AfdAddressListSockets;
static FAST_MUTEX AfdAddressListLock;
static HANDLE AfdAddressListBinding;

static VOID
AfdTellSocket(PAFD_FCB FCB, USHORT AddressType)
{
    if (FCB->LocalAddress && FCB->LocalAddress->TAAddressCount && FCB->LocalAddress->Address[0].AddressType != AddressType)
        return;

    RemoveEntryList(&FCB->AddressListChangeEntry);
    InitializeListHead(&FCB->AddressListChangeEntry);
    AfdEndWaiting(FCB, FUNCTION_ADDRESS_LIST_CHANGE, STATUS_SUCCESS);
    FCB->PollState |= AFD_EVENT_ADDRESS_LIST_CHANGE;
    FCB->PollStatus[FD_ADDRESS_LIST_CHANGE_BIT] = STATUS_SUCCESS;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

static VOID NTAPI
AfdAddressChanged(PTA_ADDRESS Address, PUNICODE_STRING DeviceName, PTDI_PNP_CONTEXT Context)
{
    PLIST_ENTRY Entry, Next;
    PAFD_FCB FCB;

    UNREFERENCED_PARAMETER(DeviceName);
    UNREFERENCED_PARAMETER(Context);

    ExAcquireFastMutex(&AfdAddressListLock);
    for (Entry = AfdAddressListSockets.Flink; Entry != &AfdAddressListSockets; Entry = Next)
    {
        Next = Entry->Flink;
        FCB = CONTAINING_RECORD(Entry, AFD_FCB, AddressListChangeEntry);
        if (!SocketAcquireStateLock(FCB))
            continue;
        AfdTellSocket(FCB, Address->AddressType);
        SocketStateUnlock(FCB);
    }
    ExReleaseFastMutex(&AfdAddressListLock);
}

VOID
AfdStartAddressList(VOID)
{
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"AFD");
    TDI_CLIENT_INTERFACE_INFO Info;

    InitializeListHead(&AfdAddressListSockets);
    ExInitializeFastMutex(&AfdAddressListLock);

    RtlZeroMemory(&Info, sizeof(Info));
    Info.TdiVersion = TDI_CURRENT_VERSION;
    Info.ClientName = &Name;
    Info.AddAddressHandlerV2 = AfdAddressChanged;
    Info.DelAddressHandlerV2 = AfdAddressChanged;
    if (!NT_SUCCESS(TdiRegisterPnPHandlers(&Info, sizeof(Info), &AfdAddressListBinding)))
        AfdAddressListBinding = NULL;
}

VOID
AfdStopAddressList(VOID)
{
    if (AfdAddressListBinding)
        TdiDeregisterPnPHandlers(AfdAddressListBinding);
}

/* A caller that does not wait gets the next change as an event */
NTSTATUS
AfdWaitForAddressListChange(PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    ULONG Flags = 0;
    NTSTATUS Status;

    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(ULONG))
        Flags = *(PULONG)Irp->AssociatedIrp.SystemBuffer;

    ExAcquireFastMutex(&AfdAddressListLock);
    if (!SocketAcquireStateLock(FCB))
    {
        ExReleaseFastMutex(&AfdAddressListLock);
        return LostSocket(Irp);
    }

    if (IsListEmpty(&FCB->AddressListChangeEntry))
        InsertTailList(&AfdAddressListSockets, &FCB->AddressListChangeEntry);
    FCB->PollState &= ~AFD_EVENT_ADDRESS_LIST_CHANGE;
    FCB->EventSelectDisabled &= ~AFD_EVENT_ADDRESS_LIST_CHANGE;

    if (Flags & AFD_IMMEDIATE)
        Status = UnlockAndMaybeComplete(FCB, STATUS_CANT_WAIT, Irp, 0);
    else
        Status = LeaveIrpUntilLater(FCB, Irp, FUNCTION_ADDRESS_LIST_CHANGE);
    ExReleaseFastMutex(&AfdAddressListLock);
    return Status;
}

VOID
AfdForgetAddressList(PAFD_FCB FCB)
{
    ExAcquireFastMutex(&AfdAddressListLock);
    if (!IsListEmpty(&FCB->AddressListChangeEntry))
        RemoveEntryList(&FCB->AddressListChangeEntry);
    InitializeListHead(&FCB->AddressListChangeEntry);
    ExReleaseFastMutex(&AfdAddressListLock);
}
