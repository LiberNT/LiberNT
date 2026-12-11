/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Driver entry and miniport lifecycle
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

static NDIS_HANDLE IwlMiniportDriverHandle;

PVOID
IwlAllocate(
    _In_ SIZE_T Size)
{
    PVOID Buffer = ExAllocatePoolZero(NonPagedPoolNx, Size, IWL_TAG);

    return Buffer;
}

VOID
IwlFree(
    _In_opt_ PVOID Buffer)
{
    if (Buffer != NULL)
        ExFreePoolWithTag(Buffer, IWL_TAG);
}

VOID
IwlSleepMs(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Interval.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

static
NDIS_STATUS
IwlSetRegistrationAttributes(
    _In_ PIWL_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Registration;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Registration.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Registration.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Registration.MiniportAdapterContext = Adapter;
    Registration.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE |
                                  NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER |
                                  NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK;
    Registration.InterfaceType = NdisInterfacePci;

    return NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle,
                                      (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Registration);
}

static
NDIS_STATUS
IwlSetGeneralAttributes(
    _In_ PIWL_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;

    RtlZeroMemory(&General, sizeof(General));
    General.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.MediaType = NdisMediumNative802_11;
    General.PhysicalMediumType = NdisPhysicalMediumNative802_11;
    General.MtuSize = IWL_MTU_SIZE;
    General.MaxXmitLinkSpeed = IWL_LINK_SPEED_MAX_BPS;
    General.MaxRcvLinkSpeed = IWL_LINK_SPEED_MAX_BPS;
    General.XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    General.RcvLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    General.MediaConnectState = MediaConnectStateDisconnected;
    General.MediaDuplexState = MediaDuplexStateFull;
    General.LookaheadSize = IWL_MAX_80211_FRAME;
    General.MacOptions = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA |
                         NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
                         NDIS_MAC_OPTION_NO_LOOPBACK;
    General.SupportedPacketFilters = NDIS_PACKET_TYPE_DIRECTED |
                                     NDIS_PACKET_TYPE_MULTICAST |
                                     NDIS_PACKET_TYPE_ALL_MULTICAST |
                                     NDIS_PACKET_TYPE_BROADCAST;
    General.MaxMulticastListSize = 32;
    General.MacAddressLength = IWL_ADDRESS_LENGTH;
    RtlCopyMemory(General.PermanentMacAddress, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);
    RtlCopyMemory(General.CurrentMacAddress, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);
    General.AccessType = NET_IF_ACCESS_BROADCAST;
    General.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    General.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    General.IfType = IF_TYPE_IEEE80211;
    General.IfConnectorPresent = TRUE;
    General.SupportedOidList = (PNDIS_OID)IwlSupportedOids;
    General.SupportedOidListLength = IwlSupportedOidCount * sizeof(NDIS_OID);

    return NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle,
                                      (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&General);
}

VOID
IwlIndicateStatus(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    NDIS_STATUS_INDICATION Indication;

    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
    Indication.SourceHandle = Adapter->MiniportAdapterHandle;
    Indication.StatusCode = StatusCode;
    Indication.StatusBuffer = Buffer;
    Indication.StatusBufferSize = BufferSize;
    NdisMIndicateStatusEx(Adapter->MiniportAdapterHandle, &Indication);
}

VOID
IwlIndicateLinkState(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Connected)
{
    NDIS_LINK_STATE LinkState;
    ULONGLONG Speed = Connected ? IwlLinkSpeed(Adapter) : 0;

    RtlZeroMemory(&LinkState, sizeof(LinkState));
    LinkState.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState.Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState.Header.Size = NDIS_SIZEOF_LINK_STATE_REVISION_1;
    LinkState.MediaConnectState = Connected ? MediaConnectStateConnected : MediaConnectStateDisconnected;
    LinkState.MediaDuplexState = MediaDuplexStateFull;
    LinkState.XmitLinkSpeed = Speed != 0 ? Speed : NDIS_LINK_SPEED_UNKNOWN;
    LinkState.RcvLinkSpeed = Speed != 0 ? Speed : NDIS_LINK_SPEED_UNKNOWN;
    IwlIndicateStatus(Adapter, NDIS_STATUS_LINK_STATE, &LinkState, sizeof(LinkState));
}

VOID
IwlQueueWork(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Scan,
    _In_ BOOLEAN Connect)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Scan)
        Adapter->ScanQueued = TRUE;
    if (Connect)
    {
        Adapter->ConnectQueued = TRUE;
        Adapter->DisconnectQueued = FALSE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
    KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
}

