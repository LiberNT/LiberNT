/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Mock NDIS, DMA and host-command support for iwlax unit tests
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include <stdlib.h>

TEST_HARNESS g_Test;

KIRQL
TestGetCurrentIrql(VOID)
{
    return g_Test.Irql;
}

VOID
TestSetCurrentIrql(
    _In_ KIRQL Irql)
{
    g_Test.Irql = Irql;
}

VOID
TestInitializeSpinLock(
    _Out_ PKSPIN_LOCK SpinLock)
{
    *SpinLock = 0;
}

VOID
TestAcquireSpinLock(
    _Inout_ PKSPIN_LOCK SpinLock,
    _Out_ PKIRQL OldIrql)
{
    ok(g_Test.Irql <= DISPATCH_LEVEL, "Invalid IRQL %u\n", g_Test.Irql);
    *OldIrql = g_Test.Irql;
    g_Test.Irql = DISPATCH_LEVEL;
    *SpinLock = 1;
}

VOID
TestReleaseSpinLock(
    _Inout_ PKSPIN_LOCK SpinLock,
    _In_ KIRQL NewIrql)
{
    *SpinLock = 0;
    g_Test.Irql = NewIrql;
}

VOID
TestAcquireSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ok(g_Test.Irql == DISPATCH_LEVEL, "Expected DISPATCH_LEVEL, got %u\n", g_Test.Irql);
    *SpinLock = 1;
}

VOID
TestReleaseSpinLockFromDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ok(g_Test.Irql == DISPATCH_LEVEL, "Expected DISPATCH_LEVEL, got %u\n", g_Test.Irql);
    *SpinLock = 0;
}

VOID
TestInitializeEvent(
    _Out_ PKEVENT Event,
    _In_ EVENT_TYPE Type,
    _In_ BOOLEAN State)
{
    RtlZeroMemory(Event, sizeof(*Event));
    Event->Header.Type = (UCHAR)Type;
    Event->Header.SignalState = State ? 1 : 0;
}

LONG
TestSetEvent(
    _Inout_ PKEVENT Event,
    _In_ KPRIORITY Increment,
    _In_ BOOLEAN Wait)
{
    LONG Previous = Event->Header.SignalState;

    UNREFERENCED_PARAMETER(Increment);
    UNREFERENCED_PARAMETER(Wait);
    Event->Header.SignalState = 1;
    return Previous;
}

VOID
TestClearEvent(
    _Inout_ PKEVENT Event)
{
    Event->Header.SignalState = 0;
}

NTSTATUS
TestWaitForSingleObject(
    _In_ PVOID Object,
    _In_ ULONG Reason,
    _In_ KPROCESSOR_MODE Mode,
    _In_ BOOLEAN Alertable,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    UNREFERENCED_PARAMETER(Reason);
    UNREFERENCED_PARAMETER(Mode);
    UNREFERENCED_PARAMETER(Alertable);
    UNREFERENCED_PARAMETER(Timeout);

    if (Event->Header.SignalState != 0)
    {
        if (Event->Header.Type == SynchronizationEvent)
            Event->Header.SignalState = 0;
        return STATUS_SUCCESS;
    }
    return STATUS_TIMEOUT;
}

ULONGLONG
TestQueryInterruptTime(VOID)
{
    return g_Test.InterruptTime;
}

VOID
TestStallExecutionProcessor(
    _In_ ULONG MicroSeconds)
{
    UNREFERENCED_PARAMETER(MicroSeconds);
}

PVOID
TestExAllocatePoolZero(
    _In_ ULONG PoolType,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    return calloc(1, NumberOfBytes ? NumberOfBytes : 1);
}

VOID
TestExFreePoolWithTag(
    _In_ PVOID P,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    free(P);
}

PVOID
IwlAllocate(
    _In_ SIZE_T Size)
{
    return calloc(1, Size ? Size : 1);
}

VOID
IwlFree(
    _In_opt_ PVOID Buffer)
{
    free(Buffer);
}

VOID
IwlSleepMs(
    _In_ ULONG Milliseconds)
{
    UNREFERENCED_PARAMETER(Milliseconds);
}

ULONG
IwlRead32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset)
{
    if (g_Test.RegReadHandler != NULL)
        return g_Test.RegReadHandler(Adapter, Offset);
    return 0;
}

VOID
IwlWrite32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    UNREFERENCED_PARAMETER(Adapter);
    g_Test.LastRegOffset = Offset;
    g_Test.LastRegValue = Value;
    g_Test.RegWriteCount++;
}

