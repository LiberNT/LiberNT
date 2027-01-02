/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DC21x4 adapter ends a power request when its work is done, and asks only for the wake-up events it was told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_NETKVM_POWER
#include "drivers/network/dd/netkvm/Common/ParaNdis-Oid.c"
#include "drivers/network/dd/netkvm/ndis6/ParaNdis6-Oid.c"
#include <hostrt.h>

#define MINIPORT ((NDIS_HANDLE)(ULONG_PTR)0x4000)
#define WORK_ITEM ((NDIS_HANDLE)(ULONG_PTR)0x3000)

static PARANDIS_ADAPTER Adapter;
static NDIS_OID_REQUEST Request;
static NDIS_IO_WORKITEM_ROUTINE Worker;
static PVOID WorkerContext;
static BOOLEAN Declared;
static NDIS_PNP_CAPABILITIES Capabilities;
static ULONG PowerOffs, PowerOns, Completions, WorkItems, Blocks;
static NDIS_STATUS PowerOnStatus, CompletionStatus;

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE Miniport, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_PNP_CAPABILITIES Given = Attributes->GeneralAttributes.PowerManagementCapabilities;

    HOST_CHECK(Miniport == MINIPORT);
    HOST_CHECK(Attributes->GeneralAttributes.Header.Type == NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES);
    Declared = Given != NULL;
    if (Given != NULL)
        Capabilities = *Given;
    return NDIS_STATUS_SUCCESS;
}

NDIS_HANDLE NTAPI NdisAllocateIoWorkItem(NDIS_HANDLE Miniport)
{
    HOST_CHECK(Miniport == MINIPORT);
    WorkItems++;
    return WORK_ITEM;
}

VOID NTAPI NdisFreeIoWorkItem(NDIS_HANDLE WorkItem)
{
    HOST_CHECK(WorkItem == WORK_ITEM && WorkItems == 1);
    WorkItems--;
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE WorkItem, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(WorkItem == WORK_ITEM && Worker == NULL);
    Worker = Routine;
    WorkerContext = Context;
}

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE Miniport, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(Miniport == MINIPORT && OidRequest == &Request);
    Completions++;
    CompletionStatus = Status;
}

PVOID ParaNdis_AllocateMemory(PARANDIS_ADAPTER *Context, ULONG Size)
{
    HOST_CHECK(Context == &Adapter);
    Blocks++;
    return calloc(1, Size);
}

VOID NTAPI NdisFreeMemory(PVOID Block, UINT Size, UINT Flags)
{
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Flags);
    Blocks--;
    free(Block);
}

VOID ParaNdis_PowerOff(PARANDIS_ADAPTER *Context)
{
    HOST_CHECK(Context == &Adapter && Completions == 0);
    PowerOffs++;
}

NDIS_STATUS ParaNdis_PowerOn(PARANDIS_ADAPTER *Context)
{
    HOST_CHECK(Context == &Adapter && Completions == 0);
    PowerOns++;
    return PowerOnStatus;
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State, NDIS_STATUS Expected)
{
    NDIS_STATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    PowerOffs = PowerOns = Completions = 0;
    PowerOnStatus = Expected;
    Worker = NULL;
    Status = ParaNdis6_OidRequest(&Adapter, &Request);
    HOST_CHECK_MSG(Status == NDIS_STATUS_PENDING, "D%d: 0x%lx", State - NdisDeviceStateD0, (unsigned long)Status);
    HOST_CHECK(Worker != NULL && Completions == 0 && PowerOffs + PowerOns == 0);
    if (Worker != NULL)
        Worker(WorkerContext, WORK_ITEM);
    HOST_CHECK(PowerOffs == (State != NdisDeviceStateD0) && PowerOns == (State == NdisDeviceStateD0));
    HOST_CHECK(Completions == 1 && CompletionStatus == Expected);
    HOST_CHECK(Adapter.PendingOidRequest == NULL && WorkItems == 0 && Blocks == 0);
}

