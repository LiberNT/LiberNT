/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport connection state: firmware disconnect events, OID connect/disconnect and key requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <pthread.h>
#include "t_pre.h"

#define NTAPI
#define _Inout_updates_(x)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NT_ERROR(s) ((ULONG)(s) >> 30 == 3)
#define NDEBUG
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define RtlSecureZeroMemory(d, n) memset((d), 0, (n))
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, v) __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define RtlMoveMemory memmove
#define MAXULONG 0xFFFFFFFFU
#define min(a, b) ((a) < (b) ? (a) : (b))

typedef int NDIS_STATUS;
typedef void *NDIS_HANDLE;
typedef ULONG NDIS_OID;
typedef enum { NdisRequestQueryInformation, NdisRequestSetInformation, NdisRequestQueryStatistics, NdisRequestMethod = 12 } NDIS_REQUEST_TYPE;
typedef struct _NDIS_OID_REQUEST
{
    NDIS_REQUEST_TYPE RequestType;
    union
    {
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InformationBufferLength; ULONG BytesWritten; ULONG BytesNeeded; } QUERY_INFORMATION;
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InformationBufferLength; ULONG BytesRead; ULONG BytesNeeded; } SET_INFORMATION;
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InputBufferLength; ULONG OutputBufferLength; ULONG MethodId; ULONG BytesWritten; ULONG BytesRead; ULONG BytesNeeded; } METHOD_INFORMATION;
    } DATA;
} NDIS_OID_REQUEST, *PNDIS_OID_REQUEST;
typedef struct { int Held; } NDIS_SPIN_LOCK;
typedef struct { pthread_mutex_t M; int IsCmd; } KMUTEX;
typedef struct { int Signaled; } KEVENT;
typedef ULONG KIRQL;
enum { Executive, KernelMode };
#define PASSIVE_LEVEL 0
typedef void (*NDIS_IO_WORKITEM_ROUTINE)(PVOID, NDIS_HANDLE);

/* Values from the Windows SDK and WDK: windot11.h, ndis.h, ntddndis.h */
#define NDIS_STATUS_SUCCESS                     ((NDIS_STATUS)0x00000000L)
#define NDIS_STATUS_PENDING                     ((NDIS_STATUS)0x00000103L)
#define NDIS_STATUS_NOT_ACCEPTED                ((NDIS_STATUS)0x00010003L)
#define NDIS_STATUS_INVALID_STATE               ((NDIS_STATUS)0xC0000184L)
#define NDIS_STATUS_DOT11_MEDIA_IN_USE          ((NDIS_STATUS)0xC0232001L)
#define NDIS_STATUS_LINK_STATE                  ((NDIS_STATUS)0x40010017L)
#define NDIS_STATUS_DOT11_DISASSOCIATION        ((NDIS_STATUS)0x40030008L)
#define NDIS_STATUS_BUFFER_OVERFLOW             ((NDIS_STATUS)0x80000005L)
#define NDIS_STATUS_NOT_SUPPORTED               ((NDIS_STATUS)0xC00000BBL)
#define NDIS_STATUS_RESET_IN_PROGRESS           ((NDIS_STATUS)0xC001000DL)
#define NDIS_STATUS_INVALID_LENGTH              ((NDIS_STATUS)0xC0010014L)
#define NDIS_STATUS_INVALID_DATA                ((NDIS_STATUS)0xC0010015L)
#define NDIS_STATUS_FAILURE                     ((NDIS_STATUS)0xC0000001L)
#define DOT11_POWER_SAVING_NO_POWER_SAVING      0
#define DOT11_POWER_SAVING_FAST_PSP             8
#define DOT11_POWER_SAVING_MAX_PSP              16
#define DOT11_POWER_SAVING_MAXIMUM_LEVEL        24
#define OID_DOT11_NDIS_START                    0x0D010300
#define OID_DOT11_RESET_REQUEST                 (OID_DOT11_NDIS_START + 16)
#define OID_DOT11_ENUM_BSS_LIST                 0x0E010179
#define DOT11_STATUS_RESET_CONFIRM              4
#define DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG      0x00000001U
#define DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG      0x00000002U
#define DOT11_AUTH_ALGO_80211_OPEN              1
#define DOT11_AUTH_ALGO_RSNA_PSK                7
#define DOT11_CIPHER_ALGO_NONE                  0x00
#define DOT11_ASSOC_STATUS_UNREACHABLE          0x00000002U
#define DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS  0x00000007U
#define DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED 0x00010000U
#define DOT11_ASSOC_STATUS_PEER_DISASSOCIATED   0x00020000U
#define DOT11_CIPHER_ALGO_WEP40                 0x01
#define DOT11_CIPHER_ALGO_TKIP                  0x02
#define DOT11_CIPHER_ALGO_CCMP                  0x04
#define NDIS_OBJECT_TYPE_DEFAULT                0x80
#define NDIS_LINK_STATE_REVISION_1              1
#define DOT11_DISASSOCIATION_PARAMETERS_REVISION_1 1
#define NDIS_LINK_SPEED_UNKNOWN                 ((ULONG64)-1)
typedef unsigned long long ULONG64;
typedef enum { MediaConnectStateUnknown, MediaConnectStateConnected, MediaConnectStateDisconnected } NDIS_MEDIA_CONNECT_STATE;
typedef enum { MediaDuplexStateUnknown, MediaDuplexStateHalf, MediaDuplexStateFull } NDIS_MEDIA_DUPLEX_STATE;
typedef struct { UCHAR Type, Revision; USHORT Size; } NDIS_OBJECT_HEADER;
typedef struct
{
    NDIS_OBJECT_HEADER Header;
    NDIS_MEDIA_CONNECT_STATE MediaConnectState;
    NDIS_MEDIA_DUPLEX_STATE MediaDuplexState;
    ULONG64 XmitLinkSpeed;
    ULONG64 RcvLinkSpeed;
} NDIS_LINK_STATE;
typedef struct
{
    NDIS_OBJECT_HEADER Header;
    UCHAR MacAddr[6];
    ULONG uReason;
} DOT11_DISASSOCIATION_PARAMETERS;
typedef enum { dot11_reset_type_phy = 1, dot11_reset_type_mac, dot11_reset_type_phy_and_mac } DOT11_RESET_TYPE;
typedef struct
{
    DOT11_RESET_TYPE dot11ResetType;
    UCHAR dot11MacAddress[6];
    BOOLEAN bSetDefaultMIB;
} DOT11_RESET_REQUEST, *PDOT11_RESET_REQUEST;
typedef struct
{
    ULONG dot11BSSType;
    UCHAR dot11BSSID[6];
    ULONG dot11ScanType;
    BOOLEAN bRestrictedScan;
    ULONG udot11SSIDsOffset;
    ULONG uNumOfdot11SSIDs;
    BOOLEAN bUseRequestIE;
    ULONG uRequestIDsOffset;
    ULONG uNumOfRequestIDs;
    ULONG uPhyTypeInfosOffset;
    ULONG uNumOfPhyTypeInfos;
    ULONG uIEsOffset;
    ULONG uIEsLength;
    UCHAR ucBuffer[1];
} DOT11_SCAN_REQUEST_V2;
#define FIELD_OFFSET(t, f) ((ULONG)__builtin_offsetof(t, f))
#define NDIS_STATUS_DOT11_SCAN_CONFIRM          ((NDIS_STATUS)0x40030000L)
#define DOT11_STATUS_SCAN_CONFIRM               1
#define IO_NO_INCREMENT                         0
typedef struct
{
    ULONG uStatusType;
    NDIS_STATUS ndisStatus;
} DOT11_STATUS_INDICATION, *PDOT11_STATUS_INDICATION;

