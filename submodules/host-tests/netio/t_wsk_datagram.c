/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A datagram socket completes each packet once, whatever the transport does with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netio/netio.c"
#undef DPRINT1
#include <hostrt.h>

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static FILE_OBJECT File;
static NTSTATUS Answer;
static PIRP Pending;
static ULONG Completions, Closings;
static UCHAR Data[64];

NTSTATUS WskNameCreateDevice(PDRIVER_OBJECT DriverObject) { return STATUS_SUCCESS; }
PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject) { return FileObject->DeviceObject; }

static VOID NTAPI CancelPending(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Irp == Pending);
    Pending = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static void Deliver(PIRP Irp, NTSTATUS Status, PCSTR Text)
{
    PTDI_REQUEST_KERNEL_RECEIVEDG Request = (PVOID)&IoGetCurrentIrpStackLocation(Irp)->Parameters;
    PTA_IP_ADDRESS From = Request->ReturnDatagramInformation->RemoteAddress;

    IoSetCancelRoutine(Irp, NULL);
    RtlCopyMemory(MmGetMdlVirtualAddress(Irp->MdlAddress), Text, strlen(Text));
    From->Address[0].Address[0].sin_port = RtlUshortByteSwap(50000);
    From->Address[0].Address[0].in_addr = RtlUlongByteSwap(0xC0000207);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = strlen(Text);
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

static NTSTATUS NTAPI Transport(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (Answer == STATUS_PENDING)
    {
        IoMarkIrpPending(Irp);
        IoSetCancelRoutine(Irp, CancelPending);
        Pending = Irp;
        return STATUS_PENDING;
    }

    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == TDI_RECEIVE_DATAGRAM && NT_SUCCESS(Answer))
    {
        Deliver(Irp, Answer, "now");
        return STATUS_SUCCESS;
    }

    Irp->IoStatus.Status = Answer;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Answer;
}

static NTSTATUS NTAPI Closed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    Closings++;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    HOST_CHECK_MSG(!Closings, "a packet completed after its socket was closed");
    Completions++;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static PIRP Prepare(PIRP Irp)
{
    Completions = 0;
    IoReuseIrp(Irp, STATUS_UNSUCCESSFUL);
    IoSetCompletionRoutine(Irp, Completed, NULL, TRUE, TRUE, TRUE);
    return Irp;
}

