/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS 6.30 miniport entry points and adapter lifecycle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

static NDIS_HANDLE gMiniportDriverHandle = NULL;

static
VOID
MrvlFreeAdapter(
    _In_ PMRVL_ADAPTER Adapter)
{
    MrvlIoStop(Adapter);
    MrvlChipTearDown(Adapter);
    if (Adapter->RxNblPool != NULL)
    {
        NdisFreeNetBufferListPool(Adapter->RxNblPool);
    }
    if (Adapter->Bss != NULL)
    {
        MrvlFree(Adapter->Bss);
    }
    NdisFreeSpinLock(&Adapter->Lock);
    MrvlFree(Adapter);
}

static
NDIS_STATUS
MrvlSetAttributes(
    _In_ PMRVL_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES RegAttr;
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES GenAttr;
    NDIS_STATUS Status;

    RtlZeroMemory(&RegAttr, sizeof(RegAttr));
    RegAttr.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    RegAttr.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    RegAttr.Header.Size = sizeof(RegAttr);
    RegAttr.MiniportAdapterContext = Adapter;
    RegAttr.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_NO_HALT_ON_SUSPEND |
                             NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK;
    RegAttr.InterfaceType = NdisInterfaceInternal;
    Status = NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&RegAttr);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        return Status;
    }

    RtlZeroMemory(&GenAttr, sizeof(GenAttr));
    GenAttr.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    GenAttr.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    GenAttr.Header.Size = sizeof(GenAttr);
    GenAttr.MediaType = NdisMediumNative802_11;
    GenAttr.PhysicalMediumType = NdisPhysicalMediumNative802_11;
    GenAttr.MtuSize = MRVL_MTU_SIZE;
    GenAttr.MaxXmitLinkSpeed = MRVL_MAX_LINK_SPEED_BPS;
    GenAttr.MaxRcvLinkSpeed = MRVL_MAX_LINK_SPEED_BPS;
    GenAttr.XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    GenAttr.RcvLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    GenAttr.MediaConnectState = MediaConnectStateDisconnected;
    GenAttr.MediaDuplexState = MediaDuplexStateFull;
    GenAttr.LookaheadSize = MRVL_MAX_FRAME_SIZE;
    GenAttr.MacOptions = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA |
                         NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
                         NDIS_MAC_OPTION_NO_LOOPBACK;
    GenAttr.SupportedPacketFilters = NDIS_PACKET_TYPE_DIRECTED |
                                     NDIS_PACKET_TYPE_MULTICAST |
                                     NDIS_PACKET_TYPE_ALL_MULTICAST |
                                     NDIS_PACKET_TYPE_BROADCAST;
    GenAttr.MaxMulticastListSize = 32;
    GenAttr.MacAddressLength = MRVL_ADDRESS_LENGTH;
    RtlCopyMemory(GenAttr.PermanentMacAddress, Adapter->PermanentAddress, MRVL_ADDRESS_LENGTH);
    RtlCopyMemory(GenAttr.CurrentMacAddress, Adapter->CurrentAddress, MRVL_ADDRESS_LENGTH);
    GenAttr.AccessType = NET_IF_ACCESS_BROADCAST;
    GenAttr.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    GenAttr.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    GenAttr.IfType = IF_TYPE_IEEE80211;
    GenAttr.IfConnectorPresent = TRUE;
    GenAttr.SupportedOidList = MrvlSupportedOids;
    GenAttr.SupportedOidListLength = MrvlSupportedOidCount * sizeof(NDIS_OID);
    return NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&GenAttr);
}

