/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The flags of an xHCI transfer keep what another processor changes once the transfer is on its endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbxhci/usbxhci.h"
#include <hostatomic.h>

static PKSPIN_LOCK WatchedLock;
static VOID (*Unlocked)(VOID);

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL Irql)
{
    VOID (*Hook)(VOID) = Unlocked;

    *SpinLock = 0;
    KeLowerIrql(Irql);
    if (SpinLock == WatchedLock && Hook)
    {
        Unlocked = NULL;
        Hook();
    }
}

#include "drivers/usb/usbxhci/usbxhci.c"
#include <hostrt.h>

#define SLOT 1
#define ENDPOINT 1
#define FIRST_TRB 0x200000000ULL
#define STATUS_TRB (FIRST_TRB + 2 * sizeof(XHCI_TRB))

static XHCI_EXTENSION Extension;
static XHCI_ENDPOINT Endpoint;
static XHCI_TRANSFER Transfer;

/* An endpoint reset on another processor finishes the transfer as soon as it can find it */
static VOID CompleteOnOtherProcessor(VOID)
{
    HOST_CHECK(Endpoint.ActiveTransfer == &Transfer);
    InterlockedOr(&Transfer.Flags, XHCI_TRANSFER_FLAG_COMPLETED);
}

int main(void)
{
    static USBPORT_TRANSFER_PARAMETERS Parameters;
    static XHCI_TRB Ring[8];
    XHCI_TRB Event = { 0 };

    Extension.MaxSlots = SLOT;
    Extension.DeviceSlots[SLOT].SlotId = SLOT;
    Extension.DeviceSlots[SLOT].InUse = TRUE;
    Extension.DeviceSlots[SLOT].Addressed = TRUE;
    Extension.DeviceSlots[SLOT].EndpointTable[ENDPOINT] = &Endpoint;
    KeInitializeSpinLock(&Extension.DeferredTransferLock);
    InitializeListHead(&Extension.DeferredTransferList);
    KeInitializeSpinLock(&Endpoint.Lock);
    InitializeListHead(&Endpoint.ActiveTransferList);
    Endpoint.Slot = &Extension.DeviceSlots[SLOT];
    Endpoint.SlotId = SLOT;
    Endpoint.EndpointId = ENDPOINT;
    Endpoint.TransferRing.Base = Ring;
    Endpoint.Closing = TRUE;
    Endpoint.EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_CONTROL;
    InitializeListHead(&Transfer.EndpointListEntry);
    InitializeListHead(&Transfer.ListEntry);

    Parameters.SetupPacket.bRequest = USB_REQUEST_SET_ADDRESS;
    Parameters.SetupPacket.wValue.W = 5;
    Transfer.TransferParameters = &Parameters;
    Transfer.Endpoint = &Endpoint;
    HostIrql = DISPATCH_LEVEL;
    HostAtomicWatch(&Transfer.Flags);
    WatchedLock = &Endpoint.Lock;
    Unlocked = CompleteOnOtherProcessor;
    HOST_CHECK(XHCI_SubmitControlTransfer(&Extension, &Endpoint, &Transfer) == MP_STATUS_FAILURE);
    HOST_CHECK(Unlocked == NULL);
    HOST_CHECK_MSG(Transfer.Flags == (XHCI_TRANSFER_FLAG_COMPLETED | XHCI_TRANSFER_FLAG_SET_ADDRESS),
                   "the submission lost the completion of another processor: flags 0x%X", (unsigned)Transfer.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "the submission wrote the whole flags word of a transfer others can find");

    RtlZeroMemory(&Transfer, sizeof(Transfer));
    Parameters.SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    Parameters.TransferBufferLength = 64;
    Transfer.TransferParameters = &Parameters;
    Transfer.Endpoint = &Endpoint;
    Transfer.IsControl = TRUE;
    Transfer.RequestedLength = 64;
    Transfer.TdFirstTrbPointer = FIRST_TRB;
    Transfer.CompletionTrbPointer = STATUS_TRB;
    InitializeListHead(&Endpoint.ActiveTransferList);
    InsertTailList(&Endpoint.ActiveTransferList, &Transfer.EndpointListEntry);
    Endpoint.ActiveTransfer = &Transfer;
    HostAtomicWatch(&Transfer.Flags);
    Event.Parameter1 = (ULONG)(FIRST_TRB + sizeof(XHCI_TRB));
    Event.Parameter2 = (ULONG)(FIRST_TRB >> 32);
    Event.Status = (XHCI_COMPLETION_SHORT_PACKET << 24) | 46;
    Event.Control = (SLOT << 24) | (ENDPOINT << 16);
    XHCI_HandleTransferEvent(&Extension, &Event, TRUE, NULL);
    HOST_CHECK_MSG(Transfer.Flags == XHCI_TRANSFER_FLAG_DATA_STAGE_DONE, "the data stage left the flags at 0x%X",
                   (unsigned)Transfer.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "the data stage wrote the whole flags word, over the change of another processor");
    return HOST_CHECK_DONE();
}
