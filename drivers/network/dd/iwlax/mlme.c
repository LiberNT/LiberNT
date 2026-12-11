/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Station MLME, Native 802.11 status indications and receive path
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

#define IWL_RX_PACKET_TAG               'RxwI'

#define IWL_DOT11_FC0_TYPE_MASK         0x0C
#define IWL_DOT11_FC0_TYPE_MGMT         0x00
#define IWL_DOT11_FC0_TYPE_DATA         0x08
#define IWL_DOT11_FC0_SUBTYPE_MASK      0xF0
#define IWL_DOT11_SUBTYPE_ASSOC_REQ     0x00
#define IWL_DOT11_SUBTYPE_ASSOC_RESP    0x10
#define IWL_DOT11_SUBTYPE_PROBE_RESP    0x50
#define IWL_DOT11_SUBTYPE_BEACON        0x80
#define IWL_DOT11_SUBTYPE_DISASSOC      0xA0
#define IWL_DOT11_SUBTYPE_AUTH          0xB0
#define IWL_DOT11_SUBTYPE_DEAUTH        0xC0
#define IWL_DOT11_SUBTYPE_ACTION        0xD0
#define IWL_DOT11_FC0_QOS_SUBTYPE       0x80
#define IWL_DOT11_FC0_NODATA_BIT        0x40

#define IWL_DOT11_FC1_DIR_MASK          0x03
#define IWL_DOT11_FC1_TODS              0x01
#define IWL_DOT11_FC1_FROMDS            0x02
#define IWL_DOT11_FC1_RETRY             0x08
#define IWL_DOT11_FC1_PROTECTED         0x40
#define IWL_DOT11_FC1_ORDER             0x80

#define IWL_DOT11_QOS_AMSDU             0x80
#define IWL_DOT11_CCMP_EXTIV            0x20

#define IWL_DOT11_IE_SSID               0
#define IWL_DOT11_IE_RATES              1
#define IWL_DOT11_IE_HT_CAP             45
#define IWL_DOT11_IE_RSN                48
#define IWL_DOT11_IE_EXT_RATES          50
#define IWL_DOT11_RATE_HT_SELECTOR      0x7F

#define IWL_CAP_ESS                     0x0001
#define IWL_CAP_PRIVACY                 0x0010
#define IWL_CAP_SHORT_PREAMBLE          0x0020
#define IWL_CAP_SHORT_SLOT              0x0400

#define IWL_JOIN_ATTEMPTS               2
#define IWL_MLME_RETRIES                3
#define IWL_AUTH_TIMEOUT_MS             500
#define IWL_ASSOC_TIMEOUT_MS            500
#define IWL_LISTEN_INTERVAL             10
#define IWL_DEAUTH_REASON_LEAVING       3
#define IWL_ASSOC_RESP_FIXED_LENGTH     6
#define IWL_ACTION_CATEGORY_BLOCK_ACK   3
#define IWL_ACTION_ADDBA_REQUEST        0
#define IWL_ACTION_ADDBA_RESPONSE       1
#define IWL_ADDBA_REQUEST_LENGTH        9
#define IWL_ADDBA_RESPONSE_LENGTH       9
#define IWL_STATUS_REQUEST_DECLINED     37
#define IWL_STATUS_SUCCESS              0
#define IWL_ACTION_DELBA                2
#define IWL_DELBA_LENGTH                6
#define IWL_ADDBA_PARAM_POLICY_IMMEDIATE 0x0002
#define IWL_ADDBA_PARAM_TID_MASK        0x003C
#define IWL_ADDBA_PARAM_TID_SHIFT       2
#define IWL_ADDBA_PARAM_BUFFER_SHIFT    6
#define IWL_DELBA_PARAM_INITIATOR       0x0800
#define IWL_DELBA_PARAM_TID_SHIFT       12
#define IWL_BEACON_LOSS_MIN_100NS       (10ULL * 10000000ULL)

typedef struct _IWL_RX_PACKET_CTX
{
    DOT11_EXTSTA_RECV_CONTEXT Context;
    PMDL Mdl;
    ULONG Length;
    UCHAR Data[];
} IWL_RX_PACKET_CTX, *PIWL_RX_PACKET_CTX;

static const UCHAR IwlBroadcast[IWL_ADDRESS_LENGTH] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static const UCHAR IwlRates24[] = { 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24 };
static const UCHAR IwlExtRates24[] = { 0x30, 0x48, 0x60, 0x6C };
static const UCHAR IwlRates5[] = { 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C };
static const UCHAR IwlSnapEapol[8] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E };

static
LONG
IwlEnergyToRssi(
    _In_ UCHAR EnergyA,
    _In_ UCHAR EnergyB)
{
    LONG A = EnergyA != 0 ? -(LONG)EnergyA : -128;
    LONG B = EnergyB != 0 ? -(LONG)EnergyB : -128;

    return max(A, B);
}

static
ULONG
IwlRxDataHeaderLength(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    ULONG HeaderLength = IWL_DOT11_HEADER_LENGTH;

    if (Length < IWL_DOT11_HEADER_LENGTH)
        return 0;
    if ((Frame[1] & IWL_DOT11_FC1_DIR_MASK) == (IWL_DOT11_FC1_TODS | IWL_DOT11_FC1_FROMDS))
        HeaderLength += IWL_ADDRESS_LENGTH;
    if (Frame[0] & IWL_DOT11_FC0_QOS_SUBTYPE)
    {
        HeaderLength += 2;
        if (Frame[1] & IWL_DOT11_FC1_ORDER)
            HeaderLength += 4;
    }

    return HeaderLength <= Length ? HeaderLength : 0;
}

static
VOID
IwlFreeRxNbl(
    _In_ PNET_BUFFER_LIST Nbl)
{
    PIWL_RX_PACKET_CTX Packet = Nbl->MiniportReserved[0];

    NdisFreeNetBufferList(Nbl);
    if (Packet != NULL)
    {
        NdisFreeMdl(Packet->Mdl);
        ExFreePoolWithTag(Packet, IWL_RX_PACKET_TAG);
    }
}

static
VOID
IwlReleaseHeldRx(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN Indicate,
    _In_ BOOLEAN MarkAssociated)
{
    PNET_BUFFER_LIST Head;
    PNET_BUFFER_LIST Next;
    ULONG Count;
    BOOLEAN Deliver = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (MarkAssociated)
        Adapter->LinkState = IwlLinkAssociated;
    Head = Adapter->HeldRxHead;
    Count = Adapter->HeldRxCount;
    Adapter->HeldRxHead = NULL;
    Adapter->HeldRxTail = NULL;
    Adapter->HeldRxCount = 0;
    if (Head != NULL && Indicate && Adapter->DataPathRunning && !Adapter->Halting && !Adapter->PausePending)
    {
        InterlockedExchangeAdd(&Adapter->RxOutstanding, (LONG)Count);
        Deliver = TRUE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Head == NULL)
        return;

    if (Deliver)
    {
        NdisMIndicateReceiveNetBufferLists(Adapter->MiniportAdapterHandle,
                                           Head,
                                           NDIS_DEFAULT_PORT_NUMBER,
                                           Count,
                                           0);
        return;
    }

    for (; Head != NULL; Head = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Head);
        IwlFreeRxNbl(Head);
    }
}

static
ULONG
IwlBuildMgmtHeader(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_(IWL_DOT11_HEADER_LENGTH) PUCHAR Frame,
    _In_ UCHAR Subtype,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid);

