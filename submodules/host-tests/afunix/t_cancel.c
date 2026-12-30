/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests of the local stream transport that are cancelled before, while and after they are queued
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/afunix/afunix.h"
#include <hostrt.h>

static BOOLEAN CancelWhileArmed;
static PDRIVER_CANCEL Taken;

static PDRIVER_CANCEL
SetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Old = (PDRIVER_CANCEL)InterlockedExchangePointer((PVOID volatile *)&Irp->CancelRoutine, Routine);

    if (Routine != NULL && CancelWhileArmed)
    {
        CancelWhileArmed = FALSE;
        Irp->Cancel = TRUE;
        Taken = (PDRIVER_CANCEL)InterlockedExchangePointer((PVOID volatile *)&Irp->CancelRoutine, NULL);
    }
    return Old;
}

#undef IoSetCancelRoutine
#define IoSetCancelRoutine(Irp, Routine) SetCancelRoutine(Irp, Routine)
#include "drivers/network/afunix/afunix.c"

#define TEST_VOLUME 0x1234
#define TEST_FILE   0x5678

NTSTATUS NTAPI
IoCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, PLARGE_INTEGER Size,
             ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength,
             CREATE_FILE_TYPE Type, PVOID Parameters, ULONG IoOptions)
{
    *Handle = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Buffer, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    if (Class == FileAttributeTagInformation)
    {
        PFILE_ATTRIBUTE_TAG_INFORMATION Tag = Buffer;

        Tag->FileAttributes = FILE_ATTRIBUTE_REPARSE_POINT;
        Tag->ReparseTag = IO_REPARSE_TAG_AF_UNIX;
    }
    else
    {
        ((PFILE_INTERNAL_INFORMATION)Buffer)->IndexNumber.QuadPart = TEST_FILE;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Buffer, ULONG Length, FS_INFORMATION_CLASS Class)
{
    ((PFILE_FS_VOLUME_INFORMATION)Buffer)->VolumeSerialNumber = TEST_VOLUME;
    return STATUS_SUCCESS;
}

enum { CancelBefore, CancelDuring, CancelAfter, CancelNever, CancelCases };
static const char *const CaseNames[] = { "before", "during", "after", "never" };

static DEVICE_OBJECT Device;
static FILE_OBJECT File;
static AFUNIX_ENDPOINT Endpoint;
static PAFUNIX_CONNECTION Connection;
static AFUNIX_FCB Fcb;

static BOOLEAN
Issue(UCHAR Minor, PIRP Irp, ULONG Case)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    BOOLEAN Pending;
    NTSTATUS Status;

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Irp->IoStatus.Information = 0x55;
    Taken = NULL;
    if (Case == CancelBefore)
        HOST_CHECK(!IoCancelIrp(Irp));
    CancelWhileArmed = (Case == CancelDuring);

    Status = AfunixInternalDeviceControl(&Device, Irp);
    Pending = (IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED) != 0;
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !CancelWhileArmed);
    if (Case == CancelBefore)
    {
        HOST_CHECK_MSG(Status == STATUS_CANCELLED, "request %u cancelled before it came gives %#x", Minor, (unsigned)Status);
        HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "request %u cancelled before it came is not completed", Minor);
        if (Status == STATUS_PENDING)
            return FALSE;
    }
    else
    {
        HOST_CHECK(Status == STATUS_PENDING && Pending && HostCompletedIrps == Completed);
        if (Case == CancelNever)
            return FALSE;
        if (Case == CancelDuring)
        {
            HOST_CHECK(Taken != NULL && Irp->CancelRoutine == NULL);
            IoAcquireCancelSpinLock(&Irp->CancelIrql);
            Taken(&Device, Irp);
        }
        else
        {
            HOST_CHECK(IoCancelIrp(Irp));
        }
    }
    HOST_CHECK(HostCompletedIrps == Completed + 1 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_CANCELLED && Irp->IoStatus.Information == 0);
    return TRUE;
}

