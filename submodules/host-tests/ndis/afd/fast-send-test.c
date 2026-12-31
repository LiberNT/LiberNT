/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise AFD fast send dispatch, ownership and fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/afd/afd/dispatch.c"
#include "drivers/network/afd/afd/sendstream.c"
#include "drivers/network/afd/afd/sendrequest.c"
#include "drivers/network/afd/afd/requests.c"
#include "drivers/network/afd/afd/rcvqueue.c"
#include "drivers/network/afd/afd/disconnect.c"
#include "drivers/network/afd/afd/sendwindow.c"
#include "drivers/network/afd/afd/userbuffers.c"
#include "drivers/network/afd/afd/usermemory.c"
#include <hostrt.h>

static DRIVER_OBJECT Transport;
static DEVICE_OBJECT Device;
static PIRP InFlight;
static UCHAR Wire[16];
static ULONG WireBytes, Polls, Sent;
static BOOLEAN Fail;

KPROCESSOR_MODE NTAPI (ExGetPreviousMode)(VOID) { return UserMode; }
VOID NTAPI ProbeForRead(const VOID *Address, SIZE_T Length, ULONG Alignment) { }
VOID AfdTransportAnswered(PAFD_FCB FCB) { }
BOOLEAN NTAPI IoIs32bitProcess(PIRP Irp) { return FALSE; }
PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject) { return &Device; }
VOID PollReeval(PAFD_DEVICE_EXTENSION DeviceExt, PFILE_OBJECT FileObject) { Polls++; }

/* The transport holds what it accepts until the test completes it, and completes at once what it refuses */
static NTSTATUS NTAPI
TransportSend(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTDI_REQUEST_KERNEL_SEND Request = (PTDI_REQUEST_KERNEL_SEND)&Stack->Parameters;

    HOST_CHECK(Stack->MinorFunction == TDI_SEND && !Request->SendFlags && !InFlight);
    Sent++;
    if (Fail)
    {
        Irp->IoStatus.Status = STATUS_CONNECTION_RESET;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_CONNECTION_RESET;
    }
    WireBytes = Request->SendLength;
    HOST_CHECK(WireBytes == MmGetMdlByteCount(Irp->MdlAddress) && WireBytes <= sizeof(Wire));
    memcpy(Wire, MmGetMdlVirtualAddress(Irp->MdlAddress), WireBytes);
    IoMarkIrpPending(Irp);
    InFlight = Irp;
    return STATUS_PENDING;
}

static VOID
CompleteSend(VOID)
{
    PIRP Irp = InFlight;

    InFlight = NULL;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = WireBytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static BOOLEAN
Write(PAFD_FCB Fcb, PAFD_RECV_INFO Request, PIO_STATUS_BLOCK Iosb)
{
    FILE_OBJECT File = {0};
    BOOLEAN Done;

    File.FsContext = Fcb;
    Done = AfdFastIoDeviceControl(&File, TRUE, Request, sizeof(*Request), NULL, 0, IOCTL_AFD_SEND, Iosb, NULL);
    HOST_CHECK(KeReadStateMutex(&Fcb->Mutex) == 1);
    return Done;
}

#define REJECT(Field, Value) do { (Field) = (Value); HOST_CHECK(!Write(&Fcb, &Request, &Iosb)); (Field) = 0; } while (0)

int main(void)
{
    static AFD_FCB Fcb;
    TA_IP_ADDRESS Remote = {0};
    AFD_WSABUF Data = {4, "abcd"};
    AFD_RECV_INFO Request = {&Data, 1, AFD_IMMEDIATE, 0};
    IO_STATUS_BLOCK Iosb = {{0}};
    LIST_ENTRY Queued;
    ULONG i;

    Transport.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = TransportSend;
    Device.DriverObject = &Transport;
    Device.StackSize = 1;
    KeInitializeMutex(&Fcb.Mutex, 0);
    for (i = 0; i < MAX_FUNCTIONS; i++)
        InitializeListHead(&Fcb.PendingIrpList[i]);
    Fcb.SharedData.State = SOCKET_STATE_CONNECTED;
    Fcb.RemoteAddress = (PTRANSPORT_ADDRESS)&Remote;
    HOST_CHECK(AfdSetSendWindowSize(&Fcb, 8) == STATUS_SUCCESS && Fcb.Send.Size == 8);

    HOST_CHECK(Write(&Fcb, &Request, &Iosb));
    HOST_CHECK(Sent == 1 && Polls == 1 && Iosb.Status == STATUS_SUCCESS && Iosb.Information == 4);
    HOST_CHECK(Fcb.Send.BytesUsed == 4 && WireBytes == 4 && !memcmp(Wire, "abcd", 4));
    HOST_CHECK(Fcb.PollState & AFD_EVENT_SEND);

    /* The second write fills the window behind the one the transport still owns */
    Data.buf = "efgh";
    Request.AfdFlags = 0;
    HOST_CHECK(Write(&Fcb, &Request, &Iosb));
    HOST_CHECK(!(Fcb.PollState & AFD_EVENT_SEND) && Fcb.Send.BytesUsed == 8);
    HOST_CHECK(!memcmp(Fcb.Send.Window, "abcdefgh", 8) && Sent == 1);
    Iosb.Information = 999;
    HOST_CHECK(!Write(&Fcb, &Request, &Iosb));

    CompleteSend();
    HOST_CHECK(Sent == 2 && WireBytes == 4 && !memcmp(Wire, "efgh", 4) && Fcb.Send.BytesUsed == 4);
    CompleteSend();
    HOST_CHECK(Sent == 2 && !Fcb.SendIrp.InFlightRequest && !Fcb.Send.BytesUsed);

    REJECT(Fcb.SendClosed, TRUE);
    REJECT(Fcb.CleanedUp, TRUE);
    InsertTailList(&Fcb.PendingIrpList[FUNCTION_SEND], &Queued);
    HOST_CHECK(!Write(&Fcb, &Request, &Iosb));
    RemoveEntryList(&Queued);
    Fcb.PollStatus[FD_CLOSE_BIT] = STATUS_CONNECTION_RESET;
    REJECT(Fcb.PollState, AFD_EVENT_ABORT);
    REJECT(Fcb.Flags, AFD_ENDPOINT_CONNECTIONLESS);
    REJECT(Request.TdiFlags, 0x20);
    REJECT(Request.AfdFlags, AFD_OVERLAPPED);
    REJECT(Data.len, 9);
    HOST_CHECK(!Write(&Fcb, &Request, &Iosb));
    Data.len = 4;
    REJECT(Request.BufferCount, 2);
    HOST_CHECK(!Write(&Fcb, &Request, &Iosb));
    Request.BufferCount = 1;
    HOST_CHECK(!Fcb.Send.BytesUsed && Iosb.Information == 999 && Sent == 2);

    Fail = TRUE;
    HOST_CHECK(Write(&Fcb, &Request, &Iosb));
    HOST_CHECK(Sent == 3 && !Fcb.Send.BytesUsed && !Fcb.SendIrp.InFlightRequest);
    HOST_CHECK(Iosb.Status == STATUS_CONNECTION_RESET && Iosb.Information == 0);
    HOST_CHECK((Fcb.PollState & AFD_EVENT_ABORT) && Fcb.PollStatus[FD_CLOSE_BIT] == STATUS_CONNECTION_RESET);
    AfdFreeWindow(Fcb.Send.Window);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