VOID
IwlSendAddbaResponse(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ const IWL_ADDBA_REQUEST *Request,
    _In_ USHORT Status,
    _In_ USHORT WinSize)
{
    UCHAR Frame[IWL_DOT11_HEADER_LENGTH + IWL_ADDBA_RESPONSE_LENGTH];
    ULONG Length = IwlBuildMgmtHeader(Adapter, Frame, IWL_DOT11_SUBTYPE_ACTION, Bssid);
    USHORT Parameters = Request->Parameters;
    NTSTATUS SendStatus;

    if (Status == IWL_STATUS_SUCCESS)
    {
        ASSERT(WinSize != 0 && WinSize <= IWL_RX_BA_WINDOW);
        Parameters = (USHORT)((Parameters & (IWL_ADDBA_PARAM_TID_MASK | IWL_ADDBA_PARAM_POLICY_IMMEDIATE)) |
                              (WinSize << IWL_ADDBA_PARAM_BUFFER_SHIFT));
    }

    Frame[Length++] = IWL_ACTION_CATEGORY_BLOCK_ACK;
    Frame[Length++] = IWL_ACTION_ADDBA_RESPONSE;
    Frame[Length++] = Request->Dialog;
    Frame[Length++] = (UCHAR)Status;
    Frame[Length++] = (UCHAR)(Status >> 8);
    Frame[Length++] = (UCHAR)Parameters;
    Frame[Length++] = (UCHAR)(Parameters >> 8);
    Frame[Length++] = (UCHAR)Request->Timeout;
    Frame[Length++] = (UCHAR)(Request->Timeout >> 8);
    ASSERT(Length == sizeof(Frame));

    SendStatus = IwlTxSendManagement(Adapter, Frame, Length);
    DPRINT1("IWLAX: BlockAck for TID %u answered with status %u, window %u (0x%08lx)\n",
            (Request->Parameters & IWL_ADDBA_PARAM_TID_MASK) >> IWL_ADDBA_PARAM_TID_SHIFT,
            Status, WinSize, SendStatus);
}

static
VOID
IwlRxHandleManagement(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor,
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength)
{
    UCHAR Subtype = Frame[0] & IWL_DOT11_FC0_SUBTYPE_MASK;
    ULONG HeaderLength = IWL_DOT11_HEADER_LENGTH + ((Frame[1] & IWL_DOT11_FC1_ORDER) ? 4 : 0);
    ULONG PadLength = (Descriptor->MacFlags2 & IWL_RX_MPDU_MFLG2_PAD) ? 2 : 0;
    ULONG TrailerLength = IWL_RX_MPDU_MFLG1_MIC_CRC_LEN(Descriptor->MacFlags1);
    const UCHAR *Body;
    ULONG BodyLength;
    BOOLEAN WakeWorker = FALSE;
    BOOLEAN DeclineAddba = FALSE;
    UCHAR Bssid[IWL_ADDRESS_LENGTH];
    IWL_ADDBA_REQUEST Addba = { 0 };

    if (MpduLength < HeaderLength + PadLength + TrailerLength)
        return;

    Body = Frame + HeaderLength + PadLength;
    BodyLength = MpduLength - HeaderLength - PadLength - TrailerLength;

    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    switch (Subtype)
    {
        case IWL_DOT11_SUBTYPE_AUTH:
            if (Adapter->MlmeExpect == IWL_DOT11_SUBTYPE_AUTH &&
                BodyLength >= 6 &&
                RtlEqualMemory(Frame + 10, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH) &&
                (Body[0] | (Body[1] << 8)) == 0 &&
                (Body[2] | (Body[3] << 8)) == 2)
            {
                Adapter->MlmeStatus = (USHORT)(Body[4] | (Body[5] << 8));
                Adapter->MlmeAnswered = TRUE;
                Adapter->MlmeExpect = 0;
                KeSetEvent(&Adapter->MlmeEvent, IO_NETWORK_INCREMENT, FALSE);
            }
            break;

        case IWL_DOT11_SUBTYPE_ASSOC_RESP:
            if (Adapter->MlmeExpect == IWL_DOT11_SUBTYPE_ASSOC_RESP &&
                BodyLength >= 6 &&
                RtlEqualMemory(Frame + 10, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH))
            {
                Adapter->MlmeStatus = (USHORT)(Body[2] | (Body[3] << 8));
                Adapter->MlmeAid = (USHORT)((Body[4] | (Body[5] << 8)) & 0x3FFF);
                Adapter->AssocResponseIeLength = min(BodyLength, (ULONG)IWL_MAX_IE_BYTES);
                RtlCopyMemory(Adapter->AssocResponseIes, Body, Adapter->AssocResponseIeLength);
                Adapter->MlmeAnswered = TRUE;
                Adapter->MlmeExpect = 0;
                KeSetEvent(&Adapter->MlmeEvent, IO_NETWORK_INCREMENT, FALSE);
            }
            break;

        case IWL_DOT11_SUBTYPE_DEAUTH:
        case IWL_DOT11_SUBTYPE_DISASSOC:
            if (Adapter->LinkState == IwlLinkAssociated &&
                RtlEqualMemory(Frame + 10, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH) &&
                (RtlEqualMemory(Frame + 4, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH) ||
                 RtlEqualMemory(Frame + 4, IwlBroadcast, IWL_ADDRESS_LENGTH)))
            {
                USHORT ReasonCode = BodyLength >= 2 ? (USHORT)(Body[0] | (Body[1] << 8)) : 0;

                Adapter->LinkLost = TRUE;
                Adapter->LinkLostReason = (Subtype == IWL_DOT11_SUBTYPE_DEAUTH ?
                                           DOT11_DISASSOC_REASON_PEER_DEAUTHENTICATED :
                                           DOT11_DISASSOC_REASON_PEER_DISASSOCIATED) |
                                          (ReasonCode & DOT11_ASSOC_STATUS_REASON_CODE_MASK);
                WakeWorker = TRUE;
                DPRINT1("IWLAX: AP sent %s reason %u\n",
                        Subtype == IWL_DOT11_SUBTYPE_DEAUTH ? "deauthentication" : "disassociation",
                        ReasonCode);
            }
            break;

        case IWL_DOT11_SUBTYPE_ACTION:
            if (Adapter->LinkState != IwlLinkAssociated ||
                BodyLength < 2 ||
                Body[0] != IWL_ACTION_CATEGORY_BLOCK_ACK ||
                !RtlEqualMemory(Frame + 4, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH) ||
                !RtlEqualMemory(Frame + 10, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH))
            {
                break;
            }
            if (Body[1] == IWL_ACTION_ADDBA_REQUEST && BodyLength >= IWL_ADDBA_REQUEST_LENGTH)
            {
                ULONG Tid;

                Addba.Dialog = Body[2];
                Addba.Parameters = (USHORT)(Body[3] | (Body[4] << 8));
                Addba.Timeout = (USHORT)(Body[5] | (Body[6] << 8));
                Addba.Ssn = (USHORT)((Body[7] | (Body[8] << 8)) >> 4);
                Tid = (Addba.Parameters & IWL_ADDBA_PARAM_TID_MASK) >> IWL_ADDBA_PARAM_TID_SHIFT;
                if (Tid < IWL_RX_BA_MAX_TID && (Addba.Parameters & IWL_ADDBA_PARAM_POLICY_IMMEDIATE))
                {
                    Adapter->AddbaRequest[Tid] = Addba;
                    Adapter->AddbaStartMask |= 1UL << Tid;
                    Adapter->AddbaStopMask &= ~(1UL << Tid);
                    WakeWorker = TRUE;
                }
                else
                {
                    RtlCopyMemory(Bssid, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH);
                    DeclineAddba = TRUE;
                }
            }
            else if (Body[1] == IWL_ACTION_DELBA && BodyLength >= IWL_DELBA_LENGTH)
            {
                USHORT Parameters = (USHORT)(Body[2] | (Body[3] << 8));
                ULONG Tid = Parameters >> IWL_DELBA_PARAM_TID_SHIFT;

                if ((Parameters & IWL_DELBA_PARAM_INITIATOR) && Tid < IWL_RX_BA_MAX_TID)
                {
                    Adapter->AddbaStartMask &= ~(1UL << Tid);
                    Adapter->AddbaStopMask |= 1UL << Tid;
                    WakeWorker = TRUE;
                }
            }
            break;

        default:
            break;
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);

    if (DeclineAddba)
        IwlSendAddbaResponse(Adapter, Bssid, &Addba, IWL_STATUS_REQUEST_DECLINED, 0);
    if (WakeWorker)
        KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
}

