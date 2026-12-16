/*
 * PROJECT:     LiberNT Basic Ethernet Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NDIS 6 miniport over the polled network adapter drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "basicnet.h"

typedef struct _BASICNET_SLOT
{
    NDIS_HANDLE MiniportHandle;
    PUCHAR Memory;
    ULONG MemoryLength;
    NDIS_PHYSICAL_ADDRESS MemoryAddress;
} BASICNET_SLOT, *PBASICNET_SLOT;

static NDIS_HANDLE BasicNetDriverHandle;
static KSPIN_LOCK BasicNetSlotLock;
static FAST_MUTEX BasicNetBindMutex;
static BASICNET_SLOT BasicNetSlots[BASICNET_MAX_ADAPTERS];
static KDNET_EXTENSIBILITY_IMPORTS BasicNetImports;
static const PBASICNIC_BIND BasicNetDrivers[] = { BasicNicBindRealtek, BasicNicBindIntel };

static const NDIS_OID BasicNetSupportedOids[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_CURRENT_LOOKAHEAD,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_STATISTICS,
    OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK,
    OID_GEN_XMIT_ERROR,
    OID_GEN_RCV_ERROR,
    OID_GEN_RCV_NO_BUFFER,
    OID_802_3_PERMANENT_ADDRESS,
    OID_802_3_CURRENT_ADDRESS,
    OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE,
    OID_PNP_SET_POWER
};

static
UCHAR
NTAPI
BasicNetReadRegisterUChar(
    _In_ PUCHAR Register)
{
    return READ_REGISTER_UCHAR(Register);
}

static
USHORT
NTAPI
BasicNetReadRegisterUShort(
    _In_ PUSHORT Register)
{
    return READ_REGISTER_USHORT(Register);
}

static
ULONG
NTAPI
BasicNetReadRegisterULong(
    _In_ PULONG Register)
{
    return READ_REGISTER_ULONG(Register);
}

static
VOID
NTAPI
BasicNetWriteRegisterUChar(
    _In_ PUCHAR Register,
    _In_ UCHAR Value)
{
    WRITE_REGISTER_UCHAR(Register, Value);
}

static
VOID
NTAPI
BasicNetWriteRegisterUShort(
    _In_ PUSHORT Register,
    _In_ USHORT Value)
{
    WRITE_REGISTER_USHORT(Register, Value);
}

static
VOID
NTAPI
BasicNetWriteRegisterULong(
    _In_ PULONG Register,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG(Register, Value);
}

static
VOID
NTAPI
BasicNetStall(
    ULONG Microseconds)
{
    KeStallExecutionProcessor(Microseconds);
}

static
ULONG64
NTAPI
BasicNetReadCycleCounter(
    _Out_opt_ ULONG64 *Frequency)
{
    LARGE_INTEGER Counter, CounterFrequency;

    Counter = KeQueryPerformanceCounter(&CounterFrequency);
    if (Frequency)
        *Frequency = (ULONG64)CounterFrequency.QuadPart;
    return (ULONG64)Counter.QuadPart;
}

/* The adapter drivers name an adapter by its bus number, which is its slot here. */
static
ULONG
NTAPI
BasicNetGetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    ASSERT(BusNumber < BASICNET_MAX_ADAPTERS);
    ASSERT(BasicNetSlots[BusNumber].MiniportHandle != NULL);
    return NdisMGetBusData(BasicNetSlots[BusNumber].MiniportHandle, PCI_WHICHSPACE_CONFIG, Offset, Buffer, Length);
}

static
ULONG
NTAPI
BasicNetSetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    ASSERT(BusNumber < BASICNET_MAX_ADAPTERS);
    ASSERT(BasicNetSlots[BusNumber].MiniportHandle != NULL);
    return NdisMSetBusData(BasicNetSlots[BusNumber].MiniportHandle, PCI_WHICHSPACE_CONFIG, Offset, Buffer, Length);
}

static
PHYSICAL_ADDRESS
NTAPI
BasicNetGetPhysicalAddress(
    _In_ PVOID Address)
{
    PHYSICAL_ADDRESS Physical;
    ULONG_PTR Offset;
    KIRQL OldIrql;
    ULONG i;

    Physical.QuadPart = 0;
    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    for (i = 0; i < BASICNET_MAX_ADAPTERS; i++)
    {
        Offset = (ULONG_PTR)Address - (ULONG_PTR)BasicNetSlots[i].Memory;
        if (Offset < BasicNetSlots[i].MemoryLength)
        {
            Physical.QuadPart = BasicNetSlots[i].MemoryAddress.QuadPart + Offset;
            break;
        }
    }
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);

    ASSERT(i < BASICNET_MAX_ADAPTERS);
    return Physical;
}

static
VOID
BasicNetBuildImports(VOID)
{
    BasicNetImports.FunctionCount = KDNET_EXT_IMPORTS;
    BasicNetImports.GetPciDataByOffset = BasicNetGetPciData;
    BasicNetImports.SetPciDataByOffset = BasicNetSetPciData;
    BasicNetImports.GetPhysicalAddress = BasicNetGetPhysicalAddress;
    BasicNetImports.StallExecutionProcessor = BasicNetStall;
    BasicNetImports.ReadRegisterUChar = BasicNetReadRegisterUChar;
    BasicNetImports.ReadRegisterUShort = BasicNetReadRegisterUShort;
    BasicNetImports.ReadRegisterULong = BasicNetReadRegisterULong;
    BasicNetImports.WriteRegisterUChar = BasicNetWriteRegisterUChar;
    BasicNetImports.WriteRegisterUShort = BasicNetWriteRegisterUShort;
    BasicNetImports.WriteRegisterULong = BasicNetWriteRegisterULong;
    BasicNetImports.ReadCycleCounter = BasicNetReadCycleCounter;
    BasicNetImports.ExecutionEnvironment = KD_ENV_KERNEL;
}

