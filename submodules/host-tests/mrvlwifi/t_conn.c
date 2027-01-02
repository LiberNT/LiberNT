/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport connection state: firmware disconnect events, OID connect/disconnect and key requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"
#include <hostthreads.h>

static ULONG Disassociations, LinkUps, LinkDowns, ScanConfirms;
static ULONG64 LastXmitSpeed, LastRcvSpeed;
static ULONG LastReason;
static UCHAR LastMac[MRVL_ADDRESS_LENGTH];
static NDIS_STATUS LastScanStatus;
static PHOST_THREAD Resetter;
static BOOLEAN IndicatedAfterReset;
static _Thread_local VOID (*OnDisassociation)(VOID);

static ULONG Commands, LastBodyLength;
static USHORT LastCmd, CommandResult;
static UCHAR LastBody[MRVL_KEY_BODY_MAX];
static ULONG AddbaRsps, Delbas, AddbaReqs;
static UCHAR AddbaRspBody[MRVL_BA_MAX_TID * 2][MRVL_BA_ADDBA_RSP_LENGTH], AddbaReqBody[MRVL_BA_ADDBA_REQ_LENGTH];
static UCHAR AddbaRspResult;
static USHORT AddbaReqStatus;
static BOOLEAN AddbaReqAnswered, DisconnectDuringAddbaReq;

static struct { NDIS_IO_WORKITEM_ROUTINE Routine; PVOID Context; } Queued;
static ULONG QueueCalls, WorkItemsFreed, OidCompletes;
static BOOLEAN QueueResult;
static CARD_SEND Send;

static VOID Indicated(NDIS_STATUS Status, PVOID Buffer, ULONG Size)
{
    HOST_CHECK(Adapter.Lock.SpinLock == 0);
    switch (Status)
    {
        case NDIS_STATUS_DOT11_DISASSOCIATION:
        {
            PDOT11_DISASSOCIATION_PARAMETERS Parameters = Buffer;

            if (OnDisassociation != NULL)
                OnDisassociation();
            HOST_CHECK(Size == sizeof(*Parameters) && Parameters->Header.Size == sizeof(*Parameters));
            Disassociations++;
            LastReason = Parameters->uReason;
            RtlCopyMemory(LastMac, Parameters->MacAddr, sizeof(LastMac));
            break;
        }
        case NDIS_STATUS_LINK_STATE:
        {
            PNDIS_LINK_STATE Link = Buffer;

            HOST_CHECK(Size == sizeof(*Link));
            LastXmitSpeed = Link->XmitLinkSpeed;
            LastRcvSpeed = Link->RcvLinkSpeed;
            if (Link->MediaConnectState == MediaConnectStateConnected)
                LinkUps++;
            else
                LinkDowns++;
            break;
        }
        case NDIS_STATUS_DOT11_SCAN_CONFIRM:
        {
            PDOT11_STATUS_INDICATION Confirm = Buffer;

            HOST_CHECK(Size == sizeof(*Confirm) && Confirm->uStatusType == DOT11_STATUS_SCAN_CONFIRM);
            ScanConfirms++;
            LastScanStatus = Confirm->ndisStatus;
            break;
        }
        default:
            HOST_CHECK_MSG(FALSE, "indication 0x%08x", Status);
    }
    if (Resetter != NULL && HostThreadEnded(Resetter))
        IndicatedAfterReset = TRUE;
}

static VOID DeauthDuringCommand(VOID);
static VOID Command(USHORT Cmd, USHORT Sequence, const UCHAR *Body, ULONG BodyLength)
{
    static const UCHAR NoNetworks[MRVL_SCAN_RSP_FIXED_LEN];
    UCHAR Response[MRVL_BA_ADDBA_RSP_LENGTH] = { 0 };

    HOST_CHECK(Adapter.Lock.SpinLock == 0);
    Commands++;
    LastCmd = Cmd;
    LastBodyLength = BodyLength;
    RtlCopyMemory(LastBody, Body, min(BodyLength, sizeof(LastBody)));
    switch (Cmd)
    {
        case MRVL_CMD_802_11_SCAN:
            CardPushResponse(Cmd, Sequence, CommandResult, NoNetworks, sizeof(NoNetworks), FALSE);
            return;
        case MRVL_CMD_11N_ADDBA_RSP:
            HOST_CHECK(BodyLength == MRVL_BA_ADDBA_RSP_LENGTH);
            if (AddbaRsps < RTL_NUMBER_OF(AddbaRspBody))
                RtlCopyMemory(AddbaRspBody[AddbaRsps], Body, sizeof(AddbaRspBody[0]));
            AddbaRsps++;
            RtlCopyMemory(Response, Body, sizeof(Response));
            Response[0] = AddbaRspResult;
            CardPushResponse(Cmd, Sequence, CommandResult, Response, sizeof(Response), FALSE);
            return;
        case MRVL_CMD_11N_ADDBA_REQ:
            HOST_CHECK(BodyLength == MRVL_BA_ADDBA_REQ_LENGTH);
            AddbaReqs++;
            RtlCopyMemory(AddbaReqBody, Body, sizeof(AddbaReqBody));
            if (DisconnectDuringAddbaReq)
                DeauthDuringCommand();
            RtlCopyMemory(Response + 1, Body + 1, 7);
            Response[8] = (UCHAR)AddbaReqStatus;
            Response[9] = (UCHAR)(AddbaReqStatus >> 8);
            Response[10] = Body[8];
            Response[11] = Body[9];
            if (AddbaReqAnswered)
                CardPushResponse(Cmd, Sequence, 0, Response, sizeof(Response), FALSE);
            return;
        case MRVL_CMD_11N_DELBA:
            Delbas++;
            break;
    }
    CardPushResponse(Cmd, Sequence, CommandResult, NULL, 0, FALSE);
}