VOID
IwlRxDeliverData(
    _In_ PIWL_ADAPTER Adapter,
    _In_ const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor,
    _In_reads_bytes_(MpduLength) const UCHAR *Frame,
    _In_ ULONG MpduLength,
    _Inout_ PIWL_RX_CHAIN Chain)
{
    ULONG HeaderLength;
    ULONG PadLength;
    ULONG TrailerLength;
    ULONG IvLength = 0;
    ULONG PayloadLength;
    ULONG OutLength;
    ULONG Tid;
    ULONG QosOffset = 0;
    const UCHAR *Payload;
    BOOLEAN Protected;
    BOOLEAN HasQos;
    BOOLEAN IsMulticast;
    BOOLEAN IsAmsdu;
    UCHAR SubframeIdx;
    UCHAR KeyId = 0;
    ULONGLONG Pn = 0;
    USHORT SeqCtrl;
    BOOLEAN Retry;
    BOOLEAN Accept = FALSE;
    ULONG Frequency = 0;
    ULONG PhyId = 0;
    PIWL_RX_PACKET_CTX Packet;
    PNET_BUFFER_LIST Nbl;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!Adapter->DataPathRunning || Adapter->Halting || Adapter->RxNblPool == NULL)
        return;
    if (Frame[0] & IWL_DOT11_FC0_NODATA_BIT)
        return;
    if ((Frame[1] & IWL_DOT11_FC1_DIR_MASK) != IWL_DOT11_FC1_FROMDS)
        return;

    HeaderLength = IwlRxDataHeaderLength(Frame, MpduLength);
    if (HeaderLength == 0)
        return;

    IsMulticast = (Frame[4] & 0x01) != 0;
    if (!IsMulticast && !RtlEqualMemory(Frame + 4, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH))
        return;

    HasQos = (Frame[0] & IWL_DOT11_FC0_QOS_SUBTYPE) != 0;
    if (HasQos)
    {
        QosOffset = HeaderLength - ((Frame[1] & IWL_DOT11_FC1_ORDER) ? 6 : 2);
        Tid = Frame[QosOffset] & 0x0F;
    }
    else
    {
        Tid = IWL_RX_SEQ_SLOTS - 1;
    }
    ASSERT(Tid < IWL_RX_SEQ_SLOTS);

    Protected = (Frame[1] & IWL_DOT11_FC1_PROTECTED) != 0;
    PadLength = (Descriptor->MacFlags2 & IWL_RX_MPDU_MFLG2_PAD) ? 2 : 0;
    TrailerLength = IWL_RX_MPDU_MFLG1_MIC_CRC_LEN(Descriptor->MacFlags1);
    IsAmsdu = (Descriptor->MacFlags2 & IWL_RX_MPDU_MFLG2_AMSDU) != 0;
    SubframeIdx = Descriptor->AmsduInfo & IWL_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK;

    if (Protected)
    {
        const UCHAR *Iv;

        if ((Descriptor->Status & IWL_RX_MPDU_RES_STATUS_SEC_ENC_MSK) != IWL_RX_MPDU_RES_STATUS_SEC_CCM_ENC ||
            (Descriptor->Status & (IWL_RX_MPDU_RES_STATUS_DEC_DONE | IWL_RX_MPDU_RES_STATUS_MIC_OK)) !=
            (IWL_RX_MPDU_RES_STATUS_DEC_DONE | IWL_RX_MPDU_RES_STATUS_MIC_OK))
        {
            InterlockedIncrement(&Adapter->RxError);
            return;
        }
        if (MpduLength < HeaderLength + IWL_CCMP_HEADER_LENGTH + PadLength + TrailerLength)
        {
            InterlockedIncrement(&Adapter->RxError);
            return;
        }
        Iv = Frame + HeaderLength;
        if (!(Iv[3] & IWL_DOT11_CCMP_EXTIV))
        {
            InterlockedIncrement(&Adapter->RxError);
            return;
        }
        KeyId = Iv[3] >> 6;
        ASSERT(KeyId < IWL_GROUP_KEY_SLOTS);
        Pn = (ULONGLONG)Iv[0] |
             ((ULONGLONG)Iv[1] << 8) |
             ((ULONGLONG)Iv[4] << 16) |
             ((ULONGLONG)Iv[5] << 24) |
             ((ULONGLONG)Iv[6] << 32) |
             ((ULONGLONG)Iv[7] << 40);
        IvLength = IWL_CCMP_HEADER_LENGTH;
    }
    else if (MpduLength < HeaderLength + PadLength + TrailerLength)
    {
        InterlockedIncrement(&Adapter->RxError);
        return;
    }

    Payload = Frame + HeaderLength + IvLength + PadLength;
    PayloadLength = MpduLength - HeaderLength - IvLength - PadLength - TrailerLength;
    if (PayloadLength < sizeof(IwlSnapEapol))
        return;

    SeqCtrl = (USHORT)(Frame[22] | (Frame[23] << 8));
    Retry = (Frame[1] & IWL_DOT11_FC1_RETRY) != 0;

    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    if ((Adapter->LinkState == IwlLinkAssociated || Adapter->LinkState == IwlLinkAssociating) &&
        RtlEqualMemory(Frame + 10, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH))
    {
        if (Protected)
        {
            if (IsMulticast)
            {
                if ((Adapter->GroupKeyMask & (1UL << KeyId)) != 0 &&
                    ((IsAmsdu && SubframeIdx > 0) ? (Pn >= Adapter->RxPnGroup[KeyId]) : (Pn > Adapter->RxPnGroup[KeyId])))
                {
                    Accept = TRUE;
                }
            }
            else
            {
                if (Adapter->PairwiseKeyValid &&
                    ((IsAmsdu && SubframeIdx > 0) ? (Pn >= Adapter->RxPnUnicast[Tid]) : (Pn > Adapter->RxPnUnicast[Tid])))
                {
                    Accept = TRUE;
                }
            }
        }
        else
        {
            BOOLEAN IsEapol = RtlEqualMemory(Payload, IwlSnapEapol, sizeof(IwlSnapEapol));

            if (Adapter->AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN && !Adapter->ExcludeUnencrypted)
                Accept = TRUE;
            else if (IsEapol && !Adapter->PairwiseKeyValid)
                Accept = TRUE;
        }

        if (Accept && !IsMulticast)
        {
            if (Retry &&
                Adapter->RxLastSequenceValid[Tid] &&
                Adapter->RxLastSequence[Tid] == SeqCtrl &&
                !(IsAmsdu && SubframeIdx > 0))
            {
                Accept = FALSE;
            }
            else
            {
                Adapter->RxLastSequence[Tid] = SeqCtrl;
                Adapter->RxLastSequenceValid[Tid] = TRUE;
            }
        }

        if (Accept)
        {
            if (Protected)
            {
                if (IsMulticast)
                    Adapter->RxPnGroup[KeyId] = Pn;
                else
                    Adapter->RxPnUnicast[Tid] = Pn;
            }
            Frequency = IwlChannelToFrequency(Adapter->Target.Channel, Adapter->Target.FiveGhz);
            PhyId = Adapter->Target.FiveGhz ? 1 : 0;
        }
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);

    if (!Accept)
        return;

    OutLength = HeaderLength + PayloadLength;
    Packet = ExAllocatePoolZero(NonPagedPoolNx, FIELD_OFFSET(IWL_RX_PACKET_CTX, Data) + OutLength, IWL_RX_PACKET_TAG);
    if (Packet == NULL)
    {
        InterlockedIncrement(&Adapter->RxError);
        return;
    }

    RtlCopyMemory(Packet->Data, Frame, HeaderLength);
    Packet->Data[1] &= ~IWL_DOT11_FC1_PROTECTED;
    if (IsAmsdu && HasQos)
        Packet->Data[QosOffset] &= ~IWL_DOT11_QOS_AMSDU;
    RtlCopyMemory(Packet->Data + HeaderLength, Payload, PayloadLength);
    Packet->Length = OutLength;

    Packet->Mdl = NdisAllocateMdl(Adapter->MiniportAdapterHandle, Packet->Data, OutLength);
    if (Packet->Mdl == NULL)
    {
        ExFreePoolWithTag(Packet, IWL_RX_PACKET_TAG);
        InterlockedIncrement(&Adapter->RxError);
        return;
    }

    Nbl = NdisAllocateNetBufferAndNetBufferList(Adapter->RxNblPool, 0, 0, Packet->Mdl, 0, OutLength);
    if (Nbl == NULL)
    {
        NdisFreeMdl(Packet->Mdl);
        ExFreePoolWithTag(Packet, IWL_RX_PACKET_TAG);
        InterlockedIncrement(&Adapter->RxError);
        return;
    }

    Packet->Context.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Packet->Context.Header.Revision = DOT11_EXTSTA_RECV_CONTEXT_REVISION_1;
    Packet->Context.Header.Size = sizeof(DOT11_EXTSTA_RECV_CONTEXT);
    Packet->Context.uPhyId = PhyId;
    Packet->Context.uChCenterFrequency = Frequency;
    Packet->Context.usNumberOfMPDUsReceived = 1;
    Packet->Context.lRSSI = IwlEnergyToRssi(Descriptor->EnergyA, Descriptor->EnergyB);

    Nbl->MiniportReserved[0] = Packet;
    Nbl->SourceHandle = Adapter->MiniportAdapterHandle;
    NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) = &Packet->Context;
    NET_BUFFER_LIST_STATUS(Nbl) = NDIS_STATUS_SUCCESS;

    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    if (!Adapter->DataPathRunning || Adapter->Halting || Adapter->PausePending)
    {
        KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
        IwlFreeRxNbl(Nbl);
        return;
    }

    if (Adapter->LinkState == IwlLinkAssociating)
    {
        if (Adapter->HeldRxCount < IWL_HELD_RX_MAX)
        {
            if (Adapter->HeldRxTail != NULL)
                NET_BUFFER_LIST_NEXT_NBL(Adapter->HeldRxTail) = Nbl;
            else
                Adapter->HeldRxHead = Nbl;
            Adapter->HeldRxTail = Nbl;
            Adapter->HeldRxCount++;
            InterlockedIncrement(&Adapter->RxOk);
            Nbl = NULL;
        }
        KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
        if (Nbl != NULL)
            IwlFreeRxNbl(Nbl);
        return;
    }

    if (Adapter->LinkState == IwlLinkAssociated)
    {
        InterlockedIncrement(&Adapter->RxOk);
        InterlockedIncrement(&Adapter->RxOutstanding);
        if (Chain->Tail != NULL)
            NET_BUFFER_LIST_NEXT_NBL(Chain->Tail) = Nbl;
        else
            Chain->Head = Nbl;
        Chain->Tail = Nbl;
        Chain->Count++;
        Nbl = NULL;
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);

    if (Nbl != NULL)
        IwlFreeRxNbl(Nbl);
}

