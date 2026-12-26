/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Association, disassociation, key installation and the matching NDIS indications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

#define MRVL_ASSOC_REQ_FIXED_LEN    4
static const UCHAR MrvlZeroBssid[MRVL_ADDRESS_LENGTH] = { 0 };

#define MRVL_ASSOC_REQ_MAX_IES      (2 + DOT11_SSID_MAX_LENGTH + MRVL_RSN_IE_LENGTH)

typedef struct _MRVL_ASSOC_INDICATION
{
    DOT11_ASSOCIATION_COMPLETION_PARAMETERS Params;
    UCHAR Data[MRVL_ASSOC_REQ_FIXED_LEN + MRVL_ASSOC_REQ_MAX_IES + MRVL_ASSOC_RSP_FIXED_LEN + MRVL_BSS_MAX_IE_LENGTH];
} MRVL_ASSOC_INDICATION, *PMRVL_ASSOC_INDICATION;

static
VOID
MrvlIndicateLinkState(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Connected)
{
    NDIS_LINK_STATE LinkState;
    ULONG64 LinkSpeed;

    NdisAcquireSpinLock(&Adapter->Lock);
    LinkSpeed = Adapter->LinkSpeed;
    NdisReleaseSpinLock(&Adapter->Lock);

    RtlZeroMemory(&LinkState, sizeof(LinkState));
    LinkState.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState.Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState.Header.Size = sizeof(LinkState);
    LinkState.MediaConnectState = Connected ? MediaConnectStateConnected : MediaConnectStateDisconnected;
    LinkState.MediaDuplexState = MediaDuplexStateFull;
    LinkState.XmitLinkSpeed = Connected ? LinkSpeed : NDIS_LINK_SPEED_UNKNOWN;
    LinkState.RcvLinkSpeed = Connected ? LinkSpeed : NDIS_LINK_SPEED_UNKNOWN;
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_LINK_STATE, &LinkState, sizeof(LinkState));
}

static
VOID
MrvlIndicateAssocStart(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ const MRVL_BSS_ENTRY *Bss)
{
    DOT11_ASSOCIATION_START_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ASSOCIATION_START_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    RtlCopyMemory(Params.MacAddr, Bss->Bssid, MRVL_ADDRESS_LENGTH);
    Params.SSID.uSSIDLength = Bss->SsidLength;
    RtlCopyMemory(Params.SSID.ucSSID, Bss->Ssid, Bss->SsidLength);
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_START, &Params, sizeof(Params));
}

static
VOID
MrvlIndicateAssocFailure(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ const UCHAR *Bssid,
    _In_ DOT11_ASSOC_STATUS Status)
{
    DOT11_ASSOCIATION_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_ASSOCIATION_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    RtlCopyMemory(Params.MacAddr, Bssid, MRVL_ADDRESS_LENGTH);
    Params.uStatus = Status;
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION, &Params, sizeof(Params));
}

static
VOID
MrvlIndicateConnectionComplete(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ DOT11_ASSOC_STATUS Status)
{
    DOT11_CONNECTION_COMPLETION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_CONNECTION_COMPLETION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    Params.uStatus = Status;
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_CONNECTION_COMPLETION, &Params, sizeof(Params));
}

static
VOID
MrvlIndicateDisassociation(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ const UCHAR *Bssid,
    _In_ ULONG Reason)
{
    DOT11_DISASSOCIATION_PARAMETERS Params;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Params.Header.Revision = DOT11_DISASSOCIATION_PARAMETERS_REVISION_1;
    Params.Header.Size = sizeof(Params);
    RtlCopyMemory(Params.MacAddr, Bssid, MRVL_ADDRESS_LENGTH);
    Params.uReason = Reason;
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_DISASSOCIATION, &Params, sizeof(Params));
}