static
BOOLEAN
BasicNetClaimSlot(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    for (i = 0; i < BASICNET_MAX_ADAPTERS; i++)
    {
        if (!BasicNetSlots[i].MiniportHandle)
        {
            ASSERT(BasicNetSlots[i].MemoryLength == 0);
            BasicNetSlots[i].MiniportHandle = Adapter->MiniportHandle;
            break;
        }
    }
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);

    Adapter->Slot = i;
    return i < BASICNET_MAX_ADAPTERS;
}

static
VOID
BasicNetSetSlotMemory(
    _In_ PBASICNET_ADAPTER Adapter)
{
    PBASICNET_SLOT Slot = &BasicNetSlots[Adapter->Slot];
    KIRQL OldIrql;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    ASSERT(Slot->MiniportHandle == Adapter->MiniportHandle);
    Slot->Memory = Adapter->Memory;
    Slot->MemoryLength = Adapter->MemoryLength;
    Slot->MemoryAddress = Adapter->MemoryAddress;
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);
}

static
VOID
BasicNetReleaseSlot(
    _In_ PBASICNET_ADAPTER Adapter)
{
    KIRQL OldIrql;

    if (Adapter->Slot >= BASICNET_MAX_ADAPTERS)
        return;

    KeAcquireSpinLock(&BasicNetSlotLock, &OldIrql);
    ASSERT(BasicNetSlots[Adapter->Slot].MiniportHandle == Adapter->MiniportHandle);
    RtlZeroMemory(&BasicNetSlots[Adapter->Slot], sizeof(BASICNET_SLOT));
    KeReleaseSpinLock(&BasicNetSlotLock, OldIrql);
    Adapter->Slot = BASICNET_MAX_ADAPTERS;
}

static
VOID
BasicNetFillLinkState(
    _In_ PBASICNET_ADAPTER Adapter,
    _Out_ PNDIS_LINK_STATE LinkState)
{
    RtlZeroMemory(LinkState, sizeof(*LinkState));
    LinkState->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState->Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState->Header.Size = NDIS_SIZEOF_LINK_STATE_REVISION_1;
    LinkState->MediaConnectState = Adapter->ConnectState;
    LinkState->MediaDuplexState = Adapter->DuplexState;
    LinkState->XmitLinkSpeed = Adapter->LinkSpeed;
    LinkState->RcvLinkSpeed = Adapter->LinkSpeed;
    LinkState->PauseFunctions = NdisPauseFunctionsUnsupported;
}

static
BOOLEAN
BasicNetUpdateLink(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    NET_IF_MEDIA_CONNECT_STATE ConnectState = MediaConnectStateDisconnected;
    NET_IF_MEDIA_DUPLEX_STATE DuplexState = MediaDuplexStateUnknown;
    ULONG64 LinkSpeed = NDIS_LINK_SPEED_UNKNOWN;

    if (Adapter->LinkUp)
    {
        ConnectState = MediaConnectStateConnected;
        DuplexState = Adapter->Shared.LinkDuplex ? MediaDuplexStateFull : MediaDuplexStateHalf;
        LinkSpeed = (ULONG64)Adapter->Shared.LinkSpeed * 1000000;
    }

    if (ConnectState == Adapter->ConnectState && DuplexState == Adapter->DuplexState && LinkSpeed == Adapter->LinkSpeed)
        return FALSE;

    Adapter->ConnectState = ConnectState;
    Adapter->DuplexState = DuplexState;
    Adapter->LinkSpeed = LinkSpeed;
    return TRUE;
}

static
VOID
BasicNetIndicateLink(
    _In_ PBASICNET_ADAPTER Adapter,
    _In_ PNDIS_LINK_STATE LinkState)
{
    NDIS_STATUS_INDICATION Indication;

    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
    Indication.SourceHandle = Adapter->MiniportHandle;
    Indication.StatusCode = NDIS_STATUS_LINK_STATE;
    Indication.StatusBuffer = LinkState;
    Indication.StatusBufferSize = sizeof(*LinkState);
    NdisMIndicateStatusEx(Adapter->MiniportHandle, &Indication);
}

static
BOOLEAN
BasicNetIsBroadcast(
    _In_reads_(MAC_ADDRESS_SIZE) const UCHAR *Address)
{
    return (Address[0] & Address[1] & Address[2] & Address[3] & Address[4] & Address[5]) == 0xFF;
}

static
BOOLEAN
BasicNetAcceptMulticast(
    _In_ PBASICNET_ADAPTER Adapter,
    _In_reads_(MAC_ADDRESS_SIZE) const UCHAR *Address)
{
    ULONG i;

    if (Adapter->PacketFilter & NDIS_PACKET_TYPE_ALL_MULTICAST)
        return TRUE;
    if (!(Adapter->PacketFilter & NDIS_PACKET_TYPE_MULTICAST))
        return FALSE;

    for (i = 0; i < Adapter->MulticastCount; i++)
    {
        if (RtlEqualMemory(Adapter->MulticastList[i], Address, MAC_ADDRESS_SIZE))
            return TRUE;
    }

    return FALSE;
}

static
BOOLEAN
BasicNetAcceptFrame(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_reads_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    if (Length < BASICNET_ETH_HEADER || Length > BASICNET_FRAME_SIZE)
    {
        Adapter->Statistics.ifInErrors++;
        return FALSE;
    }

    if (Adapter->Paused)
        return FALSE;

    if (BasicNetIsBroadcast(Frame))
    {
        if (!(Adapter->PacketFilter & NDIS_PACKET_TYPE_BROADCAST))
            return FALSE;

        Adapter->Statistics.ifHCInBroadcastPkts++;
        Adapter->Statistics.ifHCInBroadcastOctets += Length;
    }
    else if (Frame[0] & 1)
    {
        if (!BasicNetAcceptMulticast(Adapter, Frame))
            return FALSE;

        Adapter->Statistics.ifHCInMulticastPkts++;
        Adapter->Statistics.ifHCInMulticastOctets += Length;
    }
    else
    {
        if (!(Adapter->PacketFilter & NDIS_PACKET_TYPE_DIRECTED))
            return FALSE;

        Adapter->Statistics.ifHCInUcastPkts++;
        Adapter->Statistics.ifHCInUcastOctets += Length;
    }

    Adapter->Statistics.ifHCInOctets += Length;
    return TRUE;
}