#include "fwdl.h"
#include "cmd.h"
#define MRVL_TLV_HDR_LEN 4
#include "key.h"
#include "frame.h"
#include "reorder.h"
#include "ps.h"
#include "mrvlwifi_conn_defs.h"

typedef struct _MRVL_ADAPTER
{
    NDIS_SPIN_LOCK Lock;
    UCHAR CurrentAddress[MRVL_ADDRESS_LENGTH];
    BOOLEAN ScanPending;
    KEVENT ScanIdle;
    volatile LONG EventFlags;
    KMUTEX EventLock;
    ULONG DisconnectEvent;
    USHORT DisconnectReason;
    ULONG DesiredSsidLength;
    BOOLEAN HasDesiredBssid;
    ULONG AuthAlgorithm;
    ULONG UnicastCipher;
    ULONG MulticastCipher;
    ULONG DefaultKeyId;
    BOOLEAN Associated;
    UCHAR ConnectedBssid[MRVL_ADDRESS_LENGTH];
    PNDIS_OID_REQUEST PendingConnect;
    ULONG AutoConfigEnabled;
    KMUTEX CmdLock;
    MRVL_REORDER Reorder;
    volatile LONG ReorderPending;
    MRVL_BA_REQUEST PendingAddba[MRVL_BA_PENDING_MAX];
    ULONG PendingAddbaCount;
    UCHAR PendingDelba;
    UCHAR PendingDelbaPeer[MRVL_BA_MAX_TID][MRVL_ADDRESS_LENGTH];
    MRVL_TX_BA TxBa;
    PUCHAR TxWire;
    ULONG64 LinkSpeed;
    volatile LONG PsState;
    ULONG PowerSavingLevel;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

static __thread int CmdLockDepth;
#define MRVL_CMD_LOCK_HELD(A) ((void)(A), CmdLockDepth > 0)

static void NdisAcquireSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 0); L->Held = 1; }
static void NdisReleaseSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 1); L->Held = 0; }

/* Explicit rendezvous points for the reset/event race: the test waits only on these, never on time. */
static pthread_mutex_t SyncLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t SyncCond = PTHREAD_COND_INITIALIZER;
static int InIndication, IndicationGo, ResetBlocked, ResetDone, ScanRunning, ScanGo, ResetWaitsScan;
static __thread int IsServiceThread, IsResetThread, IsScanThread;

static void Signal(int *Flag) { pthread_mutex_lock(&SyncLock); *Flag = 1; pthread_cond_broadcast(&SyncCond); pthread_mutex_unlock(&SyncLock); }
static void WaitFor(int *Flag) { pthread_mutex_lock(&SyncLock); while (!*Flag) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }
static void WaitEither(int *A, int *B) { pthread_mutex_lock(&SyncLock); while (!*A && !*B) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }
static int Read(int *Flag) { int V; pthread_mutex_lock(&SyncLock); V = *Flag; pthread_mutex_unlock(&SyncLock); return V; }

static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static NTSTATUS WaitMutex(KMUTEX *M)
{
    if (pthread_mutex_trylock(&M->M) != 0)
    {
        if (IsResetThread)
            Signal(&ResetBlocked);
        pthread_mutex_lock(&M->M);
    }
    if (M->IsCmd)
        CmdLockDepth++;
    return STATUS_SUCCESS;
}
static NTSTATUS WaitEvent(KEVENT *E)
{
    if (IsResetThread)
        Signal(&ResetWaitsScan);
    WaitFor(&E->Signaled);
    return STATUS_SUCCESS;
}
static LONG KeSetEvent(KEVENT *E, LONG Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Signal(&E->Signaled); return 0; }
static VOID KeClearEvent(KEVENT *E) { pthread_mutex_lock(&SyncLock); E->Signaled = 0; pthread_mutex_unlock(&SyncLock); }
#define KeWaitForSingleObject(o, r, m, a, t) _Generic((o), KMUTEX *: WaitMutex, KEVENT *: WaitEvent)(o)
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait)
{
    (void)Wait;
    if (M->IsCmd)
    {
        CHECK(CmdLockDepth > 0);
        CmdLockDepth--;
    }
    pthread_mutex_unlock(&M->M);
    return 0;
}

/* Recorded side effects */
static ULONG Disassociations, LinkUps, LinkDowns, Wakes, Commands, QueueCalls;
static ULONG64 LastXmitSpeed, LastRcvSpeed;
static ULONG LastReason;
static int DisassociatedAfterReset;
static ULONG ScanConfirms, OidCompletes, WorkItemsCompleted;
static NDIS_STATUS LastScanStatus;
static int ScanConfirmedBeforeReset;
static UCHAR LastMac[6];
static USHORT LastCmd;
static UCHAR LastBody[64];
static ULONG LastBodyLength;
static NTSTATUS CommandResult;
static BOOLEAN QueueResult;
static BOOLEAN LockHeldAtQueue;
static MRVL_ADAPTER Adapter;

