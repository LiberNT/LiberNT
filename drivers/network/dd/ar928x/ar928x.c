/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver entry, miniport lifecycle, transmit queue and software CCMP
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#include "ar928x.h"

#define NDEBUG
#include <debug.h>

static NDIS_HANDLE AthnMiniportDriverHandle;

PVOID
AthnAllocate(
    _In_ SIZE_T Size)
{
    PVOID Buffer = ExAllocatePoolWithTag(NonPagedPool, Size, ATHN_TAG);

    if (Buffer)
        RtlZeroMemory(Buffer, Size);
    return Buffer;
}

VOID
AthnFree(
    _In_opt_ PVOID Buffer)
{
    if (Buffer)
        ExFreePoolWithTag(Buffer, ATHN_TAG);
}

VOID
AthnSleep(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

VOID
AthnWakeWorker(
    _In_ PATHN_ADAPTER Adapter)
{
    KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
}

static
ULONG
AthnNetBufferCount(
    _In_ PNET_BUFFER_LIST Nbl)
{
    PNET_BUFFER NetBuffer;
    ULONG Count = 0;

    for (NetBuffer = NET_BUFFER_LIST_FIRST_NB(Nbl); NetBuffer; NetBuffer = NET_BUFFER_NEXT_NB(NetBuffer))
        Count++;

    return Count;
}

static
VOID
AthnCompleteNbls(
    _In_ PATHN_ADAPTER Adapter,
    _In_opt_ PNET_BUFFER_LIST Nbls,
    _In_ NDIS_STATUS Status,
    _In_ BOOLEAN AtDispatch)
{
    PNET_BUFFER_LIST Nbl;

    if (!Nbls)
        return;

    for (Nbl = Nbls; Nbl; Nbl = NET_BUFFER_LIST_NEXT_NBL(Nbl))
        NET_BUFFER_LIST_STATUS(Nbl) = Status;

    NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle,
                                    Nbls,
                                    AtDispatch ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
}

VOID
AthnTxPump(
    _In_ PATHN_ADAPTER Adapter,
    _In_ BOOLEAN AtDispatch)
{
    PNET_BUFFER_LIST Nbl, Failed = NULL;
    PDOT11_EXTSTA_SEND_CONTEXT SendContext;
    PNET_BUFFER NetBuffer, Next;
    USHORT ExemptionAction;
    ULONG Count;

    for (;;)
    {
        NdisAcquireSpinLock(&Adapter->TxLock);
        Nbl = Adapter->TxQueueHead;
        if (!Nbl)
        {
            NdisReleaseSpinLock(&Adapter->TxLock);
            break;
        }
        NdisReleaseSpinLock(&Adapter->TxLock);

        Count = AthnNetBufferCount(Nbl);
        if (Count > ATHN_NTXBUFS || Adapter->LinkState != AthnLinkAssociated || !Adapter->DataPathRunning)
        {
            NdisAcquireSpinLock(&Adapter->TxLock);
            Adapter->TxQueueHead = NET_BUFFER_LIST_NEXT_NBL(Nbl);
            if (!Adapter->TxQueueHead)
                Adapter->TxQueueTail = NULL;
            NdisReleaseSpinLock(&Adapter->TxLock);
            NET_BUFFER_LIST_NEXT_NBL(Nbl) = Failed;
            Failed = Nbl;
            continue;
        }

        if (AthnFreeTxCount(Adapter) < Count)
            break;

        NdisAcquireSpinLock(&Adapter->TxLock);
        if (Adapter->TxQueueHead != Nbl)
        {
            NdisReleaseSpinLock(&Adapter->TxLock);
            continue;
        }
        Adapter->TxQueueHead = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        if (!Adapter->TxQueueHead)
            Adapter->TxQueueTail = NULL;
        NdisReleaseSpinLock(&Adapter->TxLock);
        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;

        SendContext = NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation);
        ExemptionAction = SendContext ? SendContext->usExemptionActionType : DOT11_EXEMPT_NO_EXEMPTION;

        for (NetBuffer = NET_BUFFER_LIST_FIRST_NB(Nbl); NetBuffer; NetBuffer = Next)
        {
            Next = NET_BUFFER_NEXT_NB(NetBuffer);
            if (!NT_SUCCESS(AthnSendNetBuffer(Adapter, NetBuffer, ExemptionAction, Next ? NULL : Nbl)) && !Next)
            {
                NET_BUFFER_LIST_NEXT_NBL(Nbl) = Failed;
                Failed = Nbl;
            }
        }
    }

    AthnCompleteNbls(Adapter, Failed, NDIS_STATUS_FAILURE, AtDispatch);
}