static
VOID
MrvlIndicateAssocSuccess(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_(RsnLength) const UCHAR *Rsn,
    _In_ ULONG RsnLength,
    _In_ USHORT RequestCapability,
    _In_reads_bytes_(ResponseLength) const UCHAR *Response,
    _In_ ULONG ResponseLength,
    _In_ BOOLEAN Secure)
{
    PMRVL_ASSOC_INDICATION Indication;
    PUCHAR Cursor;
    ULONG Size;

    if (ResponseLength > MRVL_ASSOC_RSP_FIXED_LEN + MRVL_BSS_MAX_IE_LENGTH)
    {
        ResponseLength = MRVL_ASSOC_RSP_FIXED_LEN + MRVL_BSS_MAX_IE_LENGTH;
    }
    Indication = MrvlAllocate(sizeof(*Indication));
    if (Indication == NULL)
    {
        MrvlIndicateAssocFailure(Adapter, Bss->Bssid, DOT11_ASSOC_STATUS_FAILURE);
        return;
    }

    Indication->Params.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Indication->Params.Header.Revision = DOT11_ASSOCIATION_COMPLETION_PARAMETERS_REVISION_1;
    Indication->Params.Header.Size = sizeof(Indication->Params);
    RtlCopyMemory(Indication->Params.MacAddr, Bss->Bssid, MRVL_ADDRESS_LENGTH);
    Indication->Params.uStatus = DOT11_ASSOC_STATUS_SUCCESS;
    Indication->Params.AuthAlgo = Adapter->AuthAlgorithm;
    Indication->Params.UnicastCipher = Adapter->UnicastCipher;
    Indication->Params.MulticastCipher = Adapter->MulticastCipher;
    Indication->Params.bPortAuthorized = !Secure;
    Indication->Params.DSInfo = DOT11_DS_UNKNOWN;

    Cursor = Indication->Data;
    Indication->Params.uAssocReqOffset = (ULONG)(Cursor - (PUCHAR)Indication);
    Cursor[0] = (UCHAR)RequestCapability;
    Cursor[1] = (UCHAR)(RequestCapability >> 8);
    Cursor[2] = MRVL_ASSOC_LISTEN_INTERVAL;
    Cursor[3] = 0;
    Cursor += MRVL_ASSOC_REQ_FIXED_LEN;
    Cursor[0] = MRVL_IE_SSID;
    Cursor[1] = Bss->SsidLength;
    RtlCopyMemory(Cursor + 2, Bss->Ssid, Bss->SsidLength);
    Cursor += 2 + Bss->SsidLength;
    if (RsnLength != 0)
    {
        RtlCopyMemory(Cursor, Rsn, RsnLength);
        Cursor += RsnLength;
    }
    Indication->Params.uAssocReqSize = (ULONG)(Cursor - (PUCHAR)Indication) - Indication->Params.uAssocReqOffset;

    Indication->Params.uAssocRespOffset = (ULONG)(Cursor - (PUCHAR)Indication);
    RtlCopyMemory(Cursor, Response, ResponseLength);
    Cursor += ResponseLength;
    Indication->Params.uAssocRespSize = ResponseLength;
    Indication->Params.bReAssocReq = FALSE;
    Indication->Params.bReAssocResp = FALSE;

    Size = (ULONG)(Cursor - (PUCHAR)Indication);
    ASSERT(Size <= sizeof(*Indication));
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION, Indication, Size);
    MrvlFree(Indication);
}

static
VOID
MrvlConnectComplete(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status)
{
    PNDIS_OID_REQUEST Request;

    NdisAcquireSpinLock(&Adapter->Lock);
    Request = Adapter->PendingConnect;
    Adapter->PendingConnect = NULL;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Request != NULL)
    {
        NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, Request, Status);
    }
}

static
UCHAR
MrvlRsnSuite(
    _In_ ULONG Cipher)
{
    switch (Cipher)
    {
        case DOT11_CIPHER_ALGO_CCMP:
            return MRVL_RSN_SUITE_CCMP;
        case DOT11_CIPHER_ALGO_TKIP:
            return MRVL_RSN_SUITE_TKIP;
        default:
            return 0;
    }
}

static
NTSTATUS
MrvlConnectBuildAssoc(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _Out_writes_bytes_(MRVL_CMD_MAX_BODY) PUCHAR Body,
    _Out_ PULONG BodyLength,
    _Out_ PULONG64 LinkSpeed,
    _Out_ PBOOLEAN UseHt)
{
    UCHAR HtCap[MRVL_HT_CAP_LENGTH];
    BOOLEAN Ht;

    Ht = NT_SUCCESS(MrvlAssocBuildHtCap(Adapter->FwCapInfo, Adapter->Dot11nDevCap, Adapter->DevMcsSupport, HtCap));
    *UseHt = MrvlAssocUseHt(Bss, RsnIe, RsnLength, Ht ? HtCap : NULL);
    *LinkSpeed = MrvlAssocLinkSpeed(Bss, RsnIe, RsnLength, Ht ? HtCap : NULL);
    return MrvlAssocBuild(Body, MRVL_CMD_MAX_BODY, Bss, RsnIe, RsnLength, Ht ? HtCap : NULL, BodyLength);
}