/* NDIS stops an adapter for sleep, and with it every connection, unless the driver says that it handles the power itself */
int main(void)
{
    Adapter.MiniportHandle = MINIPORT;
    HOST_CHECK(ParaNdis6_SetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared, "the driver does not declare that it handles power requests");
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinMagicPacketWakeUp == NdisDeviceStateUnspecified);
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinLinkChangeWakeUp == NdisDeviceStateUnspecified);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_HARD_ERRORS);
    return HOST_CHECK_DONE();
}
#elif defined(TEST_BASICNET_POWER)
#include "drivers/network/dd/basicnet/basicnet.c"
#include <hostrt.h>

#define MINIPORT ((NDIS_HANDLE)(ULONG_PTR)0x4000)

const BASICNET_PLATFORM BasicNetPlatform;
static BASICNET_ADAPTER Adapter;
static NET_BUFFER_LIST ReceiveList;
static ULONG Memory[16];
static BOOLEAN On, Declared;
static NDIS_PM_CAPABILITIES Capabilities;
static ULONG Starts, Stops, Timers;
static NTSTATUS StartStatus;

VOID BasicNetPlatformInitialize(VOID) { }
VOID BasicNetPlatformService(VOID) { }
VOID BasicNetPlatformReset(PBASICNET_ADAPTER Reset) { HOST_CHECK(Reset == &Adapter && !On); }
VOID NTAPI KeFlushQueuedDpcs(VOID) { HOST_CHECK(On); }
BOOLEAN NTAPI ExSetTimer(PEX_TIMER Timer, LONGLONG DueTime, LONGLONG Period, PEXT_SET_PARAMETERS Parameters)
{
    HOST_CHECK(DueTime < 0 && Period == 0 && Parameters == NULL);
    Timers++;
    return FALSE;
}

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE Miniport, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General = &Attributes->GeneralAttributes;

    HOST_CHECK(Miniport == MINIPORT && General->Header.Type == NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES);
    Declared = General->Header.Revision >= NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->Header.Size >= NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->PowerManagementCapabilitiesEx != NULL;
    if (Declared)
        Capabilities = *General->PowerManagementCapabilitiesEx;
    return NDIS_STATUS_SUCCESS;
}

static NTSTATUS NTAPI StartNic(PKDNET_SHARED_DATA Shared)
{
    HOST_CHECK(Shared == &Adapter.Shared && Shared->Hardware == Memory && !On);
    Starts++;
    On = NT_SUCCESS(StartStatus);
    return StartStatus;
}

static VOID NTAPI StopNic(PVOID Hardware)
{
    HOST_CHECK(Hardware == Memory && On);
    Stops++;
    On = FALSE;
}

static NTSTATUS NTAPI ReceiveNic(PVOID Hardware, PULONG Handle, PVOID *Packet, PULONG Length)
{
    HOST_CHECK_MSG(Hardware == Memory && On, "a card without power is asked for frames");
    return STATUS_IO_TIMEOUT;
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State, NDIS_STATUS Expected)
{
    NDIS_OID_REQUEST Request;
    KIRQL Irql;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    HOST_CHECK(BasicNetOidRequest(&Adapter, &Request) == Expected);
    HOST_CHECK(Adapter.Running == On && On == (State == NdisDeviceStateD0 && Expected == NDIS_STATUS_SUCCESS));
    Timers = 0;
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    BasicNetPoll(NULL, &Adapter);
    KeLowerIrql(Irql);
    HOST_CHECK(Timers == 1);
}

/* NDIS stops an adapter for sleep, and with it every connection, unless the driver says that it handles the power itself */
int main(void)
{
    Adapter.MiniportHandle = MINIPORT;
    Adapter.Memory = Memory;
    Adapter.ReceiveList = &ReceiveList;
    Adapter.Nic.KdInitializeController = StartNic;
    Adapter.Nic.KdShutdownController = StopNic;
    Adapter.Nic.KdGetRxPacket = ReceiveNic;
    Adapter.LinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    Adapter.ConnectState = MediaConnectStateDisconnected;
    HOST_CHECK(BasicNetStart(&Adapter) == STATUS_SUCCESS && Starts == 1);
    HOST_CHECK(BasicNetSetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared, "the driver does not declare that it handles power requests");
    if (Declared)
    {
        HOST_CHECK(Capabilities.Header.Type == NDIS_OBJECT_TYPE_DEFAULT && Capabilities.Header.Revision == NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Header.Size == NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Flags == 0 && Capabilities.SupportedWoLPacketPatterns == 0 && Capabilities.SupportedProtocolOffloads == 0);
        HOST_CHECK(Capabilities.MinMagicPacketWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinLinkChangeWakeUp == NdisDeviceStateUnspecified);
    }
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    HOST_CHECK(Stops == 1 && Starts == 1);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_SUCCESS);
    HOST_CHECK(Stops == 1 && Starts == 2);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    StartStatus = STATUS_IO_TIMEOUT;
    SetPower(NdisDeviceStateD0, NDIS_STATUS_HARD_ERRORS);
    HOST_CHECK(Stops == 2 && Starts == 3);
    return HOST_CHECK_DONE();
}
#elif defined(TEST_VMXNET3_POWER)
#include "drivers/network/dd/vmxnet3/vmx3.h"
#include <hostrt.h>