ULONG
AthnFrameHeaderLength(
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length)
{
    ULONG HeaderLength = DOT11_HEADER_LENGTH;

    if (Length < 2)
        return Length;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_CTRL)
        return min(Length, 16);

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_DATA)
    {
        if ((Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == (DOT11_FC1_TODS | DOT11_FC1_FROMDS))
            HeaderLength += ATHN_ADDRESS_LENGTH;
        if (Frame[0] & DOT11_QOS_SUBTYPE)
        {
            HeaderLength += 2;
            if (Frame[1] & 0x80)
                HeaderLength += 4;
        }
    }
    else if (Frame[1] & 0x80)
    {
        HeaderLength += 4;
    }

    return min(HeaderLength, Length);
}

static
const UCHAR*
AthnQosControl(
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length)
{
    ULONG Offset = DOT11_HEADER_LENGTH;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_DATA || !(Frame[0] & DOT11_QOS_SUBTYPE))
        return NULL;
    if ((Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == (DOT11_FC1_TODS | DOT11_FC1_FROMDS))
        Offset += ATHN_ADDRESS_LENGTH;
    return Offset + 2 <= Length ? Frame + Offset : NULL;
}

static
ULONG
AthnReplayCounterIndex(
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length)
{
    const UCHAR* Qos = AthnQosControl(Frame, Length);

    C_ASSERT(DOT11_QOS_TID_MASK < ATHN_REPLAY_COUNTERS - 1);
    return Qos ? (Qos[0] & DOT11_QOS_TID_MASK) : ATHN_REPLAY_COUNTERS - 1;
}

static
BOOLEAN
AthnUnsupportedDataFrame(
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length)
{
    const UCHAR* Qos;

    if (Length <= AthnFrameHeaderLength(Frame, Length))
        return TRUE;
    if ((Frame[1] & DOT11_FC1_MORE_FRAG) || (Frame[22] & DOT11_FRAGMENT_NUMBER_MASK))
        return TRUE;
    Qos = AthnQosControl(Frame, Length);
    return Qos && (Qos[0] & DOT11_QOS_AMSDU_PRESENT);
}