NTSTATUS
IwlAllocateDma(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Length,
    _Out_ PIWL_DMA Dma)
{
    PVOID Raw;
    ULONG_PTR Aligned;

    UNREFERENCED_PARAMETER(Adapter);
    Raw = calloc(1, Length + 4096 + sizeof(PVOID));
    if (Raw == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Aligned = ((ULONG_PTR)Raw + sizeof(PVOID) + 4095) & ~(ULONG_PTR)4095;
    ((PVOID *)Aligned)[-1] = Raw;
    Dma->Va = (PVOID)Aligned;
    Dma->Pa.QuadPart = (LONGLONG)Aligned;
    Dma->Length = Length;
    return STATUS_SUCCESS;
}

VOID
IwlFreeDma(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_DMA Dma)
{
    UNREFERENCED_PARAMETER(Adapter);
    if (Dma->Va != NULL)
    {
        free(((PVOID *)Dma->Va)[-1]);
        RtlZeroMemory(Dma, sizeof(*Dma));
    }
}

NTSTATUS
IwlTransSendCommand(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ UCHAR Version,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ USHORT Length,
    _Out_writes_bytes_opt_(ResponseLength) PVOID Response,
    _In_ ULONG ResponseLength,
    _Out_opt_ PULONG ReturnedLength)
{
    if (g_Test.CmdCount < TEST_MAX_CAPTURED_CMDS)
    {
        PTEST_CMD_RECORD Rec = &g_Test.Cmds[g_Test.CmdCount++];

        Rec->Group = Group;
        Rec->Command = Command;
        Rec->Version = Version;
        Rec->Length = Length;
        if (Data != NULL && Length != 0)
            RtlCopyMemory(Rec->Data, Data, min((ULONG)Length, (ULONG)TEST_MAX_CMD_BYTES));
    }

    if (ReturnedLength != NULL)
        *ReturnedLength = 0;
    if (g_Test.CmdHandler != NULL)
    {
        return g_Test.CmdHandler(Adapter, Group, Command, Version, Data, Length,
                                 Response, ResponseLength, ReturnedLength);
    }

    if (Response != NULL && ResponseLength != 0)
        RtlZeroMemory(Response, ResponseLength);
    return STATUS_SUCCESS;
}

NTSTATUS
IwlTransStartHardware(
    _In_ PIWL_ADAPTER Adapter)
{
    Adapter->DeviceEnabled = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
IwlTransStartFirmware(
    _In_ PIWL_ADAPTER Adapter)
{
    Adapter->FirmwareStarted = TRUE;
    return STATUS_SUCCESS;
}

VOID
IwlTransFirmwareAlive(
    _In_ PIWL_ADAPTER Adapter)
{
    UNREFERENCED_PARAMETER(Adapter);
}

VOID
IwlArmNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ UCHAR Group,
    _In_ UCHAR Command)
{
    UNREFERENCED_PARAMETER(Adapter);
    Wait->Group = Group;
    Wait->Command = Command;
    Wait->Armed = TRUE;
    Wait->Received = FALSE;
    g_Test.SessionArmed = TRUE;
}

NTSTATUS
IwlWaitNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ ULONG TimeoutMs)
{
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(TimeoutMs);
    Wait->Armed = FALSE;
    return g_Test.SessionWaitResult;
}

VOID
IwlMvmRxNotification(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_RX_PACKET Packet,
    _In_ ULONG PayloadLength)
{
    UNREFERENCED_PARAMETER(Adapter);
    g_Test.RxNotifCount++;
    g_Test.LastNotifGroup = Packet->Header.Group;
    g_Test.LastNotifCommand = Packet->Header.Command;
    g_Test.LastNotifSequence = Packet->Header.Sequence;
    g_Test.LastNotifLength = PayloadLength;
}

UCHAR
IwlMvmValidTxAntennas(
    _In_ PIWL_ADAPTER Adapter)
{
    return (UCHAR)(Adapter->NvmTxChains & 0x3);
}

UCHAR
IwlMvmValidRxAntennas(
    _In_ PIWL_ADAPTER Adapter)
{
    return (UCHAR)(Adapter->NvmRxChains & 0x3);
}

VOID
IwlIndicateStatus(
    _In_ PIWL_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    UNREFERENCED_PARAMETER(Adapter);
    g_Test.StatusCount++;
    g_Test.LastStatusCode = StatusCode;
    g_Test.LastStatusSize = min(BufferSize, (ULONG)sizeof(g_Test.LastStatusBuffer));
    if (Buffer != NULL && g_Test.LastStatusSize != 0)
        RtlCopyMemory(g_Test.LastStatusBuffer, Buffer, g_Test.LastStatusSize);
}