VOID
IwlRxIndicateChain(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_RX_CHAIN Chain)
{
    if (Chain->Head != NULL)
    {
        ASSERT(Chain->Count != 0);
        NdisMIndicateReceiveNetBufferLists(Adapter->MiniportAdapterHandle,
                                           Chain->Head,
                                           NDIS_DEFAULT_PORT_NUMBER,
                                           Chain->Count,
                                           KeGetCurrentIrql() == DISPATCH_LEVEL ? NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL : 0);
    }
    Chain->Head = NULL;
    Chain->Tail = NULL;
    Chain->Count = 0;
}

VOID
IwlRxMpdu(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    const IWL_RX_MPDU_DESC_V1 UNALIGNED *Descriptor = (const IWL_RX_MPDU_DESC_V1 UNALIGNED *)Data;
    const UCHAR *Frame;
    ULONG MpduLength;
    UCHAR Type;
    UCHAR Subtype;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Length < sizeof(*Descriptor))
        return;
    if ((Descriptor->Status & (IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK)) !=
        (IWL_RX_MPDU_RES_STATUS_CRC_OK | IWL_RX_MPDU_RES_STATUS_OVERRUN_OK))
    {
        return;
    }

    MpduLength = Descriptor->MpduLength;
    if (MpduLength < IWL_DOT11_HEADER_LENGTH || MpduLength > Length - sizeof(*Descriptor))
        return;

    Frame = Data + sizeof(*Descriptor);
    Type = Frame[0] & IWL_DOT11_FC0_TYPE_MASK;

    if (Type == IWL_DOT11_FC0_TYPE_MGMT)
    {
        Subtype = Frame[0] & IWL_DOT11_FC0_SUBTYPE_MASK;
        if (Subtype == IWL_DOT11_SUBTYPE_BEACON || Subtype == IWL_DOT11_SUBTYPE_PROBE_RESP)
        {
            IwlScanRxMpdu(Adapter, Data, Length);
            if (Subtype == IWL_DOT11_SUBTYPE_BEACON)
            {
                KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
                if ((Adapter->LinkState == IwlLinkAssociated || Adapter->LinkState == IwlLinkAssociating) &&
                    RtlEqualMemory(Frame + 16, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH))
                {
                    Adapter->LastBeaconTime = KeQueryInterruptTime();
                }
                KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
            }
            return;
        }

        IwlRxHandleManagement(Adapter, Descriptor, Frame, MpduLength);
        return;
    }

    if (Type == IWL_DOT11_FC0_TYPE_DATA)
    {
        IWL_RX_CHAIN Chain = { NULL, NULL, 0 };

        if (!IwlRxBaProcess(Adapter, Descriptor, Frame, MpduLength, &Chain))
            IwlRxDeliverData(Adapter, Descriptor, Frame, MpduLength, &Chain);
        IwlRxIndicateChain(Adapter, &Chain);
    }
}