static ULONG ReadDevice(volatile ULONG *Register);
static VOID WriteDevice(volatile ULONG *Register, ULONG Value);
static VOID AcquireLock(PNDIS_SPIN_LOCK Lock);

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#undef NdisAcquireSpinLock
#define NdisAcquireSpinLock(Lock) AcquireLock(Lock)
#define READ_REGISTER_ULONG(Register) ReadDevice(Register)
#define WRITE_REGISTER_ULONG(Register, Value) WriteDevice(Register, Value)
#include "drivers/network/dd/vmxnet3/vmx3.c"

#define MINIPORT ((NDIS_HANDLE)(ULONG_PTR)0x4000)
#define INTERRUPT ((NDIS_HANDLE)(ULONG_PTR)0x5000)

static VMX3_ADAPTER Adapter;
static DECLSPEC_ALIGN(512) UCHAR Dma[VMX3_DMA_LENGTH];
static UCHAR Pt[0x1000], Vd[0x100], TxData[VMX3_TX_RING_SIZE][VMX3_BUFFER_SIZE], RxData[VMX3_RX_RING_SIZE][VMX3_BUFFER_SIZE];
static NET_BUFFER_LIST RxLists[VMX3_RX_RING_SIZE];
static NET_BUFFER RxBuffers[VMX3_RX_RING_SIZE];
static MDL RxMdls[VMX3_RX_RING_SIZE];

/* The device. A reset takes the queues and the masks, a low-power state also the chosen revision */
static BOOLEAN Power, Active, Selected, Masked, DpcQueued, Synchronized;
static ULONG LowAddress, HighAddress, Answer, Mode, Link, Refusals, Activations, Resets, Untimely;
static ULONG Received, Sent, RxProducer, TxProducer;
static ULONG Indicated, Completed, LinkReports, Flushes;
static NDIS_STATUS SendStatus;
static BOOLEAN Declared;
static NDIS_PM_CAPABILITIES Capabilities;

static VOID ResetDevice(VOID)
{
    Active = FALSE;
    Masked = TRUE;
    LowAddress = HighAddress = Answer = Mode = Received = Sent = RxProducer = TxProducer = 0;
}

static BOOLEAN HasPower(VOID)
{
    if (!Power)
        Untimely++;
    return Power;
}

static ULONG ReadDevice(volatile ULONG *Register)
{
    ULONG Offset = (ULONG)((PUCHAR)Register - Vd);

    if (!HasPower())
        return MAXULONG;
    if (Offset == VMX3_VD_VRRS || Offset == VMX3_VD_UVRS)
        return 1;
    if (Offset == VMX3_VD_CMD)
        return Answer;
    if (Offset == VMX3_VD_MACL)
        return 0x563412;
    return 0;
}

static VOID Command(ULONG Value)
{
    PVMX3_SHARED Shared = (PVMX3_SHARED)(((ULONG64)HighAddress << 32) | LowAddress);

    Answer = 0;
    switch (Value)
    {
        case VMX3_CMD_RESET_DEV:
            Resets++;
            ResetDevice();
            break;
        case VMX3_CMD_QUIESCE_DEV:
            Active = FALSE;
            break;
        case VMX3_CMD_ACTIVATE_DEV:
            HOST_CHECK(Selected && !Active && Shared == (PVMX3_SHARED)(Dma + VMX3_DMA_SHARED));
            HOST_CHECK(Shared && Shared->Magic == VMX3_SHARED_MAGIC && (Shared->IntrCtrl & VMX3_IC_DISABLE_ALL));
            Activations++;
            HOST_CHECK(!Adapter.Activated);
            Vmx3CompleteTransmits(&Adapter);
            Answer = Refusals ? 1 : 0;
            Active = !Refusals;
            Mode = Shared ? Shared->RxMode : 0;
            break;
        case VMX3_CMD_UPDATE_RX_MODE:
            Mode = Adapter.Shared->RxMode;
            break;
        case VMX3_CMD_GET_LINK:
            Answer = Link;
            break;
    }
}