static
BOOLEAN
AthnAcceptDataFrame(
    _In_ PATHN_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Protected)
{
    static const UCHAR Rfc1042[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
    static const UCHAR Bridge[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0xf8 };
    ULONG HeaderLength = AthnFrameHeaderLength(Frame, Length);
    const UCHAR* Snap = Frame + HeaderLength;
    USHORT PacketType = (Frame[4] & 0x01) ? DOT11_EXEMPT_MULTICAST : DOT11_EXEMPT_UNICAST;
    PDOT11_PRIVACY_EXEMPTION Entry;
    BOOLEAN HasEtherType, Matched = FALSE, Accept = FALSE;
    ULONG i;

    HasEtherType = Length >= HeaderLength + 8 &&
                   (RtlEqualMemory(Snap, Rfc1042, sizeof(Rfc1042)) || RtlEqualMemory(Snap, Bridge, sizeof(Bridge)));

    NdisAcquireSpinLock(&Adapter->Lock);
    ASSERT(Adapter->PrivacyExemptionCount <= ATHN_MAX_PRIVACY_EXEMPTIONS);
    for (i = 0; HasEtherType && i < Adapter->PrivacyExemptionCount; i++)
    {
        Entry = &Adapter->PrivacyExemptions[i];
        if (!RtlEqualMemory(&Entry->usEtherType, Snap + 6, sizeof(Entry->usEtherType)) ||
            !(Entry->usExemptionPacketType & PacketType))
        {
            continue;
        }

        if (Entry->usExemptionActionType == DOT11_EXEMPT_ALWAYS)
        {
            Accept = !Protected;
            Matched = TRUE;
            break;
        }
        if (Entry->usExemptionActionType == DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE)
        {
            Accept = Protected || !Adapter->MgmtKeyValid;
            Matched = TRUE;
            break;
        }
    }
    /* IEEE 802.11 dot11ExcludeUnencrypted also covers group-addressed frames. */
    if (!Matched)
        Accept = Protected || !Adapter->ExcludeUnencrypted;
    NdisReleaseSpinLock(&Adapter->Lock);

    return Accept;
}

BOOLEAN
AthnSoftwareDecrypt(
    _In_ PATHN_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength = AthnFrameHeaderLength(Frame, *Length);
    PUCHAR Body = Frame + HeaderLength;
    BOOLEAN Group = (Frame[4] & 0x01) != 0;
    ULONG Counter = AthnReplayCounterIndex(Frame, *Length);
    ULONGLONG Pn = 0;
    UCHAR KeyId, Tk[16];
    BOOLEAN Valid;

    ASSERT(Counter < ATHN_REPLAY_COUNTERS);
    if (*Length < HeaderLength + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN)
        return FALSE;
    KeyId = Body[3] >> 6;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && (Group ? Adapter->GroupKeyValid[KeyId] : Adapter->MgmtKeyValid);
    if (Valid)
        RtlCopyMemory(Tk, Group ? Adapter->GroupKey[KeyId] : Adapter->MgmtTk, sizeof(Tk));
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    Valid = RsnaCcmpDecrypt(Tk, Frame, HeaderLength, Body, *Length - HeaderLength, Body, &Pn) == 0;
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    if (!Valid)
        return FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Group)
    {
        Valid = Pn > Adapter->GroupRxPn[KeyId][Counter];
        if (Valid)
            Adapter->GroupRxPn[KeyId][Counter] = Pn;
    }
    else
    {
        Valid = Pn > Adapter->DataRxPn[Counter];
        if (Valid)
            Adapter->DataRxPn[Counter] = Pn;
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    Frame[1] &= ~DOT11_FC1_PROTECTED;
    *Length -= RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
    return TRUE;
}

BOOLEAN
AthnSoftwareEncrypt(
    _In_ PATHN_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength, BodyLength;
    ULONGLONG Pn = 0;
    UCHAR Tk[16];
    BOOLEAN Valid;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_DATA || (Frame[4] & 0x01))
        return FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && Adapter->MgmtKeyValid;
    if (Valid)
    {
        Pn = ++Adapter->MgmtTxPn;
        RtlCopyMemory(Tk, Adapter->MgmtTk, sizeof(Tk));
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    HeaderLength = AthnFrameHeaderLength(Frame, *Length);
    BodyLength = *Length - HeaderLength;
    RtlMoveMemory(Frame + HeaderLength + RSNA_CCMP_HDR_LEN, Frame + HeaderLength, BodyLength);
    Frame[1] |= DOT11_FC1_PROTECTED;
    RsnaCcmpEncrypt(Tk, Frame, HeaderLength, Pn, 0,
                    Frame + HeaderLength + RSNA_CCMP_HDR_LEN, BodyLength,
                    Frame + HeaderLength);
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    *Length += RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
    return TRUE;
}

BOOLEAN
AthnProtectFrame(
    _In_ PATHN_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ USHORT ExemptionAction)
{
    BOOLEAN KeyAvailable, Required;

    if (ExemptionAction == DOT11_EXEMPT_ALWAYS)
        return TRUE;

    NdisAcquireSpinLock(&Adapter->Lock);
    KeyAvailable = Adapter->SoftwareCrypto && Adapter->MgmtKeyValid;
    Required = Adapter->UnicastCipher != DOT11_CIPHER_ALGO_NONE;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (!KeyAvailable)
        return !Required || ExemptionAction == DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE;

    return AthnSoftwareEncrypt(Adapter, Frame, Length);
}

VOID
AthnProcessFrame(
    _In_ PATHN_ADAPTER Adapter,
    _Inout_updates_bytes_(Length) PUCHAR Frame,
    _In_ ULONG Length,
    _In_ LONG Rssi)
{
    BOOLEAN Protected;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < 10)
        return;

    switch (Frame[0] & DOT11_FC0_TYPE_MASK)
    {
        case DOT11_FC0_TYPE_MGMT:
            AthnMlmeReceive(Adapter, Frame, Length, Rssi, FALSE);
            break;

        case DOT11_FC0_TYPE_DATA:
            Protected = (Frame[1] & DOT11_FC1_PROTECTED) != 0;
            if (AthnUnsupportedDataFrame(Frame, Length) ||
                (Protected && (!Adapter->SoftwareCrypto || !AthnSoftwareDecrypt(Adapter, Frame, &Length))) ||
                !AthnAcceptDataFrame(Adapter, Frame, Length, Protected))
            {
                Adapter->RxError++;
                break;
            }
            AthnReceiveData(Adapter, Frame, Length, Rssi, 0);
            break;

        default:
            break;
    }
}