static VOID MrvlIndicateDot11Status(PMRVL_ADAPTER A, NDIS_STATUS Code, PVOID Buffer, ULONG Size)
{
    CHECK(A->Lock.Held == 0);
    if (Code == NDIS_STATUS_DOT11_DISASSOCIATION)
    {
        DOT11_DISASSOCIATION_PARAMETERS *P = Buffer;
        if (IsServiceThread)
        {
            Signal(&InIndication);
            WaitFor(&IndicationGo);
        }
        DisassociatedAfterReset = Read(&ResetDone);
        CHECK(Size == sizeof(*P));
        CHECK(P->Header.Size == sizeof(*P));
        Disassociations++;
        LastReason = P->uReason;
        memcpy(LastMac, P->MacAddr, 6);
    }
    else if (Code == NDIS_STATUS_LINK_STATE)
    {
        NDIS_LINK_STATE *L = Buffer;
        CHECK(Size == sizeof(*L));
        LastXmitSpeed = L->XmitLinkSpeed;
        LastRcvSpeed = L->RcvLinkSpeed;
        if (L->MediaConnectState == MediaConnectStateConnected)
            LinkUps++;
        else
            LinkDowns++;
    }
    else if (Code == NDIS_STATUS_DOT11_SCAN_CONFIRM)
    {
        DOT11_STATUS_INDICATION *S = Buffer;
        CHECK(Size == sizeof(*S));
        CHECK(S->uStatusType == DOT11_STATUS_SCAN_CONFIRM);
        ScanConfirms++;
        LastScanStatus = S->ndisStatus;
        ScanConfirmedBeforeReset = !Read(&ResetDone);
    }
    else
    {
        CHECK(!"unexpected indication");
    }
}

static UCHAR AddbaRspResult;
static ULONG AddbaRsps, Delbas;
static UCHAR AddbaRspBody[MRVL_BA_MAX_TID * 2][MRVL_BA_ADDBA_RSP_LENGTH];
static ULONG AddbaReqs;
static UCHAR AddbaReqBody[MRVL_BA_ADDBA_REQ_LENGTH];
static UCHAR AddbaReqResult;
static USHORT AddbaReqStatus;
static NTSTATUS AddbaReqCommandResult;
static int DisconnectDuringAddbaReq;
static void DeauthDuringCommand(void);
static NTSTATUS MrvlCmdExchange(PMRVL_ADAPTER A, USHORT CmdId, const UCHAR *Body, ULONG BodyLength,
                                PUCHAR Response, ULONG ResponseCapacity, PULONG ResponseLength)
{
    CHECK(A->Lock.Held == 0);
    CHECK(CmdLockDepth == 0);
    if (CmdId == MRVL_CMD_11N_ADDBA_RSP)
    {
        CHECK(BodyLength == MRVL_BA_ADDBA_RSP_LENGTH && ResponseCapacity >= MRVL_BA_ADDBA_RSP_LENGTH && ResponseLength != NULL);
        if (AddbaRsps < MRVL_BA_MAX_TID * 2)
            memcpy(AddbaRspBody[AddbaRsps], Body, MRVL_BA_ADDBA_RSP_LENGTH);
        AddbaRsps++;
        memcpy(Response, Body, MRVL_BA_ADDBA_RSP_LENGTH);
        Response[0] = AddbaRspResult;
        *ResponseLength = MRVL_BA_ADDBA_RSP_LENGTH;
    }
    else if (CmdId == MRVL_CMD_11N_DELBA)
    {
        Delbas++;
    }
    else if (CmdId == MRVL_CMD_11N_ADDBA_REQ)
    {
        USHORT Param = (USHORT)(Body[8] | (Body[9] << 8));

        CHECK(BodyLength == MRVL_BA_ADDBA_REQ_LENGTH && ResponseCapacity >= MRVL_BA_ADDBA_RSP_LENGTH && ResponseLength != NULL);
        AddbaReqs++;
        memcpy(AddbaReqBody, Body, MRVL_BA_ADDBA_REQ_LENGTH);
        if (DisconnectDuringAddbaReq)
            DeauthDuringCommand();
        memset(Response, 0, MRVL_BA_ADDBA_RSP_LENGTH);
        Response[0] = AddbaReqResult;
        memcpy(Response + 1, Body + 1, 7);
        Response[8] = (UCHAR)AddbaReqStatus;
        Response[9] = (UCHAR)(AddbaReqStatus >> 8);
        Response[10] = (UCHAR)Param;
        Response[11] = (UCHAR)(Param >> 8);
        *ResponseLength = MRVL_BA_ADDBA_RSP_LENGTH;
        Commands++;
        LastCmd = CmdId;
        return AddbaReqCommandResult;
    }
    CHECK(BodyLength <= sizeof(LastBody));
    Commands++;
    LastCmd = CmdId;
    LastBodyLength = BodyLength;
    memcpy(LastBody, Body, BodyLength);
    return CommandResult;
}

static VOID MrvlIoWake(PMRVL_ADAPTER A) { (void)A; Wakes++; }
static VOID MrvlConnectWorker(PVOID Context, NDIS_HANDLE WorkItem) { (void)Context; (void)WorkItem; }
static VOID NTAPI MrvlScanWorker(PVOID WorkItemContext, NDIS_HANDLE NdisIoWorkItemHandle);
static NDIS_IO_WORKITEM_ROUTINE QueuedRoutine;
static BOOLEAN MrvlQueueWorkItem(PMRVL_ADAPTER A, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    CHECK(Routine == MrvlConnectWorker || Routine == MrvlScanWorker);
    CHECK(Context == A);
    LockHeldAtQueue = A->Lock.Held;
    QueuedRoutine = Routine;
    QueueCalls++;
    return QueueResult;
}

/* The scan worker's firmware scan: on the scan thread it stops at ScanRunning until the test lets it go. */
static NTSTATUS MrvlRunScan(PMRVL_ADAPTER A, PULONG Count)
{
    CHECK(A == &Adapter);
    if (IsScanThread)
    {
        Signal(&ScanRunning);
        WaitFor(&ScanGo);
    }
    *Count = 1;
    return STATUS_SUCCESS;
}
static VOID MrvlCompleteWorkItem(PMRVL_ADAPTER A, NDIS_HANDLE WorkItem) { CHECK(A == &Adapter); (void)WorkItem; WorkItemsCompleted++; }
static VOID NdisMOidRequestComplete(NDIS_HANDLE Handle, PNDIS_OID_REQUEST Request, NDIS_STATUS Status)
{
    (void)Handle;
    (void)Request;
    (void)Status;
    OidCompletes++;
}

