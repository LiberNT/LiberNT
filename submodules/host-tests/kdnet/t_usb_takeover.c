/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The USB network debugger keeps receiving after the system took the controller over
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/kdnet/kd_usbnet/xhci.c"
#include "drivers/base/kdnet/kd_usbnet/xhcidev.c"
#include "drivers/base/kdnet/kd_usbnet/proto.c"
#include "drivers/base/kdnet/kd_usbnet/usb.c"
#include "drivers/base/kdnet/kd_usbnet/usbnet.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

#define SLOT        1
#define PORT        1
#define DCI_OUT     4
#define DCI_IN      5
#define FRAME       60

static USBNET_ADAPTER Adapter;
static KDNET_SHARED_DATA KdNet;
static UCHAR LinkState;
static DECLSPEC_ALIGN(64) UCHAR Registers[0x4000];
static DECLSPEC_ALIGN(64) UCHAR Contexts[32 * 32];
static DECLSPEC_ALIGN(64) ULONG Rings[2][USBNET_RING_TRBS * 4], Events[USBNET_RING_TRBS * 4];
static DECLSPEC_ALIGN(64) UCHAR Receive[USBNET_RX_SIZE], Transmit[USBNET_TX_COUNT * PAGE_SIZE];
static ULONG Posted;

static PHYSICAL_ADDRESS NTAPI Physical(PVOID Address)
{
    PHYSICAL_ADDRESS Result;

    Result.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Result;
}

static ULONG NTAPI ReadRegister(PULONG Register) { return *(volatile ULONG *)Register; }
static VOID NTAPI WriteRegister(PULONG Register, ULONG Value) { *(volatile ULONG *)Register = Value; }
static VOID NTAPI Stall(ULONG Microseconds) { }

static KDNET_EXTENSIBILITY_IMPORTS Imports =
{
    .GetPhysicalAddress = Physical,
    .ReadRegisterULong = ReadRegister,
    .WriteRegisterULong = WriteRegister,
    .StallExecutionProcessor = Stall
};
PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports = &Imports;

static VOID Post(ULONG64 Trb, UCHAR Code, ULONG Dci, ULONG Residual)
{
    PULONG Event = Events + Posted++ * 4;

    Event[0] = (ULONG)Trb;
    Event[1] = (ULONG)(Trb >> 32);
    Event[2] = Residual | ((ULONG)Code << TRB_CODE_SHIFT);
    Event[3] = (SLOT << TRB_SLOT_SHIFT) | (Dci << TRB_ENDPOINT_SHIFT) | (TRB_TRANSFER_EVENT << TRB_TYPE_SHIFT) | TRB_CYCLE;
}

/* What the controller shows of an endpoint: its state and the transfer it goes on with */
static VOID Show(ULONG Dci, ULONG State, ULONG64 Dequeue)
{
    PULONG Context = (PULONG)(Contexts + Dci * 32);

    Context[0] = State;
    Context[2] = (ULONG)Dequeue | TRB_CYCLE;
    Context[3] = (ULONG)(Dequeue >> 32);
}

static VOID Start(VOID)
{
    PUCHAR Port;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(Rings, sizeof(Rings));
    RtlZeroMemory(Events, sizeof(Events));
    Posted = 0;
    KdNet.LinkState = &LinkState;
    Adapter.KdNet = &KdNet;
    Adapter.Operational = Registers;
    Adapter.Runtime = Registers + 0x2000;
    Adapter.Doorbells = Registers + 0x3000;
    Adapter.ContextSize = 32;
    Adapter.Device = &Adapter.Devices[0];
    Adapter.Device->Slot = SLOT;
    Adapter.Device->Port = PORT;
    Adapter.Device->Context = Contexts;
    Adapter.Share.Port = PORT;
    Adapter.Function.Protocol = UsbNetEcm;
    Adapter.BulkIn.Dci = DCI_IN;
    Adapter.BulkIn.MaxPacket = 512;
    Adapter.BulkIn.Ring.Trbs = Rings[0];
    Adapter.BulkIn.Ring.Physical = (ULONG64)(ULONG_PTR)Rings[0];
    Adapter.BulkIn.Ring.Cycle = TRB_CYCLE;
    Adapter.BulkOut.Dci = DCI_OUT;
    Adapter.BulkOut.MaxPacket = 512;
    Adapter.BulkOut.Ring.Trbs = Rings[1];
    Adapter.BulkOut.Ring.Physical = (ULONG64)(ULONG_PTR)Rings[1];
    Adapter.BulkOut.Ring.Cycle = TRB_CYCLE;
    Adapter.SharedEvents = Events;
    Adapter.SharedEventsPhysical = (ULONG64)(ULONG_PTR)Events;
    Adapter.SharedEventCycle = TRB_CYCLE;
    Adapter.RxBuffer = Receive;
    Adapter.TxBuffers = Transmit;
    Adapter.Running = Adapter.Shared = Adapter.LinkUp = Adapter.Carrier = TRUE;
    LinkState = 1;
    Port = Registers + XHCI_OP_PORTSC(PORT);
    *(PULONG)Port = XHCI_PORT_ENABLED;
}