VOID
IwlRxReturnNetBufferLists(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists)
{
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER_LIST Next;
    LONG Returned = 0;
    BOOLEAN CompletePause = FALSE;
    KIRQL OldIrql;

    for (Nbl = NetBufferLists; Nbl != NULL; Nbl = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        IwlFreeRxNbl(Nbl);
        Returned++;
    }

    if (Returned == 0)
        return;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    ASSERT(Adapter->RxOutstanding >= Returned);
    if (InterlockedExchangeAdd(&Adapter->RxOutstanding, -Returned) - Returned == 0 && Adapter->PausePending)
    {
        Adapter->PausePending = FALSE;
        CompletePause = TRUE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (CompletePause)
        NdisMPauseComplete(Adapter->MiniportAdapterHandle);
}

static
ULONG
IwlBuildMgmtHeader(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_(IWL_DOT11_HEADER_LENGTH) PUCHAR Frame,
    _In_ UCHAR Subtype,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid)
{
    RtlZeroMemory(Frame, IWL_DOT11_HEADER_LENGTH);
    Frame[0] = IWL_DOT11_FC0_TYPE_MGMT | Subtype;
    RtlCopyMemory(Frame + 4, Bssid, IWL_ADDRESS_LENGTH);
    RtlCopyMemory(Frame + 10, Adapter->PermanentAddress, IWL_ADDRESS_LENGTH);
    RtlCopyMemory(Frame + 16, Bssid, IWL_ADDRESS_LENGTH);
    return IWL_DOT11_HEADER_LENGTH;
}

static
BOOLEAN
IwlRateSupported(
    _In_ BOOLEAN FiveGhz,
    _In_ UCHAR Rate)
{
    static const UCHAR Supported[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
    ULONG Start = FiveGhz ? 4 : 0;
    ULONG Index;

    for (Index = Start; Index < RTL_NUMBER_OF(Supported); Index++)
    {
        if (Supported[Index] == Rate)
            return TRUE;
    }
    return FALSE;
}

static
ULONG
IwlAppendAssocRates(
    _In_ PIWL_BSS Bss,
    _Out_writes_bytes_(40) PUCHAR Out,
    _Out_ PBOOLEAN ApRequiresHt)
{
    static const UCHAR Ids[] = { IWL_DOT11_IE_RATES, IWL_DOT11_IE_EXT_RATES };
    UCHAR Matched[16];
    ULONG Count = 0;
    ULONG IdIdx;
    ULONG Item;
    ULONG Offset = 0;
    ULONG First;

    *ApRequiresHt = FALSE;
    for (IdIdx = 0; IdIdx < RTL_NUMBER_OF(Ids); IdIdx++)
    {
        const UCHAR *Ie = IwlFindIe(Bss->Ies, Bss->IeLength, Ids[IdIdx]);

        if (Ie == NULL)
            continue;
        for (Item = 0; Item < Ie[1] && Count < RTL_NUMBER_OF(Matched); Item++)
        {
            UCHAR Raw = Ie[2 + Item];
            UCHAR Val = Raw & 0x7F;

            if (Val == IWL_DOT11_RATE_HT_SELECTOR)
            {
                *ApRequiresHt = TRUE;
                Matched[Count++] = Raw;
            }
            else if (IwlRateSupported(Bss->FiveGhz, Val))
            {
                Matched[Count++] = Raw;
            }
        }
    }

    if (Count == 0)
    {
        if (Bss->FiveGhz)
        {
            Out[Offset++] = IWL_DOT11_IE_RATES;
            Out[Offset++] = sizeof(IwlRates5);
            RtlCopyMemory(Out + Offset, IwlRates5, sizeof(IwlRates5));
            return Offset + sizeof(IwlRates5);
        }

        Out[Offset++] = IWL_DOT11_IE_RATES;
        Out[Offset++] = sizeof(IwlRates24);
        RtlCopyMemory(Out + Offset, IwlRates24, sizeof(IwlRates24));
        Offset += sizeof(IwlRates24);
        Out[Offset++] = IWL_DOT11_IE_EXT_RATES;
        Out[Offset++] = sizeof(IwlExtRates24);
        RtlCopyMemory(Out + Offset, IwlExtRates24, sizeof(IwlExtRates24));
        return Offset + sizeof(IwlExtRates24);
    }

    First = min(Count, 8UL);
    Out[Offset++] = IWL_DOT11_IE_RATES;
    Out[Offset++] = (UCHAR)First;
    RtlCopyMemory(Out + Offset, Matched, First);
    Offset += First;

    if (Count > First)
    {
        Out[Offset++] = IWL_DOT11_IE_EXT_RATES;
        Out[Offset++] = (UCHAR)(Count - First);
        RtlCopyMemory(Out + Offset, Matched + First, Count - First);
        Offset += Count - First;
    }

    return Offset;
}

static
ULONG
IwlBuildRsnIe(
    _In_ PIWL_ADAPTER Adapter,
    _Out_writes_bytes_(22) PUCHAR Out)
{
    static const UCHAR Template[22] =
    {
        0x30, 0x14, 0x01, 0x00,
        0x00, 0x0F, 0xAC, 0x04,
        0x01, 0x00, 0x00, 0x0F, 0xAC, 0x04,
        0x01, 0x00, 0x00, 0x0F, 0xAC, 0x02,
        0x00, 0x00
    };

    RtlCopyMemory(Out, Template, sizeof(Template));
    if (Adapter->MulticastCipher == DOT11_CIPHER_ALGO_TKIP)
        Out[7] = 2;
    if (Adapter->AuthAlgorithm == DOT11_AUTH_ALGO_RSNA)
        Out[19] = 1;
    return sizeof(Template);
}

static
ULONG
IwlNonHtRateMask(
    _In_ PIWL_BSS Bss)
{
    static const UCHAR Rates[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
    static const UCHAR Ids[] = { IWL_DOT11_IE_RATES, IWL_DOT11_IE_EXT_RATES };
    ULONG Mask = 0;
    ULONG IdIdx;
    ULONG Item;
    ULONG RateIdx;

    for (IdIdx = 0; IdIdx < RTL_NUMBER_OF(Ids); IdIdx++)
    {
        const UCHAR *Ie = IwlFindIe(Bss->Ies, Bss->IeLength, Ids[IdIdx]);

        if (Ie == NULL)
            continue;
        for (Item = 0; Item < Ie[1]; Item++)
        {
            UCHAR Value = Ie[2 + Item] & 0x7F;

            for (RateIdx = 0; RateIdx < RTL_NUMBER_OF(Rates); RateIdx++)
            {
                if (Rates[RateIdx] == Value)
                    Mask |= 1UL << RateIdx;
            }
        }
    }

    if (Bss->FiveGhz)
        Mask &= ~0xFUL;
    if (Mask == 0)
        Mask = Bss->FiveGhz ? 0xFF0 : 0xFFF;
    return Mask;
}

static
BOOLEAN
IwlSelectBss(
    _In_ PIWL_ADAPTER Adapter,
    _Out_ PIWL_BSS Selected)
{
    ULONGLONG Now = KeQueryInterruptTime();
    DOT11_SSID DesiredSsid;
    UCHAR DesiredBssid[IWL_ADDRESS_LENGTH];
    BOOLEAN HaveDesiredBssid;
    DOT11_AUTH_ALGORITHM AuthAlgo;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    PIWL_BSS Best = NULL;
    ULONG Index;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    DesiredSsid = Adapter->DesiredSsid;
    HaveDesiredBssid = Adapter->HaveDesiredBssid;
    RtlCopyMemory(DesiredBssid, Adapter->DesiredBssid, IWL_ADDRESS_LENGTH);
    AuthAlgo = Adapter->AuthAlgorithm;
    UnicastCipher = Adapter->UnicastCipher;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    KeAcquireSpinLock(&Adapter->BssLock, &OldIrql);
    for (Index = 0; Index < Adapter->BssCount; Index++)
    {
        PIWL_BSS Bss = &Adapter->Bss[Index];
        const UCHAR *SsidIe;
        BOOLEAN Secure;

        if (Now > Bss->LastSeen && Now - Bss->LastSeen > IWL_BSS_EXPIRY_100NS)
            continue;
        if (!(Bss->Capability & IWL_CAP_ESS))
            continue;
        if (HaveDesiredBssid && !RtlEqualMemory(Bss->Bssid, DesiredBssid, IWL_ADDRESS_LENGTH))
            continue;

        if (DesiredSsid.uSSIDLength != 0)
        {
            SsidIe = IwlFindIe(Bss->Ies, Bss->IeLength, IWL_DOT11_IE_SSID);
            if (SsidIe == NULL || SsidIe[1] != DesiredSsid.uSSIDLength ||
                !RtlEqualMemory(SsidIe + 2, DesiredSsid.ucSSID, DesiredSsid.uSSIDLength))
            {
                continue;
            }
        }

        Secure = AuthAlgo == DOT11_AUTH_ALGO_RSNA_PSK || AuthAlgo == DOT11_AUTH_ALGO_RSNA;
        if (Secure)
        {
            if (!(Bss->Capability & IWL_CAP_PRIVACY) ||
                IwlFindIe(Bss->Ies, Bss->IeLength, IWL_DOT11_IE_RSN) == NULL)
            {
                continue;
            }
        }
        else if (AuthAlgo == DOT11_AUTH_ALGO_80211_OPEN && UnicastCipher == DOT11_CIPHER_ALGO_NONE)
        {
            if (Bss->Capability & IWL_CAP_PRIVACY)
                continue;
        }

        if (Best == NULL || Bss->Rssi > Best->Rssi)
            Best = Bss;
    }

    if (Best != NULL)
        *Selected = *Best;
    KeReleaseSpinLock(&Adapter->BssLock, OldIrql);

    return Best != NULL;
}

static
VOID
IwlIndicateConnectionStart(
    _In_ PIWL_ADAPTER Adapter)
{
    DOT11_CONNECTION_START_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_CONNECTION_START_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    Params.BSSType = dot11_BSS_type_infrastructure;
    IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_CONNECTION_START, &Params, sizeof(Params));
}

static
VOID
IwlIndicateAssociationStart(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss)
{
    DOT11_ASSOCIATION_START_PARAMETERS Params;
    const UCHAR *SsidIe;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ASSOCIATION_START_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    RtlCopyMemory(Params.MacAddr, Bss->Bssid, IWL_ADDRESS_LENGTH);
    SsidIe = IwlFindIe(Bss->Ies, Bss->IeLength, IWL_DOT11_IE_SSID);
    if (SsidIe != NULL && SsidIe[1] <= DOT11_SSID_MAX_LENGTH)
    {
        Params.SSID.uSSIDLength = SsidIe[1];
        RtlCopyMemory(Params.SSID.ucSSID, SsidIe + 2, SsidIe[1]);
    }
    IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_START, &Params, sizeof(Params));
}

static
VOID
IwlIndicateAssociationCompletion(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ DOT11_ASSOC_STATUS Status)
{
    PDOT11_ASSOCIATION_COMPLETION_PARAMETERS Params;
    ULONG Size;
    PUCHAR Tail;

    Size = sizeof(*Params);
    if (Status == DOT11_ASSOC_STATUS_SUCCESS)
        Size += Adapter->AssocRequestIeLength + Adapter->AssocResponseIeLength;

    Params = IwlAllocate(Size);
    if (Params == NULL)
        return;

    Params->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params->Header.Revision = DOT11_ASSOCIATION_COMPLETION_PARAMETERS_REVISION_1;
    Params->Header.Size = sizeof(*Params);
    RtlCopyMemory(Params->MacAddr, Bssid, IWL_ADDRESS_LENGTH);
    Params->uStatus = Status;

    if (Status == DOT11_ASSOC_STATUS_SUCCESS)
    {
        Params->AuthAlgo = Adapter->AuthAlgorithm;
        Params->UnicastCipher = Adapter->UnicastCipher;
        Params->MulticastCipher = Adapter->MulticastCipher;
        Params->bPortAuthorized = Adapter->AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN;
        Params->DSInfo = DOT11_DS_UNKNOWN;
        Tail = (PUCHAR)(Params + 1);
        Params->uAssocReqOffset = sizeof(*Params);
        Params->uAssocReqSize = Adapter->AssocRequestIeLength;
        RtlCopyMemory(Tail, Adapter->AssocRequestIes, Adapter->AssocRequestIeLength);
        Params->uAssocRespOffset = sizeof(*Params) + Adapter->AssocRequestIeLength;
        Params->uAssocRespSize = Adapter->AssocResponseIeLength;
        RtlCopyMemory(Tail + Adapter->AssocRequestIeLength, Adapter->AssocResponseIes, Adapter->AssocResponseIeLength);
    }

    IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION, Params, Size);
    IwlFree(Params);
}