#define OTHER_OID_STATUS ((NDIS_STATUS)0x12345678)
static ULONG FailedSendCalls, OtherOidCalls;
static NDIS_STATUS FailedSendStatus;
static VOID MrvlIoFailQueuedSends(PMRVL_ADAPTER A, NDIS_STATUS Status)
{
    CHECK(A->Lock.Held == 0);
    FailedSendCalls++;
    FailedSendStatus = Status;
}
static NDIS_STATUS MrvlOidQuery(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }
static NDIS_STATUS MrvlOidSet(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }
static NDIS_STATUS MrvlOidEnumBssList(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }

static ULONG RxDelivered, RxDiscarded;
static VOID TestDeliver(PVOID Context, PVOID Packet) { CHECK(Context == &Adapter); (void)Packet; RxDelivered++; }
static VOID TestDiscard(PVOID Context, PVOID Packet) { CHECK(Context == &Adapter); (void)Packet; RxDiscarded++; }

#include "mrvlwifi_conn_reorder.h"
VOID MrvlIoResetReorder(PMRVL_ADAPTER Adapter);
#include "mrvlwifi_conn_frame.h"
#include "mrvlwifi_conn_key.h"
#include "mrvlwifi_conn_conn.h"
#include "mrvlwifi_conn_ps.h"
#include "mrvlwifi_conn_io.h"
#include "mrvlwifi_conn_oid.h"
#include "mrvlwifi_conn_bss.h"

static void HandleEvent(const UCHAR *Packet, ULONG Length)
{
    WaitMutex(&Adapter.CmdLock);
    MrvlIoHandleEvent(&Adapter, Packet, Length);
    KeReleaseMutex(&Adapter.CmdLock, FALSE);
}

static const UCHAR Bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Station[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };

static UCHAR TxWire[MRVL_SDIO_HDR_LEN + MRVL_TXPD_LEN];

static void Reset(BOOLEAN Associated)
{
    memset(&Adapter, 0, sizeof(Adapter));
    pthread_mutex_init(&Adapter.EventLock.M, NULL);
    pthread_mutex_init(&Adapter.CmdLock.M, NULL);
    Adapter.CmdLock.IsCmd = 1;
    MrvlReorderInit(&Adapter.Reorder, TestDeliver, TestDiscard, &Adapter);
    RxDelivered = RxDiscarded = AddbaRsps = Delbas = AddbaReqs = 0;
    AddbaRspResult = AddbaReqResult = 0;
    AddbaReqStatus = 0;
    AddbaReqCommandResult = STATUS_SUCCESS;
    DisconnectDuringAddbaReq = 0;
    Adapter.TxWire = TxWire;
    memset(TxWire, 0, sizeof(TxWire));
    Adapter.Associated = Associated;
    Adapter.DesiredSsidLength = 4;
    memcpy(Adapter.ConnectedBssid, Bssid, 6);
    memcpy(Adapter.CurrentAddress, Station, 6);
    Disassociations = LinkUps = LinkDowns = Wakes = Commands = QueueCalls = 0;
    FailedSendCalls = OtherOidCalls = 0;
    FailedSendStatus = NDIS_STATUS_SUCCESS;
    LastReason = 0;
    memset(LastMac, 0, 6);
    CommandResult = STATUS_SUCCESS;
    QueueResult = TRUE;
    Adapter.ScanIdle.Signaled = 1;
    QueuedRoutine = NULL;
    ScanConfirms = OidCompletes = WorkItemsCompleted = 0;
    LastScanStatus = NDIS_STATUS_FAILURE;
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
static void TestEvents(void)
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
        CHECK(Adapter.Associated == FALSE);
        CHECK(Adapter.EventFlags == MRVL_EVT_DISCONNECT);
        CHECK(Wakes == 1);
        CHECK(Disassociations == 0);
        HandleEvent(Packet, MakeEvent(Packet, Cases[i].Id));
        MrvlIoProcessEvents(&Adapter);
        CHECK(Adapter.EventFlags == 0);
        CHECK(Disassociations == 1);
        CHECK(LastReason == Cases[i].Reason);
        CHECK(memcmp(LastMac, Bssid, 6) == 0);
        CHECK(LinkDowns == 1);
        CHECK(LinkUps == 0);
        MrvlIoProcessEvents(&Adapter);
        CHECK(Disassociations == 1);
        CHECK(LinkDowns == 1);
    }

    /* A deauthentication event with no body reports reason 0. */
    Reset(TRUE);
    MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007);
    Packet[0] = 8;
    HandleEvent(Packet, 8);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED);

    /* The reason of an earlier connection does not leak into the next one. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x000F));
    MrvlIoProcessEvents(&Adapter);
    Adapter.Associated = TRUE;
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 2);
    CHECK(LastReason == DOT11_ASSOC_STATUS_UNREACHABLE);
    Adapter.Associated = TRUE;
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DISASSOCIATED, 0x0004));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 3);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0004));

    /* Not associated: an event changes nothing. */
    Reset(FALSE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(Adapter.EventFlags == 0);

    /* PS_SLEEP and PS_AWAKE move the card's power state only: the connection and the event flags stay as they are. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_PS_SLEEP));
    CHECK(Adapter.PsState == MRVL_PS_PRE_SLEEP);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_PS_AWAKE));
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Adapter.Associated == TRUE);
    CHECK(Adapter.EventFlags == 0);
    CHECK(Wakes == 0);
    CHECK(Disassociations == 0);
    CHECK(Commands == 0);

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
    CHECK(Adapter.Associated == TRUE);
    CHECK(Adapter.EventFlags == 0);
    CHECK(Disassociations == 0);
}

/* A channel switch announcement (firmware event 0x50, sent with 802.11h active) moves the AP to a channel the
 * station has not checked: like mwifiex, the driver deauthenticates from the AP with reason 3 and reports it
 * unreachable, once, so the OS scans and joins again (mwifiex sta_event.c, facts only). */
static void TestChannelSwitch(void)
{
    UCHAR Packet[16];

    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    CHECK(Adapter.Associated == FALSE);
    CHECK(Adapter.EventFlags == MRVL_EVT_DISCONNECT);
    CHECK(Wakes == 1);
    CHECK(Commands == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    CHECK(LastBodyLength == 8);
    CHECK(memcmp(LastBody, Bssid, 6) == 0);
    CHECK(LastBody[6] == MRVL_REASON_LEAVING && LastBody[7] == 0);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_UNREACHABLE);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Commands == 1);
    CHECK(Disassociations == 1);

    /* A deauthentication the firmware refuses still ends the connection on the host side. */
    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);
    CHECK(LinkDowns == 1);

    /* Not associated: nothing is sent or indicated. */
    Reset(FALSE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_CHANNEL_SWITCH));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);

    /* The other disconnect events never send a deauthentication: the firmware has already left the BSS. */
    Reset(TRUE);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Commands == 0);
    CHECK(Disassociations == 1);
}