static void
Transfer(ULONG Case)
{
    static UCHAR Data[AFUNIX_PIPE_SIZE], Target[16];
    PAFUNIX_PIPE Pipe = AfunixCreatePipe();
    PIRP Irp = HostAllocateIrp(1);
    PTDI_REQUEST_KERNEL_RECEIVE Receive = (PTDI_REQUEST_KERNEL_RECEIVE)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    PTDI_REQUEST_KERNEL_SEND Send;
    MDL Mdl = {0};

    Mdl.MdlFlags = MDL_SOURCE_IS_NONPAGED_POOL;
    Mdl.MappedSystemVa = Target;
    Connection->Rx = Connection->Tx = Pipe;
    Receive->ReceiveLength = sizeof(Target);
    Irp->MdlAddress = &Mdl;
    if (!Issue(TDI_RECEIVE, Irp, Case))
    {
        HOST_CHECK(!IsListEmpty(&Pipe->ReceiveQueue));
        AfunixCloseWriteSide(Pipe);
        HOST_CHECK(Case != CancelNever || (Irp->IoStatus.Status == STATUS_SUCCESS && Irp->IoStatus.Information == 0));
        Pipe->WriteClosed = FALSE;
    }
    HOST_CHECK_MSG(IsListEmpty(&Pipe->ReceiveQueue), "a receive cancelled %s it is queued stays queued", CaseNames[Case]);
    free(Irp);

    HOST_CHECK(AfunixRingWrite(Pipe, Data, sizeof(Data)) == sizeof(Data));
    Irp = HostAllocateIrp(1);
    Send = (PTDI_REQUEST_KERNEL_SEND)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    Send->SendLength = sizeof(Target);
    Irp->MdlAddress = &Mdl;
    if (!Issue(TDI_SEND, Irp, Case))
    {
        HOST_CHECK(!IsListEmpty(&Pipe->SendQueue));
        AfunixCloseReadSide(Pipe);
        HOST_CHECK(Case != CancelNever || Irp->IoStatus.Status == STATUS_REMOTE_DISCONNECT);
    }
    HOST_CHECK_MSG(IsListEmpty(&Pipe->SendQueue), "a send cancelled %s it is queued stays queued", CaseNames[Case]);
    HOST_CHECK(Pipe->Count == AFUNIX_PIPE_SIZE);
    free(Irp);

    Connection->Rx = Connection->Tx = NULL;
    AfunixDereferencePipe(Pipe);
}

static void
Listen(ULONG Case)
{
    PIRP Irp = HostAllocateIrp(1);

    Connection->Endpoint = &Endpoint;
    Endpoint.RefCount++;
    Endpoint.HasListened = FALSE;
    if (!Issue(TDI_LISTEN, Irp, Case))
    {
        HOST_CHECK(Connection->PendingListen == Irp && !IsListEmpty(&Endpoint.ListenQueue));
        AfunixTearDownConnection(Connection);
        Connection->Disconnected = FALSE;
    }
    HOST_CHECK(Endpoint.HasListened);
    HOST_CHECK(IsListEmpty(&Endpoint.ListenQueue) && IsListEmpty(&Connection->ListenEntry));
    HOST_CHECK(Connection->PendingListen == NULL);
    free(Irp);
    Connection->Endpoint = NULL;
    Endpoint.RefCount--;
}

static void
Connect(ULONG Case)
{
    static const char Path[] = "/socket";
    TA_UNIX_ADDRESS Address = {0};
    TDI_CONNECTION_INFORMATION Information = {0};
    PIRP Irp = HostAllocateIrp(1);
    PTDI_REQUEST_KERNEL_CONNECT Request = (PTDI_REQUEST_KERNEL_CONNECT)&IoGetCurrentIrpStackLocation(Irp)->Parameters;

    Address.TAAddressCount = 1;
    Address.Address[0].AddressLength = TDI_ADDRESS_LENGTH_UNIX;
    Address.Address[0].AddressType = TDI_ADDRESS_TYPE_UNIX;
    memcpy(Address.Address[0].Address, Path, sizeof(Path));
    Information.RemoteAddress = &Address;
    Information.RemoteAddressLength = sizeof(Address);
    Request->RequestConnectionInformation = &Information;
    if (!Issue(TDI_CONNECT, Irp, Case))
    {
        HOST_CHECK(Connection->PendingConnect == Irp && Endpoint.ConnectQueueCount == 1);
        AfunixUnregisterEndpoint(&Endpoint);
        InsertTailList(&AfunixEndpointList, &Endpoint.ListEntry);
        Endpoint.Registered = TRUE;
        HOST_CHECK(Case != CancelNever || Irp->IoStatus.Status == STATUS_CONNECTION_REFUSED);
    }
    HOST_CHECK(IsListEmpty(&Endpoint.ConnectQueue) && Endpoint.ConnectQueueCount == 0);
    HOST_CHECK(Connection->PendingConnect == NULL && !Connection->Connected && Connection->RefCount == 1);
    free(Irp);
}

static PIRP
MakeTransfer(UCHAR Minor, PMDL Mdl, ULONG Length)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    if (Minor == TDI_SEND)
        ((PTDI_REQUEST_KERNEL_SEND)&Stack->Parameters)->SendLength = Length;
    else
        ((PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters)->ReceiveLength = Length;
    Irp->MdlAddress = Mdl;
    return Irp;
}

enum { WakeByTransfer, WakeByWriteClose, WakeByReadClose };