static BOOLEAN Frame(VOID)
{
    ULONG Handle, Length;
    PVOID Packet;

    if (!NT_SUCCESS(UsbNetGetRxPacket(&Adapter, &Handle, &Packet, &Length)))
        return FALSE;

    CHECK(Packet == Receive && Length == FRAME);
    UsbNetReleaseRxPacket(&Adapter, Handle);
    return TRUE;
}

int main(void)
{
    ULONG64 First, Second;

    /* The stopped transfer is still the next one: it goes on by itself, and is not queued twice */
    Start();
    CHECK(!Frame());
    First = Adapter.BulkIn.FirstTrb;
    Post(First, XHCI_CC_STOPPED, DCI_IN, USBNET_RX_SIZE);
    Show(DCI_IN, EP_STATE_RUNNING, First);
    CHECK(!Frame() && !Frame() && Adapter.BulkIn.FirstTrb == First);
    Post(First, XHCI_CC_SHORT_PACKET, DCI_IN, USBNET_RX_SIZE - FRAME);
    CHECK(Frame());

    /* The controller has gone past it: no transfer waits for the network until it is queued again */
    Start();
    CHECK(!Frame());
    First = Adapter.BulkIn.FirstTrb;
    Post(First, XHCI_CC_STOPPED, DCI_IN, USBNET_RX_SIZE);
    Show(DCI_IN, EP_STATE_STOPPED, First + USBNET_TRB_SIZE);
    CHECK(!Frame() && Adapter.BulkIn.FirstTrb == First);
    Show(DCI_IN, EP_STATE_RUNNING, First + USBNET_TRB_SIZE);
    CHECK(!Frame() && !Frame());
    Second = Adapter.BulkIn.FirstTrb;
    CHECK(Second == First + USBNET_TRB_SIZE && LinkState && Adapter.LinkUp);
    Post(Second, XHCI_CC_SHORT_PACKET, DCI_IN, USBNET_RX_SIZE - FRAME);
    CHECK(Frame());

    /* It finished while the endpoint started again */
    Start();
    CHECK(!Frame());
    First = Adapter.BulkIn.FirstTrb;
    Post(First, XHCI_CC_STOPPED, DCI_IN, USBNET_RX_SIZE);
    Post(First, XHCI_CC_SHORT_PACKET, DCI_IN, USBNET_RX_SIZE - FRAME);
    Show(DCI_IN, EP_STATE_RUNNING, First + USBNET_TRB_SIZE);
    CHECK(Frame());

    /* A frame that was being sent is lost, the network is not */
    Start();
    Show(DCI_OUT, EP_STATE_RUNNING, (ULONG64)(ULONG_PTR)Rings[1] + USBNET_TRB_SIZE);
    Post((ULONG64)(ULONG_PTR)Rings[1], XHCI_CC_STOPPED, DCI_OUT, FRAME);
    CHECK(!NT_SUCCESS(UsbNetSendTxPacket(&Adapter, TRANSMIT_HANDLE, FRAME)));
    CHECK(Adapter.LinkUp && LinkState);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