/* 802.11h in the firmware follows the BSS being joined: SNMP_MIB (0x0016) set (action 1), oid 10 (dot11h), a 2-byte
 * value 1 or 0 (mwifiex fw.h and sta_cmd.c, facts only). A failure is returned to the caller. */
static void TestSet11h(void)
{
    static const UCHAR On[] = { 1, 0, 10, 0, 2, 0, 1, 0 };
    static const UCHAR Off[] = { 1, 0, 10, 0, 2, 0, 0, 0 };

    Reset(FALSE);
    CHECK(MrvlConnectSet11h(&Adapter, TRUE) == STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_SNMP_MIB);
    CHECK(LastBodyLength == sizeof(On) && memcmp(LastBody, On, sizeof(On)) == 0);
    CHECK(MrvlConnectSet11h(&Adapter, FALSE) == STATUS_SUCCESS);
    CHECK(Commands == 2);
    CHECK(LastBodyLength == sizeof(Off) && memcmp(LastBody, Off, sizeof(Off)) == 0);
    CommandResult = STATUS_UNSUCCESSFUL;
    CHECK(MrvlConnectSet11h(&Adapter, TRUE) == STATUS_UNSUCCESSFUL);
    CHECK(Adapter.Lock.Held == 0);
}

/* OID disconnect: deauthenticate the connected BSS with reason 3, indicate once; a firmware event that follows the
 * OID adds nothing; disconnecting while not associated fails with no side effect. */
static void TestDisconnect(void)
{
    UCHAR Packet[16];

    Reset(TRUE);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    CHECK(LastBodyLength == 8);
    CHECK(memcmp(LastBody, Bssid, 6) == 0);
    CHECK(LastBody[6] == MRVL_REASON_LEAVING && LastBody[7] == 0);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    HandleEvent(Packet, MakeEvent(Packet, MRVL_EVENT_DEAUTHENTICATED));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);
    CHECK(LinkDowns == 1);

    /* The firmware refusing the deauthentication still ends the connection on the host side. */
    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Disassociations == 1);
    CHECK(LinkDowns == 1);

    Reset(FALSE);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_INVALID_STATE);
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
}

/* OID connect: refused without a desired SSID, while a connect is pending or while associated; a work item that cannot
 * be queued leaves no pending request behind. */
static void TestConnect(void)
{
    NDIS_OID_REQUEST R1, R2;

    Reset(FALSE);
    Adapter.DesiredSsidLength = 0;
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_INVALID_STATE);
    CHECK(QueueCalls == 0);
    CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_PENDING);
    CHECK(QueueCalls == 1);
    CHECK(LockHeldAtQueue == 0);
    CHECK(Adapter.PendingConnect == &R1);
    CHECK(MrvlConnectRequest(&Adapter, &R2) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    CHECK(QueueCalls == 1);
    CHECK(Adapter.PendingConnect == &R1);

    Reset(TRUE);
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    CHECK(QueueCalls == 0);
    CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    QueueResult = FALSE;
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_NOT_ACCEPTED);
    CHECK(QueueCalls == 1);
    CHECK(Adapter.PendingConnect == NULL);
}

/* Keys: CCMP and TKIP reach the firmware as KEY_MATERIAL, anything else is refused before a command is sent, and a
 * firmware failure is returned. */
/* The link state reports the association's rate, not a fixed 54 Mbit/s; a link down reports an unknown speed. */
static void TestLinkSpeed(void)
{
    Reset(TRUE);
    Adapter.LinkSpeed = 130000000;
    MrvlIndicateLinkState(&Adapter, TRUE);
    CHECK(LinkUps == 1);
    CHECK(LastXmitSpeed == 130000000);
    CHECK(LastRcvSpeed == 130000000);

    Adapter.LinkSpeed = 11000000;
    MrvlIndicateLinkState(&Adapter, TRUE);
    CHECK(LastXmitSpeed == 11000000 && LastRcvSpeed == 11000000);

    MrvlIndicateLinkState(&Adapter, FALSE);
    CHECK(LinkDowns == 1);
    CHECK(LastXmitSpeed == NDIS_LINK_SPEED_UNKNOWN && LastRcvSpeed == NDIS_LINK_SPEED_UNKNOWN);
    CHECK(Adapter.Lock.Held == 0);
}

static void TestKeys(void)
{
    UCHAR Key[32];

    memset(Key, 0x5A, sizeof(Key));
    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, MRVL_KEY_LEN_CCMP) == STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_KEY_MATERIAL);
    CHECK(LastBodyLength == 2 + MRVL_TLV_HDR_LEN + MRVL_KEY_FIXED_LEN + MRVL_KEY_LEN_CCMP);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, FALSE, DOT11_CIPHER_ALGO_TKIP, FALSE, Key, MRVL_KEY_LEN_TKIP) == STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastBodyLength == MRVL_KEY_BODY_MAX);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_WEP40, FALSE, Key, 5) == STATUS_NOT_SUPPORTED);
    CHECK(Commands == 0);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, 7) != STATUS_SUCCESS);
    CHECK(Commands == 0);

    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, TRUE, Key, MRVL_KEY_LEN_CCMP) == STATUS_UNSUCCESSFUL);
    CHECK(Commands == 1);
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

static void SetMib(void)
{
    Adapter.HasDesiredBssid = TRUE;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_TKIP;
    Adapter.DefaultKeyId = 2;
    Adapter.AutoConfigEnabled = 0;
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_MAX_PSP;
}

static void CheckMibKept(void)
{
    CHECK(Adapter.DesiredSsidLength == 4);
    CHECK(Adapter.HasDesiredBssid == TRUE);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_CCMP);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_TKIP);
    CHECK(Adapter.DefaultKeyId == 2);
    CHECK(Adapter.AutoConfigEnabled == 0);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAX_PSP);
}

static void CheckUntouched(void)
{
    CHECK(Adapter.Associated == TRUE);
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(FailedSendCalls == 0);
    CheckMibKept();
}