static
NTSTATUS
MrvlConnectSet11h(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Enable)
{
    UCHAR Body[MRVL_SNMP_SET_BODY_LEN];

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Body[0] = (UCHAR)MRVL_CMD_ACT_SET;
    Body[1] = 0;
    Body[2] = MRVL_SNMP_OID_DOT11H;
    Body[3] = 0;
    Body[4] = 2;
    Body[5] = 0;
    Body[6] = Enable ? 1 : 0;
    Body[7] = 0;
    return MrvlCmdExchange(Adapter, MRVL_CMD_802_11_SNMP_MIB, Body, sizeof(Body), NULL, 0, NULL);
}

static
VOID
NTAPI
MrvlConnectWorker(
    _In_ PVOID WorkItemContext,
    _In_ NDIS_HANDLE NdisIoWorkItemHandle)
{
    PMRVL_ADAPTER Adapter = WorkItemContext;
    PMRVL_BSS_ENTRY Bss;
    PUCHAR Body = NULL;
    PUCHAR Response = NULL;
    UCHAR Ssid[DOT11_SSID_MAX_LENGTH];
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];
    UCHAR Rsn[MRVL_RSN_IE_LENGTH];
    ULONG SsidLength;
    ULONG BodyLength;
    ULONG ResponseLength;
    ULONG RsnLength = 0;
    ULONG AuthAlgorithm;
    ULONG UnicastCipher;
    ULONG MulticastCipher;
    ULONG IeLength;
    ULONG Count;
    ULONG64 LinkSpeed = 0;
    USHORT Capability;
    USHORT FwStatus;
    USHORT Aid;
    const UCHAR *Ie;
    BOOLEAN HasBssid;
    BOOLEAN Secure;
    BOOLEAN UseHt = FALSE;
    NDIS_STATUS Result = NDIS_STATUS_FAILURE;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    NdisAcquireSpinLock(&Adapter->Lock);
    SsidLength = Adapter->DesiredSsidLength;
    RtlCopyMemory(Ssid, Adapter->DesiredSsid, sizeof(Ssid));
    RtlCopyMemory(Bssid, Adapter->DesiredBssid, sizeof(Bssid));
    HasBssid = Adapter->HasDesiredBssid;
    AuthAlgorithm = Adapter->AuthAlgorithm;
    UnicastCipher = Adapter->UnicastCipher;
    MulticastCipher = Adapter->MulticastCipher;
    NdisReleaseSpinLock(&Adapter->Lock);

    Bss = MrvlAllocate(sizeof(*Bss));
    Body = MrvlAllocate(MRVL_CMD_MAX_BODY);
    Response = MrvlAllocate(MRVL_FW_UPLD_SIZE);
    if (Bss == NULL || Body == NULL || Response == NULL)
    {
        Result = NDIS_STATUS_RESOURCES;
        goto Failed;
    }

    if (MrvlFindBss(Adapter, Ssid, SsidLength, HasBssid ? Bssid : NULL, Bss) == NULL)
    {
        DPRINT1("MRVL: connect: SSID not in the BSS list, scanning\n");
        (VOID)MrvlRunScan(Adapter, &Count);
        if (MrvlFindBss(Adapter, Ssid, SsidLength, HasBssid ? Bssid : NULL, Bss) == NULL)
        {
            DPRINT1("MRVL: connect: SSID not found\n");
            MrvlIndicateAssocFailure(Adapter, HasBssid ? Bssid : MrvlZeroBssid, DOT11_ASSOC_STATUS_UNREACHABLE);
            MrvlIndicateConnectionComplete(Adapter, DOT11_CONNECTION_STATUS_CANDIDATE_LIST_EXHAUSTED);
            MrvlConnectComplete(Adapter, NDIS_STATUS_SUCCESS);
            goto Done;
        }
    }

    Secure = AuthAlgorithm != DOT11_AUTH_ALGO_80211_OPEN;
    if (Secure)
    {
        UCHAR Group = MrvlRsnSuite(MulticastCipher);
        UCHAR Pairwise = MrvlRsnSuite(UnicastCipher);

        if (AuthAlgorithm != DOT11_AUTH_ALGO_RSNA_PSK ||
            NT_ERROR(MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), Group, Pairwise, MRVL_RSN_AKM_PSK, &RsnLength)))
        {
            DPRINT1("MRVL: connect: auth %lu cipher %lu/%lu not supported\n", AuthAlgorithm, UnicastCipher, MulticastCipher);
            Result = NDIS_STATUS_NOT_SUPPORTED;
            goto Failed;
        }
    }

    MrvlIndicateAssocStart(Adapter, Bss);
    Status = MrvlConnectBuildAssoc(Adapter, Bss, Secure ? Rsn : NULL, RsnLength, Body, &BodyLength, &LinkSpeed, &UseHt);
    if (NT_SUCCESS(Status))
    {
        Status = MrvlConnectSet11h(Adapter, MrvlAssocSpectrumManagement(Bss));
    }
    if (NT_SUCCESS(Status))
    {
        DPRINT("MRVL: associating with %02x:%02x:%02x:%02x:%02x:%02x channel %u (%s)\n",
               Bss->Bssid[0], Bss->Bssid[1], Bss->Bssid[2], Bss->Bssid[3], Bss->Bssid[4], Bss->Bssid[5],
               Bss->Channel, Secure ? "secure" : "open");
        Status = MrvlCmdExchangeTimeout(Adapter, MRVL_CMD_802_11_ASSOCIATE, Body, BodyLength,
                                        Response, MRVL_FW_UPLD_SIZE, &ResponseLength, MRVL_ASSOC_TIMEOUT_MS);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlAssocParse(Response, ResponseLength, &Capability, &FwStatus, &Aid, &Ie, &IeLength);
    }
    if (!NT_SUCCESS(Status) || FwStatus != 0)
    {
        DPRINT1("MRVL: association failed (0x%08lx), firmware status %u\n", Status, NT_SUCCESS(Status) ? FwStatus : 0);
        MrvlIndicateAssocFailure(Adapter, Bss->Bssid,
                                 NT_SUCCESS(Status) ? (DOT11_ASSOC_STATUS_ASSOCIATION_RESPONSE | FwStatus) : DOT11_ASSOC_STATUS_FAILURE);
        MrvlIndicateConnectionComplete(Adapter, DOT11_CONNECTION_STATUS_FAILURE);
        MrvlConnectComplete(Adapter, NDIS_STATUS_SUCCESS);
        goto Done;
    }

    MrvlIoStartTxBa(Adapter, UseHt);
    NdisAcquireSpinLock(&Adapter->Lock);
    RtlCopyMemory(Adapter->ConnectedBssid, Bss->Bssid, MRVL_ADDRESS_LENGTH);
    Adapter->ConnectedChannel = Bss->Channel;
    Adapter->ConnectedRssi = Bss->RssiDbm;
    Adapter->LinkSpeed = LinkSpeed;
    Adapter->Associated = TRUE;
    NdisReleaseSpinLock(&Adapter->Lock);

    DPRINT("MRVL: associated, aid %u\n", Aid);
    MrvlIndicateAssocSuccess(Adapter, Bss, Rsn, RsnLength, (USHORT)(Bss->Capability & MRVL_ASSOC_CAP_MASK),
                             Response, ResponseLength, Secure);
    MrvlIndicateLinkState(Adapter, TRUE);
    MrvlIndicateConnectionComplete(Adapter, DOT11_CONNECTION_STATUS_SUCCESS);
    MrvlConnectComplete(Adapter, NDIS_STATUS_SUCCESS);
    MrvlIoWake(Adapter);
    goto Done;