static
ULONG
BasicNetReceive(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    PNET_BUFFER NetBuffer = NET_BUFFER_LIST_FIRST_NB(Adapter->ReceiveList);
    BOOLEAN Found, Deliver;
    ULONG Count, Handle, Length;
    PVOID Packet;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Count = 0; Count < BASICNET_RECEIVE_BUDGET; Count++)
    {
        NdisDprAcquireSpinLock(&Adapter->Lock);
        Found = Adapter->Running && NT_SUCCESS(Adapter->Nic.KdGetRxPacket(Adapter->Memory, &Handle, &Packet, &Length));
        Deliver = Found && BasicNetAcceptFrame(Adapter, Packet, Length);
        NdisDprReleaseSpinLock(&Adapter->Lock);
        if (!Found)
            break;

        if (Deliver)
        {
            ASSERT((ULONG_PTR)Packet - (ULONG_PTR)Adapter->Memory <= Adapter->MemoryLength - Length);
            NET_BUFFER_FIRST_MDL(NetBuffer) = Adapter->ReceiveMdl;
            NET_BUFFER_CURRENT_MDL(NetBuffer) = Adapter->ReceiveMdl;
            NET_BUFFER_DATA_OFFSET(NetBuffer) = (ULONG)((PUCHAR)Packet - (PUCHAR)Adapter->Memory);
            NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer) = NET_BUFFER_DATA_OFFSET(NetBuffer);
            NET_BUFFER_DATA_LENGTH(NetBuffer) = Length;
            NET_BUFFER_LIST_NEXT_NBL(Adapter->ReceiveList) = NULL;
            NET_BUFFER_LIST_STATUS(Adapter->ReceiveList) = NDIS_STATUS_SUCCESS;
            Adapter->ReceiveList->SourceHandle = Adapter->MiniportHandle;
            NdisMIndicateReceiveNetBufferLists(Adapter->MiniportHandle, Adapter->ReceiveList, NDIS_DEFAULT_PORT_NUMBER,
                                               1, NDIS_RECEIVE_FLAGS_RESOURCES | NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL);
        }

        NdisDprAcquireSpinLock(&Adapter->Lock);
        if (Adapter->Running)
            Adapter->Nic.KdReleaseRxPacket(Adapter->Memory, Handle);
        NdisDprReleaseSpinLock(&Adapter->Lock);
    }

    return Count;
}

static
BOOLEAN
BasicNetMapFrame(
    _In_ PNET_BUFFER NetBuffer)
{
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);
    ULONG Remaining = NET_BUFFER_DATA_LENGTH(NetBuffer);
    PMDL Mdl;

    for (Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer); Mdl && Remaining; Mdl = Mdl->Next)
    {
        ASSERT(Offset <= MmGetMdlByteCount(Mdl));
        if (!MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority))
            return FALSE;

        Remaining -= min(MmGetMdlByteCount(Mdl) - Offset, Remaining);
        Offset = 0;
    }

    return Remaining == 0;
}

static
VOID
BasicNetCopyFrame(
    _In_ PNET_BUFFER NetBuffer,
    _Out_ PUCHAR Frame)
{
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);
    ULONG Remaining = NET_BUFFER_DATA_LENGTH(NetBuffer);
    ULONG Length;
    PMDL Mdl;

    for (Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer); Remaining; Mdl = Mdl->Next)
    {
        ASSERT(Mdl != NULL);
        Length = min(MmGetMdlByteCount(Mdl) - Offset, Remaining);
        RtlCopyMemory(Frame, (PUCHAR)MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority) + Offset, Length);
        Frame += Length;
        Remaining -= Length;
        Offset = 0;
    }
}

static
VOID
BasicNetCountSent(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_ const UCHAR *Frame,
    _In_ ULONG Length)
{
    if (!(Frame[0] & 1))
    {
        Adapter->Statistics.ifHCOutUcastPkts++;
        Adapter->Statistics.ifHCOutUcastOctets += Length;
    }
    else if (BasicNetIsBroadcast(Frame))
    {
        Adapter->Statistics.ifHCOutBroadcastPkts++;
        Adapter->Statistics.ifHCOutBroadcastOctets += Length;
    }
    else
    {
        Adapter->Statistics.ifHCOutMulticastPkts++;
        Adapter->Statistics.ifHCOutMulticastOctets += Length;
    }

    Adapter->Statistics.ifHCOutOctets += Length;
}

static
BOOLEAN
BasicNetTransmitList(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _Inout_ PNET_BUFFER_LIST List)
{
    ULONG Handle, Length;
    PUCHAR Frame;

    if (Adapter->Paused || !Adapter->Running)
    {
        NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_PAUSED;
        return TRUE;
    }

    if (Adapter->ConnectState != MediaConnectStateConnected)
    {
        NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_MEDIA_DISCONNECTED;
        return TRUE;
    }

    for (; Adapter->SendBuffer; Adapter->SendBuffer = NET_BUFFER_NEXT_NB(Adapter->SendBuffer))
    {
        Length = NET_BUFFER_DATA_LENGTH(Adapter->SendBuffer);
        if (Length < BASICNET_ETH_HEADER || Length > BASICNET_FRAME_SIZE)
        {
            NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_INVALID_LENGTH;
            Adapter->Statistics.ifOutErrors++;
            continue;
        }

        /* A transmit buffer taken from the adapter has to be sent, so the copy into it may not fail. */
        if (!BasicNetMapFrame(Adapter->SendBuffer))
        {
            NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_RESOURCES;
            Adapter->Statistics.ifOutErrors++;
            continue;
        }

        if (!NT_SUCCESS(Adapter->Nic.KdGetTxPacket(Adapter->Memory, &Handle)))
            return FALSE;

        Frame = Adapter->Nic.KdGetPacketAddress(Adapter->Memory, Handle);
        ASSERT(Frame != NULL);
        BasicNetCopyFrame(Adapter->SendBuffer, Frame);
        if (!NT_SUCCESS(Adapter->Nic.KdSendTxPacket(Adapter->Memory, Handle | TRANSMIT_ASYNC, Length)))
        {
            NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_FAILURE;
            Adapter->Statistics.ifOutErrors++;
            continue;
        }

        BasicNetCountSent(Adapter, Frame, Length);
    }

    return TRUE;
}