static VOID WriteDevice(volatile ULONG *Register, ULONG Value)
{
    PUCHAR Address = (PUCHAR)Register;

    if (!HasPower())
        return;
    if (Address == Pt + VMX3_PT_IMR)
        Masked = (BOOLEAN)(Value & 1);
    else if (Address == Pt + VMX3_PT_RXPROD)
    {
        HOST_CHECK(Active);
        RxProducer = Value;
    }
    else if (Address == Pt + VMX3_PT_TXPROD)
    {
        HOST_CHECK(Active);
        TxProducer = Value;
    }
    else if (Address == Vd + VMX3_VD_VRRS)
        Selected = TRUE;
    else if (Address == Vd + VMX3_VD_DSAL)
        LowAddress = Value;
    else if (Address == Vd + VMX3_VD_DSAH)
        HighAddress = Value;
    else if (Address == Vd + VMX3_VD_CMD)
        Command(Value);
}

static VOID DeviceReceive(VOID)
{
    PVMX3_RX_COMP Completion = &Adapter.RxComp[Received % VMX3_RX_RING_SIZE];
    PVMX3_RX_DESC Descriptor = &Adapter.RxRing[Received % VMX3_RX_RING_SIZE];
    ULONG Generation = ((Received / VMX3_RX_RING_SIZE) & 1) ? 0 : VMX3_RXD_GEN;

    HOST_CHECK(Active && (Descriptor->Flags & VMX3_RXD_GEN) == Generation);
    Completion->Index = (Received % VMX3_RX_RING_SIZE) | VMX3_RXCD_SOP | VMX3_RXCD_EOP;
    Completion->Length = 60;
    Completion->Flags = Generation;
    Received++;
}

static ULONG DeviceTransmit(VOID)
{
    ULONG Count = 0;

    while (Active && Sent % VMX3_TX_RING_SIZE != TxProducer)
    {
        ULONG Generation = ((Sent / VMX3_TX_RING_SIZE) & 1) ? 0 : VMX3_TXCD_GEN;

        HOST_CHECK(((Adapter.TxRing[Sent % VMX3_TX_RING_SIZE].Flags[0] & VMX3_TXD_GEN) != 0) == (Generation != 0));
        Adapter.TxComp[Sent % VMX3_TX_RING_SIZE].Flags = Generation;
        Sent++;
        Count++;
    }
    return Count;
}

BOOLEAN NTAPI NdisMSynchronizeWithInterruptEx(NDIS_HANDLE Handle, ULONG MessageId, MINIPORT_SYNCHRONIZE_INTERRUPT_HANDLER Function, PVOID Context)
{
    HOST_CHECK(Handle == INTERRUPT && Power);
    Synchronized = TRUE;
    return Function(Context);
}

static VOID RunDpc(VOID)
{
    KIRQL Irql;

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    Vmx3InterruptDpc(&Adapter, NULL, NULL, NULL);
    KeLowerIrql(Irql);
}

/* A DPC that was queued before the stop runs now. The interrupts have to stay off after it */
VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Power && Synchronized);
    Flushes++;
    if (DpcQueued)
        RunDpc();
    DpcQueued = FALSE;
    HOST_CHECK_MSG(Masked, "a late DPC turns the interrupts on again");
}

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE Miniport, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General = &Attributes->GeneralAttributes;

    HOST_CHECK(Miniport == MINIPORT && General->Header.Type == NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES);
    Declared = General->Header.Revision >= NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->Header.Size >= NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->PowerManagementCapabilitiesEx != NULL;
    if (Declared)
        Capabilities = *General->PowerManagementCapabilitiesEx;
    return NDIS_STATUS_SUCCESS;
}