static void
Behind(UCHAR Minor, ULONG Wake, NTSTATUS Expected, ULONG_PTR Information)
{
    static UCHAR Data[AFUNIX_PIPE_SIZE], Target[16];
    PAFUNIX_PIPE Pipe = AfunixCreatePipe();
    PIRP First, Second, Other;
    PDRIVER_CANCEL Cancel;
    MDL Mdl = {0};
    ULONG Completed;

    Mdl.MdlFlags = MDL_SOURCE_IS_NONPAGED_POOL;
    Mdl.MappedSystemVa = Target;
    Connection->Rx = Connection->Tx = Pipe;
    if (Minor == TDI_SEND)
        AfunixRingWrite(Pipe, Data, sizeof(Data));
    First = MakeTransfer(Minor, &Mdl, sizeof(Target));
    Second = MakeTransfer(Minor, &Mdl, sizeof(Target));
    Other = MakeTransfer(Minor == TDI_SEND ? TDI_RECEIVE : TDI_SEND, &Mdl, sizeof(Target));
    HOST_CHECK(AfunixInternalDeviceControl(&Device, First) == STATUS_PENDING);
    HOST_CHECK(AfunixInternalDeviceControl(&Device, Second) == STATUS_PENDING);
    Completed = HostCompletedIrps;

    First->Cancel = TRUE;
    Cancel = SetCancelRoutine(First, NULL);
    HOST_CHECK(Cancel != NULL);
    if (Wake == WakeByTransfer)
        HOST_CHECK(AfunixInternalDeviceControl(&Device, Other) == STATUS_SUCCESS && ++Completed);
    else if (Wake == WakeByWriteClose)
        AfunixCloseWriteSide(Pipe);
    else
        AfunixCloseReadSide(Pipe);
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "request %u behind a cancelled one is left waiting (%u)", Minor,
                   (unsigned)Wake);
    if (HostCompletedIrps == Completed + 1)
        HOST_CHECK(Second->IoStatus.Status == Expected && Second->IoStatus.Information == Information);
    IoAcquireCancelSpinLock(&First->CancelIrql);
    Cancel(&Device, First);
    HOST_CHECK(First->IoStatus.Status == STATUS_CANCELLED && First->IoStatus.Information == 0);
    if (HostCompletedIrps != Completed + 2)
        IoCancelIrp(Second);
    HOST_CHECK(IsListEmpty(&Pipe->ReceiveQueue) && IsListEmpty(&Pipe->SendQueue));

    free(First);
    free(Second);
    free(Other);
    Connection->Rx = Connection->Tx = NULL;
    AfunixDereferencePipe(Pipe);
}

int
main(void)
{
    ULONG Case, Allocations, Frees;

    InitializeListHead(&AfunixEndpointList);
    KeInitializeSpinLock(&AfunixLock);
    AfunixDeviceObject = &Device;
    Endpoint.RefCount = 1;
    Endpoint.VolumeSerialNumber = TEST_VOLUME;
    Endpoint.FileId.QuadPart = TEST_FILE;
    Endpoint.Registered = TRUE;
    InitializeListHead(&Endpoint.ListenQueue);
    InitializeListHead(&Endpoint.ConnectQueue);
    InsertTailList(&AfunixEndpointList, &Endpoint.ListEntry);

    Allocations = HostPoolAllocations;
    Frees = HostPoolFrees;
    for (Case = 0; Case < CancelCases; Case++)
    {
        HOST_CHECK(AfunixCreateConnection(&Fcb) == STATUS_SUCCESS);
        Connection = Fcb.Connection;
        File.FsContext = &Fcb;
        Transfer(Case);
        Listen(Case);
        Connect(Case);
        AfunixDereferenceConnection(Connection);
        HOST_CHECK_MSG(HostPoolAllocations - Allocations == HostPoolFrees - Frees, "%d blocks left by requests cancelled %s",
                       (int)(HostPoolAllocations - Allocations - HostPoolFrees + Frees), CaseNames[Case]);
    }
    HOST_CHECK(Endpoint.RefCount == 1);

    HOST_CHECK(AfunixCreateConnection(&Fcb) == STATUS_SUCCESS);
    Connection = Fcb.Connection;
    Behind(TDI_RECEIVE, WakeByTransfer, STATUS_SUCCESS, 16);
    Behind(TDI_RECEIVE, WakeByWriteClose, STATUS_SUCCESS, 0);
    Behind(TDI_RECEIVE, WakeByReadClose, STATUS_SUCCESS, 0);
    Behind(TDI_SEND, WakeByTransfer, STATUS_SUCCESS, 16);
    Behind(TDI_SEND, WakeByReadClose, STATUS_REMOTE_DISCONNECT, 0);
    AfunixDereferenceConnection(Connection);
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees - Frees);
    return HOST_CHECK_DONE();
}