NDIS_HANDLE NTAPI NdisAllocateIoWorkItem(NDIS_HANDLE NdisObjectHandle)
{
    QueueCalls++;
    return QueueResult ? &Queued : NULL;
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE NdisIoWorkItemHandle, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID WorkItemContext)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(NdisIoWorkItemHandle == &Queued && WorkItemContext == &Adapter);
    Queued.Routine = Routine;
    Queued.Context = WorkItemContext;
}

VOID NTAPI NdisFreeIoWorkItem(NDIS_HANDLE NdisIoWorkItemHandle)
{
    HOST_CHECK(NdisIoWorkItemHandle == &Queued);
    WorkItemsFreed++;
}

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE MiniportAdapterHandle, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    OidCompletes++;
}

static VOID RunQueued(VOID)
{
    NDIS_IO_WORKITEM_ROUTINE Routine = Queued.Routine;

    Queued.Routine = NULL;
    Routine(Queued.Context, &Queued);
}

static VOID HandleEvent(const UCHAR *Packet, ULONG Length)
{
    CardLock();
    MrvlIoHandleEvent(&Adapter, Packet, Length);
    CardUnlock();
}

static VOID Receive(UCHAR Tid, USHORT Sequence)
{
    BOOLEAN Got;

    CardOfferSequence(Tid, Sequence);
    HOST_CHECK(CardDrain(&Got) == STATUS_SUCCESS);
}

/* Count frames came in and every one was dropped */
static BOOLEAN Discarded(ULONG Count)
{
    return Card.NblsAllocated == Count && Card.NblsFreed == Count && Adapter.RxCount == 0 && Adapter.OutstandingRx == 0;
}

static VOID Reset(BOOLEAN Associated)
{
    static MRVL_BSS_ENTRY Entries[MRVL_BSS_MAX_ENTRIES];

    CardReset();
    Card.OnIndication = Indicated;
    Card.OnCommand = Command;
    Adapter.Bss = Entries;
    Adapter.Associated = Associated;
    Adapter.DesiredSsidLength = 4;
    RtlCopyMemory(Adapter.CurrentAddress, CardStation, sizeof(CardStation));
    Disassociations = LinkUps = LinkDowns = ScanConfirms = 0;
    LastReason = 0;
    RtlZeroMemory(LastMac, sizeof(LastMac));
    LastScanStatus = NDIS_STATUS_FAILURE;
    Resetter = NULL;
    IndicatedAfterReset = FALSE;
    Commands = LastBodyLength = 0;
    LastCmd = CommandResult = 0;
    AddbaRsps = Delbas = AddbaReqs = 0;
    AddbaRspResult = 0;
    AddbaReqStatus = 0;
    AddbaReqAnswered = TRUE;
    DisconnectDuringAddbaReq = FALSE;
    Queued.Routine = NULL;
    QueueCalls = WorkItemsFreed = OidCompletes = 0;
    QueueResult = TRUE;
}

/* SDIO event packet: length, type, LE32 event cause, then the event body, whose first LE16 is the 802.11 reason code
 * for the disconnect events (mwifiex sta_event.c and Marvell's mlan_sta_event.c read it there). */
static ULONG MakeEventReason(UCHAR *P, ULONG Id, USHORT Reason)
{
    memset(P, 0, 16);
    P[0] = 12;
    P[2] = MRVL_SDIO_TYPE_EVENT;
    P[4] = (UCHAR)Id;
    P[5] = (UCHAR)(Id >> 8);
    P[8] = (UCHAR)Reason;
    P[9] = (UCHAR)(Reason >> 8);
    return 12;
}

static ULONG MakeEvent(UCHAR *P, ULONG Id)
{
    return MakeEventReason(P, Id, 0);
}

/* Each firmware disconnect event gives one disassociation with its reason and one link-down, and only once. A
 * deauthentication or disassociation carries the AP's reason code in the low 16 bits (DOT11_ASSOC_STATUS codes). */