/* OID_DOT11_RESET_REQUEST is a method request (Native 802.11 OID reference): input DOT11_RESET_REQUEST, output the
 * DOT11_STATUS_INDICATION reset confirm in the same buffer, BytesRead the request size, BytesWritten left alone. The
 * station leaves its BSS with an OS disassociation indication, fails its queued sends with RESET_IN_PROGRESS and keeps
 * its MIB unless bSetDefaultMIB asks for the defaults. An ExtSTA station supports only the PHY and MAC reset. */
static void TestReset(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;

    /* nwifi's request while associated: phy_and_mac, the current address, MIB kept. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(R.DATA.METHOD_INFORMATION.BytesWritten == 0);
    CHECK(OtherOidCalls == 0);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    CHECK(FailedSendCalls == 1);
    CHECK(FailedSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    CHECK(Adapter.Lock.Held == 0);
    CheckMibKept();

    /* The same request when the station already lost its BSS, the case nwifi meets before each connect. */
    Reset(FALSE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(FailedSendCalls == 1);
    CHECK(FailedSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    CheckMibKept();

    /* bSetDefaultMIB: the MIB objects go back to their MiniportInitializeEx defaults. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(Disassociations == 1);
    CHECK(Adapter.DesiredSsidLength == 0);
    CHECK(Adapter.HasDesiredBssid == FALSE);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_NONE);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_NONE);
    CHECK(Adapter.DefaultKeyId == 0);
    CHECK(Adapter.AutoConfigEnabled == (DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG));
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Commands == 2);
    CHECK(LastCmd == MRVL_CMD_802_11_PS_MODE_ENH);
    CHECK(LastBodyLength == MRVL_PS_DISABLE_BODY_LENGTH);
    CHECK(LastBody[0] == 0xFE && LastBody[1] == 0x00 && LastBody[2] == 0x10 && LastBody[3] == 0x00);

    /* An output buffer too small for the confirm: BUFFER_OVERFLOW with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(DOT11_STATUS_INDICATION) - 1, &R) ==
          NDIS_STATUS_BUFFER_OVERFLOW);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_STATUS_INDICATION));
    CheckUntouched();

    /* An input shorter than the request: INVALID_LENGTH with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request) - 1, sizeof(B), &R) == NDIS_STATUS_INVALID_LENGTH);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_RESET_REQUEST));
    CheckUntouched();

    /* PHY-only, MAC-only and out-of-range reset types are refused. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, dot11_reset_type_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)0, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)4, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();

    /* Another station address cannot be programmed: refused, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Bssid, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_NOT_SUPPORTED);
    CheckUntouched();

    /* Other requests keep their handlers. */
    Reset(TRUE);
    R.RequestType = NdisRequestMethod;
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_ENUM_BSS_LIST;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_NDIS_START;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_NOT_SUPPORTED);
    R.RequestType = NdisRequestSetInformation;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    R.RequestType = NdisRequestQueryInformation;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    CHECK(OtherOidCalls == 3);
}

static void *ServiceThread(void *Context)
{
    (void)Context;
    IsServiceThread = 1;
    MrvlIoProcessEvents(&Adapter);
    return NULL;
}

static NDIS_STATUS RaceResetStatus;
static RESET_BUFFER RaceBuffer;
static NDIS_OID_REQUEST RaceRequest;

static void *ResetThread(void *Context)
{
    (void)Context;
    IsResetThread = 1;
    RaceResetStatus = ResetMethod(&RaceBuffer, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(RaceBuffer.Request),
                                  sizeof(RaceBuffer), &RaceRequest);
    Signal(&ResetDone);
    return NULL;
}

/* A firmware disconnect the station has taken but not indicated yet is indicated, with the AP's reason, before the
 * reset completes: by the reset itself when the event is still pending, and by the service thread, which the reset
 * waits for, when that thread already claimed it. A disassociation after the reset would end nwifi's next connect. */
static void TestResetAfterEvent(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;
    UCHAR Packet[16];
    pthread_t Service, Resetter;

    Reset(TRUE);
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(Disassociations == 1);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    CHECK(LinkDowns == 1);
    CHECK(Commands == 0);
    CHECK(Adapter.EventFlags == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);

    Reset(TRUE);
    InIndication = IndicationGo = ResetBlocked = ResetDone = 0;
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    pthread_create(&Service, NULL, ServiceThread, NULL);
    WaitFor(&InIndication);
    pthread_create(&Resetter, NULL, ResetThread, NULL);
    WaitEither(&ResetBlocked, &ResetDone);
    CHECK(Read(&ResetDone) == 0);
    Signal(&IndicationGo);
    pthread_join(Service, NULL);
    pthread_join(Resetter, NULL);
    CHECK(RaceResetStatus == NDIS_STATUS_SUCCESS);
    CHECK(RaceBuffer.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(Disassociations == 1);
    CHECK(DisassociatedAfterReset == 0);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    CHECK(LinkDowns == 1);
    CHECK(Commands == 0);
}

static void *ScanThread(void *Context)
{
    (void)Context;
    IsScanThread = 1;
    MrvlScanWorker(&Adapter, NULL);
    return NULL;
}

static void MakeScanRequest(NDIS_OID_REQUEST *R, DOT11_SCAN_REQUEST_V2 *Scan)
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
static void TestResetDuringScan(void)
{
    DOT11_SCAN_REQUEST_V2 Scan;
    NDIS_OID_REQUEST S, S2;
    pthread_t Scanner, Resetter;

    Reset(FALSE);
    ScanRunning = ScanGo = ResetWaitsScan = ResetBlocked = ResetDone = 0;
    MakeScanRequest(&S, &Scan);
    CHECK(MrvlOidScanRequest(&Adapter, &S) == NDIS_STATUS_SUCCESS);
    CHECK(QueueCalls == 1);
    CHECK(QueuedRoutine == MrvlScanWorker);
    MakeScanRequest(&S2, &Scan);
    CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    CHECK(QueueCalls == 1);

    pthread_create(&Scanner, NULL, ScanThread, NULL);
    WaitFor(&ScanRunning);
    pthread_create(&Resetter, NULL, ResetThread, NULL);
    WaitEither(&ResetWaitsScan, &ResetDone);
    CHECK(Read(&ResetDone) == 0);
    CHECK(ScanConfirms == 0);
    Signal(&ScanGo);
    pthread_join(Scanner, NULL);
    pthread_join(Resetter, NULL);
    CHECK(RaceResetStatus == NDIS_STATUS_SUCCESS);
    CHECK(RaceBuffer.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(ScanConfirms == 1);
    CHECK(ScanConfirmedBeforeReset == 1);
    CHECK(LastScanStatus == NDIS_STATUS_SUCCESS);
    CHECK(OidCompletes == 0);
    CHECK(WorkItemsCompleted == 1);

    /* The scan is over: the next request starts a new one. */
    ResetDone = 0;
    MakeScanRequest(&S2, &Scan);
    CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_SUCCESS);
    CHECK(QueueCalls == 2);
    MrvlScanWorker(&Adapter, NULL);
    CHECK(ScanConfirms == 2);
    CHECK(OidCompletes == 0);

    /* A scan whose work item cannot be queued leaves no scan behind. */
    QueueResult = FALSE;
    MakeScanRequest(&S2, &Scan);
    CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_NOT_ACCEPTED);
    QueueResult = TRUE;
    MakeScanRequest(&S2, &Scan);
    CHECK(MrvlOidScanRequest(&Adapter, &S2) == NDIS_STATUS_SUCCESS);
    MrvlScanWorker(&Adapter, NULL);
    CHECK(ScanConfirms == 3);
    CHECK(OidCompletes == 0);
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

    memcpy(Body + 1, Bssid, 6);
    Body[7] = (UCHAR)(0x40 + Tid);
    Body[8] = (UCHAR)Param; Body[9] = (UCHAR)(Param >> 8);
    Body[12] = (UCHAR)Ssn; Body[13] = (UCHAR)(Ssn >> 8);
    return MakeBaEvent(P, MRVL_EVENT_ADDBA, Body, sizeof(Body));
}

/* The firmware's ADDBA request is answered from the event processing, never from inside the drain, and the TID gets a
 * receive reordering window first; DELBA, a block ack timeout and every disconnect end it. */
static void TestBlockAck(void)
{
    UCHAR Packet[64], Body[16];
    ULONG i;
    int Dummy;

    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 3, 0x123, 32));
    CHECK(AddbaRsps == 0 && Commands == 0);
    CHECK(Adapter.PendingAddbaCount == 1);
    CHECK((Adapter.EventFlags & MRVL_EVT_BLOCK_ACK) != 0 && Wakes == 1);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && Adapter.PendingAddbaCount == 0 && Adapter.EventFlags == 0);
    CHECK(LastCmd == MRVL_CMD_11N_ADDBA_RSP);
    CHECK(AddbaRspBody[0][0] == 0 && memcmp(AddbaRspBody[0] + 1, Bssid, 6) == 0 && AddbaRspBody[0][7] == 0x43);
    CHECK(AddbaRspBody[0][8] == 0 && AddbaRspBody[0][9] == 0);
    CHECK((AddbaRspBody[0][10] | (AddbaRspBody[0][11] << 8)) == ((32 << 6) | (3 << 2) | 0x2));
    CHECK(AddbaRspBody[0][14] == 0x23 && AddbaRspBody[0][15] == 0x01);
    CHECK(Adapter.Reorder.Stream[3].Active && Adapter.Reorder.Stream[3].WinStart == 0x123 && Adapter.Reorder.Stream[3].WinSize == 32);
    CHECK(Disassociations == 0);

    /* A frame held behind a hole: DELBA from the originator releases it and ends the window. */
    MrvlReorderRx(&Adapter.Reorder, 3, 0x124, &Dummy, 0);
    CHECK(Adapter.Reorder.Buffered == 1 && RxDelivered == 0);
    memset(Body, 0, sizeof(Body));
    memcpy(Body + 1, Bssid, 6);
    Body[8] = 0x30;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    CHECK(Adapter.Reorder.Stream[3].Active);
    Body[8] = 0x38;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    CHECK(!Adapter.Reorder.Stream[3].Active && RxDelivered == 1 && Adapter.Reorder.Buffered == 0);
    CHECK(Adapter.ReorderPending == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && Delbas == 0);

    /* The firmware refuses the response, or the command fails: no window is left behind. */
    Reset(TRUE);
    AddbaRspResult = 2;
    HandleEvent(Packet, MakeAddba(Packet, 1, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && !Adapter.Reorder.Stream[1].Active);
    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    HandleEvent(Packet, MakeAddba(Packet, 1, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && !Adapter.Reorder.Stream[1].Active);

    /* TSPEC TID 9 is declined with status 37 and gets no window. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 9, 7, 64));
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && (AddbaRspBody[0][8] | (AddbaRspBody[0][9] << 8)) == MRVL_BA_STATUS_DECLINED);
    for (i = 0; i < MRVL_BA_MAX_TID; i++) CHECK(!Adapter.Reorder.Stream[i].Active);

    /* More ADDBA requests than the queue holds: the extra one is dropped, the AP retries it. */
    Reset(TRUE);
    for (i = 0; i < MRVL_BA_PENDING_MAX + 1; i++)
        HandleEvent(Packet, MakeAddba(Packet, i % MRVL_BA_MAX_TID, (USHORT)i, 64));
    CHECK(Adapter.PendingAddbaCount == MRVL_BA_PENDING_MAX);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == MRVL_BA_PENDING_MAX);
    for (i = 0; i < MRVL_BA_PENDING_MAX; i++) CHECK(AddbaRspBody[i][14] == i);

    /* Our receive window timed out: the window ends and a DELBA as recipient goes out; the originator case is ours to ignore. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 6, 0, 16));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Adapter.Reorder.Stream[6].Active);
    Body[0] = 6;
    memcpy(Body + 1, Bssid, 6);
    Body[7] = 1;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Adapter.Reorder.Stream[6].Active && Delbas == 0);
    Body[7] = 0;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    CHECK(!Adapter.Reorder.Stream[6].Active && Delbas == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Delbas == 1 && LastCmd == MRVL_CMD_11N_DELBA && LastBodyLength == MRVL_BA_DELBA_LENGTH);
    CHECK(memcmp(LastBody + 1, Bssid, 6) == 0 && LastBody[7] == 0 && LastBody[8] == 0x60 && LastBody[9] == 39);

    /* A disconnect drops held frames and queued requests before the AP is gone. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 0, 10, 8));
    MrvlIoProcessEvents(&Adapter);
    MrvlReorderRx(&Adapter.Reorder, 0, 12, &Dummy, 0);
    HandleEvent(Packet, MakeAddba(Packet, 5, 0, 8));
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    CHECK(RxDiscarded == 1 && RxDelivered == 0 && Adapter.Reorder.Buffered == 0 && !Adapter.Reorder.Stream[0].Active);
    CHECK(Adapter.PendingAddbaCount == 0 && Adapter.ReorderPending == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaRsps == 1 && Disassociations == 1);

    /* A late ADDBA event once the association is gone opens no window. */
    Reset(FALSE);
    HandleEvent(Packet, MakeAddba(Packet, 4, 0, 8));
    MrvlIoProcessEvents(&Adapter);
    CHECK(!Adapter.Reorder.Stream[4].Active);

    /* So does a disconnect the OS asks for. */
    Reset(TRUE);
    HandleEvent(Packet, MakeAddba(Packet, 2, 10, 8));
    MrvlIoProcessEvents(&Adapter);
    MrvlReorderRx(&Adapter.Reorder, 2, 11, &Dummy, 0);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    CHECK(RxDiscarded == 1 && !Adapter.Reorder.Stream[2].Active && Adapter.Reorder.Buffered == 0);
    CHECK(CmdLockDepth == 0);
}