VOID
IwlQueueWork(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Scan,
    _In_ BOOLEAN Connect)
{
    if (Scan)
        Adapter->ScanQueued = TRUE;
    if (Connect)
    {
        Adapter->ConnectQueued = TRUE;
        Adapter->DisconnectQueued = FALSE;
    }
}

VOID
IwlIndicateLinkState(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Connected)
{
    UNREFERENCED_PARAMETER(Adapter);
    g_Test.ConnectedState = Connected;
}

PMDL
TestNdisAllocateMdl(
    _In_ NDIS_HANDLE Handle,
    _In_ PVOID VirtualAddress,
    _In_ ULONG Length)
{
    PMDL Mdl = calloc(1, sizeof(MDL));

    UNREFERENCED_PARAMETER(Handle);
    if (Mdl != NULL)
    {
        Mdl->StartVa = VirtualAddress;
        Mdl->ByteOffset = 0;
        Mdl->ByteCount = Length;
    }
    return Mdl;
}

VOID
TestNdisFreeMdl(
    _In_ PMDL Mdl)
{
    free(Mdl);
}

PNET_BUFFER_LIST
TestNdisAllocateNetBufferAndNetBufferList(
    _In_ NDIS_HANDLE Pool,
    _In_ USHORT ContextSize,
    _In_ USHORT ContextBackFill,
    _In_opt_ PMDL MdlChain,
    _In_ ULONG DataOffset,
    _In_ SIZE_T DataLength)
{
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER Nb;

    UNREFERENCED_PARAMETER(Pool);
    UNREFERENCED_PARAMETER(ContextSize);
    UNREFERENCED_PARAMETER(ContextBackFill);

    Nbl = calloc(1, sizeof(NET_BUFFER_LIST));
    Nb = calloc(1, sizeof(NET_BUFFER));
    if (Nbl == NULL || Nb == NULL)
    {
        free(Nbl);
        free(Nb);
        return NULL;
    }

    Nb->CurrentMdl = MdlChain;
    Nb->CurrentMdlOffset = DataOffset;
    Nb->DataLength = (ULONG)DataLength;
    Nbl->FirstNetBuffer = Nb;
    return Nbl;
}

VOID
TestNdisFreeNetBufferList(
    _In_ PNET_BUFFER_LIST Nbl)
{
    if (Nbl != NULL)
    {
        free(Nbl->FirstNetBuffer);
        free(Nbl);
    }
}

VOID
TestNdisMIndicateReceiveNetBufferLists(
    _In_ NDIS_HANDLE Handle,
    _In_ PNET_BUFFER_LIST Nbls,
    _In_ ULONG PortNumber,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    PNET_BUFFER_LIST Tail = Nbls;

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(PortNumber);
    UNREFERENCED_PARAMETER(Flags);

    while (Tail != NULL && Tail->Next != NULL)
        Tail = Tail->Next;
    if (Tail != NULL)
    {
        Tail->Next = g_Test.IndicatedRxHead;
        g_Test.IndicatedRxHead = Nbls;
    }
    g_Test.IndicatedRxCount += Count;
}

VOID
TestNdisMSendNetBufferListsComplete(
    _In_ NDIS_HANDLE Handle,
    _In_ PNET_BUFFER_LIST Nbls,
    _In_ ULONG Flags)
{
    PNET_BUFFER_LIST Walk;
    PNET_BUFFER_LIST Next;

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Flags);

    for (Walk = Nbls; Walk != NULL; Walk = Next)
    {
        Next = Walk->Next;
        Walk->Next = g_Test.CompletedTxHead;
        g_Test.CompletedTxHead = Walk;
        g_Test.CompletedTxCount++;
    }
}

VOID
TestNdisMPauseComplete(
    _In_ NDIS_HANDLE Handle)
{
    UNREFERENCED_PARAMETER(Handle);
    g_Test.PauseCompleteCount++;
}

VOID
TestNdisMOidRequestComplete(
    _In_ NDIS_HANDLE Handle,
    _In_ PNDIS_OID_REQUEST Request,
    _In_ NDIS_STATUS Status)
{
    UNREFERENCED_PARAMETER(Handle);
    g_Test.OidCompleteCount++;
    g_Test.LastCompletedOid = Request;
    g_Test.LastOidCompleteStatus = Status;
}