static VOID TestEvents(VOID)
{
    static const struct { ULONG Id; USHORT Code; ULONG Reason; } Cases[] = {
        { MRVL_EVENT_LINK_LOST, 0x0001, DOT11_ASSOC_STATUS_UNREACHABLE },
        { MRVL_EVENT_DEAUTHENTICATED, 0x0007, DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007 },
        { MRVL_EVENT_DEAUTHENTICATED, 0x0102, DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0102 },
        { MRVL_EVENT_DISASSOCIATED, 0x0008, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0008 },
        { MRVL_EVENT_DISASSOCIATED, 0xFFFF, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0xFFFF },
    };
    UCHAR Packet[16];
    ULONG i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        Reset(TRUE);
        HandleEvent(Packet, MakeEventReason(Packet, Cases[i].Id, Cases[i].Code));
        HOST_CHECK(Adapter.Associated == FALSE);
        HOST_CHECK(Adapter.EventFlags == MRVL_EVT_DISCONNECT);
        HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
        HOST_CHECK(Disassociations == 0);
        HandleEvent(Packet, MakeEvent(Packet, Cases[i].Id));
        MrvlIoProcessEvents(&Adapter);
        HOST_CHECK(Adapter.EventFlags == 0);
        HOST_CHECK(Disassociations == 1);
        HOST_CHECK(LastReason == Cases[i].Reason);
        HOST_CHECK(memcmp(LastMac, CardBssid, 6) == 0);
        HOST_CHECK(LinkDowns == 1);
        HOST_CHECK(LinkUps == 0);
        MrvlIoProcessEvents(&Adapter);
        HOST_CHECK(Disassociations == 1);
        HOST_CHECK(LinkDowns == 1);
    }

    /* A deauthentication event with no body reports reason 0. */
    Reset(TRUE);
    MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007);
    Packet[0] = 8;
    HandleEvent(Packet, 8);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED);

    /* The reason of an earlier connection does not leak into the next one. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x000F));
    MrvlIoProcessEvents(&Adapter);
    Adapter.Associated = TRUE;
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 2);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_UNREACHABLE);
    Adapter.Associated = TRUE;
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DISASSOCIATED, 0x0004));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 3);
    HOST_CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0004));

    /* Not associated: an event changes nothing. */
    Reset(FALSE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
    HOST_CHECK(Adapter.EventFlags == 0);

    /* PS_SLEEP and PS_AWAKE move the card's power state only: the connection and the event flags stay as they are. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_PS_SLEEP));
    HOST_CHECK(Adapter.PsState == MRVL_PS_PRE_SLEEP);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_PS_AWAKE));
    HOST_CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Adapter.Associated == TRUE);
    HOST_CHECK(Adapter.EventFlags == 0);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 0);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(Commands == 0);

    /* Unknown or malformed events leave the connection alone. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, 0x77));
    Packet[2] = MRVL_SDIO_TYPE_CMD;
    HandleEvent(Packet, 12);
    MakeEvent(Packet, MRVL_EVENT_LINK_LOST);
    HandleEvent(Packet, 7);
    Packet[0] = 40;
    HandleEvent(Packet, 12);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Adapter.Associated == TRUE);
    HOST_CHECK(Adapter.EventFlags == 0);
    HOST_CHECK(Disassociations == 0);
}

/* A channel switch announcement (firmware event 0x50, sent with 802.11h active) moves the AP to a channel the
 * station has not checked: like mwifiex, the driver deauthenticates from the AP with reason 3 and reports it
 * unreachable, once, so the OS scans and joins again (mwifiex sta_event.c, facts only). */
static VOID TestChannelSwitch(VOID)
{
    UCHAR Packet[16];

    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    HOST_CHECK(Adapter.Associated == FALSE);
    HOST_CHECK(Adapter.EventFlags == MRVL_EVT_DISCONNECT);
    HOST_CHECK(KeReadStateEvent(&Adapter.ServiceWake) == 1);
    HOST_CHECK(Commands == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    HOST_CHECK(LastBodyLength == 8);
    HOST_CHECK(memcmp(LastBody, CardBssid, 6) == 0);
    HOST_CHECK(LastBody[6] == MRVL_REASON_LEAVING && LastBody[7] == 0);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_UNREACHABLE);
    HOST_CHECK(memcmp(LastMac, CardBssid, 6) == 0);
    HOST_CHECK(LinkDowns == 1);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(Disassociations == 1);

    /* A deauthentication the firmware refuses still ends the connection on the host side. */
    Reset(TRUE);
    CommandResult = 1;
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LinkDowns == 1);

    /* Not associated: nothing is sent or indicated. */
    Reset(FALSE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Disassociations == 0);

    /* The other disconnect events never send a deauthentication: the firmware has already left the BSS. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Disassociations == 1);
}

/* 802.11h in the firmware follows the BSS being joined: SNMP_MIB (0x0016) set (action 1), oid 10 (dot11h), a 2-byte
 * value 1 or 0 (mwifiex fw.h and sta_cmd.c, facts only). A failure is returned to the caller. */
static VOID TestSet11h(VOID)
{
    static const UCHAR On[] = { 1, 0, 10, 0, 2, 0, 1, 0 };
    static const UCHAR Off[] = { 1, 0, 10, 0, 2, 0, 0, 0 };

    Reset(FALSE);
    HOST_CHECK(MrvlConnectSet11h(&Adapter, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_SNMP_MIB);
    HOST_CHECK(LastBodyLength == sizeof(On) && memcmp(LastBody, On, sizeof(On)) == 0);
    HOST_CHECK(MrvlConnectSet11h(&Adapter, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Commands == 2);
    HOST_CHECK(LastBodyLength == sizeof(Off) && memcmp(LastBody, Off, sizeof(Off)) == 0);
    CommandResult = 1;
    HOST_CHECK(MrvlConnectSet11h(&Adapter, TRUE) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Adapter.Lock.SpinLock == 0);
}

/* OID disconnect: deauthenticate the connected BSS with reason 3, indicate once; a firmware event that follows the
 * OID adds nothing; disconnecting while not associated fails with no side effect. */
static VOID TestDisconnect(VOID)
{
    UCHAR Packet[16];

    Reset(TRUE);
    HOST_CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.Associated == FALSE);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    HOST_CHECK(LastBodyLength == 8);
    HOST_CHECK(memcmp(LastBody, CardBssid, 6) == 0);
    HOST_CHECK(LastBody[6] == MRVL_REASON_LEAVING && LastBody[7] == 0);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    HOST_CHECK(memcmp(LastMac, CardBssid, 6) == 0);
    HOST_CHECK(LinkDowns == 1);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_DEAUTHENTICATED));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LinkDowns == 1);

    /* The firmware refusing the deauthentication still ends the connection on the host side. */
    Reset(TRUE);
    CommandResult = 1;
    HOST_CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.Associated == FALSE);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LinkDowns == 1);

    Reset(FALSE);
    HOST_CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_INVALID_STATE);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
}

/* OID connect: refused without a desired SSID, while a connect is pending or while associated; a work item that cannot
 * be queued leaves no pending request behind. */