static
VOID
NTAPI
AthnMiniportSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;
    BOOLEAN AtDispatch = NDIS_TEST_SEND_AT_DISPATCH_LEVEL(SendFlags) ? TRUE : FALSE;
    PNET_BUFFER_LIST Tail;

    UNREFERENCED_PARAMETER(PortNumber);

    if (!Adapter->DataPathRunning || Adapter->Halting)
    {
        AthnCompleteNbls(Adapter, NetBufferLists, NDIS_STATUS_PAUSED, AtDispatch);
        return;
    }

    if (Adapter->LinkState != AthnLinkAssociated)
    {
        AthnCompleteNbls(Adapter, NetBufferLists, NDIS_STATUS_MEDIA_DISCONNECTED, AtDispatch);
        return;
    }

    for (Tail = NetBufferLists; NET_BUFFER_LIST_NEXT_NBL(Tail); Tail = NET_BUFFER_LIST_NEXT_NBL(Tail))
    {
    }

    NdisAcquireSpinLock(&Adapter->TxLock);
    if (Adapter->TxQueueTail)
        NET_BUFFER_LIST_NEXT_NBL(Adapter->TxQueueTail) = NetBufferLists;
    else
        Adapter->TxQueueHead = NetBufferLists;
    Adapter->TxQueueTail = Tail;
    NdisReleaseSpinLock(&Adapter->TxLock);

    AthnTxPump(Adapter, AtDispatch);
}

static
VOID
NTAPI
AthnMiniportCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static
VOID
AthnFlushTxQueue(
    _In_ PATHN_ADAPTER Adapter,
    _In_ NDIS_STATUS Status)
{
    PNET_BUFFER_LIST Nbls;

    NdisAcquireSpinLock(&Adapter->TxLock);
    Nbls = Adapter->TxQueueHead;
    Adapter->TxQueueHead = NULL;
    Adapter->TxQueueTail = NULL;
    NdisReleaseSpinLock(&Adapter->TxLock);

    AthnCompleteNbls(Adapter, Nbls, Status, FALSE);
}

static
NDIS_STATUS
AthnSetRegistrationAttributes(
    _In_ PATHN_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Registration;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Registration.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Registration.Header.Size = sizeof(Registration);
    Registration.MiniportAdapterContext = Adapter;
    Registration.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_NO_HALT_ON_SUSPEND |
                                  NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK;
    Registration.InterfaceType = NdisInterfacePci;

    return NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle,
                                      (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Registration);
}

