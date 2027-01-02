/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetAdapterCx gives the DMA channel back after every list, whatever becomes of the packet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netadaptercx/inc/netcx_prelude.h"

/* RtlSizeTMult stores an unsigned long long, and size_t is an unsigned long where long has 64 bits */
static NTSTATUS RtlULongLongMult(ULONGLONG Multiplicand, ULONGLONG Multiplier, size_t *Result)
{
    ULONGLONG Product;
    NTSTATUS Status = RtlULongLongMult(Multiplicand, Multiplier, &Product);

    *Result = Product;
    return Status;
}

#include "drivers/network/netadaptercx/netcx/translator/nxringcontext.cpp"
#include "drivers/network/netadaptercx/netcx/translator/nxdma.cpp"
#include <hostrt.h>

/* An adapter with one channel; a list that is built without a routine leaves the channel to the caller */
static BOOLEAN ChannelBusy;
static ULONG Lists, Frees, Refused;
static NTSTATUS BuildStatus;
static SCATTER_GATHER_LIST *LastBuffer;

static NTSTATUS NTAPI GetInfo(PDMA_ADAPTER Adapter, PDMA_ADAPTER_INFO Info)
{
    Info->V1.Flags = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI CalculateSize(PDMA_ADAPTER Adapter, PMDL Mdl, PVOID CurrentVa, ULONG Length, PULONG Size, PULONG Registers)
{
    *Size = 256;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI InitializeContext(PDMA_ADAPTER Adapter, PVOID Context)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI BuildList(PDMA_ADAPTER Adapter, PDEVICE_OBJECT DeviceObject, PVOID Context, PMDL Mdl, ULONGLONG Offset,
                                ULONG Length, ULONG Flags, PDRIVER_LIST_CONTROL Routine, PVOID RoutineContext, BOOLEAN WriteToDevice,
                                PVOID Buffer, ULONG BufferLength, PDMA_COMPLETION_ROUTINE Completion, PVOID CompletionContext,
                                PVOID List)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
    HOST_CHECK(Flags == DMA_SYNCHRONOUS_CALLBACK && !Routine && !Completion && Context && Buffer && BufferLength == 256 && List);
    if (ChannelBusy)
    {
        Refused++;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (BuildStatus != STATUS_SUCCESS)
        return BuildStatus;
    ChannelBusy = TRUE;
    Lists++;
    LastBuffer = static_cast<SCATTER_GATHER_LIST *>(Buffer);
    *static_cast<PSCATTER_GATHER_LIST *>(List) = LastBuffer;
    return STATUS_SUCCESS;
}

static VOID NTAPI FreeObject(PDMA_ADAPTER Adapter, IO_ALLOCATION_ACTION Action)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && Action == DeallocateObjectKeepRegisters);
    HOST_CHECK_MSG(ChannelBusy, "a channel that is free was freed");
    ChannelBusy = FALSE;
    Frees++;
}

static VOID NTAPI PutList(PDMA_ADAPTER Adapter, PSCATTER_GATHER_LIST List, BOOLEAN WriteToDevice)
{
    HOST_CHECK_MSG(!ChannelBusy, "the list is given back while the channel is held");
    HOST_CHECK(WriteToDevice);
    Lists--;
}

static ULONG QueryUlong(DRIVER_CONFIG_ENUM Config) { return 0; }
static BOOLEAN QueryBoolean(DRIVER_CONFIG_ENUM Config) { return TRUE; }

enum class Outcome { Kept, Bounced, Refused };

static void Send(NxDmaAdapter &Adapter, NET_PACKET &Packet, Outcome Expected)
{
    MDL Mdl = {};
    SCATTER_GATHER_LIST *List = nullptr;
    auto Transfer = Adapter.InitializeDmaTransfer(Packet);

    HOST_CHECK(static_cast<bool>(Transfer));
    auto Status = Adapter.BuildScatterGatherListEx(Transfer, &Mdl, 0, 100, &List);
    HOST_CHECK_MSG(Expected == Outcome::Refused ? Status == BuildStatus : Status == STATUS_SUCCESS, "a list gave %#x", (unsigned)Status);
    if (Status != STATUS_SUCCESS)
        return;
    if (Expected == Outcome::Bounced)
        Adapter.PutScatterGatherList(List);
    else
        Transfer.GetTransferContext().ScatterGatherList = List;
}

int main()
{
    static const Outcome Orders[][3] =
    {
        { Outcome::Kept, Outcome::Kept, Outcome::Kept },
        { Outcome::Bounced, Outcome::Kept, Outcome::Bounced },
        { Outcome::Refused, Outcome::Kept, Outcome::Refused },
        { Outcome::Bounced, Outcome::Refused, Outcome::Kept },
    };
    static DMA_OPERATIONS Operations;
    static DMA_ADAPTER Object;
    static DEVICE_OBJECT Device;
    static union { NET_RING Ring; UCHAR Bytes[sizeof(NET_RING) + 4 * sizeof(NET_PACKET)]; } Packets;
    NET_RING_COLLECTION Rings = {};
    NET_CLIENT_ADAPTER_DATAPATH_CAPABILITIES Capabilities = {};
    NET_CLIENT_DISPATCH Dispatch = {};

    Operations.GetDmaAdapterInfo = GetInfo;
    Operations.CalculateScatterGatherList = CalculateSize;
    Operations.InitializeDmaTransferContext = InitializeContext;
    Operations.BuildScatterGatherListEx = BuildList;
    Operations.FreeAdapterObject = FreeObject;
    Operations.PutScatterGatherList = PutList;
    Object.DmaOperations = &Operations;
    Packets.Ring.NumberOfElements = 4;
    Packets.Ring.ElementIndexMask = 3;
    Packets.Ring.ElementStride = sizeof(NET_PACKET);
    Rings.Rings[NetRingTypePacket] = &Packets.Ring;
    Capabilities.TxMemoryConstraints.Dma.DmaAdapter = &Object;
    Capabilities.TxMemoryConstraints.Dma.PhysicalDeviceObject = &Device;
    Capabilities.NominalMtu = 1514;
    Dispatch.NetClientQueryDriverConfigurationUlong = QueryUlong;
    Dispatch.NetClientQueryDriverConfigurationBoolean = QueryBoolean;

    NxDmaAdapter Adapter(Capabilities, Rings);
    HOST_CHECK(Adapter.Initialize(Dispatch) == STATUS_SUCCESS && !Adapter.BypassHal());

    for (auto const &Order : Orders)
    {
        ChannelBusy = FALSE;
        Lists = Frees = Refused = 0;
        for (auto i = 0u; i < 3; i++)
        {
            BuildStatus = Order[i] == Outcome::Refused ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
            Send(Adapter, *NetRingGetPacketAtIndex(&Packets.Ring, i), Order[i]);
            HOST_CHECK_MSG(!ChannelBusy, "the channel stays busy after packet %u", i);
        }
        HOST_CHECK(!Refused && KeGetCurrentIrql() == PASSIVE_LEVEL);
        for (auto i = 0u; i < 3; i++)
            Adapter.CleanupNetPacket(*NetRingGetPacketAtIndex(&Packets.Ring, i));
        HOST_CHECK_MSG(!Lists, "%u lists are left", Lists);
    }
    return HOST_CHECK_DONE();
}