static VOID TestConnect(VOID)
{
    NDIS_OID_REQUEST R1, R2;

    Reset(FALSE);
    Adapter.DesiredSsidLength = 0;
    HOST_CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_INVALID_STATE);
    HOST_CHECK(QueueCalls == 0);
    HOST_CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    HOST_CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_PENDING);
    HOST_CHECK(QueueCalls == 1);
    HOST_CHECK(Adapter.PendingConnect == &R1);
    HOST_CHECK(MrvlConnectRequest(&Adapter, &R2) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    HOST_CHECK(QueueCalls == 1);
    HOST_CHECK(Adapter.PendingConnect == &R1);

    Reset(TRUE);
    HOST_CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    HOST_CHECK(QueueCalls == 0);
    HOST_CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    QueueResult = FALSE;
    HOST_CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_NOT_ACCEPTED);
    HOST_CHECK(QueueCalls == 1);
    HOST_CHECK(Adapter.PendingConnect == NULL);
}

/* Keys: CCMP and TKIP reach the firmware as KEY_MATERIAL, anything else is refused before a command is sent, and a
 * firmware failure is returned. */
/* The link state reports the association's rate, not a fixed 54 Mbit/s; a link down reports an unknown speed. */
static VOID TestLinkSpeed(VOID)
{
    Reset(TRUE);
    Adapter.LinkSpeed = 130000000;
    MrvlIndicateLinkState(&Adapter, TRUE);
    HOST_CHECK(LinkUps == 1);
    HOST_CHECK(LastXmitSpeed == 130000000);
    HOST_CHECK(LastRcvSpeed == 130000000);

    Adapter.LinkSpeed = 11000000;
    MrvlIndicateLinkState(&Adapter, TRUE);
    HOST_CHECK(LastXmitSpeed == 11000000 && LastRcvSpeed == 11000000);

    MrvlIndicateLinkState(&Adapter, FALSE);
    HOST_CHECK(LinkDowns == 1);
    HOST_CHECK(LastXmitSpeed == NDIS_LINK_SPEED_UNKNOWN && LastRcvSpeed == NDIS_LINK_SPEED_UNKNOWN);
    HOST_CHECK(Adapter.Lock.SpinLock == 0);
}

static VOID TestKeys(VOID)
{
    UCHAR Key[32];

    memset(Key, 0x5A, sizeof(Key));
    Reset(TRUE);
    HOST_CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, MRVL_KEY_LEN_CCMP) == STATUS_SUCCESS);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_KEY_MATERIAL);
    HOST_CHECK(LastBodyLength == 2 + MRVL_TLV_HDR_LEN + MRVL_KEY_FIXED_LEN + MRVL_KEY_LEN_CCMP);

    Reset(TRUE);
    HOST_CHECK(MrvlSetKey(&Adapter, FALSE, DOT11_CIPHER_ALGO_TKIP, FALSE, Key, MRVL_KEY_LEN_TKIP) == STATUS_SUCCESS);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastBodyLength == MRVL_KEY_BODY_MAX);

    Reset(TRUE);
    HOST_CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_WEP40, FALSE, Key, 5) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Commands == 0);

    Reset(TRUE);
    HOST_CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, 7) != STATUS_SUCCESS);
    HOST_CHECK(Commands == 0);

    Reset(TRUE);
    CommandResult = 1;
    HOST_CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, TRUE, Key, MRVL_KEY_LEN_CCMP) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Commands == 1);
}

typedef union
{
    DOT11_RESET_REQUEST Request;
    DOT11_STATUS_INDICATION Confirm;
} RESET_BUFFER;

static NDIS_STATUS ResetMethod(RESET_BUFFER *B, DOT11_RESET_TYPE Type, const UCHAR *Mac, BOOLEAN SetDefaultMib,
                               ULONG InputLength, ULONG OutputLength, NDIS_OID_REQUEST *R)
{
    memset(B, 0, sizeof(*B));
    B->Request.dot11ResetType = Type;
    memcpy(B->Request.dot11MacAddress, Mac, 6);
    B->Request.bSetDefaultMIB = SetDefaultMib;
    memset(R, 0, sizeof(*R));
    R->RequestType = NdisRequestMethod;
    R->DATA.METHOD_INFORMATION.Oid = OID_DOT11_RESET_REQUEST;
    R->DATA.METHOD_INFORMATION.InformationBuffer = B;
    R->DATA.METHOD_INFORMATION.InputBufferLength = InputLength;
    R->DATA.METHOD_INFORMATION.OutputBufferLength = OutputLength;
    R->DATA.METHOD_INFORMATION.BytesWritten = 0xDEAD;
    R->DATA.METHOD_INFORMATION.BytesRead = 0xDEAD;
    R->DATA.METHOD_INFORMATION.BytesNeeded = 0xDEAD;
    return MrvlMiniportOidRequest(&Adapter, R);
}

/* A MIB other than the default, and a frame waiting to be sent */
static VOID SetMib(VOID)
{
    CardInitSend(&Send);
    MrvlIoQueueSend(&Adapter, &Send.Nbl, 0);
    Adapter.HasDesiredBssid = TRUE;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_TKIP;
    Adapter.DefaultKeyId = 2;
    Adapter.AutoConfigEnabled = 0;
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_MAX_PSP;
}

static VOID CheckMibKept(VOID)
{
    HOST_CHECK(Adapter.DesiredSsidLength == 4);
    HOST_CHECK(Adapter.HasDesiredBssid == TRUE);
    HOST_CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
    HOST_CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_CCMP);
    HOST_CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_TKIP);
    HOST_CHECK(Adapter.DefaultKeyId == 2);
    HOST_CHECK(Adapter.AutoConfigEnabled == 0);
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAX_PSP);
}

static VOID CheckUntouched(VOID)
{
    HOST_CHECK(Adapter.Associated == TRUE);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
    HOST_CHECK(Card.SendsCompleted == 0);
    CheckMibKept();
}