static
VOID
NTAPI
IwlWorkerThread(
    _In_ PVOID Context)
{
    PIWL_ADAPTER Adapter = Context;
    LARGE_INTEGER Period;
    DOT11_SSID Ssid;
    DOT11_STATUS_INDICATION Confirm;
    NTSTATUS Status;
    KIRQL OldIrql;
    BOOLEAN Scan;
    BOOLEAN Connect;
    BOOLEAN Disconnect;
    BOOLEAN ForcePassive;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (;;)
    {
        Period.QuadPart = -(LONGLONG)IwlRxBaPollMs(Adapter) * 10000;
        KeWaitForSingleObject(&Adapter->WorkerEvent, Executive, KernelMode, FALSE, &Period);
        if (Adapter->WorkerStop)
            break;

        IwlCompletePendingOid(Adapter);

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Disconnect = Adapter->DisconnectQueued;
        Adapter->DisconnectQueued = FALSE;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (Disconnect)
            IwlMlmeLeave(Adapter, TRUE, DOT11_DISASSOC_REASON_RADIO_OFF);

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Scan = Adapter->ScanQueued;
        Ssid = Adapter->ScanSsid;
        ForcePassive = Adapter->ScanForcePassive;
        Adapter->ScanQueued = FALSE;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (Scan)
        {
            if (Adapter->HardwareReady && Adapter->RadioOn && !Adapter->Halting)
                Status = IwlScanRun(Adapter, Ssid.uSSIDLength != 0 ? &Ssid : NULL, ForcePassive);
            else
                Status = STATUS_DEVICE_NOT_READY;
            RtlZeroMemory(&Confirm, sizeof(Confirm));
            Confirm.uStatusType = DOT11_STATUS_SCAN_CONFIRM;
            Confirm.ndisStatus = NT_SUCCESS(Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE;
            IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_SCAN_CONFIRM, &Confirm, sizeof(Confirm));
        }

        IwlCompletePendingOid(Adapter);

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Disconnect = Adapter->DisconnectQueued;
        Connect = Adapter->ConnectQueued;
        Adapter->DisconnectQueued = FALSE;
        Adapter->ConnectQueued = FALSE;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (Disconnect)
            IwlMlmeLeave(Adapter, TRUE, DOT11_DISASSOC_REASON_RADIO_OFF);

        if (Connect)
            IwlMlmeConnect(Adapter);

        IwlCompletePendingOid(Adapter);
        IwlRxBaWork(Adapter);
        IwlMlmeCheckLink(Adapter);
    }

    IwlCompletePendingOid(Adapter);
    IwlMlmeLeave(Adapter, TRUE, DOT11_DISASSOC_REASON_OS);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
IwlStopWorker(
    _In_ PIWL_ADAPTER Adapter)
{
    KIRQL OldIrql;

    if (Adapter->WorkerThread == NULL)
        return;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->WorkerStop = TRUE;
    KeSetEvent(&Adapter->ScanCompleteEvent, IO_NETWORK_INCREMENT, FALSE);
    KeSetEvent(&Adapter->MlmeEvent, IO_NETWORK_INCREMENT, FALSE);
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
    KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
    KeWaitForSingleObject(Adapter->WorkerThread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Adapter->WorkerThread);
    Adapter->WorkerThread = NULL;
}

static
NTSTATUS
IwlStartWorker(
    _In_ PIWL_ADAPTER Adapter)
{
    HANDLE ThreadHandle;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, IwlWorkerThread, Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, NULL, KernelMode,
                                       (PVOID *)&Adapter->WorkerThread, NULL);
    ZwClose(ThreadHandle);
    ASSERT(NT_SUCCESS(Status));
    return Status;
}