/* Returns the lists that are done; the rest waits for a transmit buffer. */
static
PNET_BUFFER_LIST
BasicNetTransmit(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    PNET_BUFFER_LIST First = Adapter->SendHead, Last = NULL;

    while (Adapter->SendHead && BasicNetTransmitList(Adapter, Adapter->SendHead))
    {
        Last = Adapter->SendHead;
        Adapter->SendHead = NET_BUFFER_LIST_NEXT_NBL(Last);
        Adapter->SendBuffer = Adapter->SendHead ? NET_BUFFER_LIST_FIRST_NB(Adapter->SendHead) : NULL;
    }

    if (!Last)
        return NULL;
    if (!Adapter->SendHead)
        Adapter->SendTail = NULL;

    NET_BUFFER_LIST_NEXT_NBL(Last) = NULL;
    return First;
}

/* One line on the debug output whenever the controller starts, its link changes or it stops */
static
VOID
BasicNetLogState(
    _In_ PBASICNET_ADAPTER Adapter,
    _In_ PCSTR What)
{
    const NDIS_STATISTICS_INFO *Statistics = &Adapter->Statistics;

    DPRINT1("Adapter %04x:%04x %s: link %s, %lu Mbit/s %s duplex, sent %I64u, received %I64u, receive errors %I64u\n",
            Adapter->Device.VendorID, Adapter->Device.DeviceID, What, Adapter->LinkUp ? "up" : "down",
            Adapter->LinkUp ? Adapter->Shared.LinkSpeed : 0, Adapter->Shared.LinkDuplex ? "full" : "half",
            Statistics->ifHCOutUcastPkts + Statistics->ifHCOutBroadcastPkts + Statistics->ifHCOutMulticastPkts,
            Statistics->ifHCInUcastPkts + Statistics->ifHCInBroadcastPkts + Statistics->ifHCInMulticastPkts,
            Statistics->ifInErrors);
}

static
VOID
NTAPI
BasicNetPoll(
    _In_ PEX_TIMER Timer,
    _In_opt_ PVOID Context)
{
    PBASICNET_ADAPTER Adapter = Context;
    PNET_BUFFER_LIST Completed;
    NDIS_LINK_STATE LinkState;
    BOOLEAN LinkChanged;
    LONGLONG Interval;
    ULONG Received;

    Received = BasicNetReceive(Adapter);

    NdisDprAcquireSpinLock(&Adapter->Lock);
    LinkChanged = BasicNetUpdateLink(Adapter);
    if (LinkChanged)
        BasicNetFillLinkState(Adapter, &LinkState);
    Completed = BasicNetTransmit(Adapter);
    if (Received || Adapter->Active || Adapter->SendHead)
        Adapter->IdlePolls = 0;
    else if (Adapter->IdlePolls < BASICNET_IDLE_POLLS)
        Adapter->IdlePolls++;
    Adapter->Active = FALSE;
    Interval = Adapter->IdlePolls < BASICNET_IDLE_POLLS ? BASICNET_BUSY_INTERVAL : BASICNET_IDLE_INTERVAL;
    NdisDprReleaseSpinLock(&Adapter->Lock);

    if (Completed)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, Completed, NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL);
    if (LinkChanged)
    {
        BasicNetLogState(Adapter, "link changed");
        BasicNetIndicateLink(Adapter, &LinkState);
    }

    ExSetTimer(Timer, -Interval, 0, NULL);
}

static
NTSTATUS
BasicNetStart(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Adapter->Running);
    RtlZeroMemory(Adapter->Memory, Adapter->MemoryLength);
    RtlZeroMemory(&Adapter->Shared, sizeof(Adapter->Shared));
    Adapter->LinkUp = 0;
    Adapter->Shared.Hardware = Adapter->Memory;
    Adapter->Shared.Device = &Adapter->Device;
    Adapter->Shared.TargetMacAddress = Adapter->MacAddress;
    Adapter->Shared.LinkState = &Adapter->LinkUp;
    Status = Adapter->Nic.KdInitializeController(&Adapter->Shared);
    if (!NT_SUCCESS(Status))
        return Status;

    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->Running = TRUE;
    NdisReleaseSpinLock(&Adapter->Lock);
    return STATUS_SUCCESS;
}

static
VOID
BasicNetStop(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    BOOLEAN WasRunning;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    NdisAcquireSpinLock(&Adapter->Lock);
    WasRunning = Adapter->Running;
    Adapter->Running = FALSE;
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!WasRunning)
        return;

    /* A poll under way still uses a receive buffer. */
    KeFlushQueuedDpcs();
    Adapter->Nic.KdShutdownController(Adapter->Memory);
}