static
VOID
IwlIndicateConnectionCompletion(
    _In_ PIWL_ADAPTER Adapter,
    _In_ DOT11_ASSOC_STATUS Status)
{
    DOT11_CONNECTION_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_CONNECTION_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    Params.uStatus = Status;
    IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_CONNECTION_COMPLETION, &Params, sizeof(Params));
}

static
VOID
IwlIndicateDisassociation(
    _In_ PIWL_ADAPTER Adapter,
    _In_reads_bytes_(IWL_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ ULONG Reason)
{
    DOT11_DISASSOCIATION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_DISASSOCIATION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    RtlCopyMemory(Params.MacAddr, Bssid, IWL_ADDRESS_LENGTH);
    Params.uReason = Reason;
    IwlIndicateStatus(Adapter, NDIS_STATUS_DOT11_DISASSOCIATION, &Params, sizeof(Params));
}

static
BOOLEAN
IwlWaitMlme(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG TimeoutMs,
    _Out_ PUSHORT ResponseStatus)
{
    LARGE_INTEGER Timeout;
    BOOLEAN Answered;
    KIRQL OldIrql;

    Timeout.QuadPart = -(LONGLONG)TimeoutMs * 10000;
    KeWaitForSingleObject(&Adapter->MlmeEvent, Executive, KernelMode, FALSE, &Timeout);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->MlmeExpect = 0;
    Answered = Adapter->MlmeAnswered;
    *ResponseStatus = Adapter->MlmeStatus;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
    return Answered;
}

static
BOOLEAN
IwlAuthenticate(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _Out_ PUSHORT StatusCode)
{
    UCHAR Frame[IWL_DOT11_HEADER_LENGTH + 6];
    ULONG Length;
    ULONG Attempt;
    KIRQL OldIrql;

    *StatusCode = 0;
    for (Attempt = 0; Attempt < IWL_MLME_RETRIES && !Adapter->Halting && !Adapter->WorkerStop; Attempt++)
    {
        Length = IwlBuildMgmtHeader(Adapter, Frame, IWL_DOT11_SUBTYPE_AUTH, Bss->Bssid);
        Frame[Length++] = 0;
        Frame[Length++] = 0;
        Frame[Length++] = 1;
        Frame[Length++] = 0;
        Frame[Length++] = 0;
        Frame[Length++] = 0;

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Adapter->MlmeAnswered = FALSE;
        Adapter->MlmeStatus = 0;
        Adapter->MlmeExpect = IWL_DOT11_SUBTYPE_AUTH;
        KeClearEvent(&Adapter->MlmeEvent);
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (!NT_SUCCESS(IwlTxSendManagement(Adapter, Frame, Length)))
        {
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            Adapter->MlmeExpect = 0;
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            return FALSE;
        }

        if (IwlWaitMlme(Adapter, IWL_AUTH_TIMEOUT_MS, StatusCode))
        {
            DPRINT1("IWLAX: authentication status %u\n", *StatusCode);
            return *StatusCode == 0;
        }
    }

    DPRINT1("IWLAX: authentication timed out\n");
    return FALSE;
}

static
BOOLEAN
IwlAssociate(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_BSS Bss,
    _Out_ PUSHORT StatusCode)
{
    UCHAR Frame[IWL_DOT11_HEADER_LENGTH + IWL_MAX_ASSOC_REQ_IES];
    const UCHAR *SsidIe;
    UCHAR SsidLength = 0;
    BOOLEAN Secure = Adapter->AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK ||
                     Adapter->AuthAlgorithm == DOT11_AUTH_ALGO_RSNA;
    BOOLEAN ApRequiresHt = FALSE;
    ULONG Attempt;
    KIRQL OldIrql;

    SsidIe = IwlFindIe(Bss->Ies, Bss->IeLength, IWL_DOT11_IE_SSID);
    if (SsidIe != NULL && SsidIe[1] <= DOT11_SSID_MAX_LENGTH)
        SsidLength = SsidIe[1];

    *StatusCode = 0;
    for (Attempt = 0; Attempt < IWL_MLME_RETRIES && !Adapter->Halting && !Adapter->WorkerStop; Attempt++)
    {
        ULONG Length = IwlBuildMgmtHeader(Adapter, Frame, IWL_DOT11_SUBTYPE_ASSOC_REQ, Bss->Bssid);
        ULONG BodyStart = Length;
        USHORT Capability = IWL_CAP_ESS | (Bss->Capability & IWL_CAP_SHORT_PREAMBLE);

        if (Secure)
            Capability |= IWL_CAP_PRIVACY;
        if (!Bss->FiveGhz)
            Capability |= Bss->Capability & IWL_CAP_SHORT_SLOT;

        Frame[Length++] = (UCHAR)Capability;
        Frame[Length++] = (UCHAR)(Capability >> 8);
        Frame[Length++] = IWL_LISTEN_INTERVAL;
        Frame[Length++] = 0;

        Frame[Length++] = IWL_DOT11_IE_SSID;
        Frame[Length++] = SsidLength;
        if (SsidLength != 0)
        {
            RtlCopyMemory(Frame + Length, SsidIe + 2, SsidLength);
            Length += SsidLength;
        }
        Length += IwlAppendAssocRates(Bss, Frame + Length, &ApRequiresHt);
        if (Secure)
            Length += IwlBuildRsnIe(Adapter, Frame + Length);
        Length += IwlLinkBuildAssocIes(Adapter, &Adapter->Link, Frame + Length);
        if (ApRequiresHt && !Adapter->Link.Ht)
            DPRINT1("IWLAX: the network requires HT but advertises no WMM or HT operation\n");

        ASSERT(Length - BodyStart <= sizeof(Adapter->AssocRequestIes));
        Adapter->AssocRequestIeLength = Length - BodyStart;
        RtlCopyMemory(Adapter->AssocRequestIes, Frame + BodyStart, Adapter->AssocRequestIeLength);

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Adapter->LinkState = IwlLinkAssociating;
        Adapter->MlmeAnswered = FALSE;
        Adapter->MlmeStatus = 0;
        Adapter->MlmeAid = 0;
        Adapter->MlmeExpect = IWL_DOT11_SUBTYPE_ASSOC_RESP;
        KeClearEvent(&Adapter->MlmeEvent);
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (!NT_SUCCESS(IwlTxSendManagement(Adapter, Frame, Length)))
        {
            KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
            Adapter->MlmeExpect = 0;
            KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
            return FALSE;
        }

        if (IwlWaitMlme(Adapter, IWL_ASSOC_TIMEOUT_MS, StatusCode))
        {
            DPRINT1("IWLAX: association status %u aid %u\n", *StatusCode, Adapter->MlmeAid);
            return *StatusCode == 0;
        }
    }

    DPRINT1("IWLAX: association timed out\n");
    return FALSE;
}

VOID
IwlMlmeLeave(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN SendDeauth,
    _In_ ULONG Reason)
{
    UCHAR Frame[IWL_DOT11_HEADER_LENGTH + 2];
    UCHAR Bssid[IWL_ADDRESS_LENGTH];
    BOOLEAN WasAssociated;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Adapter->LinkState == IwlLinkIdle && Adapter->FwContexts == 0)
    {
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        return;
    }
    WasAssociated = Adapter->LinkState == IwlLinkAssociated;
    RtlCopyMemory(Bssid, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH);
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (SendDeauth && WasAssociated && Adapter->TxEnabled && !Adapter->Halting)
    {
        ULONG Length = IwlBuildMgmtHeader(Adapter, Frame, IWL_DOT11_SUBTYPE_DEAUTH, Bssid);

        Frame[Length++] = IWL_DEAUTH_REASON_LEAVING;
        Frame[Length++] = 0;
        IwlTxSendManagement(Adapter, Frame, Length);
        IwlSleepMs(20);
    }

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->LinkState = IwlLinkIdle;
    Adapter->AssociationId = 0;
    Adapter->LinkLost = FALSE;
    Adapter->LinkLostReason = 0;
    Adapter->MlmeExpect = 0;
    Adapter->LastBeaconTime = 0;
    RtlZeroMemory(Adapter->RxPnUnicast, sizeof(Adapter->RxPnUnicast));
    RtlZeroMemory(Adapter->RxPnGroup, sizeof(Adapter->RxPnGroup));
    RtlZeroMemory(Adapter->RxLastSequenceValid, sizeof(Adapter->RxLastSequenceValid));
    Adapter->AddbaStartMask = 0;
    Adapter->AddbaStopMask = 0;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    IwlReleaseHeldRx(Adapter, FALSE, FALSE);
    IwlRxBaStopAll(Adapter, TRUE);
    IwlCtxtLeave(Adapter);

    if (WasAssociated)
    {
        IwlIndicateDisassociation(Adapter, Bssid, Reason);
        IwlIndicateLinkState(Adapter, FALSE);
        DPRINT1("IWLAX: left %02x:%02x:%02x:%02x:%02x:%02x reason 0x%08lx\n",
                Bssid[0], Bssid[1], Bssid[2], Bssid[3], Bssid[4], Bssid[5], Reason);
    }
}