static
VOID
IwlReleaseAdapter(
    _In_ PIWL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter->Halting = TRUE;
    Adapter->HardwareReady = FALSE;
    Adapter->DataPathRunning = FALSE;
    IwlTxFlushPending(Adapter, NDIS_STATUS_ADAPTER_REMOVED);
    IwlStopWorker(Adapter);
    IwlCompletePendingOid(Adapter);
    IwlTransClose(Adapter);
    IwlRxBaStopAll(Adapter, FALSE);
    if (Adapter->RxNblPool != NULL)
    {
        ASSERT(Adapter->RxOutstanding == 0);
        NdisFreeNetBufferListPool(Adapter->RxNblPool);
        Adapter->RxNblPool = NULL;
    }
    IwlFirmwareRelease(Adapter);
    IwlFree(Adapter);
}

static
NDIS_STATUS
NTAPI
IwlMiniportInitializeEx(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS InitParameters)
{
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    PIWL_ADAPTER Adapter;
    NDIS_STATUS Status;
    NTSTATUS NtStatus;

    UNREFERENCED_PARAMETER(MiniportDriverContext);

    Adapter = IwlAllocate(sizeof(*Adapter));
    if (Adapter == NULL)
        return NDIS_STATUS_RESOURCES;

    Adapter->MiniportAdapterHandle = MiniportAdapterHandle;
    KeInitializeSpinLock(&Adapter->CmdLock);
    KeInitializeSpinLock(&Adapter->NotifyLock);
    KeInitializeEvent(&Adapter->CmdSerialize, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Adapter->CmdEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->AliveWait.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->InitCompleteWait.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->SessionWait.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->MlmeEvent, SynchronizationEvent, FALSE);
    KeInitializeSpinLock(&Adapter->TxLock);
    KeInitializeEvent(&Adapter->WorkerEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter->ScanCompleteEvent, NotificationEvent, FALSE);
    KeInitializeSpinLock(&Adapter->StateLock);
    KeInitializeSpinLock(&Adapter->BssLock);
    IwlRxBaInitialize(Adapter);

    Adapter->OperationMode = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
    Adapter->CurrentPhyType = dot11_phy_type_erp;
    Adapter->RadioOn = TRUE;
    Adapter->AutoConfigEnabled = TRUE;
    Adapter->RtsThreshold = 2347;
    Adapter->FragmentationThreshold = 2346;
    Adapter->DesiredBssType = dot11_BSS_type_infrastructure;
    Adapter->AuthAlgorithm = DOT11_AUTH_ALGO_80211_OPEN;
    Adapter->UnicastCipher = DOT11_CIPHER_ALGO_NONE;
    Adapter->MulticastCipher = DOT11_CIPHER_ALGO_NONE;

    Status = IwlSetRegistrationAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        IwlFree(Adapter);
        return Status;
    }

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = IWL_TAG;
    Adapter->RxNblPool = NdisAllocateNetBufferListPool(MiniportAdapterHandle, &PoolParameters);
    if (Adapter->RxNblPool == NULL)
    {
        IwlFree(Adapter);
        return NDIS_STATUS_RESOURCES;
    }

    NtStatus = IwlTransOpen(Adapter, InitParameters->AllocatedResources);
    if (NT_SUCCESS(NtStatus))
        NtStatus = IwlFirmwareLoad(Adapter);
    if (NT_SUCCESS(NtStatus))
        NtStatus = IwlMvmStart(Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        DPRINT1("IWLAX: bring-up failed 0x%08lx\n", NtStatus);
        IwlReleaseAdapter(Adapter);
        return NDIS_STATUS_HARD_ERRORS;
    }

    Status = IwlSetGeneralAttributes(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Adapter->HardwareReady = TRUE;
        NtStatus = IwlStartWorker(Adapter);
        if (!NT_SUCCESS(NtStatus))
            Status = NDIS_STATUS_RESOURCES;
    }
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("IWLAX: registering the adapter failed 0x%08lx\n", Status);
        IwlReleaseAdapter(Adapter);
        return Status;
    }

    DPRINT1("IWLAX: adapter ready\n");
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
IwlMiniportHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    UNREFERENCED_PARAMETER(HaltAction);

    ASSERT(!((PIWL_ADAPTER)MiniportAdapterContext)->DataPathRunning);
    IwlReleaseAdapter(MiniportAdapterContext);
}