static void DeauthDuringCommand(void)
{
    UCHAR Packet[16];

    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
}

static void SendFrames(ULONG Count, UCHAR Priority, USHORT EtherType)
{
    ULONG i;

    TxWire[MRVL_SDIO_HDR_LEN + MRVL_TXPD_PRIORITY_OFFSET] = Priority;
    for (i = 0; i < Count; i++)
    {
        WaitMutex(&Adapter.CmdLock);
        MrvlIoCountTx(&Adapter, EtherType);
        KeReleaseMutex(&Adapter.CmdLock, FALSE);
    }
}

/* Transmit block ack as originator: data frames (EAPOL excepted) on an HT association ask for a stream on their
 * TxPD priority, the ADDBA request goes out from the event processing with the AP as peer, and the recipient's DELBA,
 * our stream's timeout and every disconnect end it. */
static void TestTxBlockAck(void)
{
    UCHAR Packet[64], Body[16];

    /* Legacy association: no stream is ever asked for. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, FALSE);
    SendFrames(100, 0, 0x0800);
    CHECK(Adapter.EventFlags == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 0 && Commands == 0);

    /* HT: the 4-way handshake does not count, the 16th IP frame does. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    SendFrames(100, 0, MRVL_ETHERTYPE_EAPOL);
    SendFrames(15, 0, 0x0800);
    CHECK(Adapter.EventFlags == 0);
    SendFrames(1, 0, 0x0800);
    CHECK((Adapter.EventFlags & MRVL_EVT_BLOCK_ACK) != 0 && AddbaReqs == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1 && LastCmd == MRVL_CMD_11N_ADDBA_REQ && Adapter.EventFlags == 0);
    CHECK(memcmp(AddbaReqBody + 1, Bssid, 6) == 0);
    CHECK((AddbaReqBody[8] | (AddbaReqBody[9] << 8)) == ((64 << 6) | (0 << 2) | 0x2));
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaActive && CmdLockDepth == 0);
    SendFrames(100, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1);

    /* The recipient's DELBA (initiator bit clear) ends our stream; a DELBA for its own stream leaves ours alone. */
    memset(Body, 0, sizeof(Body));
    memcpy(Body + 1, Bssid, 6);
    Body[8] = 0x08;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaActive);
    Body[8] = 0x00;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_DELBA, Body, MRVL_BA_DELBA_LENGTH));
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Delbas == 0 && AddbaReqs == 1);
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 2 && Adapter.TxBa.State[0] == MrvlTxBaActive);
    CHECK(AddbaReqBody[7] != 0);

    /* Our stream timed out: a DELBA as initiator with reason 39 goes out from the event processing. */
    memset(Body, 0, sizeof(Body));
    Body[0] = 0;
    memcpy(Body + 1, Bssid, 6);
    Body[7] = 1;
    HandleEvent(Packet, MakeBaEvent(Packet, MRVL_EVENT_BA_STREAM_TIMEOUT, Body, MRVL_BA_TIMEOUT_EVENT_LENGTH));
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaTeardown && Delbas == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Delbas == 1 && LastCmd == MRVL_CMD_11N_DELBA && LastBodyLength == MRVL_BA_DELBA_LENGTH);
    CHECK(memcmp(LastBody + 1, Bssid, 6) == 0 && LastBody[7] == 0 && LastBody[8] == 0x08 && LastBody[9] == 39);
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle && CmdLockDepth == 0);

    /* The AP declines: that TID is not asked again on this association, the next association asks again. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqStatus = 37;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1 && Adapter.TxBa.State[0] == MrvlTxBaRefused);
    SendFrames(100, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqStatus = 0;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 2 && Adapter.TxBa.State[0] == MrvlTxBaActive);

    /* The command times out: idle, asked again after more traffic. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    AddbaReqCommandResult = STATUS_IO_TIMEOUT;
    SendFrames(16, 5, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1 && Adapter.TxBa.State[5] == MrvlTxBaIdle);
    CHECK((AddbaReqBody[8] | (AddbaReqBody[9] << 8)) == ((64 << 6) | (5 << 2) | 0x2));
    AddbaReqCommandResult = STATUS_SUCCESS;
    SendFrames(16, 5, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 2 && Adapter.TxBa.State[5] == MrvlTxBaActive);

    /* A disconnect ends every stream and stops the counting until the next association. */
    HandleEvent(Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    CHECK(Adapter.TxBa.State[5] == MrvlTxBaIdle && !Adapter.TxBa.Enabled);
    MrvlIoProcessEvents(&Adapter);
    SendFrames(100, 5, 0x0800);
    CHECK(Adapter.EventFlags == 0 && AddbaReqs == 2);

    /* The AP drops us while the request is out: its reply opens no stream on the dead association. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    DisconnectDuringAddbaReq = 1;
    SendFrames(16, 0, 0x0800);
    MrvlIoProcessEvents(&Adapter);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 1 && Disassociations == 1);
    CHECK(Adapter.TxBa.State[0] == MrvlTxBaIdle && !Adapter.TxBa.Enabled);

    /* So does a disconnect the OS asks for, before the request goes out. */
    Reset(TRUE);
    MrvlIoStartTxBa(&Adapter, TRUE);
    SendFrames(16, 0, 0x0800);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    MrvlIoProcessEvents(&Adapter);
    CHECK(AddbaReqs == 0 && Adapter.TxBa.State[0] == MrvlTxBaIdle && CmdLockDepth == 0);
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
    printf("mrvlwifi conn: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