Failed:
    MrvlIndicateAssocFailure(Adapter, HasBssid ? Bssid : MrvlZeroBssid, DOT11_ASSOC_STATUS_FAILURE);
    MrvlIndicateConnectionComplete(Adapter, DOT11_CONNECTION_STATUS_FAILURE);
    MrvlConnectComplete(Adapter, Result);

Done:
    if (Bss != NULL) MrvlFree(Bss);
    if (Body != NULL) MrvlFree(Body);
    if (Response != NULL) MrvlFree(Response);
    MrvlCompleteWorkItem(Adapter, NdisIoWorkItemHandle);
}

NDIS_STATUS
MrvlConnectRequest(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    ASSERT(Adapter != NULL);
    ASSERT(Request != NULL);

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->DesiredSsidLength == 0)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_INVALID_STATE;
    }
    if (Adapter->PendingConnect != NULL || Adapter->Associated)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_DOT11_MEDIA_IN_USE;
    }
    Adapter->PendingConnect = Request;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (!MrvlQueueWorkItem(Adapter, MrvlConnectWorker, Adapter))
    {
        NdisAcquireSpinLock(&Adapter->Lock);
        Adapter->PendingConnect = NULL;
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_NOT_ACCEPTED;
    }
    return NDIS_STATUS_PENDING;
}