int main(void)
{
    const WSK_PROVIDER_DATAGRAM_DISPATCH *Dispatch;
    PWSK_SOCKET_INTERNAL Socket = NULL;
    SOCKADDR_IN Remote = { AF_INET }, From;
    ULONG ControlLength, ControlFlags, Before, i;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIRP CloseIrp = IoAllocateIrp(1, FALSE);
    WSK_BUF Buffer;
    LONG Fail;

    Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Transport;
    Device.DriverObject = &Driver;
    Device.StackSize = 1;
    File.DeviceObject = &Device;
    Buffer.Mdl = IoAllocateMdl(Data, sizeof(Data), FALSE, FALSE, NULL);
    MmBuildMdlForNonPagedPool(Buffer.Mdl);
    Buffer.Offset = 8;
    Buffer.Length = 16;

    HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSK_FLAG_DATAGRAM_SOCKET, &Socket)));
    Socket->LocalAddressFile = &File;
    Dispatch = Socket->Socket.Dispatch;
    Before = HostPoolAllocations - HostPoolFrees;

    /* The transport refuses a datagram it has no way for, and says so before the call returns */
    Answer = STATUS_NETWORK_UNREACHABLE;
    Dispatch->WskSendTo(&Socket->Socket, &Buffer, 0, (PSOCKADDR)&Remote, 0, NULL, Prepare(Irp));
    HOST_CHECK_MSG(Completions == 1, "a refused send completed its packet %u times", Completions);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_NETWORK_UNREACHABLE && Socket->RefCount == 1);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "a refused send left or overfreed memory");

    Answer = STATUS_SUCCESS;
    Dispatch->WskSendTo(&Socket->Socket, &Buffer, 0, (PSOCKADDR)&Remote, 0, NULL, Prepare(Irp));
    HOST_CHECK(Completions == 1 && NT_SUCCESS(Irp->IoStatus.Status) && Socket->RefCount == 1);

    /* A datagram that is already there, one that comes later, and one larger than the buffer */
    Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, (PSOCKADDR)&From, &ControlLength, NULL, &ControlFlags, Prepare(Irp));
    HOST_CHECK(Completions == 1 && Irp->IoStatus.Information == 3 && !memcmp(Data + 8, "now", 3) && !Data[7] && !Data[11]);

    Answer = STATUS_PENDING;
    Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, (PSOCKADDR)&From, &ControlLength, NULL, &ControlFlags, Prepare(Irp));
    HOST_CHECK(!Completions && Pending);
    Deliver(Pending, STATUS_SUCCESS, "later");
    HOST_CHECK(Completions == 1 && Irp->IoStatus.Status == STATUS_SUCCESS && Irp->IoStatus.Information == 5);
    HOST_CHECK(!memcmp(Data + 8, "later", 5) && !ControlFlags);
    HOST_CHECK(From.sin_family == AF_INET && From.sin_port == RtlUshortByteSwap(50000));
    HOST_CHECK(From.sin_addr.s_addr == RtlUlongByteSwap(0xC0000207));

    Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, NULL, &ControlLength, NULL, &ControlFlags, Prepare(Irp));
    Deliver(Pending, STATUS_BUFFER_OVERFLOW, "0123456789abcdef");
    HOST_CHECK(Completions == 1 && Irp->IoStatus.Status == STATUS_BUFFER_OVERFLOW && ControlFlags == MSG_TRUNC);
    HOST_CHECK(Socket->RefCount == 1 && IsListEmpty(&Socket->Receives));
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "a receive left or overfreed memory");

    /* Every allocation of both calls fails once */
    for (Fail = 0; Fail < 5; Fail++)
    {
        for (i = 0; i < 2; i++)
        {
            Answer = STATUS_SUCCESS;
            Prepare(Irp);
            HostPoolFailAfter = Fail;
            if (i)
                Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, NULL, &ControlLength, NULL, NULL, Irp);
            else
                Dispatch->WskSendTo(&Socket->Socket, &Buffer, 0, (PSOCKADDR)&Remote, 0, NULL, Irp);
            HostPoolFailAfter = -1;
            HOST_CHECK_MSG(Completions == 1 && Socket->RefCount == 1, "call %u, allocation %d: %u completions", i, Fail, Completions);
            HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
        }
    }

    /* A connection the transport refuses to use, and one whose packet cannot be allocated */
    Socket->ConnectionFile = &File;
    for (i = 0; i < 2; i++)
    {
        Answer = STATUS_CONNECTION_RESET;
        WskStreamIo(&Socket->Socket, &Buffer, 0, Prepare(Irp), i ? DIR_RECEIVE : DIR_SEND);
        HOST_CHECK_MSG(Completions == 1, "a refused stream request completed its packet %u times", Completions);
        HOST_CHECK(Irp->IoStatus.Status == STATUS_CONNECTION_RESET && Socket->RefCount == 1);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
        Prepare(Irp);
        HostPoolFailAfter = 1;
        WskStreamIo(&Socket->Socket, &Buffer, 0, Irp, i ? DIR_RECEIVE : DIR_SEND);
        HostPoolFailAfter = -1;
        HOST_CHECK_MSG(Completions == 1 && Socket->RefCount == 1, "the socket kept %d references", (int)Socket->RefCount);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before);
    }
    Socket->ConnectionFile = NULL;

    /* Closing the socket ends the receive that waits */
    Answer = STATUS_PENDING;
    Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, NULL, &ControlLength, NULL, NULL, Prepare(Irp));
    HOST_CHECK(!Completions);
    CancelReceives(Socket);
    HOST_CHECK(Completions == 1 && Irp->IoStatus.Status == STATUS_CANCELLED && !Pending);
    HOST_CHECK(Socket->RefCount == 1 && HostPoolAllocations - HostPoolFrees == Before);
    Dispatch->WskCloseSocket(&Socket->Socket, Prepare(Irp));
    HOST_CHECK(Completions == 1 && HostPoolAllocations - HostPoolFrees == Before - 1);

    /* The transport is already filling the receive, too late to cancel, when the socket closes */
    HOST_CHECK(NT_SUCCESS(CreateSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSK_FLAG_DATAGRAM_SOCKET, &Socket)));
    Socket->LocalAddressFile = &File;
    Dispatch->WskReceiveFrom(&Socket->Socket, &Buffer, 0, NULL, &ControlLength, NULL, NULL, Prepare(Irp));
    IoSetCancelRoutine(Pending, NULL);
    IoSetCompletionRoutine(CloseIrp, Closed, NULL, TRUE, TRUE, TRUE);
    Dispatch->WskCloseSocket(&Socket->Socket, CloseIrp);
    HOST_CHECK_MSG(!Closings && !Completions, "the socket closed while a receive was still pending");
    Deliver(Pending, STATUS_SUCCESS, "last");
    HOST_CHECK(Completions == 1 && Closings == 1 && CloseIrp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Before - 1);

    return HOST_CHECK_DONE();
}
