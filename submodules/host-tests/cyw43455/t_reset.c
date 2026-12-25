/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CYW43455 miniport OID_DOT11_RESET_REQUEST method request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOID void
#define NTAPI
#define _In_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define NDEBUG
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlSecureZeroMemory(d, n) memset((d), 0, (n))
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
#define InterlockedExchange64(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((p), (c), (v))

typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG;
typedef long long LONG64;
typedef unsigned long long ULONG64;
typedef int NTSTATUS;
typedef int NDIS_STATUS;
typedef UCHAR BOOLEAN;
typedef void *PVOID;
typedef const char *PCSTR;
typedef void *NDIS_HANDLE;
typedef ULONG NDIS_OID;
typedef ULONG KIRQL;

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

/* Values from the Windows SDK and WDK: windot11.h, ndis.h, ntstatus.h */
#define STATUS_SUCCESS                          ((NTSTATUS)0x00000000L)
#define STATUS_IO_TIMEOUT                       ((NTSTATUS)0xC00000B5L)
#define NDIS_STATUS_SUCCESS                     ((NDIS_STATUS)0x00000000L)
#define NDIS_STATUS_NOT_ACCEPTED                ((NDIS_STATUS)0x00010003L)
#define NDIS_STATUS_BUFFER_OVERFLOW             ((NDIS_STATUS)0x80000005L)
#define NDIS_STATUS_FAILURE                     ((NDIS_STATUS)0xC0000001L)
#define NDIS_STATUS_NOT_SUPPORTED               ((NDIS_STATUS)0xC00000BBL)
#define NDIS_STATUS_BUFFER_TOO_SHORT            ((NDIS_STATUS)0xC0010016L)
#define NDIS_STATUS_REQUEST_ABORTED             ((NDIS_STATUS)0xC001000CL)
#define NDIS_STATUS_INVALID_LENGTH              ((NDIS_STATUS)0xC0010014L)
#define NDIS_STATUS_INVALID_DATA                ((NDIS_STATUS)0xC0010015L)
#define NDIS_STATUS_DOT11_DISASSOCIATION        ((NDIS_STATUS)0x40030008L)
#define NDIS_OBJECT_TYPE_DEFAULT                0x80
#define DOT11_DISASSOCIATION_PARAMETERS_REVISION_1 1
#define OID_DOT11_NDIS_START                    0x0D010300
#define OID_DOT11_RESET_REQUEST                 (OID_DOT11_NDIS_START + 16)
#define OID_DOT11_ENUM_BSS_LIST                 0x0E010179
#define DOT11_STATUS_RESET_CONFIRM              4
#define DOT11_ASSOC_STATUS_UNREACHABLE          0x00000002U
#define DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS  0x00000007U
#define DOT11_AUTH_ALGO_80211_OPEN              1
#define DOT11_AUTH_ALGO_RSNA_PSK                7
#define DOT11_CIPHER_ALGO_NONE                  0x00
#define DOT11_CIPHER_ALGO_CCMP                  0x04
#define PASSIVE_LEVEL                           0
#define CYW_ADDRESS_LENGTH                      6
#define CYW_SAE_PASSWORD_MAX                    128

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
typedef struct { UCHAR Type, Revision; USHORT Size; } NDIS_OBJECT_HEADER;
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
    ULONG uStatusType;
    NDIS_STATUS ndisStatus;
} DOT11_STATUS_INDICATION, *PDOT11_STATUS_INDICATION;
typedef struct { int Held; } NDIS_SPIN_LOCK;

typedef struct _CYW_ADAPTER
{
    volatile LONG Halting;
    NDIS_SPIN_LOCK Lock;
    BOOLEAN LinkUp;
    UCHAR ConnectedBssid[CYW_ADDRESS_LENGTH];
    UCHAR CurrentAddress[CYW_ADDRESS_LENGTH];
    ULONG DesiredSsidLength;
    BOOLEAN HasDesiredBssid;
    UCHAR SaePassword[CYW_SAE_PASSWORD_MAX];
    ULONG SaePasswordLen;
    ULONG DefaultKeyId;
    ULONG BssCount;
    ULONG AuthAlgorithm;
    ULONG UnicastCipher;
    ULONG MulticastCipher;
    LONG64 TxOkCount;
    LONG64 TxErrCount;
    LONG64 RxOkCount;
} CYW_ADAPTER, *PCYW_ADAPTER;

static void NdisAcquireSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 0); L->Held = 1; }
static void NdisReleaseSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 1); L->Held = 0; }
static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }

static CYW_ADAPTER Adapter;
static int OtherOidCalls, AbortCalls, DisconnectCalls, Disassociations, LinkDowns, AddressSets;
static NDIS_STATUS AbortStatus;
static ULONG LastReason;
static UCHAR LastMac[6], SetAddress[6];
static NTSTATUS DisconnectResult;

static const UCHAR Station[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Other[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };
static const UCHAR Bssid[6] = { 0x24, 0x79, 0xEF, 0x01, 0x02, 0x03 };

static NDIS_STATUS CywOidQuery(PCYW_ADAPTER A, PNDIS_OID_REQUEST R) { OtherOidCalls++; return NDIS_STATUS_NOT_SUPPORTED; }
static NDIS_STATUS CywOidSet(PCYW_ADAPTER A, PNDIS_OID_REQUEST R) { OtherOidCalls++; return NDIS_STATUS_NOT_SUPPORTED; }
static ULONG CywBuildBssList(PCYW_ADAPTER A, PVOID B, ULONG L, PULONG N) { OtherOidCalls++; *N = 0; return 0; }
static NDIS_STATUS CywNtStatusToNdisStatus(NTSTATUS S) { return NT_SUCCESS(S) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE; }

static void CywAbortPendingOids(PCYW_ADAPTER A, NDIS_STATUS S)
{
    AbortCalls++;
    AbortStatus = S;
}

static NTSTATUS CywDisconnect(PCYW_ADAPTER A)
{
    CHECK(A->Lock.Held == 0);
    DisconnectCalls++;
    A->LinkUp = FALSE;
    return DisconnectResult;
}

static void CywIndicateDot11Status(PCYW_ADAPTER A, NDIS_STATUS Status, PVOID Buffer, ULONG Length)
{
    DOT11_DISASSOCIATION_PARAMETERS *P = Buffer;

    CHECK(Status == NDIS_STATUS_DOT11_DISASSOCIATION);
    CHECK(Length == sizeof(*P));
    Disassociations++;
    LastReason = P->uReason;
    memcpy(LastMac, P->MacAddr, 6);
}

static void CywIndicateLinkState(PCYW_ADAPTER A, BOOLEAN Connected, ULONG64 Speed)
{
    CHECK(!Connected);
    LinkDowns++;
}

static NTSTATUS CywFilIovarSet(PCYW_ADAPTER A, PCSTR Name, PVOID Data, ULONG Length)
{
    CHECK(strcmp(Name, "cur_etheraddr") == 0);
    CHECK(Length == 6);
    AddressSets++;
    memcpy(SetAddress, Data, 6);
    return STATUS_SUCCESS;
}

#include "cyw43455_reset_oid.h"

typedef union
{
    DOT11_RESET_REQUEST Request;
    DOT11_STATUS_INDICATION Confirm;
} RESET_BUFFER;

static void Reset(BOOLEAN LinkUp)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.LinkUp = LinkUp;
    memcpy(Adapter.ConnectedBssid, Bssid, 6);
    memcpy(Adapter.CurrentAddress, Station, 6);
    Adapter.DesiredSsidLength = 7;
    Adapter.HasDesiredBssid = TRUE;
    Adapter.SaePasswordLen = 8;
    memset(Adapter.SaePassword, 'p', 8);
    Adapter.DefaultKeyId = 2;
    Adapter.BssCount = 5;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.TxOkCount = 10;
    Adapter.TxErrCount = 11;
    Adapter.RxOkCount = 12;
    OtherOidCalls = AbortCalls = DisconnectCalls = Disassociations = LinkDowns = AddressSets = 0;
    AbortStatus = NDIS_STATUS_SUCCESS;
    LastReason = 0;
    memset(LastMac, 0, 6);
    memset(SetAddress, 0, 6);
    DisconnectResult = STATUS_SUCCESS;
}

static NDIS_STATUS ResetMethod(RESET_BUFFER *B, DOT11_RESET_TYPE Type, const UCHAR *Address, BOOLEAN Defaults,
                               ULONG InputLength, ULONG OutputLength, PNDIS_OID_REQUEST R)
{
    memset(B, 0xA5, sizeof(*B));
    B->Request.dot11ResetType = Type;
    memcpy(B->Request.dot11MacAddress, Address, 6);
    B->Request.bSetDefaultMIB = Defaults;
    memset(R, 0, sizeof(*R));
    R->RequestType = NdisRequestMethod;
    R->DATA.METHOD_INFORMATION.Oid = OID_DOT11_RESET_REQUEST;
    R->DATA.METHOD_INFORMATION.InformationBuffer = B;
    R->DATA.METHOD_INFORMATION.InputBufferLength = InputLength;
    R->DATA.METHOD_INFORMATION.OutputBufferLength = OutputLength;
    R->DATA.METHOD_INFORMATION.BytesWritten = 0x5A5A;
    return CywMiniportOidRequest(&Adapter, R);
}