VOID
TestNdisMAllocateSharedMemory(
    _In_ NDIS_HANDLE Handle,
    _In_ ULONG Length,
    _In_ BOOLEAN Cached,
    _Out_ PVOID *Va,
    _Out_ PNDIS_PHYSICAL_ADDRESS Pa)
{
    IWL_DMA Dma = { 0 };

    UNREFERENCED_PARAMETER(Cached);
    if (NT_SUCCESS(IwlAllocateDma(Handle, Length, &Dma)))
    {
        *Va = Dma.Va;
        *Pa = Dma.Pa;
    }
    else
    {
        *Va = NULL;
        Pa->QuadPart = 0;
    }
}

VOID
TestNdisMFreeSharedMemory(
    _In_ NDIS_HANDLE Handle,
    _In_ ULONG Length,
    _In_ BOOLEAN Cached,
    _In_ PVOID Va,
    _In_ NDIS_PHYSICAL_ADDRESS Pa)
{
    IWL_DMA Dma;

    UNREFERENCED_PARAMETER(Cached);
    Dma.Va = Va;
    Dma.Pa = Pa;
    Dma.Length = Length;
    IwlFreeDma(Handle, &Dma);
}

NDIS_STATUS
TestNdisMMapIoSpace(
    _Out_ PVOID *Va,
    _In_ NDIS_HANDLE Handle,
    _In_ NDIS_PHYSICAL_ADDRESS Pa,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Pa);
    UNREFERENCED_PARAMETER(Length);
    *Va = NULL;
    return NDIS_STATUS_FAILURE;
}

VOID
TestNdisMUnmapIoSpace(
    _In_ NDIS_HANDLE Handle,
    _In_ PVOID Va,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Va);
    UNREFERENCED_PARAMETER(Length);
}

ULONG
TestNdisMGetBusData(
    _In_ NDIS_HANDLE Handle,
    _In_ ULONG WhichSpace,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(WhichSpace);
    UNREFERENCED_PARAMETER(Offset);
    RtlZeroMemory(Buffer, Length);
    return 0;
}

NDIS_STATUS
TestNdisMRegisterScatterGatherDma(
    _In_ NDIS_HANDLE Handle,
    _In_ PNDIS_SG_DMA_DESCRIPTION Desc,
    _Out_ NDIS_HANDLE *DmaHandle)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Desc);
    *DmaHandle = (NDIS_HANDLE)1;
    return NDIS_STATUS_SUCCESS;
}

VOID
TestNdisMDeregisterScatterGatherDma(
    _In_ NDIS_HANDLE DmaHandle)
{
    UNREFERENCED_PARAMETER(DmaHandle);
}

NDIS_STATUS
TestNdisMRegisterInterruptEx(
    _In_ NDIS_HANDLE Handle,
    _In_ NDIS_HANDLE Context,
    _In_ PNDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Chars,
    _Out_ NDIS_HANDLE *IntHandle)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Chars);
    *IntHandle = (NDIS_HANDLE)1;
    return NDIS_STATUS_SUCCESS;
}

VOID
TestNdisMDeregisterInterruptEx(
    _In_ NDIS_HANDLE IntHandle)
{
    UNREFERENCED_PARAMETER(IntHandle);
}

VOID
TestResetHarness(
    _Out_ PIWL_ADAPTER Adapter)
{
    RtlZeroMemory(&g_Test, sizeof(g_Test));
    RtlZeroMemory(Adapter, sizeof(*Adapter));
    g_Test.Irql = PASSIVE_LEVEL;
    g_Test.InterruptTime = 100ULL * 10000000ULL;
    g_Test.SessionWaitResult = STATUS_SUCCESS;

    Adapter->MiniportAdapterHandle = (NDIS_HANDLE)0x1000;
    Adapter->RxNblPool = (NDIS_HANDLE)0x2000;
    Adapter->DataPathRunning = TRUE;
    Adapter->ValidTxAntenna = 1;
    Adapter->NvmTxChains = 3;
    Adapter->NvmRxChains = 3;
    Adapter->MgmtRate = 0x4000;
    Adapter->PermanentAddress[0] = 0x78;
    Adapter->PermanentAddress[1] = 0x2B;
    Adapter->PermanentAddress[2] = 0x46;
    Adapter->PermanentAddress[3] = 0xD4;
    Adapter->PermanentAddress[4] = 0xD1;
    Adapter->PermanentAddress[5] = 0x40;

    KeInitializeSpinLock(&Adapter->CmdLock);
    KeInitializeSpinLock(&Adapter->NotifyLock);
    KeInitializeSpinLock(&Adapter->StateLock);
    KeInitializeSpinLock(&Adapter->TxLock);
    KeInitializeSpinLock(&Adapter->BssLock);
    KeInitializeEvent(&Adapter->CmdSerialize, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Adapter->CmdEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->WorkerEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter->MlmeEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->ScanCompleteEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->AliveWait.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->InitCompleteWait.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->SessionWait.Event, NotificationEvent, FALSE);
}