VOID
IwlMlmeConnect(
    _In_ PIWL_ADAPTER Adapter)
{
    IWL_BSS Candidate;
    IWL_LINK Link;
    DOT11_SSID DesiredSsid;
    DOT11_ASSOC_STATUS AssocStatus = DOT11_ASSOC_STATUS_FAILURE;
    USHORT FrameStatus = 0;
    BOOLEAN Connected = FALSE;
    ULONG Attempt;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    IwlMlmeLeave(Adapter, TRUE, DOT11_DISASSOC_REASON_OS);
    IwlIndicateConnectionStart(Adapter);

    if (!Adapter->HardwareReady || !Adapter->RadioOn || Adapter->Halting)
    {
        IwlIndicateConnectionCompletion(Adapter, DOT11_CONNECTION_STATUS_PHY_POWER_DOWN);
        return;
    }

    if (!IwlSelectBss(Adapter, &Candidate))
    {
        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        DesiredSsid = Adapter->DesiredSsid;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        IwlScanRun(Adapter, DesiredSsid.uSSIDLength != 0 ? &DesiredSsid : NULL, FALSE);
        if (!IwlSelectBss(Adapter, &Candidate))
        {
            DPRINT1("IWLAX: desired network not found\n");
            IwlIndicateConnectionCompletion(Adapter, DOT11_CONNECTION_STATUS_CANDIDATE_LIST_EXHAUSTED);
            return;
        }
    }

    {
        const UCHAR *RatesIe = IwlFindIe(Candidate.Ies, Candidate.IeLength, IWL_DOT11_IE_RATES);
        const UCHAR *ExtIe = IwlFindIe(Candidate.Ies, Candidate.IeLength, IWL_DOT11_IE_EXT_RATES);
        BOOLEAN HasHt = IwlFindIe(Candidate.Ies, Candidate.IeLength, IWL_DOT11_IE_HT_CAP) != NULL;

        DPRINT1("IWLAX: joining %02x:%02x:%02x:%02x:%02x:%02x channel %u rssi %ld auth %lu cipher %lu/%lu cap 0x%04x rates %u+%u ht %u\n",
                Candidate.Bssid[0], Candidate.Bssid[1], Candidate.Bssid[2],
                Candidate.Bssid[3], Candidate.Bssid[4], Candidate.Bssid[5],
                Candidate.Channel, Candidate.Rssi,
                (ULONG)Adapter->AuthAlgorithm, (ULONG)Adapter->UnicastCipher, (ULONG)Adapter->MulticastCipher,
                Candidate.Capability,
                RatesIe != NULL ? RatesIe[1] : 0,
                ExtIe != NULL ? ExtIe[1] : 0,
                HasHt ? 1 : 0);
    }

    IwlLinkNegotiate(Adapter, &Candidate, Candidate.Ies, Candidate.IeLength, &Link);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->Target = Candidate;
    Adapter->Link = Link;
    Adapter->LinkState = IwlLinkJoining;
    Adapter->AssociationId = 0;
    Adapter->LinkLost = FALSE;
    Adapter->LinkLostReason = 0;
    RtlZeroMemory(Adapter->RxPnUnicast, sizeof(Adapter->RxPnUnicast));
    RtlZeroMemory(Adapter->RxPnGroup, sizeof(Adapter->RxPnGroup));
    RtlZeroMemory(Adapter->RxLastSequenceValid, sizeof(Adapter->RxLastSequenceValid));
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    Status = IwlCtxtJoin(Adapter, &Adapter->Target);
    if (!NT_SUCCESS(Status))
    {
        IwlCtxtLeave(Adapter);
        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Adapter->LinkState = IwlLinkIdle;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);
        IwlIndicateConnectionCompletion(Adapter, DOT11_CONNECTION_STATUS_FAILURE);
        return;
    }

    IwlIndicateAssociationStart(Adapter, &Adapter->Target);

    for (Attempt = 0; Attempt < IWL_JOIN_ATTEMPTS && !Connected && !Adapter->Halting && !Adapter->WorkerStop; Attempt++)
    {
        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Adapter->LinkState = IwlLinkJoining;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (!IwlAuthenticate(Adapter, &Adapter->Target, &FrameStatus))
        {
            if (FrameStatus != 0)
                AssocStatus = DOT11_ASSOC_STATUS_ASSOCIATION_RESPONSE | FrameStatus;
            continue;
        }

        if (IwlAssociate(Adapter, &Adapter->Target, &FrameStatus))
        {
            Connected = TRUE;
            AssocStatus = DOT11_ASSOC_STATUS_SUCCESS;
        }
        else
        {
            IwlReleaseHeldRx(Adapter, FALSE, FALSE);
            if (FrameStatus != 0)
                AssocStatus = DOT11_ASSOC_STATUS_ASSOCIATION_RESPONSE | FrameStatus;
        }
    }

    if (Connected)
    {
        ULONG Rates = IwlNonHtRateMask(&Adapter->Target);
        ULONG Index;

        KeAcquireSpinLock(&Adapter->BssLock, &OldIrql);
        for (Index = 0; Index < Adapter->BssCount; Index++)
        {
            if (RtlEqualMemory(Adapter->Bss[Index].Bssid, Adapter->Target.Bssid, IWL_ADDRESS_LENGTH))
            {
                if (Adapter->Bss[Index].DtimPeriod != 0)
                {
                    Adapter->Target.DtimCount = Adapter->Bss[Index].DtimCount;
                    Adapter->Target.DtimPeriod = Adapter->Bss[Index].DtimPeriod;
                    Adapter->Target.BeaconGp2 = Adapter->Bss[Index].BeaconGp2;
                    Adapter->Target.BeaconTsf = Adapter->Bss[Index].BeaconTsf;
                }
                break;
            }
        }
        KeReleaseSpinLock(&Adapter->BssLock, OldIrql);

        KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
        Adapter->AssociationId = Adapter->MlmeAid;
        Adapter->LastBeaconTime = KeQueryInterruptTime();
        Adapter->LinkLost = FALSE;
        Adapter->LinkLostReason = 0;
        KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

        if (Adapter->AssocResponseIeLength > IWL_ASSOC_RESP_FIXED_LENGTH)
        {
            IwlLinkNegotiate(Adapter, &Adapter->Target,
                             Adapter->AssocResponseIes + IWL_ASSOC_RESP_FIXED_LENGTH,
                             Adapter->AssocResponseIeLength - IWL_ASSOC_RESP_FIXED_LENGTH, &Link);
        }
        else
        {
            Link = Adapter->Link;
        }

        Status = IwlCtxtRun(Adapter, &Adapter->Target, &Link, Rates);
        if (NT_SUCCESS(Status))
        {
            IwlIndicateAssociationCompletion(Adapter, Adapter->Target.Bssid, DOT11_ASSOC_STATUS_SUCCESS);
            IwlReleaseHeldRx(Adapter, TRUE, TRUE);
            IwlIndicateConnectionCompletion(Adapter, DOT11_CONNECTION_STATUS_SUCCESS);
            IwlIndicateLinkState(Adapter, TRUE);
            return;
        }
        AssocStatus = DOT11_ASSOC_STATUS_FAILURE;
    }

    IwlReleaseHeldRx(Adapter, FALSE, FALSE);
    IwlCtxtLeave(Adapter);
    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    Adapter->LinkState = IwlLinkIdle;
    Adapter->AssociationId = 0;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    IwlIndicateAssociationCompletion(Adapter, Adapter->Target.Bssid, AssocStatus);
    IwlIndicateConnectionCompletion(Adapter, DOT11_CONNECTION_STATUS_FAILURE);
}