static void CheckMibKept(void)
{
    CHECK(Adapter.BssCount == 5);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_CCMP);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_CCMP);
}

static void CheckUntouched(void)
{
    CHECK(AbortCalls == 0);
    CHECK(DisconnectCalls == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(AddressSets == 0);
    CHECK(Adapter.LinkUp == TRUE);
    CHECK(Adapter.DesiredSsidLength == 7);
    CHECK(Adapter.TxOkCount == 10);
    CheckMibKept();
}

/* OID_DOT11_RESET_REQUEST is a method request (Native 802.11 OID reference): input DOT11_RESET_REQUEST, output the
 * DOT11_STATUS_INDICATION reset confirm in the same buffer, BytesRead the request size, BytesWritten not set. The
 * station leaves its BSS with an OS disassociation indication and keeps its MIB unless bSetDefaultMIB asks for the
 * defaults. An ExtSTA station supports only the PHY and MAC reset. */
static void TestReset(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;

    /* nwifi's request while associated: phy_and_mac, the current address, MIB kept. */
    Reset(TRUE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(R.DATA.METHOD_INFORMATION.BytesWritten == 0);
    CHECK(OtherOidCalls == 0);
    CHECK(AbortCalls == 1);
    CHECK(AbortStatus == NDIS_STATUS_REQUEST_ABORTED);
    CHECK(DisconnectCalls == 1);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    CHECK(AddressSets == 1);
    CHECK(memcmp(SetAddress, Station, 6) == 0);
    CHECK(memcmp(Adapter.CurrentAddress, Station, 6) == 0);
    CHECK(Adapter.DesiredSsidLength == 0);
    CHECK(Adapter.HasDesiredBssid == FALSE);
    CHECK(Adapter.SaePasswordLen == 0);
    CHECK(Adapter.SaePassword[0] == 0);
    CHECK(Adapter.DefaultKeyId == 0);
    CHECK(Adapter.TxOkCount == 0);
    CHECK(Adapter.TxErrCount == 0);
    CHECK(Adapter.RxOkCount == 0);
    CHECK(Adapter.Lock.Held == 0);
    CheckMibKept();

    /* The same request when the station already lost its BSS, the case nwifi meets before each connect. */
    Reset(FALSE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(DisconnectCalls == 1);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CheckMibKept();

    /* bSetDefaultMIB returns the MIB to its defaults. */
    Reset(FALSE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.BssCount == 0);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_NONE);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_NONE);

    /* A locally administered address given in the request becomes the station address. */
    Reset(FALSE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Other, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(memcmp(SetAddress, Other, 6) == 0);
    CHECK(memcmp(Adapter.CurrentAddress, Other, 6) == 0);

    /* A failed reset still confirms, with the failure in the confirm. */
    Reset(TRUE);
    DisconnectResult = STATUS_IO_TIMEOUT;
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_FAILURE);
    CHECK(Disassociations == 1);
    CHECK(AddressSets == 0);

    /* Short buffers fail before the station is touched. */
    Reset(TRUE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request) - 1, sizeof(B), &R) == NDIS_STATUS_INVALID_LENGTH);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_RESET_REQUEST));
    CheckUntouched();
    Reset(TRUE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(DOT11_STATUS_INDICATION) - 1, &R) == NDIS_STATUS_BUFFER_OVERFLOW);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_STATUS_INDICATION));
    CheckUntouched();

    /* ExtSTA supports only the PHY and MAC reset, and the address must be a unicast one. */
    Reset(TRUE);
    CHECK(ResetMethod(&B, dot11_reset_type_phy, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();
    Reset(TRUE);
    CHECK(ResetMethod(&B, dot11_reset_type_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();
    {
        UCHAR Multicast[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 };
        UCHAR Zero[6] = { 0 };

        Reset(TRUE);
        CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Multicast, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
        CheckUntouched();
        Reset(TRUE);
        CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Zero, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
        CheckUntouched();
    }

    /* A halting adapter takes no request. */
    Reset(TRUE);
    Adapter.Halting = 1;
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_NOT_ACCEPTED);
    CheckUntouched();
}

int main(void)
{
    TestReset();
    printf("cyw43455.reset: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