VOID
TestPopulateQuFirmwareVersions(
    _Out_ PIWL_FIRMWARE Firmware)
{
    static const IWL_FW_CMD_VERSION QuVersions[] =
    {
        { IWL_UCODE_ALIVE_NTFY, IWL_LEGACY_GROUP, 0, 6 },
        { IWL_NVM_GET_INFO, IWL_REGULATORY_AND_NVM_GROUP, 1, 4 },
        { IWL_SCAN_CFG_CMD, IWL_LONG_GROUP, 5, 0 },
        { IWL_SCAN_REQ_UMAC, IWL_LONG_GROUP, 15, 0 },
        { IWL_MCC_UPDATE_CMD, IWL_LONG_GROUP, 4, 5 },
        { IWL_PHY_CONTEXT_CMD, IWL_LONG_GROUP, 4, 0 },
        { IWL_ADD_STA, IWL_LONG_GROUP, 12, 0 },
        { IWL_REMOVE_STA, IWL_LONG_GROUP, 2, 0 },
        { IWL_TX_CMD, IWL_LONG_GROUP, 9, 7 },
        { IWL_TXPATH_FLUSH, IWL_LONG_GROUP, 2, 0 },
        { IWL_MAC_CONTEXT_CMD, IWL_LONG_GROUP, 5, 0 },
        { IWL_BINDING_CONTEXT_CMD, IWL_LONG_GROUP, 2, 0 },
        { IWL_MAC_PM_POWER_TABLE, IWL_LONG_GROUP, 1, 0 },
        { IWL_MCAST_FILTER_CMD, IWL_LONG_GROUP, 1, 0 },
        { IWL_REPLY_SF_CFG_CMD, IWL_LONG_GROUP, 3, 0 },
        { IWL_REPLY_BEACON_FILTERING_CMD, IWL_LONG_GROUP, 4, 0 },
        { IWL_SESSION_PROTECTION_CMD, IWL_MAC_CONF_GROUP, 1, 2 },
        { IWL_RLC_CONFIG_CMD, IWL_DATA_PATH_GROUP, 2, 0 },
        { IWL_TLC_MNG_CONFIG_CMD, IWL_DATA_PATH_GROUP, 4, 0 },
        { IWL_SCD_QUEUE_CONFIG_CMD, IWL_DATA_PATH_GROUP, 3, 0 },
        { IWL_SEC_KEY_CMD, IWL_DATA_PATH_GROUP, 1, 0 },
    };
    static const ULONG QuCapabilities[] =
    {
        IWL_UCODE_TLV_CAPA_LAR_SUPPORT,
        IWL_UCODE_TLV_CAPA_UMAC_SCAN,
        IWL_UCODE_TLV_CAPA_DS_PARAM_SET_IE_SUPPORT,
        IWL_UCODE_TLV_CAPA_SOC_LATENCY_SUPPORT,
        IWL_UCODE_TLV_CAPA_CDB_SUPPORT,
        IWL_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS,
        IWL_UCODE_TLV_CAPA_SESSION_PROT_CMD,
        IWL_UCODE_TLV_CAPA_CT_KILL_BY_FW,
        IWL_UCODE_TLV_CAPA_MCC_UPDATE_11AX_SUPPORT,
    };
    static const ULONG QuApis[] =
    {
        IWL_UCODE_TLV_API_WIFI_MCC_UPDATE,
        IWL_UCODE_TLV_API_REDUCED_SCAN_CONFIG,
        IWL_UCODE_TLV_API_SCAN_EXT_CHAN_VER,
    };
    ULONG Index;

    RtlZeroMemory(Firmware, sizeof(*Firmware));
    Firmware->PhySku = (3UL << 16) | (3UL << 20);
    Firmware->CmdVersionCount = RTL_NUMBER_OF(QuVersions);
    RtlCopyMemory(Firmware->CmdVersions, QuVersions, sizeof(QuVersions));
    for (Index = 0; Index < RTL_NUMBER_OF(QuCapabilities); Index++)
        Firmware->Capabilities[QuCapabilities[Index] / 32] |= 1UL << (QuCapabilities[Index] % 32);
    for (Index = 0; Index < RTL_NUMBER_OF(QuApis); Index++)
        Firmware->Api[QuApis[Index] / 32] |= 1UL << (QuApis[Index] % 32);
}