static
NDIS_STATUS
AthnSetGeneralAttributes(
    _In_ PATHN_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;

    RtlZeroMemory(&General, sizeof(General));
    General.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.Header.Size = sizeof(General);
    General.MediaType = NdisMediumNative802_11;
    General.PhysicalMediumType = NdisPhysicalMediumNative802_11;
    General.MtuSize = ATHN_MTU_SIZE;
    General.MaxXmitLinkSpeed = ATHN_LINK_SPEED_BPS;
    General.MaxRcvLinkSpeed = ATHN_LINK_SPEED_BPS;
    General.XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    General.RcvLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    General.MediaConnectState = MediaConnectStateDisconnected;
    General.MediaDuplexState = MediaDuplexStateFull;
    General.LookaheadSize = ATHN_MAX_80211_FRAME;
    General.MacOptions = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA |
                         NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
                         NDIS_MAC_OPTION_NO_LOOPBACK;
    General.SupportedPacketFilters = NDIS_PACKET_TYPE_DIRECTED |
                                     NDIS_PACKET_TYPE_MULTICAST |
                                     NDIS_PACKET_TYPE_ALL_MULTICAST |
                                     NDIS_PACKET_TYPE_BROADCAST;
    General.MaxMulticastListSize = 32;
    General.MacAddressLength = ATHN_ADDRESS_LENGTH;
    RtlCopyMemory(General.PermanentMacAddress, Adapter->PermanentAddress, ATHN_ADDRESS_LENGTH);
    RtlCopyMemory(General.CurrentMacAddress, Adapter->CurrentAddress, ATHN_ADDRESS_LENGTH);
    General.AccessType = NET_IF_ACCESS_BROADCAST;
    General.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    General.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    General.IfType = IF_TYPE_IEEE80211;
    General.IfConnectorPresent = TRUE;
    General.SupportedOidList = AthnSupportedOids;
    General.SupportedOidListLength = AthnSupportedOidCount * sizeof(NDIS_OID);

    return NdisMSetMiniportAttributes(Adapter->MiniportAdapterHandle,
                                      (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&General);
}

static
VOID
AthnReleaseAdapter(
    _In_ PATHN_ADAPTER Adapter)
{
    if (Adapter->WorkerThread)
    {
        Adapter->WorkerStop = TRUE;
        AthnWakeWorker(Adapter);
        KeWaitForSingleObject(&Adapter->WorkerStopped, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Adapter->WorkerThread);
        Adapter->WorkerThread = NULL;
    }

    Adapter->Halting = TRUE;
    if (Adapter->Registers)
        AthnHardwareShutdown(Adapter);
    AthnFlushTxQueue(Adapter, NDIS_STATUS_FAILURE);

    AthnPciCleanup(Adapter);

    if (Adapter->RxNblPool)
        NdisFreeNetBufferListPool(Adapter->RxNblPool);

    NdisFreeSpinLock(&Adapter->Lock);
    NdisFreeSpinLock(&Adapter->TxLock);
    AthnFree(Adapter);
}

static
NDIS_STATUS
NTAPI
AthnMiniportInitializeEx(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS InitParameters)
{
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    HANDLE ThreadHandle;
    PATHN_ADAPTER Adapter;
    NDIS_STATUS Status;
    NTSTATUS NtStatus;

    UNREFERENCED_PARAMETER(MiniportDriverContext);

    Adapter = AthnAllocate(sizeof(*Adapter));
    if (!Adapter)
        return NDIS_STATUS_RESOURCES;

    Adapter->MiniportAdapterHandle = MiniportAdapterHandle;
    NdisAllocateSpinLock(&Adapter->Lock);
    NdisAllocateSpinLock(&Adapter->TxLock);
    KeInitializeMutex(&Adapter->HardwareLock, 0);
    KeInitializeEvent(&Adapter->WorkerEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter->WorkerStopped, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->MlmeEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter->SaeEvent, SynchronizationEvent, FALSE);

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
    Adapter->LinkState = AthnLinkIdle;

    Status = AthnSetRegistrationAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Fail;

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = ATHN_TAG;
    Adapter->RxNblPool = NdisAllocateNetBufferListPool(MiniportAdapterHandle, &PoolParameters);
    if (!Adapter->RxNblPool)
    {
        Status = NDIS_STATUS_RESOURCES;
        goto Fail;
    }

    Status = AthnPciInitialize(Adapter, InitParameters);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Fail;

    NtStatus = AthnHardwareAttach(Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        DPRINT1("AR928X: hardware attach failed 0x%08lx\n", NtStatus);
        Status = NDIS_STATUS_ADAPTER_NOT_FOUND;
        goto Fail;
    }

    NtStatus = AthnHardwareInitialize(Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        DPRINT1("AR928X: hardware initialization failed 0x%08lx\n", NtStatus);
        Status = NDIS_STATUS_HARD_ERRORS;
        goto Fail;
    }

    Status = AthnSetGeneralAttributes(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        goto Fail;

    NtStatus = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, AthnWorkerThread, Adapter);
    if (!NT_SUCCESS(NtStatus))
    {
        Status = NDIS_STATUS_RESOURCES;
        goto Fail;
    }

    ObReferenceObjectByHandle(ThreadHandle, THREAD_ALL_ACCESS, NULL, KernelMode, (PVOID*)&Adapter->WorkerThread, NULL);
    ZwClose(ThreadHandle);

    DPRINT1("AR928X: adapter ready\n");
    return NDIS_STATUS_SUCCESS;

Fail:
    AthnReleaseAdapter(Adapter);
    return Status;
}

static
VOID
NTAPI
AthnMiniportHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(HaltAction);

    Adapter->DataPathRunning = FALSE;
    AthnReleaseAdapter(Adapter);
}