static
VOID
MrvlDeauthenticate(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_(MRVL_ADDRESS_LENGTH) const UCHAR *Bssid)
{
    UCHAR Body[MRVL_ADDRESS_LENGTH + 2];

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    RtlCopyMemory(Body, Bssid, MRVL_ADDRESS_LENGTH);
    Body[MRVL_ADDRESS_LENGTH] = MRVL_REASON_LEAVING;
    Body[MRVL_ADDRESS_LENGTH + 1] = 0;
    if (!NT_SUCCESS(MrvlCmdExchange(Adapter, MRVL_CMD_802_11_DEAUTHENTICATE, Body, sizeof(Body), NULL, 0, NULL)))
    {
        DPRINT1("MRVL: deauthenticate command failed\n");
    }
}

NDIS_STATUS
MrvlDisconnectRequest(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];

    NdisAcquireSpinLock(&Adapter->Lock);
    if (!Adapter->Associated)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_INVALID_STATE;
    }
    RtlCopyMemory(Bssid, Adapter->ConnectedBssid, sizeof(Bssid));
    Adapter->Associated = FALSE;
    NdisReleaseSpinLock(&Adapter->Lock);
    MrvlIoResetReorder(Adapter);

    MrvlDeauthenticate(Adapter, Bssid);
    MrvlIndicateDisassociation(Adapter, Bssid, DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    MrvlIndicateLinkState(Adapter, FALSE);
    return NDIS_STATUS_SUCCESS;
}

VOID
MrvlConnectionLost(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];
    ULONG Reason;
    ULONG Event;

    NdisAcquireSpinLock(&Adapter->Lock);
    RtlCopyMemory(Bssid, Adapter->ConnectedBssid, sizeof(Bssid));
    Event = Adapter->DisconnectEvent;
    Reason = Event == MRVL_EVENT_DEAUTHENTICATED ? DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | Adapter->DisconnectReason :
             Event == MRVL_EVENT_DISASSOCIATED ? DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | Adapter->DisconnectReason :
             DOT11_ASSOC_STATUS_UNREACHABLE;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Event == MRVL_EVENT_CHANNEL_SWITCH)
    {
        MrvlDeauthenticate(Adapter, Bssid);
    }
    MrvlIndicateDisassociation(Adapter, Bssid, Reason);
    MrvlIndicateLinkState(Adapter, FALSE);
}

NTSTATUS
MrvlSetKey(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN Pairwise,
    _In_ ULONG Algorithm,
    _In_ BOOLEAN Delete,
    _In_reads_bytes_(KeyLength) const UCHAR *Key,
    _In_ ULONG KeyLength)
{
    UCHAR Body[MRVL_KEY_BODY_MAX];
    UCHAR Type;
    ULONG BodyLength;
    NTSTATUS Status;

    switch (Algorithm)
    {
        case DOT11_CIPHER_ALGO_CCMP:
            Type = MRVL_KEY_TYPE_AES;
            break;
        case DOT11_CIPHER_ALGO_TKIP:
            Type = MRVL_KEY_TYPE_TKIP;
            break;
        default:
            return STATUS_NOT_SUPPORTED;
    }

    Status = MrvlKeyBuild(Body, sizeof(Body), Type, Pairwise, !Delete, Key, KeyLength, &BodyLength);
    if (NT_SUCCESS(Status))
    {
        Status = MrvlCmdExchange(Adapter, MRVL_CMD_802_11_KEY_MATERIAL, Body, BodyLength, NULL, 0, NULL);
    }
    RtlSecureZeroMemory(Body, sizeof(Body));
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: %s key %s failed (0x%08lx)\n", Pairwise ? "pairwise" : "group", Delete ? "removal" : "install", Status);
    }
    return Status;
}
