/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The port driver is asked to come for every DWC2 transfer that ends, wherever the miniport notices it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbdwc2/usbdwc2.c"
#include <hostrt.h>

#define SECOND 10000000ULL

static union { ULONG Values[0x400]; UCHAR Bytes[0x1000]; } Registers;
static DWC2_EXTENSION Extension;
static DWC2_ENDPOINT Endpoint;
static DWC2_TRANSFER Transfer;
static USBPORT_TRANSFER_PARAMETERS Parameters;
static USBPORT_SCATTER_GATHER_LIST SgList;
static UCHAR Buffer[0x4000];
static ULONG Notified, SoftInterrupts, Completed;
static USBD_STATUS CompletedStatus;

#define REGISTER(Offset) Registers.Values[(Offset) / sizeof(ULONG)]

static ULONG NTAPI InvalidateEndpoint(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    HOST_CHECK(MiniPortExtension == &Extension && MiniPortEndpoint == &Endpoint);
    Notified++;
    return 0;
}

static ULONG NTAPI InvalidateController(PVOID MiniPortExtension, ULONG Type)
{
    if (Type == USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT)
        SoftInterrupts++;
    return 0;
}

static ULONG NTAPI InvalidateRootHub(PVOID MiniPortExtension)
{
    return 0;
}

static VOID NTAPI CompleteTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID TransferParameters, USBD_STATUS Status,
                                   ULONG Length)
{
    Completed++;
    CompletedStatus = Status;
}

/* A bulk transfer to a high speed device is on channel 0 */
static VOID Start(VOID)
{
    USBPORT_ENDPOINT_PROPERTIES Properties = {0};

    memset(&Registers, 0, sizeof(Registers));
    memset(&Extension, 0, sizeof(Extension));
    memset(&Transfer, 0, sizeof(Transfer));
    HostSetInterruptTime(100 * SECOND);
    Dwc2RegPacket.UsbPortInvalidateEndpoint = (PVOID)InvalidateEndpoint;
    Dwc2RegPacket.UsbPortInvalidateController = (PVOID)InvalidateController;
    Dwc2RegPacket.UsbPortInvalidateRootHub = (PVOID)InvalidateRootHub;
    Dwc2RegPacket.UsbPortCompleteTransfer = (PVOID)CompleteTransfer;
    Extension.Registers = Registers.Bytes;
    Extension.RegisterLength = sizeof(Registers);
    Extension.NumberOfChannels = 1;
    Extension.Started = TRUE;
    KeInitializeSpinLock(&Extension.Lock);
    KeInitializeSpinLock(&Extension.RetryTimerLock);
    KeInitializeTimerEx(&Extension.RetryTimer, NotificationTimer);
    KeInitializeDpc(&Extension.RetryTimerDpc, Dwc2RetryTimerDpc, &Extension);
    KeInitializeEvent(&Extension.RetryTimerDpcEvent, NotificationEvent, TRUE);
    InitializeListHead(&Extension.EndpointList);

    Properties.TransferType = USBPORT_TRANSFER_TYPE_BULK;
    Properties.DeviceSpeed = UsbHighSpeed;
    Properties.DeviceAddress = 3;
    Properties.EndpointAddress = 1;
    Properties.MaxPacketSize = 512;
    Properties.TtHubAddr = (USHORT)-1;
    Properties.BufferVA = (ULONG_PTR)Buffer;
    Properties.BufferPA = 0x100000;
    Properties.BufferLength = sizeof(Buffer);
    HOST_CHECK(Dwc2OpenEndpoint(&Extension, &Properties, &Endpoint) == MP_STATUS_SUCCESS);
    Dwc2SetEndpointState(&Extension, &Endpoint, USBPORT_ENDPOINT_ACTIVE);

    memset(&Parameters, 0, sizeof(Parameters));
    memset(&SgList, 0, sizeof(SgList));
    HOST_CHECK(Dwc2SubmitTransfer(&Extension, &Endpoint, &Parameters, &Transfer, &SgList) == MP_STATUS_SUCCESS);
    HOST_CHECK(Transfer.Channel == 0 && !Transfer.Done && (REGISTER(DWC2_HCCHAR(0)) & DWC2_HCCHAR_CHENA));
    REGISTER(DWC2_HCINT(0)) = 0;
    Notified = SoftInterrupts = Completed = 0;
}

/* The controller has ended the transfer and halted the channel */
static VOID EndTransfer(ULONG Status)
{
    REGISTER(DWC2_HCCHAR(0)) &= ~DWC2_HCCHAR_CHENA;
    REGISTER(DWC2_HCTSIZ(0)) = 0;
    REGISTER(DWC2_HCINT(0)) = DWC2_HCINT_CHHLTD | Status;
    Extension.PendingChannelInterrupts = 1;
}

static VOID CheckDone(USBD_STATUS Status, BOOLEAN IsVisited, const char *Name)
{
    HOST_CHECK_MSG(Transfer.Done && Transfer.Channel == DWC2_INVALID_CHANNEL && Notified == 1, "%s: the transfer has not ended, %u",
                   Name, (unsigned)Notified);
    HOST_CHECK_MSG(IsVisited ? !SoftInterrupts : SoftInterrupts != 0, "%s: %u soft interrupts were requested", Name,
                   (unsigned)SoftInterrupts);
    Dwc2PollEndpoint(&Extension, &Endpoint);
    HOST_CHECK_MSG(Completed == 1 && CompletedStatus == Status, "%s: status 0x%x", Name, (unsigned)CompletedStatus);
}

int main(void)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    /* The port driver visits its endpoints after the interrupt's call */
    Start();
    EndTransfer(DWC2_HCINT_XFERCOMPL);
    Dwc2InterruptDpc(&Extension, FALSE);
    CheckDone(USBD_STATUS_SUCCESS, TRUE, "an interrupt");

    /* It does not after these two */
    Start();
    EndTransfer(DWC2_HCINT_STALL);
    Dwc2PollController(&Extension);
    CheckDone(USBD_STATUS_STALL_PID, FALSE, "a polled controller");

    Start();
    HostSetInterruptTime(103 * SECOND);
    Dwc2CheckController(&Extension);
    CheckDone(USBD_STATUS_DEV_NOT_RESPONDING, FALSE, "a channel without any activity");

    /* The last interrupt changes nothing for a later call */
    Start();
    EndTransfer(DWC2_HCINT_XFERCOMPL);
    Dwc2InterruptDpc(&Extension, FALSE);
    CheckDone(USBD_STATUS_SUCCESS, TRUE, "an interrupt before a poll");
    HOST_CHECK(Dwc2SubmitTransfer(&Extension, &Endpoint, &Parameters, &Transfer, &SgList) == MP_STATUS_SUCCESS);
    Notified = SoftInterrupts = Completed = 0;
    EndTransfer(DWC2_HCINT_XFERCOMPL);
    Dwc2PollController(&Extension);
    CheckDone(USBD_STATUS_SUCCESS, FALSE, "a poll after an interrupt");

    KeLowerIrql(OldIrql);
    return HOST_CHECK_DONE();
}