static
NDIS_STATUS
NTAPI
AthnMiniportPauseEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;
    ULONG Wait;

    UNREFERENCED_PARAMETER(PauseParameters);

    Adapter->DataPathRunning = FALSE;
    AthnFlushTxQueue(Adapter, NDIS_STATUS_PAUSED);
    for (Wait = 0; Wait < 500 && (Adapter->RxIndicated || Adapter->TxPending); Wait++)
        AthnSleep(2);

    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
AthnMiniportRestartEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(RestartParameters);

    Adapter->DataPathRunning = TRUE;
    AthnIndicateLinkState(Adapter, Adapter->LinkState == AthnLinkAssociated);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
AthnMiniportShutdownEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;

    UNREFERENCED_PARAMETER(ShutdownAction);

    Adapter->DataPathRunning = FALSE;
}

static
VOID
NTAPI
AthnMiniportDevicePnpEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    PATHN_ADAPTER Adapter = MiniportAdapterContext;

    if (NetDevicePnPEvent->DevicePnPEvent == NdisDevicePnPEventSurpriseRemoved)
    {
        Adapter->Halting = TRUE;
        Adapter->DataPathRunning = FALSE;
    }
}

static
VOID
NTAPI
AthnMiniportUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (AthnMiniportDriverHandle)
    {
        NdisMDeregisterMiniportDriver(AthnMiniportDriverHandle);
        AthnMiniportDriverHandle = NULL;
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
    Characteristics.Header.Size = sizeof(Characteristics);
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 20;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.MinorDriverVersion = 0;
    Characteristics.InitializeHandlerEx = AthnMiniportInitializeEx;
    Characteristics.HaltHandlerEx = AthnMiniportHaltEx;
    Characteristics.UnloadHandler = AthnMiniportUnload;
    Characteristics.PauseHandler = AthnMiniportPauseEx;
    Characteristics.RestartHandler = AthnMiniportRestartEx;
    Characteristics.OidRequestHandler = AthnMiniportOidRequest;
    Characteristics.SendNetBufferListsHandler = AthnMiniportSendNetBufferLists;
    Characteristics.ReturnNetBufferListsHandler = AthnMiniportReturnNetBufferLists;
    Characteristics.CancelSendHandler = AthnMiniportCancelSend;
    Characteristics.DevicePnPEventNotifyHandler = AthnMiniportDevicePnpEventNotify;
    Characteristics.ShutdownHandlerEx = AthnMiniportShutdownEx;
    Characteristics.CancelOidRequestHandler = AthnMiniportCancelOidRequest;

    return NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &AthnMiniportDriverHandle);
}