VOID
IwlMlmeCheckLink(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONGLONG Now = KeQueryInterruptTime();
    ULONGLONG Timeout;
    BOOLEAN Lost = FALSE;
    ULONG Reason = 0;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (Adapter->LinkState == IwlLinkAssociated)
    {
        if (Adapter->LinkLost)
        {
            Lost = TRUE;
            Reason = Adapter->LinkLostReason;
            Adapter->LinkLost = FALSE;
        }
        else if (Adapter->LastBeaconTime != 0)
        {
            Timeout = (ULONGLONG)(Adapter->Target.BeaconPeriod != 0 ? Adapter->Target.BeaconPeriod : 100) * 30ULL * 10240ULL;
            if (Timeout < IWL_BEACON_LOSS_MIN_100NS)
                Timeout = IWL_BEACON_LOSS_MIN_100NS;
            if (Now > Adapter->LastBeaconTime && Now - Adapter->LastBeaconTime > Timeout)
            {
                Lost = TRUE;
                Reason = DOT11_DISASSOC_REASON_PEER_UNREACHABLE;
            }
        }
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Lost)
    {
        DPRINT1("IWLAX: link lost, reason 0x%08lx\n", Reason);
        IwlMlmeLeave(Adapter, FALSE, Reason);
    }
}