static
NDIS_STATUS
BasicNetMapRegisters(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NDIS_STATUS Status;
    ULONG i;

    for (i = 0; Resources && i < Resources->Count; i++)
    {
        Descriptor = &Resources->PartialDescriptors[i];
        if (Descriptor->Type != CmResourceTypeMemory)
            continue;

        Status = NdisMMapIoSpace(&Adapter->Registers, Adapter->MiniportHandle, Descriptor->u.Memory.Start,
                                 Descriptor->u.Memory.Length);
        if (Status != NDIS_STATUS_SUCCESS)
        {
            Adapter->Registers = NULL;
            return Status;
        }

        Adapter->RegistersLength = Descriptor->u.Memory.Length;
        Adapter->Device.BaseAddress[0].Type = CmResourceTypeMemory;
        Adapter->Device.BaseAddress[0].Valid = TRUE;
        Adapter->Device.BaseAddress[0].TranslatedAddress = Adapter->Registers;
        Adapter->Device.BaseAddress[0].Length = Adapter->RegistersLength;
        return NDIS_STATUS_SUCCESS;
    }

    return NDIS_STATUS_RESOURCE_CONFLICT;
}

static
NDIS_STATUS
BasicNetBindDriver(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    static CHAR Options[] = "LOCAL_BROADCAST=1";
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    PCI_COMMON_HEADER Config;
    ULONG i;

    if (!BasicNetClaimSlot(Adapter))
        return NDIS_STATUS_RESOURCES;

    if (BasicNetGetPciData(Adapter->Slot, 0, &Config, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH)
        return NDIS_STATUS_ADAPTER_NOT_FOUND;

    Adapter->Device.Bus = Adapter->Slot;
    Adapter->Device.VendorID = Config.VendorID;
    Adapter->Device.DeviceID = Config.DeviceID;
    Adapter->Device.BaseClass = Config.BaseClass;
    Adapter->Device.SubClass = Config.SubClass;
    Adapter->Device.ProgIf = Config.ProgIf;
    Adapter->Device.NameSpace = KdNameSpacePCI;
    Adapter->Device.Memory.Cached = TRUE;

    ExAcquireFastMutex(&BasicNetBindMutex);
    Adapter->Nic.FunctionCount = KDNET_EXT_EXPORTS;
    BasicNetImports.Exports = &Adapter->Nic;
    for (i = 0; i < RTL_NUMBER_OF(BasicNetDrivers) && !NT_SUCCESS(Status); i++)
        Status = BasicNicInitializeLibrary(&BasicNetImports, Options, &Adapter->Device, BasicNetDrivers[i]);
    BasicNetImports.Exports = NULL;
    ExReleaseFastMutex(&BasicNetBindMutex);

    return NT_SUCCESS(Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_NOT_SUPPORTED;
}

static
VOID
NTAPI
BasicNetProcessSGList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST ScatterGatherList,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(ScatterGatherList);
    UNREFERENCED_PARAMETER(Context);
}

static
NDIS_STATUS
BasicNetAllocateMemory(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    NET_BUFFER_LIST_POOL_PARAMETERS Pool;
    NDIS_SG_DMA_DESCRIPTION Dma;
    NDIS_STATUS Status;

    RtlZeroMemory(&Dma, sizeof(Dma));
    Dma.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Dma.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.MaximumPhysicalMapping = BASICNET_FRAME_SIZE;
    Dma.ProcessSGListHandler = BasicNetProcessSGList;
    Status = NdisMRegisterScatterGatherDma(Adapter->MiniportHandle, &Dma, &Adapter->DmaHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->DmaHandle = NULL;
        return Status;
    }

    Adapter->MemoryLength = Adapter->Device.Memory.Length;
    NdisMAllocateSharedMemory(Adapter->MiniportHandle, Adapter->MemoryLength, TRUE, &Adapter->Memory,
                              &Adapter->MemoryAddress);
    if (!Adapter->Memory)
        return NDIS_STATUS_RESOURCES;

    Adapter->Device.Memory.VirtualAddress = Adapter->Memory;
    Adapter->Device.Memory.Start = Adapter->MemoryAddress;
    BasicNetSetSlotMemory(Adapter);

    Adapter->ReceiveMdl = NdisAllocateMdl(Adapter->MiniportHandle, Adapter->Memory, Adapter->MemoryLength);
    if (!Adapter->ReceiveMdl)
        return NDIS_STATUS_RESOURCES;

    RtlZeroMemory(&Pool, sizeof(Pool));
    Pool.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Pool.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Pool.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Pool.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    Pool.fAllocateNetBuffer = TRUE;
    Pool.PoolTag = BASICNET_TAG;
    Adapter->ReceivePool = NdisAllocateNetBufferListPool(Adapter->MiniportHandle, &Pool);
    if (!Adapter->ReceivePool)
        return NDIS_STATUS_RESOURCES;

    Adapter->ReceiveList = NdisAllocateNetBufferAndNetBufferList(Adapter->ReceivePool, 0, 0, Adapter->ReceiveMdl, 0, 0);
    return Adapter->ReceiveList ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
}

static
NDIS_STATUS
BasicNetSetRegistrationAttributes(
    _In_ PBASICNET_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Attributes;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.MiniportAdapterContext = Adapter;
    Attributes.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE |
                                NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER |
                                NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK;
    Attributes.InterfaceType = NdisInterfacePci;
    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static
NDIS_STATUS
BasicNetSetGeneralAttributes(
    _In_ PBASICNET_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES Attributes;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.MediaType = NdisMedium802_3;
    Attributes.PhysicalMediumType = NdisPhysicalMedium802_3;
    Attributes.MtuSize = BASICNET_MTU;
    Attributes.MaxXmitLinkSpeed = BASICNET_MAX_LINK_SPEED;
    Attributes.MaxRcvLinkSpeed = BASICNET_MAX_LINK_SPEED;
    Attributes.XmitLinkSpeed = Adapter->LinkSpeed;
    Attributes.RcvLinkSpeed = Adapter->LinkSpeed;
    Attributes.MediaConnectState = Adapter->ConnectState;
    Attributes.MediaDuplexState = Adapter->DuplexState;
    Attributes.LookaheadSize = Adapter->Lookahead;
    Attributes.MacOptions = BASICNET_MAC_OPTIONS;
    Attributes.SupportedPacketFilters = BASICNET_SUPPORTED_FILTERS;
    Attributes.MaxMulticastListSize = BASICNET_MAX_MULTICAST;
    Attributes.MacAddressLength = MAC_ADDRESS_SIZE;
    RtlCopyMemory(Attributes.PermanentMacAddress, Adapter->MacAddress, MAC_ADDRESS_SIZE);
    RtlCopyMemory(Attributes.CurrentMacAddress, Adapter->MacAddress, MAC_ADDRESS_SIZE);
    Attributes.AccessType = NET_IF_ACCESS_BROADCAST;
    Attributes.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    Attributes.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    Attributes.IfType = IF_TYPE_ETHERNET_CSMACD;
    Attributes.IfConnectorPresent = TRUE;
    Attributes.SupportedStatistics = BASICNET_SUPPORTED_STATISTICS;
    Attributes.SupportedPauseFunctions = NdisPauseFunctionsUnsupported;
    Attributes.SupportedOidList = (PNDIS_OID)BasicNetSupportedOids;
    Attributes.SupportedOidListLength = sizeof(BasicNetSupportedOids);
    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static
VOID
BasicNetRelease(
    _In_ PBASICNET_ADAPTER Adapter)
{
    ASSERT(Adapter->SendHead == NULL);
    if (Adapter->Timer)
        ExDeleteTimer(Adapter->Timer, TRUE, TRUE, NULL);
    if (Adapter->Running)
        BasicNetLogState(Adapter, "stops");
    BasicNetStop(Adapter);
    if (Adapter->ReceiveList)
        NdisFreeNetBufferList(Adapter->ReceiveList);
    if (Adapter->ReceivePool)
        NdisFreeNetBufferListPool(Adapter->ReceivePool);
    if (Adapter->ReceiveMdl)
        NdisFreeMdl(Adapter->ReceiveMdl);
    BasicNetReleaseSlot(Adapter);
    if (Adapter->Memory)
    {
        NdisMFreeSharedMemory(Adapter->MiniportHandle, Adapter->MemoryLength, TRUE, Adapter->Memory,
                              Adapter->MemoryAddress);
    }
    if (Adapter->DmaHandle)
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
    if (Adapter->Registers)
        NdisMUnmapIoSpace(Adapter->MiniportHandle, Adapter->Registers, Adapter->RegistersLength);
    NdisFreeSpinLock(&Adapter->Lock);
    ExFreePoolWithTag(Adapter, BASICNET_TAG);
}

static
NDIS_STATUS
NTAPI
BasicNetInitializeEx(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PBASICNET_ADAPTER Adapter;
    NDIS_STATUS Status;

    UNREFERENCED_PARAMETER(MiniportDriverContext);

    Adapter = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Adapter), BASICNET_TAG);
    if (!Adapter)
        return NDIS_STATUS_RESOURCES;

    Adapter->MiniportHandle = MiniportAdapterHandle;
    Adapter->Slot = BASICNET_MAX_ADAPTERS;
    Adapter->Paused = TRUE;
    Adapter->Lookahead = BASICNET_MTU;
    Adapter->Statistics.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Adapter->Statistics.Header.Revision = NDIS_STATISTICS_INFO_REVISION_1;
    Adapter->Statistics.Header.Size = NDIS_SIZEOF_STATISTICS_INFO_REVISION_1;
    Adapter->Statistics.SupportedStatistics = BASICNET_SUPPORTED_STATISTICS;
    NdisAllocateSpinLock(&Adapter->Lock);

    Status = BasicNetSetRegistrationAttributes(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = BasicNetMapRegisters(Adapter, MiniportInitParameters->AllocatedResources);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = BasicNetBindDriver(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = BasicNetAllocateMemory(Adapter);
    if (Status == NDIS_STATUS_SUCCESS && !NT_SUCCESS(BasicNetStart(Adapter)))
        Status = NDIS_STATUS_HARD_ERRORS;
    if (Status == NDIS_STATUS_SUCCESS)
    {
        BasicNetUpdateLink(Adapter);
        Status = BasicNetSetGeneralAttributes(Adapter);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Adapter->Timer = ExAllocateTimer(BasicNetPoll, Adapter, EX_TIMER_HIGH_RESOLUTION);
        if (!Adapter->Timer)
            Status = NDIS_STATUS_RESOURCES;
    }

    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("Adapter %04x:%04x did not start, 0x%08lx\n", Adapter->Device.VendorID, Adapter->Device.DeviceID, Status);
        BasicNetRelease(Adapter);
        return Status;
    }

    BasicNetLogState(Adapter, "started");
    ExSetTimer(Adapter->Timer, -BASICNET_BUSY_INTERVAL, 0, NULL);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
BasicNetHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    UNREFERENCED_PARAMETER(HaltAction);

    BasicNetRelease((PBASICNET_ADAPTER)MiniportAdapterContext);
}

static
NDIS_STATUS
NTAPI
BasicNetPause(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    PBASICNET_ADAPTER Adapter = (PBASICNET_ADAPTER)MiniportAdapterContext;
    PNET_BUFFER_LIST Completed;

    UNREFERENCED_PARAMETER(PauseParameters);

    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->Paused = TRUE;
    Completed = BasicNetTransmit(Adapter);
    ASSERT(Adapter->SendHead == NULL);
    NdisReleaseSpinLock(&Adapter->Lock);
    if (Completed)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, Completed, 0);

    /* A poll under way may still be indicating a frame. */
    KeFlushQueuedDpcs();
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
BasicNetRestart(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    PBASICNET_ADAPTER Adapter = (PBASICNET_ADAPTER)MiniportAdapterContext;

    UNREFERENCED_PARAMETER(RestartParameters);

    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->Paused = FALSE;
    NdisReleaseSpinLock(&Adapter->Lock);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
BasicNetSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PBASICNET_ADAPTER Adapter = (PBASICNET_ADAPTER)MiniportAdapterContext;
    PNET_BUFFER_LIST Last = NULL, List, Completed;

    UNREFERENCED_PARAMETER(PortNumber);

    for (List = NetBufferLists; List; List = NET_BUFFER_LIST_NEXT_NBL(List))
    {
        NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_SUCCESS;
        Last = List;
    }
    ASSERT(Last != NULL);

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->SendTail)
    {
        NET_BUFFER_LIST_NEXT_NBL(Adapter->SendTail) = NetBufferLists;
    }
    else
    {
        ASSERT(Adapter->SendHead == NULL);
        Adapter->SendHead = NetBufferLists;
        Adapter->SendBuffer = NET_BUFFER_LIST_FIRST_NB(NetBufferLists);
    }
    Adapter->SendTail = Last;
    Adapter->Active = TRUE;
    Completed = BasicNetTransmit(Adapter);
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Completed)
    {
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, Completed,
                                        NDIS_TEST_SEND_AT_DISPATCH_LEVEL(SendFlags) ?
                                        NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
    }
}