/* OID_DOT11_RESET_REQUEST is a method request (Native 802.11 OID reference): input DOT11_RESET_REQUEST, output the
 * DOT11_STATUS_INDICATION reset confirm in the same buffer, BytesRead the request size, BytesWritten left alone. The
 * station leaves its BSS with an OS disassociation indication, fails its queued sends with RESET_IN_PROGRESS and keeps
 * its MIB unless bSetDefaultMIB asks for the defaults. An ExtSTA station supports only the PHY and MAC reset. */
static VOID TestReset(VOID)
{
    ULONG KeyId = 3;
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;

    /* nwifi's request while associated: phy_and_mac, the current address, MIB kept. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesWritten == 0);
    HOST_CHECK(Adapter.Associated == FALSE);
    HOST_CHECK(Commands == 1);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    HOST_CHECK(memcmp(LastMac, CardBssid, 6) == 0);
    HOST_CHECK(LinkDowns == 1);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    HOST_CHECK(Adapter.Lock.SpinLock == 0);
    CheckMibKept();

    /* The same request when the station already lost its BSS, the case nwifi meets before each connect. */
    Reset(FALSE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Disassociations == 0);
    HOST_CHECK(LinkDowns == 0);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(Card.LastSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    CheckMibKept();

    /* bSetDefaultMIB: the MIB objects go back to their MiniportInitializeEx defaults. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(Adapter.DesiredSsidLength == 0);
    HOST_CHECK(Adapter.HasDesiredBssid == FALSE);
    HOST_CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
    HOST_CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_NONE);
    HOST_CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_NONE);
    HOST_CHECK(Adapter.DefaultKeyId == 0);
    HOST_CHECK(Adapter.AutoConfigEnabled == (DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG));
    HOST_CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    HOST_CHECK(Commands == 2);
    HOST_CHECK(LastCmd == MRVL_CMD_802_11_PS_MODE_ENH);
    HOST_CHECK(LastBodyLength == MRVL_PS_DISABLE_BODY_LENGTH);
    HOST_CHECK(LastBody[0] == 0xFE && LastBody[1] == 0x00 && LastBody[2] == 0x10 && LastBody[3] == 0x00);

    /* An output buffer too small for the confirm: BUFFER_OVERFLOW with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, TRUE, sizeof(B.Request), sizeof(DOT11_STATUS_INDICATION) - 1, &R) ==
          NDIS_STATUS_BUFFER_OVERFLOW);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_STATUS_INDICATION));
    CheckUntouched();

    /* An input shorter than the request: INVALID_LENGTH with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, TRUE, sizeof(B.Request) - 1, sizeof(B), &R) == NDIS_STATUS_INVALID_LENGTH);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_RESET_REQUEST));
    CheckUntouched();

    /* PHY-only, MAC-only and out-of-range reset types are refused. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy, CardStation, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_mac, CardStation, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    HOST_CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)0, CardStation, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    HOST_CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)4, CardStation, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();

    /* Another station address cannot be programmed: refused, nothing reset. */
    Reset(TRUE);
    SetMib();
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardBssid, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_NOT_SUPPORTED);
    CheckUntouched();

    /* Other requests keep their handlers. */
    Reset(TRUE);
    RtlZeroMemory(&R, sizeof(R));
    R.RequestType = NdisRequestMethod;
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_ENUM_BSS_LIST;
    HOST_CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_BUFFER_TOO_SHORT);
    HOST_CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer));
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_NDIS_START;
    HOST_CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_NOT_SUPPORTED);
    RtlZeroMemory(&R, sizeof(R));
    R.RequestType = NdisRequestSetInformation;
    R.DATA.SET_INFORMATION.Oid = OID_DOT11_CIPHER_DEFAULT_KEY_ID;
    R.DATA.SET_INFORMATION.InformationBuffer = &KeyId;
    R.DATA.SET_INFORMATION.InformationBufferLength = sizeof(KeyId);
    HOST_CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.DefaultKeyId == 3);
    KeyId = 0;
    RtlZeroMemory(&R, sizeof(R));
    R.RequestType = NdisRequestQueryInformation;
    R.DATA.QUERY_INFORMATION.Oid = OID_DOT11_CIPHER_DEFAULT_KEY_ID;
    R.DATA.QUERY_INFORMATION.InformationBuffer = &KeyId;
    R.DATA.QUERY_INFORMATION.InformationBufferLength = sizeof(KeyId);
    HOST_CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(KeyId == 3);
}

static PHOST_THREAD Service;
static KEVENT InIndication, IndicationGo, ResetBlocked;
static PVOID ResetBlockedOn;
static NDIS_STATUS RaceResetStatus;
static RESET_BUFFER RaceBuffer;
static NDIS_OID_REQUEST RaceRequest;

static VOID Set(PKEVENT Event) { KeSetEvent(Event, IO_NO_INCREMENT, FALSE); }
static VOID Wait(PKEVENT Event) { KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL); }

static VOID IndicationStops(VOID)
{
    Set(&InIndication);
    Wait(&IndicationGo);
}

static VOID NTAPI ServiceThread(PVOID Context)
{
    OnDisassociation = IndicationStops;
    MrvlIoProcessEvents(&Adapter);
}

static VOID Blocked(PVOID Object)
{
    ResetBlockedOn = Object;
    Set(&ResetBlocked);
}

static VOID NTAPI ResetThread(PVOID Context)
{
    HostThreadBlocks = Blocked;
    RaceResetStatus = ResetMethod(&RaceBuffer, dot11_reset_type_phy_and_mac, CardStation, FALSE, sizeof(RaceBuffer.Request),
                                  sizeof(RaceBuffer), &RaceRequest);
}