static
NDIS_STATUS
NTAPI
IwlMiniportPauseEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    PIWL_ADAPTER Adapter = MiniportAdapterContext;
    BOOLEAN Pending = FALSE;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(PauseParameters);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->DataPathRunning = FALSE;
    if (Adapter->RxOutstanding != 0)
    {
        Adapter->PausePending = TRUE;
        Pending = TRUE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    IwlTxFlushPending(Adapter, NDIS_STATUS_PAUSED);
    return Pending ? NDIS_STATUS_PENDING : NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
IwlMiniportRestartEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    PIWL_ADAPTER Adapter = MiniportAdapterContext;
    BOOLEAN Connected;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(RestartParameters);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->PausePending = FALSE;
    Adapter->DataPathRunning = TRUE;
    Connected = Adapter->LinkState == IwlLinkAssociated;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    IwlIndicateLinkState(Adapter, Connected);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
IwlMiniportCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    IwlCancelPendingOid(MiniportAdapterContext, RequestId);
}

static
VOID
NTAPI
IwlMiniportSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    UNREFERENCED_PARAMETER(PortNumber);

    IwlTxSendNetBufferLists(MiniportAdapterContext, NetBufferLists,
                            (SendFlags & NDIS_SEND_FLAGS_DISPATCH_LEVEL) != 0);
}

static
VOID
NTAPI
IwlMiniportReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(ReturnFlags);

    IwlRxReturnNetBufferLists(MiniportAdapterContext, NetBufferLists);
}

static
VOID
NTAPI
IwlMiniportCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static
VOID
NTAPI
IwlMiniportDevicePnpEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    PIWL_ADAPTER Adapter = MiniportAdapterContext;

    if (NetDevicePnPEvent->DevicePnPEvent == NdisDevicePnPEventSurpriseRemoved)
    {
        Adapter->Halting = TRUE;
        Adapter->DataPathRunning = FALSE;
        IwlTxFlushPending(Adapter, NDIS_STATUS_ADAPTER_REMOVED);
    }
}

static
VOID
NTAPI
IwlMiniportShutdownEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    PIWL_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(ShutdownAction);

    if (Adapter->Regs == NULL)
        return;

    if (Adapter->MsixMode)
    {
        IwlWrite32(Adapter, CSR_MSIX_FH_INT_MASK_AD, 0xFFFFFFFF);
        IwlWrite32(Adapter, CSR_MSIX_HW_INT_MASK_AD, 0xFFFFFFFF);
    }
    else
    {
        IwlWrite32(Adapter, CSR_INT_MASK, 0);
    }
    IwlWrite32(Adapter, CSR_RESET, CSR_RESET_REG_FLAG_STOP_MASTER | CSR_RESET_REG_FLAG_SW_RESET);
}

static
VOID
NTAPI
IwlMiniportUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (IwlMiniportDriverHandle != NULL)
    {
        NdisMDeregisterMiniportDriver(IwlMiniportDriverHandle);
        IwlMiniportDriverHandle = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Characteristics;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 20;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.MinorDriverVersion = 0;
    Characteristics.InitializeHandlerEx = IwlMiniportInitializeEx;
    Characteristics.HaltHandlerEx = IwlMiniportHaltEx;
    Characteristics.UnloadHandler = IwlMiniportUnload;
    Characteristics.PauseHandler = IwlMiniportPauseEx;
    Characteristics.RestartHandler = IwlMiniportRestartEx;
    Characteristics.OidRequestHandler = IwlMiniportOidRequest;
    Characteristics.SendNetBufferListsHandler = IwlMiniportSendNetBufferLists;
    Characteristics.ReturnNetBufferListsHandler = IwlMiniportReturnNetBufferLists;
    Characteristics.CancelSendHandler = IwlMiniportCancelSend;
    Characteristics.DevicePnPEventNotifyHandler = IwlMiniportDevicePnpEventNotify;
    Characteristics.ShutdownHandlerEx = IwlMiniportShutdownEx;
    Characteristics.CancelOidRequestHandler = IwlMiniportCancelOidRequest;

    return NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &IwlMiniportDriverHandle);
}