VOID NTAPI NdisMIndicateReceiveNetBufferLists(NDIS_HANDLE Miniport, PNET_BUFFER_LIST Lists, NDIS_PORT_NUMBER Port, ULONG Count, ULONG Flags)
{
    HOST_CHECK(Miniport == MINIPORT && Lists != NULL && (Flags & NDIS_RECEIVE_FLAGS_RESOURCES));
    Indicated += Count;
}

VOID NTAPI NdisMSendNetBufferListsComplete(NDIS_HANDLE Miniport, PNET_BUFFER_LIST Lists, ULONG Flags)
{
    HOST_CHECK(Miniport == MINIPORT && NET_BUFFER_LIST_NEXT_NBL(Lists) == NULL);
    SendStatus = NET_BUFFER_LIST_STATUS(Lists);
    Completed++;
}

VOID NTAPI NdisMIndicateStatusEx(NDIS_HANDLE Miniport, PNDIS_STATUS_INDICATION Indication)
{
    HOST_CHECK(Miniport == MINIPORT && Indication->StatusCode == NDIS_STATUS_LINK_STATE);
    LinkReports++;
}

static NDIS_STATUS Set(NDIS_OID Oid, ULONG Value)
{
    NDIS_OID_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = Oid;
    Request.DATA.SET_INFORMATION.InformationBuffer = &Value;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(Value);
    return Vmx3OidRequest(&Adapter, &Request);
}

/* The bus takes the power after the driver's answer and gives it back before the next request */
static NDIS_STATUS SetPower(NDIS_DEVICE_POWER_STATE State)
{
    NDIS_STATUS Status;

    if (State == NdisDeviceStateD0)
        Power = TRUE;
    Synchronized = FALSE;
    Status = Set(OID_PNP_SET_POWER, State);
    if (State != NdisDeviceStateD0)
    {
        HOST_CHECK_MSG(!Active && Masked, "D%d: the device still runs", State - NdisDeviceStateD0);
        ResetDevice();
        Selected = FALSE;
        Power = State < NdisDeviceStateD3;
    }
    return Status;
}

/* The power goes away while another thread is about to take the lock */
static PNDIS_SPIN_LOCK SleepAtLock;
static ULONG SleepAtCount;

static VOID AcquireLock(PNDIS_SPIN_LOCK Lock)
{
    if (Lock == SleepAtLock && --SleepAtCount == 0)
    {
        SleepAtLock = NULL;
        SetPower(NdisDeviceStateD3);
        Untimely = 0;
    }
    KeAcquireSpinLock(&Lock->SpinLock, &Lock->OldIrql);
}

static NDIS_STATUS Send(VOID)
{
    static UCHAR Frame[60];
    NET_BUFFER_LIST List;
    NET_BUFFER Buffer;
    MDL Mdl;
    ULONG Before = Completed;

    RtlZeroMemory(&List, sizeof(List));
    RtlZeroMemory(&Buffer, sizeof(Buffer));
    RtlZeroMemory(&Mdl, sizeof(Mdl));
    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Mdl.MappedSystemVa = Frame;
    Mdl.ByteCount = sizeof(Frame);
    NET_BUFFER_CURRENT_MDL(&Buffer) = &Mdl;
    NET_BUFFER_DATA_LENGTH(&Buffer) = sizeof(Frame);
    NET_BUFFER_LIST_FIRST_NB(&List) = &Buffer;
    Vmx3SendNetBufferLists(&Adapter, &List, NDIS_DEFAULT_PORT_NUMBER, 0);
    HOST_CHECK(Completed == Before + 1);
    return SendStatus;
}

static VOID Traffic(ULONG Frames)
{
    ULONG i;

    for (i = 0; i < Frames; i++)
    {
        Indicated = 0;
        DeviceReceive();
        RunDpc();
        HOST_CHECK_MSG(Indicated == 1, "%lu frames arrived instead of one", (unsigned long)Indicated);
        HOST_CHECK(!Masked && Send() == NDIS_STATUS_SUCCESS && DeviceTransmit() == 1);
    }
}

