/*
 * PROJECT:     LiberNT Kernel Debug Network Adapter
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Virtual adapter that reaches the network through the adapter the network debugger uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "basicnet.h"
#include <ndk/kdfuncs.h>
#include <kdnicshare.h>

C_ASSERT(KDNIC_FRAME_SIZE == BASICNET_FRAME_SIZE);

const BASICNET_PLATFORM BasicNetPlatform =
{
    "LiberNT Kernel Debug Network Adapter",
    NDIS_MINIPORT_ATTRIBUTES_NDIS_WDM | NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK,
    NdisInterfaceInternal
};

static volatile LONG KdNicAttached;

static
VOID
KdNicReadLink(
    _Inout_ PKDNET_SHARED_DATA Shared,
    _In_ PKDNIC_SHARE Share)
{
    Shared->LinkSpeed = Share->LinkSpeed;
    Shared->LinkDuplex = Share->LinkDuplex;
    *Shared->LinkState = Share->LinkUp;
}

static PKDNET_SHARED_DATA KdNicShared;

static
NTSTATUS
NTAPI
KdNicInitializeController(
    _In_ PKDNET_SHARED_DATA KdNet)
{
    PKDNIC_SHARE Share = KdNet->Hardware;

    ASSERT(Share->Signature == KDNIC_SHARE_SIGNATURE);
    ASSERT(!Share->Connected);
    RtlCopyMemory(KdNet->TargetMacAddress, Share->Address, MAC_ADDRESS_SIZE);
    KdNicReadLink(KdNet, Share);
    KdNicShared = KdNet;

    /* Frames from before a pause or sleep are stale */
    WriteRelease(&Share->Receive.Consumed, ReadAcquire(&Share->Receive.Produced));
    WriteRelease(&Share->Connected, TRUE);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
KdNicShutdownController(
    _In_ PVOID Adapter)
{
    WriteRelease(&((PKDNIC_SHARE)Adapter)->Connected, FALSE);
}

static
NTSTATUS
NTAPI
KdNicGetRxPacket(
    _In_ PVOID Adapter,
    _Out_ PULONG Handle,
    _Out_ PVOID *Packet,
    _Out_ PULONG Length)
{
    PKDNIC_SHARE Share = Adapter;
    PKDNIC_FRAME Frame;

    KdNicReadLink(KdNicShared, Share);
    Frame = KdNicRingNext(&Share->Receive);
    if (!Frame)
        return STATUS_IO_TIMEOUT;

    *Handle = 0;
    *Packet = Frame->Data;
    *Length = Frame->Length;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
KdNicReleaseRxPacket(
    _In_ PVOID Adapter,
    _In_ ULONG Handle)
{
    UNREFERENCED_PARAMETER(Handle);

    KdNicRingConsume(&((PKDNIC_SHARE)Adapter)->Receive);
}

static
NTSTATUS
NTAPI
KdNicGetTxPacket(
    _In_ PVOID Adapter,
    _Out_ PULONG Handle)
{
    *Handle = 0;
    return KdNicRingFree(&((PKDNIC_SHARE)Adapter)->Transmit) ? STATUS_SUCCESS : STATUS_IO_TIMEOUT;
}

static
PVOID
NTAPI
KdNicGetPacketAddress(
    _In_ PVOID Adapter,
    _In_ ULONG Handle)
{
    PKDNIC_FRAME Frame = KdNicRingFree(&((PKDNIC_SHARE)Adapter)->Transmit);

    UNREFERENCED_PARAMETER(Handle);

    ASSERT(Frame != NULL);
    return Frame->Data;
}

static
NTSTATUS
NTAPI
KdNicSendTxPacket(
    _In_ PVOID Adapter,
    _In_ ULONG Handle,
    _In_ ULONG Length)
{
    PKDNIC_SHARE Share = Adapter;
    PKDNIC_FRAME Frame = KdNicRingFree(&Share->Transmit);

    UNREFERENCED_PARAMETER(Handle);

    ASSERT(Frame != NULL);
    ASSERT(Length <= KDNIC_FRAME_SIZE);
    Frame->Length = Length;
    KdNicRingProduce(&Share->Transmit);
    return STATUS_SUCCESS;
}

static
PKDNIC_SHARE
KdNicFindShare(VOID)
{
    union
    {
        LONG Size;
        PHYSICAL_ADDRESS Address;
    } Value;
    RTL_QUERY_REGISTRY_TABLE Table[2];
    PKDNIC_SHARE Share;
    NTSTATUS Status;

    RtlZeroMemory(Table, sizeof(Table));
    RtlZeroMemory(&Value, sizeof(Value));
    Value.Size = -(LONG)sizeof(Value.Address);
    Table[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
    Table[0].Name = KDNIC_SHARE_VALUE;
    Table[0].EntryContext = &Value;
    Table[0].DefaultType = (REG_BINARY << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;
    Status = RtlQueryRegistryValues(RTL_REGISTRY_SERVICES, KDNIC_SHARE_KEY, Table, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return NULL;

    Share = MmGetVirtualForPhysical(Value.Address);
    if (!Share || Share->Signature != KDNIC_SHARE_SIGNATURE || Share->Version != KDNIC_SHARE_VERSION ||
        Share->Length != sizeof(*Share))
    {
        return NULL;
    }
    return Share;
}

VOID
BasicNetPlatformInitialize(VOID)
{
}

NDIS_STATUS
BasicNetPlatformAttach(
    _Inout_ PBASICNET_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    PKDNIC_SHARE Share;

    UNREFERENCED_PARAMETER(Resources);

    /* The device outlives the debugging mode: without the network debugger there is nothing to reach */
    Share = KdNicFindShare();
    if (!Share)
        return NDIS_STATUS_ADAPTER_NOT_FOUND;
    if (InterlockedExchange(&KdNicAttached, TRUE))
        return NDIS_STATUS_RESOURCE_CONFLICT;

    Adapter->Memory = Share;
    Adapter->MemoryLength = sizeof(*Share);
    Adapter->Nic.FunctionCount = KDNET_EXT_EXPORTS;
    Adapter->Nic.KdInitializeController = KdNicInitializeController;
    Adapter->Nic.KdShutdownController = KdNicShutdownController;
    Adapter->Nic.KdGetRxPacket = KdNicGetRxPacket;
    Adapter->Nic.KdReleaseRxPacket = KdNicReleaseRxPacket;
    Adapter->Nic.KdGetTxPacket = KdNicGetTxPacket;
    Adapter->Nic.KdGetPacketAddress = KdNicGetPacketAddress;
    Adapter->Nic.KdSendTxPacket = KdNicSendTxPacket;
    return NDIS_STATUS_SUCCESS;
}

VOID
BasicNetPlatformDetach(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    if (!Adapter->Memory)
        return;

    ASSERT(!((PKDNIC_SHARE)Adapter->Memory)->Connected);
    Adapter->Memory = NULL;
    InterlockedExchange(&KdNicAttached, FALSE);
}

VOID
BasicNetPlatformReset(
    _Inout_ PBASICNET_ADAPTER Adapter)
{
    /* The queues belong to the debugger as well */
    UNREFERENCED_PARAMETER(Adapter);
}

/* The debugger moves the frames whenever it looks for a break-in */
/* TODO: go on while KdDisableDebugger is in effect, when KdPollBreakIn does nothing */
VOID
BasicNetPlatformService(VOID)
{
    if (KdPollBreakIn())
        DbgBreakPointWithStatus(DBG_STATUS_CONTROL_C);
}