static
VOID
NTAPI
BasicNetReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetBufferLists);
    UNREFERENCED_PARAMETER(ReturnFlags);

    /* Every frame is indicated with NDIS_RECEIVE_FLAGS_RESOURCES, so none comes back here. */
    ASSERT(FALSE);
}

static
VOID
NTAPI
BasicNetCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static
NDIS_STATUS
BasicNetCopyQuery(
    _Inout_ PNDIS_OID_REQUEST Request,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length)
{
    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength < Length)
    {
        Request->DATA.QUERY_INFORMATION.BytesNeeded = Length;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }

    RtlCopyMemory(Request->DATA.QUERY_INFORMATION.InformationBuffer, Source, Length);
    Request->DATA.QUERY_INFORMATION.BytesWritten = Length;
    return NDIS_STATUS_SUCCESS;
}

/* A counter may be asked for in 32 or 64 bits. */
static
NDIS_STATUS
BasicNetCopyCounter(
    _Inout_ PNDIS_OID_REQUEST Request,
    _In_ ULONG64 Value)
{
    ULONG Short = (ULONG)Value;

    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength >= sizeof(Value))
        return BasicNetCopyQuery(Request, &Value, sizeof(Value));

    Request->DATA.QUERY_INFORMATION.BytesNeeded = sizeof(Value);
    return BasicNetCopyQuery(Request, &Short, sizeof(Short));
}