static VOID Sleep(NDIS_DEVICE_POWER_STATE State, ULONG FramesBefore)
{
    ULONG Before;

    Traffic(FramesBefore);
    DeviceReceive();
    DpcQueued = TRUE;
    Before = Flushes;
    HOST_CHECK_MSG(SetPower(State) == NDIS_STATUS_SUCCESS, "D%d is refused", State - NdisDeviceStateD0);
    HOST_CHECK(Flushes == Before + 1);
    DpcQueued = FALSE;

    Untimely = 0;
    Before = LinkReports;
    HOST_CHECK(Send() == NDIS_STATUS_MEDIA_DISCONNECTED);
    HOST_CHECK(Set(OID_GEN_CURRENT_PACKET_FILTER, NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_BROADCAST) == NDIS_STATUS_SUCCESS);
    Vmx3CheckForHang(&Adapter);
    RunDpc();
    Vmx3Shutdown(&Adapter, NdisShutdownPowerOff);
    HOST_CHECK_MSG(!Untimely, "%lu register accesses without power", (unsigned long)Untimely);
    HOST_CHECK(LinkReports == Before);
    HOST_CHECK(SetPower(State) == NDIS_STATUS_SUCCESS);
}

/* NDIS stops an adapter for sleep, and with it every connection, unless the driver says that it handles the power itself */
int main(void)
{
    ULONG i, Before;

    Adapter.MiniportHandle = MINIPORT;
    Adapter.InterruptHandle = INTERRUPT;
    Adapter.Pt = Pt;
    Adapter.Vd = Vd;
    Adapter.Dma = Dma;
    Adapter.DmaPhysical.QuadPart = (LONG64)(ULONG_PTR)Dma;
    Adapter.TxRing = (PVMX3_TX_DESC)(Dma + VMX3_DMA_TX_RING);
    Adapter.TxComp = (PVMX3_TX_COMP)(Dma + VMX3_DMA_TX_COMP);
    Adapter.RxRing = (PVMX3_RX_DESC)(Dma + VMX3_DMA_RX_RING);
    Adapter.RxComp = (PVMX3_RX_COMP)(Dma + VMX3_DMA_RX_COMP);
    Adapter.Queues = (PVMX3_QUEUES)(Dma + VMX3_DMA_QUEUES);
    Adapter.Shared = (PVMX3_SHARED)(Dma + VMX3_DMA_SHARED);
    for (i = 0; i < VMX3_RX_RING_SIZE; i++)
    {
        Adapter.Tx[i].VirtualAddress = TxData[i];
        Adapter.Rx[i].Buffer.VirtualAddress = RxData[i];
        Adapter.Rx[i].Mdl = &RxMdls[i];
        Adapter.Rx[i].NetBufferList = &RxLists[i];
        NET_BUFFER_LIST_FIRST_NB(&RxLists[i]) = &RxBuffers[i];
    }
    NdisAllocateSpinLock(&Adapter.TxLock);
    NdisAllocateSpinLock(&Adapter.RxLock);
    NdisAllocateSpinLock(&Adapter.CommandLock);
    Power = TRUE;
    Link = (10000 << 16) | 1;
    ResetDevice();

    HOST_CHECK(Vmx3ProbeDevice(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Vmx3Activate(&Adapter) == NDIS_STATUS_SUCCESS && Activations == 1);
    Vmx3UpdateLink(&Adapter, FALSE);
    HOST_CHECK(Adapter.MediaConnectState == MediaConnectStateConnected && !LinkReports);
    HOST_CHECK(Vmx3SetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared, "the driver does not declare that it handles power requests");
    if (Declared)
    {
        HOST_CHECK(Capabilities.Header.Type == NDIS_OBJECT_TYPE_DEFAULT && Capabilities.Header.Revision == NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Header.Size == NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Flags == 0 && Capabilities.SupportedWoLPacketPatterns == 0 && Capabilities.SupportedProtocolOffloads == 0);
        HOST_CHECK(Capabilities.MinMagicPacketWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinLinkChangeWakeUp == NdisDeviceStateUnspecified);
    }
    Vmx3EnableInterrupts(&Adapter);
    HOST_CHECK(Set(OID_GEN_CURRENT_PACKET_FILTER, NDIS_PACKET_TYPE_DIRECTED) == NDIS_STATUS_SUCCESS && Mode == VMX3_RXM_UCAST);

    Sleep(NdisDeviceStateD3, 5);
    HOST_CHECK_MSG(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS, "D0 is refused");
    HOST_CHECK_MSG(Active && !Masked && Activations == 2, "the device is not set up again");
    HOST_CHECK(Mode == (VMX3_RXM_UCAST | VMX3_RXM_BCAST) && !LinkReports);
    if (Active)
    {
        Indicated = 0;
        RunDpc();
        HOST_CHECK_MSG(!Indicated && Adapter.TxCompleted == 0, "%lu frames from before the sleep arrive again", (unsigned long)Indicated);
        Before = Activations;
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS && Activations == Before && Active);

        Sleep(NdisDeviceStateD2, VMX3_RX_RING_SIZE + 3);
        Link = 0;
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
        HOST_CHECK(LinkReports == 1 && Adapter.MediaConnectState == MediaConnectStateDisconnected);
        Link = (10000 << 16) | 1;
        Vmx3CheckForHang(&Adapter);
        HOST_CHECK(LinkReports == 2);

        Sleep(NdisDeviceStateD3, 2);
        Refusals = 1;
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_HARD_ERRORS && !Active && Masked);
        HOST_CHECK(Send() == NDIS_STATUS_MEDIA_DISCONNECTED);
        Refusals = 0;
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
        Traffic(3);

        Before = LinkReports;
        SleepAtLock = &Adapter.CommandLock;
        SleepAtCount = 1;
        Vmx3CheckForHang(&Adapter);
        HOST_CHECK_MSG(SleepAtLock == NULL && !Untimely && LinkReports == Before, "the hang check asks a device without power for its link");
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
        SleepAtLock = &Adapter.TxLock;
        SleepAtCount = 2;
        HOST_CHECK(Send() == NDIS_STATUS_MEDIA_DISCONNECTED);
        HOST_CHECK_MSG(SleepAtLock == NULL && !Untimely, "a frame goes to a device without power");
        HOST_CHECK(SetPower(NdisDeviceStateD0) == NDIS_STATUS_SUCCESS);
        Traffic(1);
    }
    HOST_CHECK(Set(OID_PNP_SET_POWER, NdisDeviceStateUnspecified) == NDIS_STATUS_INVALID_DATA);
    return HOST_CHECK_DONE();
}
#else
#include <ndis.h>