/* A reset on a thread of its own, which has to wait for Object */
static VOID StartReset(PVOID Object)
{
    PVOID Either[2];

    KeInitializeEvent(&ResetBlocked, NotificationEvent, FALSE);
    ResetBlockedOn = NULL;
    Resetter = HostStartThread(ResetThread, NULL);
    Either[0] = &ResetBlocked;
    Either[1] = Resetter;
    HOST_CHECK(KeWaitForMultipleObjects(2, Either, WaitAny, Executive, KernelMode, FALSE, NULL, NULL) == STATUS_WAIT_0);
    HOST_CHECK(ResetBlockedOn == Object);
}

/* A firmware disconnect the station has taken but not indicated yet is indicated, with the AP's reason, before the
 * reset completes: by the reset itself when the event is still pending, and by the service thread, which the reset
 * waits for, when that thread already claimed it. A disassociation after the reset would end nwifi's next connect. */
static VOID TestResetAfterEvent(VOID)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;
    UCHAR Packet[16];

    Reset(TRUE);
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    HOST_CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, CardStation, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    HOST_CHECK(LinkDowns == 1);
    HOST_CHECK(Commands == 0);
    HOST_CHECK(Adapter.EventFlags == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Disassociations == 1);

    Reset(TRUE);
    KeInitializeEvent(&InIndication, NotificationEvent, FALSE);
    KeInitializeEvent(&IndicationGo, NotificationEvent, FALSE);
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    Service = HostStartThread(ServiceThread, NULL);
    Wait(&InIndication);
    StartReset(&Adapter.EventLock);
    Set(&IndicationGo);
    HostJoinThread(Service);
    HostJoinThread(Resetter);
    HOST_CHECK(RaceResetStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(RaceBuffer.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(Disassociations == 1);
    HOST_CHECK(!IndicatedAfterReset);
    HOST_CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    HOST_CHECK(LinkDowns == 1);
    HOST_CHECK(Commands == 0);
}

static VOID MakeScanRequest(NDIS_OID_REQUEST *R, DOT11_SCAN_REQUEST_V2 *Scan)
{
    memset(Scan, 0, sizeof(*Scan));
    memset(R, 0, sizeof(*R));
    R->RequestType = NdisRequestSetInformation;
    R->DATA.SET_INFORMATION.InformationBuffer = Scan;
    R->DATA.SET_INFORMATION.InformationBufferLength = sizeof(*Scan);
}

/* OID_DOT11_SCAN_REQUEST completes at once with NDIS_STATUS_SUCCESS and the scan ends with an
 * NDIS_STATUS_DOT11_SCAN_CONFIRM indication; a second request during the scan fails with
 * NDIS_STATUS_DOT11_MEDIA_IN_USE. A reset during the scan makes that indication before it completes
 * (Native 802.11 OID reference: OID_DOT11_SCAN_REQUEST, OID_DOT11_RESET_REQUEST). */
static VOID TestResetDuringScan(VOID)
{
    DOT11_SCAN_REQUEST_V2 Scan;
    NDIS_OID_REQUEST S, S2;

    Reset(FALSE);
    MakeScanRequest(&S, &Scan);
    HOST_CHECK(MrvlOidScanRequest(&Adapter, &S) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(QueueCalls == 1);
    HOST_CHECK(Queued.Routine == MrvlScanWorker);
    MakeScanRequest(&S2, &Scan);
    HOST_CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    HOST_CHECK(QueueCalls == 1);

    StartReset(&Adapter.ScanIdle);
    HOST_CHECK(ScanConfirms == 0);
    RunQueued();
    HostJoinThread(Resetter);
    HOST_CHECK(RaceResetStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(RaceBuffer.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    HOST_CHECK(ScanConfirms == 1);
    HOST_CHECK(!IndicatedAfterReset);
    HOST_CHECK(LastScanStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK(OidCompletes == 0);
    HOST_CHECK(WorkItemsFreed == 1 && Adapter.WorkItemsPending == 0);

    /* The scan is over: the next request starts a new one. */
    Resetter = NULL;
    MakeScanRequest(&S2, &Scan);
    HOST_CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(QueueCalls == 2);
    RunQueued();
    HOST_CHECK(ScanConfirms == 2);
    HOST_CHECK(OidCompletes == 0);

    /* A scan whose work item cannot be queued leaves no scan behind. */
    QueueResult = FALSE;
    MakeScanRequest(&S2, &Scan);
    HOST_CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_NOT_ACCEPTED);
    QueueResult = TRUE;
    MakeScanRequest(&S2, &Scan);
    HOST_CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_SUCCESS);
    RunQueued();
    HOST_CHECK(ScanConfirms == 3);
    HOST_CHECK(OidCompletes == 0);
}

static ULONG MakeBaEvent(UCHAR *P, ULONG Id, const UCHAR *Body, ULONG Length)
{
    memset(P, 0, 8 + Length);
    P[0] = (UCHAR)(8 + Length);
    P[2] = MRVL_SDIO_TYPE_EVENT;
    P[4] = (UCHAR)Id;
    memcpy(P + 8, Body, Length);
    return 8 + Length;
}

static ULONG MakeAddba(UCHAR *P, ULONG Tid, USHORT Ssn, ULONG Buffer)
{
    UCHAR Body[MRVL_BA_ADDBA_REQ_LENGTH] = { 0 };
    USHORT Param = (USHORT)((Buffer << 6) | (Tid << 2) | 0x3);

    memcpy(Body + 1, CardBssid, 6);
    Body[7] = (UCHAR)(0x40 + Tid);
    Body[8] = (UCHAR)Param; Body[9] = (UCHAR)(Param >> 8);
    Body[12] = (UCHAR)Ssn; Body[13] = (UCHAR)(Ssn >> 8);
    return MakeBaEvent(P, MRVL_EVENT_ADDBA, Body, sizeof(Body));
}

/* The firmware's ADDBA request is answered from the event processing, never from inside the drain, and the TID gets a
 * receive reordering window first; DELBA, a block ack timeout and every disconnect end it. */
static VOID TestBlockAck(VOID)
{
    UCHAR Packet[64], Body[16];
    ULONG i;

    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 3, 0x123, 32));
    HOST_CHECK(AddbaRsps == 0 && Commands == 0);
    HOST_CHECK(Adapter.PendingAddbaCount == 1);
    HOST_CHECK((Adapter.EventFlags & MRVL_EVT_BLOCK_ACK) != 0 && KeReadStateEvent(&Adapter.ServiceWake) == 1);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && Adapter.PendingAddbaCount == 0 && Adapter.EventFlags == 0);
    HOST_CHECK(LastCmd == MRVL_CMD_11N_ADDBA_RSP);
    HOST_CHECK(AddbaRspBody[0][0] == 0 && memcmp(AddbaRspBody[0] + 1, CardBssid, 6) == 0 && AddbaRspBody[0][7] == 0x43);
    HOST_CHECK(AddbaRspBody[0][8] == 0 && AddbaRspBody[0][9] == 0);
    HOST_CHECK((AddbaRspBody[0][10] | (AddbaRspBody[0][11] << 8)) == ((32 << 6) | (3 << 2) | 0x2));
    HOST_CHECK(AddbaRspBody[0][14] == 0x23 && AddbaRspBody[0][15] == 0x01);
    HOST_CHECK(Adapter.Reorder.Stream[3].Active && Adapter.Reorder.Stream[3].WinStart == 0x123 && Adapter.Reorder.Stream[3].WinSize == 32);
    HOST_CHECK(Disassociations == 0);

    /* A frame held behind a hole: DELBA from the originator releases it and ends the window. */
    Receive(3, 0x124);
    HOST_CHECK(Adapter.Reorder.Buffered == 1 && Adapter.RxCount == 0);
    memset(Body, 0, sizeof(Body));
    memcpy(Body + 1, CardBssid, 6);
    Body[8] = 0x30;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    HOST_CHECK(Adapter.Reorder.Stream[3].Active);
    Body[8] = 0x38;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    HOST_CHECK(!Adapter.Reorder.Stream[3].Active && Adapter.RxCount == 1 && Adapter.Reorder.Buffered == 0);
    HOST_CHECK(Adapter.ReorderPending == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && Delbas == 0);
    CardReleaseRx();

    /* The firmware refuses the response, or the command fails: no window is left behind. */
    Reset(TRUE);
    AddbaRspResult = 2;
    HandleEvent(Packet, MakeAddba(Packet, 1, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && !Adapter.Reorder.Stream[1].Active);
    Reset(TRUE);
    CommandResult = 1;
    HandleEvent(Packet, MakeAddba(Packet, 1, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && !Adapter.Reorder.Stream[1].Active);

    /* TSPEC TID 9 is declined with status 37 and gets no window. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 9, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && (AddbaRspBody[0][8] | (AddbaRspBody[0][9] << 8)) == MRVL_BA_STATUS_DECLINED);
    for (i = 0; i < MRVL_BA_MAX_TID; i++) HOST_CHECK(!Adapter.Reorder.Stream[i].Active);

    /* More ADDBA requests than the queue holds: the extra one is dropped, the AP retries it. */
    Reset(TRUE);
    for (i = 0; i < MRVL_BA_PENDING_MAX + 1; i++)
        HandleEvent(Packet, MakeAddba(Packet, i % MRVL_BA_MAX_TID, (USHORT)i, 64));
    HOST_CHECK(Adapter.PendingAddbaCount == MRVL_BA_PENDING_MAX);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == MRVL_BA_PENDING_MAX);
    for (i = 0; i < MRVL_BA_PENDING_MAX; i++) HOST_CHECK(AddbaRspBody[i][14] == i);

    /* Our receive window timed out: the window ends and a DELBA as recipient goes out; the originator case is ours to ignore. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 6, 0, 16));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Adapter.Reorder.Stream[6].Active);
    Body[0] = 6;
    memcpy(Body + 1, CardBssid, 6);
    Body[7] = 1;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Adapter.Reorder.Stream[6].Active && Delbas == 0);
    Body[7] = 0;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    HOST_CHECK(!Adapter.Reorder.Stream[6].Active && Delbas == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Delbas == 1 && LastCmd == MRVL_CMD_11N_DELBA && LastBodyLength == MRVL_BA_DELBA_LENGTH);
    HOST_CHECK(memcmp(LastBody + 1, CardBssid, 6) == 0 && LastBody[7] == 0 && LastBody[8] == 0x60 && LastBody[9] == 39);

    /* A disconnect drops held frames and queued requests before the AP is gone. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 0, 10, 8));
    MrvlIoProcessEvents(&Adapter);
    Receive(0, 12);
    HandleEvent(Packet, MakeAddba(Packet, 5, 0, 8));
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    HOST_CHECK(Discarded(1) && Adapter.Reorder.Buffered == 0 && !Adapter.Reorder.Stream[0].Active);
    HOST_CHECK(Adapter.PendingAddbaCount == 0 && Adapter.ReorderPending == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaRsps == 1 && Disassociations == 1);

    /* A late ADDBA event once the association is gone opens no window. */
    Reset(FALSE);
    HandleEvent(Packet, MakeAddba(Packet, 4, 0, 8));
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(!Adapter.Reorder.Stream[4].Active);

    /* So does a disconnect the OS asks for. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 2, 10, 8));
    MrvlIoProcessEvents(&Adapter);
    Receive(2, 11);
    HOST_CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Discarded(1) && !Adapter.Reorder.Stream[2].Active && Adapter.Reorder.Buffered == 0);
    HOST_CHECK(KeReadStateMutex(&Adapter.CmdLock) == 1);
}

static VOID DeauthDuringCommand(VOID)
{
    UCHAR Packet[16];
    ULONG Length = MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007);

    CardPushControl(MRVL_SDIO_TYPE_EVENT, Packet + MRVL_SDIO_HDR_LEN, Length - MRVL_SDIO_HDR_LEN, Length, FALSE);
}

static VOID SendFrames(ULONG Count, UCHAR Priority, USHORT EtherType)
{
    ULONG i;

    Adapter.TxWire[MRVL_SDIO_HDR_LEN + MRVL_TXPD_PRIORITY_OFFSET] = Priority;
    for (i = 0; i < Count; i++)
    {
        CardLock();
        MrvlIoCountTx(&Adapter, EtherType);
        CardUnlock();
    }
}

/* Transmit block ack as originator: data frames (EAPOL excepted) on an HT association ask for a stream on their
 * TxPD priority, the ADDBA request goes out from the event processing with the AP as peer, and the recipient's DELBA,
 * our stream's timeout and every disconnect end it. */
static VOID TestTxBlockAck(VOID)
{
    UCHAR Packet[64], Body[16];

    /* Legacy association: no stream is ever asked for. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, FALSE);
    SendFrames(100, 0, 0x0800);
    HOST_CHECK(Adapter.EventFlags == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 0 && Commands == 0);

    /* HT: the 4-way handshake does not count, the 16th IP frame does. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    SendFrames(100, 0, MRVL_ETHERTYPE_EAPOL);
    SendFrames(15, 0, 0x0800);
    HOST_CHECK(Adapter.EventFlags == 0);
    SendFrames(1, 0, 0x0800);
    HOST_CHECK((Adapter.EventFlags & MRVL_EVT_BLOCK_ACK) != 0 && AddbaReqs == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1 && LastCmd == MRVL_CMD_11N_ADDBA_REQ && Adapter.EventFlags == 0);
    HOST_CHECK(memcmp(AddbaReqBody + 1, CardBssid, 6) == 0);
    HOST_CHECK((AddbaReqBody[8] | (AddbaReqBody[9] << 8)) == ((64 << 6) | (0 << 2) | 0x2));
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaActive && KeReadStateMutex(&Adapter.CmdLock) == 1);
    SendFrames(100, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1);

    /* The recipient's DELBA (initiator bit clear) ends our stream; a DELBA for its own stream leaves ours alone. */
    memset(Body, 0, sizeof(Body));
    memcpy(Body + 1, CardBssid, 6);
    Body[8] = 0x08;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaActive);
    Body[8] = 0x00;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Delbas == 0 && AddbaReqs == 1);
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 2 && Adapter.TxBa.State[0] == MrvlTxBaActive);
    HOST_CHECK(AddbaReqBody[7] != 0);

    /* Our stream timed out: a DELBA as initiator with reason 39 goes out from the event processing. */
    memset(Body, 0, sizeof(Body));
    Body[0] = 0;
    memcpy(Body + 1, CardBssid, 6);
    Body[7] = 1;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaTeardown && Delbas == 0);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(Delbas == 1 && LastCmd == MRVL_CMD_11N_DELBA && LastBodyLength == MRVL_BA_DELBA_LENGTH);
    HOST_CHECK(memcmp(LastBody + 1, CardBssid, 6) == 0 && LastBody[7] == 0 && LastBody[8] == 0x08 && LastBody[9] == 39);
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle && KeReadStateMutex(&Adapter.CmdLock) == 1);

    /* The AP declines: that TID is not asked again on this association, the next association asks again. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqStatus = 37;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1 && Adapter.TxBa.State[0] == MrvlTxBaRefused);
    SendFrames(100, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqStatus = 0;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 2 && Adapter.TxBa.State[0] == MrvlTxBaActive);

    /* The command times out: idle, asked again after more traffic. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqAnswered = FALSE;
    SendFrames(16, 5, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1 && Adapter.TxBa.State[5] == MrvlTxBaIdle);
    HOST_CHECK((AddbaReqBody[8] | (AddbaReqBody[9] << 8)) == ((64 << 6) | (5 << 2) | 0x2));
    AddbaReqAnswered = TRUE;
    SendFrames(16, 5, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 2 && Adapter.TxBa.State[5] == MrvlTxBaActive);

    /* A disconnect ends every stream and stops the counting until the next association. */
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    HOST_CHECK(Adapter.TxBa.State[5] == MrvlTxBaIdle && !Adapter.TxBa.Enabled);
    MrvlIoProcessEvents(&Adapter);
    SendFrames(100, 5, 0x0800);
    HOST_CHECK(Adapter.EventFlags == 0 && AddbaReqs == 2);

    /* The AP drops us while the request is out: its reply opens no stream on the dead association. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    DisconnectDuringAddbaReq = 1;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 1 && Disassociations == 1);
    HOST_CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle && !Adapter.TxBa.Enabled);

    /* So does a disconnect the OS asks for, before the request goes out. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    SendFrames(16, 0, 0x0800);
    HOST_CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    MrvlIoProcessEvents(&Adapter);
    HOST_CHECK(AddbaReqs == 0 && Adapter.TxBa.State[0] == MrvlTxBaIdle && KeReadStateMutex(&Adapter.CmdLock) == 1);
}

int main(void)
{
    TestEvents();
    TestDisconnect();
    TestConnect();
    TestLinkSpeed();
    TestKeys();
    TestReset();
    TestResetAfterEvent();
    TestResetDuringScan();
    TestBlockAck();
    TestTxBlockAck();
    TestChannelSwitch();
    TestSet11h();
    return HOST_CHECK_DONE();
}