static
NDIS_STATUS
BasicNetQueryInformation(
    _In_ PBASICNET_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    static const CHAR Description[] = "Basic Ethernet Adapter";
    NDIS_HARDWARE_STATUS HardwareStatus = NdisHardwareStatusReady;
    NDIS_STATISTICS_INFO Statistics;
    ULONG Value;

    Request->DATA.QUERY_INFORMATION.BytesWritten = 0;
    Request->DATA.QUERY_INFORMATION.BytesNeeded = 0;
    NdisAcquireSpinLock(&Adapter->Lock);
    Statistics = Adapter->Statistics;
    NdisReleaseSpinLock(&Adapter->Lock);

    switch (Request->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_GEN_SUPPORTED_LIST:
            return BasicNetCopyQuery(Request, BasicNetSupportedOids, sizeof(BasicNetSupportedOids));

        case OID_GEN_HARDWARE_STATUS:
            return BasicNetCopyQuery(Request, &HardwareStatus, sizeof(HardwareStatus));

        case OID_GEN_CURRENT_PACKET_FILTER:
            return BasicNetCopyQuery(Request, &Adapter->PacketFilter, sizeof(Adapter->PacketFilter));

        case OID_GEN_CURRENT_LOOKAHEAD:
            return BasicNetCopyQuery(Request, &Adapter->Lookahead, sizeof(Adapter->Lookahead));

        case OID_GEN_MAXIMUM_TOTAL_SIZE:
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
            Value = BASICNET_FRAME_SIZE;
            return BasicNetCopyQuery(Request, &Value, sizeof(Value));

        case OID_GEN_VENDOR_ID:
            Value = Adapter->MacAddress[0] | (Adapter->MacAddress[1] << 8) | (Adapter->MacAddress[2] << 16);
            return BasicNetCopyQuery(Request, &Value, sizeof(Value));

        case OID_GEN_VENDOR_DESCRIPTION:
            return BasicNetCopyQuery(Request, Description, sizeof(Description));

        case OID_GEN_VENDOR_DRIVER_VERSION:
            Value = BASICNET_DRIVER_VERSION;
            return BasicNetCopyQuery(Request, &Value, sizeof(Value));

        case OID_GEN_STATISTICS:
            return BasicNetCopyQuery(Request, &Statistics, sizeof(Statistics));

        case OID_GEN_XMIT_OK:
            return BasicNetCopyCounter(Request, Statistics.ifHCOutUcastPkts + Statistics.ifHCOutMulticastPkts +
                                                Statistics.ifHCOutBroadcastPkts);

        case OID_GEN_RCV_OK:
            return BasicNetCopyCounter(Request, Statistics.ifHCInUcastPkts + Statistics.ifHCInMulticastPkts +
                                                Statistics.ifHCInBroadcastPkts);

        case OID_GEN_XMIT_ERROR:
            return BasicNetCopyCounter(Request, Statistics.ifOutErrors);

        case OID_GEN_RCV_ERROR:
            return BasicNetCopyCounter(Request, Statistics.ifInErrors);

        case OID_GEN_RCV_NO_BUFFER:
            return BasicNetCopyCounter(Request, Statistics.ifInDiscards);

        case OID_802_3_PERMANENT_ADDRESS:
        case OID_802_3_CURRENT_ADDRESS:
            return BasicNetCopyQuery(Request, Adapter->MacAddress, MAC_ADDRESS_SIZE);

        case OID_802_3_MULTICAST_LIST:
            return BasicNetCopyQuery(Request, Adapter->MulticastList, Adapter->MulticastCount * MAC_ADDRESS_SIZE);

        case OID_802_3_MAXIMUM_LIST_SIZE:
            Value = BASICNET_MAX_MULTICAST;
            return BasicNetCopyQuery(Request, &Value, sizeof(Value));
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

static
NDIS_STATUS
BasicNetSetPower(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_ NDIS_DEVICE_POWER_STATE State)
{
    if (State != NdisDeviceStateD0)
    {
        BasicNetStop(Adapter);
        return NDIS_STATUS_SUCCESS;
    }

    if (Adapter->Running)
        return NDIS_STATUS_SUCCESS;
    return NT_SUCCESS(BasicNetStart(Adapter)) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_HARD_ERRORS;
}

static
NDIS_STATUS
BasicNetSetInformation(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    PVOID Buffer = Request->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = Request->DATA.SET_INFORMATION.InformationBufferLength;
    ULONG Value;

    Request->DATA.SET_INFORMATION.BytesRead = 0;
    Request->DATA.SET_INFORMATION.BytesNeeded = 0;

    if (Request->DATA.SET_INFORMATION.Oid == OID_802_3_MULTICAST_LIST)
    {
        if (Length % MAC_ADDRESS_SIZE)
            return NDIS_STATUS_INVALID_LENGTH;
        if (Length > BASICNET_MAX_MULTICAST * MAC_ADDRESS_SIZE)
            return NDIS_STATUS_MULTICAST_FULL;

        NdisAcquireSpinLock(&Adapter->Lock);
        RtlCopyMemory(Adapter->MulticastList, Buffer, Length);
        Adapter->MulticastCount = Length / MAC_ADDRESS_SIZE;
        NdisReleaseSpinLock(&Adapter->Lock);
        Request->DATA.SET_INFORMATION.BytesRead = Length;
        return NDIS_STATUS_SUCCESS;
    }

    C_ASSERT(sizeof(NDIS_DEVICE_POWER_STATE) == sizeof(Value));
    if (Length < sizeof(Value))
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(Value);
        return NDIS_STATUS_INVALID_LENGTH;
    }

    Value = *(PULONG)Buffer;
    Request->DATA.SET_INFORMATION.BytesRead = sizeof(Value);
    switch (Request->DATA.SET_INFORMATION.Oid)
    {
        case OID_GEN_CURRENT_PACKET_FILTER:
            if (Value & ~BASICNET_SUPPORTED_FILTERS)
                return NDIS_STATUS_NOT_SUPPORTED;

            NdisAcquireSpinLock(&Adapter->Lock);
            Adapter->PacketFilter = Value;
            NdisReleaseSpinLock(&Adapter->Lock);
            return NDIS_STATUS_SUCCESS;

        case OID_GEN_CURRENT_LOOKAHEAD:
            Adapter->Lookahead = min(Value, BASICNET_MTU);
            return NDIS_STATUS_SUCCESS;

        case OID_PNP_SET_POWER:
            return BasicNetSetPower(Adapter, (NDIS_DEVICE_POWER_STATE)Value);
    }

    Request->DATA.SET_INFORMATION.BytesRead = 0;
    return NDIS_STATUS_NOT_SUPPORTED;
}

static
NDIS_STATUS
NTAPI
BasicNetOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    PBASICNET_ADAPTER Adapter = (PBASICNET_ADAPTER)MiniportAdapterContext;

    switch (OidRequest->RequestType)
    {
        case NdisRequestQueryInformation:
        case NdisRequestQueryStatistics:
            return BasicNetQueryInformation(Adapter, OidRequest);

        case NdisRequestSetInformation:
            return BasicNetSetInformation(Adapter, OidRequest);

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static
VOID
NTAPI
BasicNetCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(RequestId);
}

static
VOID
NTAPI
BasicNetDevicePnPEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetDevicePnPEvent);
}