static VOID WritePort(PULONG Port, ULONG Value);

#undef NdisRawReadPortUlong
#undef NdisRawWritePortUlong
#define NdisRawReadPortUlong(Port, Value) (*(Value) = 0)
#define NdisRawWritePortUlong(Port, Value) WritePort(Port, Value)
#include "drivers/network/dd/dc21x4/requests.c"
#include "drivers/network/dd/dc21x4/power.c"
#include <hostrt.h>

static DC21X4_ADAPTER Adapter;
static ULONG SetupFrame[DC_SETUP_FRAME_SIZE / sizeof(ULONG)], SetupFrameSaved[DC_SETUP_FRAME_SIZE / sizeof(ULONG)];
static NDIS_OID_REQUEST Request;
static NDIS_IO_WORKITEM_ROUTINE Worker;
static PVOID WorkerContext;
static ULONG Completions, WakeUpControl;
static NDIS_STATUS CompletionStatus;

static VOID WritePort(PULONG Port, ULONG Value)
{
    if (Port == (PULONG)(Adapter.IoBase + DcCsr2_WakeUpControl))
        WakeUpControl = Value;
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE WorkItem, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(WorkItem == Adapter.PowerWorkItem && Worker == NULL);
    Worker = Routine;
    WorkerContext = Context;
}

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE MiniportAdapterHandle, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(MiniportAdapterHandle == Adapter.AdapterHandle && OidRequest == &Request);
    Completions++;
    CompletionStatus = Status;
}

VOID DcStopAdapter(PDC21X4_ADAPTER StopAdapter, BOOLEAN WaitForPackets) { (void)StopAdapter; (void)WaitForPackets; }
BOOLEAN DcSetupFrameDownload(PDC21X4_ADAPTER FrameAdapter, BOOLEAN WaitForCompletion) { (void)FrameAdapter; (void)WaitForCompletion; return TRUE; }
VOID DcStartAdapter(PDC21X4_ADAPTER StartAdapter) { (void)StartAdapter; }
NDIS_STATUS DcSetupAdapter(PDC21X4_ADAPTER SetupAdapter) { (void)SetupAdapter; return NDIS_STATUS_SUCCESS; }