static
NDIS_STATUS
NTAPI
MrvlMiniportInitializeEx(
    _In_ NDIS_HANDLE NdisMiniportHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PMRVL_ADAPTER Adapter;
    NDIS_STATUS Status;
    NTSTATUS NtStatus;

    UNREFERENCED_PARAMETER(MiniportDriverContext);
    UNREFERENCED_PARAMETER(MiniportInitParameters);

    DPRINT("MRVL: InitializeEx\n");

    Adapter = MrvlAllocate(sizeof(*Adapter));
    if (Adapter == NULL)
    {
        return NDIS_STATUS_RESOURCES;
    }
    Adapter->MiniportAdapterHandle = NdisMiniportHandle;
    Adapter->LookaheadSize = MRVL_MAX_FRAME_SIZE;
    Adapter->RadioOn = TRUE;
    Adapter->AutoConfigEnabled = DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG;
    Adapter->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Adapter->UnicastCipher = DOT11_CIPHER_ALGO_NONE;
    Adapter->MulticastCipher = DOT11_CIPHER_ALGO_NONE;
    NdisAllocateSpinLock(&Adapter->Lock);
    KeInitializeMutex(&Adapter->EventLock, 0);
    KeInitializeSpinLock(&Adapter->WorkItemLock);
    KeInitializeSpinLock(&Adapter->TxLock);
    InitializeListHead(&Adapter->TxQueue);
    KeInitializeEvent(&Adapter->WorkItemsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter->ServiceStop, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->ServiceWake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter->RxDrained, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter->ScanIdle, NotificationEvent, TRUE);
    MrvlReorderInit(&Adapter->Reorder, MrvlIoDeliverRx, MrvlIoDiscardRx, Adapter);
    Adapter->Bss = MrvlAllocate(MRVL_BSS_MAX_ENTRIES * sizeof(*Adapter->Bss));
    if (Adapter->Bss == NULL)
    {
        MrvlFreeAdapter(Adapter);
        return NDIS_STATUS_RESOURCES;
    }

    NdisMGetDeviceProperty(NdisMiniportHandle, &Adapter->Pdo, NULL, NULL, NULL, NULL);
    if (Adapter->Pdo == NULL)
    {
        MrvlFreeAdapter(Adapter);
        return NDIS_STATUS_FAILURE;
    }

    {
        NET_BUFFER_LIST_POOL_PARAMETERS PoolParams;

        RtlZeroMemory(&PoolParams, sizeof(PoolParams));
        PoolParams.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
        PoolParams.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
        PoolParams.Header.Size = sizeof(PoolParams);
        PoolParams.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
        PoolParams.fAllocateNetBuffer = TRUE;
        PoolParams.PoolTag = MRVL_TAG;
        Adapter->RxNblPool = NdisAllocateNetBufferListPool(NdisMiniportHandle, &PoolParams);
        if (Adapter->RxNblPool == NULL)
        {
            MrvlFreeAdapter(Adapter);
            return NDIS_STATUS_RESOURCES;
        }
    }

    NtStatus = MrvlChipBringUp(Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        DPRINT1("MRVL: bring-up failed (0x%08lx)\n", NtStatus);
        MrvlFreeAdapter(Adapter);
        return NDIS_STATUS_FAILURE;
    }
    NtStatus = MrvlIoStart(Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        DPRINT1("MRVL: service thread failed (0x%08lx)\n", NtStatus);
        MrvlFreeAdapter(Adapter);
        return NDIS_STATUS_FAILURE;
    }

    Status = MrvlSetAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        MrvlFreeAdapter(Adapter);
        return Status;
    }

    DPRINT("MRVL: 88W8797 up, MAC %02x:%02x:%02x:%02x:%02x:%02x, firmware 0x%08lx\n",
            Adapter->PermanentAddress[0], Adapter->PermanentAddress[1], Adapter->PermanentAddress[2],
            Adapter->PermanentAddress[3], Adapter->PermanentAddress[4], Adapter->PermanentAddress[5],
            Adapter->FwRelease);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
MrvlMiniportHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    PMRVL_ADAPTER Adapter = MiniportAdapterContext;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(HaltAction);

    KeAcquireSpinLock(&Adapter->WorkItemLock, &OldIrql);
    InterlockedExchange(&Adapter->Halting, 1);
    KeReleaseSpinLock(&Adapter->WorkItemLock, OldIrql);
    KeWaitForSingleObject(&Adapter->WorkItemsDrainedEvent, Executive, KernelMode, FALSE, NULL);
    (VOID)MrvlPsSetLevel(Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING);
    MrvlIoStop(Adapter);
    MrvlIoFailQueuedSends(Adapter, NDIS_STATUS_FAILURE);
    MrvlIoResetReorder(Adapter);
    KeWaitForSingleObject(&Adapter->RxDrained, Executive, KernelMode, FALSE, NULL);
    MrvlFreeAdapter(Adapter);
}

static
NDIS_STATUS
NTAPI
MrvlMiniportPauseEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    PMRVL_ADAPTER Adapter = MiniportAdapterContext;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(PauseParameters);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    InterlockedExchange(&Adapter->Paused, 1);
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    MrvlIoResetReorder(Adapter);
    MrvlIoFailQueuedSends(Adapter, NDIS_STATUS_PAUSED);
    KeWaitForSingleObject(&Adapter->RxDrained, Executive, KernelMode, FALSE, NULL);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
MrvlMiniportRestartEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    PMRVL_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(RestartParameters);

    InterlockedExchange(&Adapter->Paused, 0);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
MrvlMiniportSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    UNREFERENCED_PARAMETER(PortNumber);

    MrvlIoQueueSend(MiniportAdapterContext, NetBufferLists, SendFlags);
}

static
VOID
NTAPI
MrvlMiniportReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(ReturnFlags);

    MrvlIoReturnNbls(MiniportAdapterContext, NetBufferLists);
}

static
VOID
NTAPI
MrvlMiniportCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static
VOID
NTAPI
MrvlMiniportCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    MrvlCancelScan(MiniportAdapterContext, RequestId);
}

static
VOID
NTAPI
MrvlMiniportDevicePnpEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetDevicePnPEvent);
}

static
VOID
NTAPI
MrvlMiniportShutdownEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(ShutdownAction);
}

static
VOID
NTAPI
MrvlMiniportUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (gMiniportDriverHandle != NULL)
    {
        NdisMDeregisterMiniportDriver(gMiniportDriverHandle);
        gMiniportDriverHandle = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Chars;
    NDIS_STATUS Status;

    DPRINT1("MRVL: DriverEntry\n");
    RtlZeroMemory(&Chars, sizeof(Chars));
    Chars.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Chars.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Chars.Header.Size = sizeof(Chars);
    Chars.MajorNdisVersion = 6;
    Chars.MinorNdisVersion = 30;
    Chars.MajorDriverVersion = 1;
    Chars.MinorDriverVersion = 0;
    Chars.InitializeHandlerEx = MrvlMiniportInitializeEx;
    Chars.HaltHandlerEx = MrvlMiniportHaltEx;
    Chars.UnloadHandler = MrvlMiniportUnload;
    Chars.PauseHandler = MrvlMiniportPauseEx;
    Chars.RestartHandler = MrvlMiniportRestartEx;
    Chars.OidRequestHandler = MrvlMiniportOidRequest;
    Chars.SendNetBufferListsHandler = MrvlMiniportSendNetBufferLists;
    Chars.ReturnNetBufferListsHandler = MrvlMiniportReturnNetBufferLists;
    Chars.CancelSendHandler = MrvlMiniportCancelSend;
    Chars.CancelOidRequestHandler = MrvlMiniportCancelOidRequest;
    Chars.DevicePnPEventNotifyHandler = MrvlMiniportDevicePnpEventNotify;
    Chars.ShutdownHandlerEx = MrvlMiniportShutdownEx;

    Status = NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Chars, &gMiniportDriverHandle);
    DPRINT1("MRVL: NdisMRegisterMiniportDriver returned 0x%08lx\n", Status);
    return (NTSTATUS)Status;
}