static
VOID
NTAPI
BasicNetShutdownEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    PBASICNET_ADAPTER Adapter = (PBASICNET_ADAPTER)MiniportAdapterContext;

    /* Nothing else runs during a bug check, and whoever holds the lock never lets go of it. */
    if (ShutdownAction == NdisShutdownBugCheck)
    {
        if (Adapter->Running)
            Adapter->Nic.KdShutdownController(Adapter->Memory);
        return;
    }

    BasicNetStop(Adapter);
}

static
VOID
NTAPI
BasicNetUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    NdisMDeregisterMiniportDriver(BasicNetDriverHandle);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Characteristics;

    KeInitializeSpinLock(&BasicNetSlotLock);
    ExInitializeFastMutex(&BasicNetBindMutex);
    BasicNetBuildImports();
    BasicNicMulticast = TRUE;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 30;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.InitializeHandlerEx = BasicNetInitializeEx;
    Characteristics.HaltHandlerEx = BasicNetHaltEx;
    Characteristics.UnloadHandler = BasicNetUnload;
    Characteristics.PauseHandler = BasicNetPause;
    Characteristics.RestartHandler = BasicNetRestart;
    Characteristics.OidRequestHandler = BasicNetOidRequest;
    Characteristics.CancelOidRequestHandler = BasicNetCancelOidRequest;
    Characteristics.SendNetBufferListsHandler = BasicNetSendNetBufferLists;
    Characteristics.CancelSendHandler = BasicNetCancelSend;
    Characteristics.ReturnNetBufferListsHandler = BasicNetReturnNetBufferLists;
    Characteristics.DevicePnPEventNotifyHandler = BasicNetDevicePnPEventNotify;
    Characteristics.ShutdownHandlerEx = BasicNetShutdownEx;
    return NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &BasicNetDriverHandle);
}