static BOOLEAN Declared;
static NDIS_PNP_CAPABILITIES Capabilities;

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE MiniportAdapterHandle, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_PNP_CAPABILITIES Given = Attributes->GeneralAttributes.PowerManagementCapabilities;

    HOST_CHECK(MiniportAdapterHandle == Adapter.AdapterHandle);
    Declared = Given != NULL;
    if (Given != NULL)
        Capabilities = *Given;
    return NDIS_STATUS_SUCCESS;
}

/* The driver has no pattern filter yet */
static VOID Declares(ULONG Features, BOOLEAN Expected)
{
    Adapter.Features = Features;
    HOST_CHECK(DcSetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared == Expected, "features 0x%lx: wake-up declared %u", (unsigned long)Features, Declared);
    if (Declared)
    {
        HOST_CHECK(Capabilities.WakeUpCapabilities.MinMagicPacketWakeUp == NdisDeviceStateD3 &&
                   Capabilities.WakeUpCapabilities.MinLinkChangeWakeUp == NdisDeviceStateD3 &&
                   Capabilities.WakeUpCapabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
    }
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State)
{
    NDIS_STATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    Completions = 0;
    Worker = NULL;
    Status = DcOidRequest(&Adapter, &Request);
    HOST_CHECK_MSG(Status == NDIS_STATUS_PENDING, "D%d: 0x%lx before the adapter did anything", State - NdisDeviceStateD0, (unsigned long)Status);
    HOST_CHECK(Worker != NULL && Completions == 0);
    if (Worker != NULL)
        Worker(WorkerContext, Adapter.PowerWorkItem);
    HOST_CHECK_MSG(Completions == 1 && CompletionStatus == NDIS_STATUS_SUCCESS, "D%d: completed %lu times", State - NdisDeviceStateD0, (unsigned long)Completions);
    HOST_CHECK(Adapter.PendingOidRequest == NULL && Adapter.PrevPowerState == State);
}

int main(void)
{
    static const struct { ULONG Flags, Control; } Wakes[] =
    {
        { 0, 0 },
        { NDIS_PNP_WAKE_UP_MAGIC_PACKET, DC_WAKE_UP_CONTROL_MAGIC_PACKET },
        { NDIS_PNP_WAKE_UP_LINK_CHANGE, DC_WAKE_UP_CONTROL_LINK_CHANGE },
        { NDIS_PNP_WAKE_UP_MAGIC_PACKET | NDIS_PNP_WAKE_UP_LINK_CHANGE, DC_WAKE_UP_CONTROL_MAGIC_PACKET | DC_WAKE_UP_CONTROL_LINK_CHANGE },
    };
    ULONG Index;

    Adapter.IoBase = (PUCHAR)(ULONG_PTR)0x6000;
    Adapter.SetupFrame = SetupFrame;
    Adapter.SetupFrameSaved = SetupFrameSaved;
    Adapter.PowerWorkItem = (NDIS_HANDLE)(ULONG_PTR)0x3000;
    Adapter.AdapterHandle = (NDIS_HANDLE)(ULONG_PTR)0x4000;
    Declares(0, FALSE);
    Declares(DC_HAS_POWER_MANAGEMENT, TRUE);
    Adapter.PowerState = Adapter.PrevPowerState = NdisDeviceStateD0;
    for (Index = 0; Index < RTL_NUMBER_OF(Wakes); Index++)
    {
        Adapter.WakeUpFlags = Wakes[Index].Flags;
        SetPower(NdisDeviceStateD3);
        HOST_CHECK_MSG(WakeUpControl == (Wakes[Index].Control | DC_WAKE_UP_STATUS_LINK_CHANGE | DC_WAKE_UP_STATUS_MAGIC_PACKET | DC_WAKE_UP_STATUS_PATTERN_MATCH),
                       "wake-up control 0x%lx for 0x%lx", (unsigned long)WakeUpControl, (unsigned long)Wakes[Index].Flags);
        SetPower(NdisDeviceStateD0);
    }
    return HOST_CHECK_DONE();
}
#endif
