/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check that NWIFI programs ExcludeUnencrypted on connect and passes the GTK receive sequence counter down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define _In_
#define _Out_
#define _In_opt_
#define _In_reads_bytes_(x)
#define _In_reads_bytes_opt_(x)
#define _Out_writes_bytes_(x)

typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef void VOID, *PVOID;
typedef int NDIS_STATUS;
typedef ULONG NDIS_OID;
typedef ULONG DOT11_CIPHER_ALGORITHM, DOT11_AUTH_ALGORITHM, DOT11_BSS_TYPE;
typedef UCHAR DOT11_MAC_ADDRESS[6];

#define TRUE 1
#define FALSE 0
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlSecureZeroMemory(d, n) memset((d), 0, (n))
#define RtlUshortByteSwap(v) ((USHORT)((((v) & 0xff) << 8) | ((v) >> 8)))
#define DPRINT1(...) do { } while (0)
#define IEEE80211_ADDR_LEN 6

#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_PENDING 0x103
#define NDIS_STATUS_NOT_SUPPORTED ((NDIS_STATUS)0xC00000BB)
#define NDIS_STATUS_RESOURCES ((NDIS_STATUS)0xC000009A)
#define NDIS_STATUS_INVALID_LENGTH ((NDIS_STATUS)0xC0010014)
#define NDIS_STATUS_MEDIA_BUSY ((NDIS_STATUS)0xC0010013)

#define OID_DOT11_CONNECT_REQUEST 1
#define OID_DOT11_EXCLUDE_UNENCRYPTED 2
#define OID_DOT11_PRIVACY_EXEMPTION_LIST 3
#define OID_DOT11_CIPHER_DEFAULT_KEY_ID 4
#define OID_DOT11_CIPHER_DEFAULT_KEY 5
#define OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM 6
#define OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM 7

#define DOT11_CIPHER_ALGO_NONE 0x00
#define DOT11_CIPHER_ALGO_WEP40 0x01
#define DOT11_CIPHER_ALGO_TKIP 0x02
#define DOT11_CIPHER_ALGO_CCMP 0x04
#define DOT11_CIPHER_ALGO_WEP104 0x05
#define DOT11_AUTH_ALGO_80211_OPEN 1
#define DOT11_AUTH_ALGO_RSNA_PSK 7
#define DOT11_AUTH_ALGO_WPA3_SAE 9
#define DOT11_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE 2
#define DOT11_EXEMPT_BOTH 3
#define NDIS_OBJECT_TYPE_DEFAULT 0x80
#define DOT11_PRIVACY_EXEMPTION_LIST_REVISION_1 1
#define DOT11_CIPHER_DEFAULT_KEY_VALUE_REVISION_1 1

typedef enum { NdisRequestQueryInformation, NdisRequestSetInformation } NDIS_REQUEST_TYPE;
typedef struct { UCHAR Type; UCHAR Revision; USHORT Size; } NDIS_OBJECT_HEADER;
typedef struct { ULONG uSSIDLength; UCHAR ucSSID[32]; } DOT11_SSID;

typedef struct DOT11_PRIVACY_EXEMPTION {
    USHORT usEtherType;
    USHORT usExemptionActionType;
    USHORT usExemptionPacketType;
} DOT11_PRIVACY_EXEMPTION;

typedef struct DOT11_PRIVACY_EXEMPTION_LIST {
    NDIS_OBJECT_HEADER Header;
    ULONG uNumOfEntries;
    ULONG uTotalNumOfEntries;
    DOT11_PRIVACY_EXEMPTION PrivacyExemptionEntries[1];
} DOT11_PRIVACY_EXEMPTION_LIST;

typedef struct DOT11_CIPHER_DEFAULT_KEY_VALUE {
    NDIS_OBJECT_HEADER Header;
    ULONG uKeyIndex;
    DOT11_CIPHER_ALGORITHM AlgorithmId;
    DOT11_MAC_ADDRESS MacAddr;
    BOOLEAN bDelete;
    BOOLEAN bStatic;
    USHORT usKeyLength;
    UCHAR ucKey[1];
} DOT11_CIPHER_DEFAULT_KEY_VALUE, *PDOT11_CIPHER_DEFAULT_KEY_VALUE;

typedef struct DOT11_KEY_ALGO_TKIP_MIC {
    UCHAR ucIV48Counter[6];
    ULONG ulTKIPKeyLength;
    ULONG ulMICKeyLength;
    UCHAR ucTKIPMICKeys[1];
} DOT11_KEY_ALGO_TKIP_MIC, *PDOT11_KEY_ALGO_TKIP_MIC;

typedef struct DOT11_KEY_ALGO_CCMP {
    UCHAR ucIV48Counter[6];
    ULONG ulCCMPKeyLength;
    UCHAR ucCCMPKey[1];
} DOT11_KEY_ALGO_CCMP, *PDOT11_KEY_ALGO_CCMP;

typedef struct { int Held; } NDIS_SPIN_LOCK;

static void NdisAcquireSpinLock(NDIS_SPIN_LOCK* Lock)
{
    if (Lock->Held)
        abort();
    Lock->Held = 1;
}

static void NdisReleaseSpinLock(NDIS_SPIN_LOCK* Lock)
{
    if (!Lock->Held)
        abort();
    Lock->Held = 0;
}

typedef struct _NWIFI_ADAPTER { int Unused; } NWIFI_ADAPTER, *PNWIFI_ADAPTER;

typedef enum { NwifiMsmIdle, NwifiMsmScanning, NwifiMsmAssociating } NWIFI_MSM_STATE;
typedef enum { NwifiNotifyDisconnected } NWIFI_NOTIFICATION_CODE;

typedef struct _NWIFI_CONNECT_PARAMS
{
    DOT11_SSID Ssid;
    DOT11_MAC_ADDRESS DesiredBssid;
    BOOLEAN HaveBssid;
    DOT11_BSS_TYPE BssType;
    DOT11_AUTH_ALGORITHM AuthAlgorithm;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    DOT11_CIPHER_ALGORITHM MulticastCipher;
    BOOLEAN Secure;
} NWIFI_CONNECT_PARAMS, *PNWIFI_CONNECT_PARAMS;

typedef struct _NWIFI_MSM
{
    struct _NWIFI_ADAPTER* Adapter;
    NDIS_SPIN_LOCK Lock;
    NWIFI_MSM_STATE State;
    BOOLEAN Reassociating;
    BOOLEAN LowerOperating;
    NWIFI_CONNECT_PARAMS Connect;
    DOT11_SSID CurrentSsid;
} NWIFI_MSM, *PNWIFI_MSM;

#define MAX_REQUESTS 32
static NDIS_OID RequestOid[MAX_REQUESTS];
static UCHAR RequestData[MAX_REQUESTS][128];
static ULONG RequestLength[MAX_REQUESTS];
static ULONG RequestCount;

static NDIS_STATUS NwifiDoRequest(PNWIFI_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid,
                                  PVOID Buffer, ULONG Length, PULONG BytesNeeded)
{
    (void)Adapter; (void)BytesNeeded;
    if (Type != NdisRequestSetInformation || RequestCount >= MAX_REQUESTS || Length > sizeof(RequestData[0]))
        abort();
    RequestOid[RequestCount] = Oid;
    RequestLength[RequestCount] = Length;
    if (Length)
        memcpy(RequestData[RequestCount], Buffer, Length);
    RequestCount++;
    return NDIS_STATUS_SUCCESS;
}

static PVOID NwifiAllocate(ULONG Size)
{
    return calloc(1, Size);
}

static void NwifiFree(PVOID Buffer)
{
    free(Buffer);
}

static NDIS_STATUS NwifiMsmDisconnectLower(PNWIFI_MSM Msm, NWIFI_NOTIFICATION_CODE Code, NDIS_STATUS Status)
{
    (void)Msm; (void)Code;
    return Status;
}

static void NwifiMsmReturnLowerToInit(PNWIFI_MSM Msm) { (void)Msm; }
static void NwifiSupplicantResetSession(PNWIFI_MSM Msm) { (void)Msm; }
static void NwifiSupplicantStop(PNWIFI_MSM Msm) { (void)Msm; }
static NDIS_STATUS NwifiSupplicantStart(PNWIFI_MSM Msm) { (void)Msm; return NDIS_STATUS_SUCCESS; }
static void NwifiSupplicantSeedFirmware(PNWIFI_MSM Msm) { (void)Msm; }
static BOOLEAN NwifiAuthCipherSupported(PNWIFI_ADAPTER Adapter, DOT11_AUTH_ALGORITHM Auth, DOT11_CIPHER_ALGORITHM Cipher)
{
    (void)Adapter; (void)Auth; (void)Cipher;
    return TRUE;
}
static NDIS_STATUS NwifiProgramBssType(PNWIFI_ADAPTER Adapter, DOT11_BSS_TYPE Type) { (void)Adapter; (void)Type; return 0; }
static NDIS_STATUS NwifiProgramDesiredSsid(PNWIFI_ADAPTER Adapter, DOT11_SSID* Ssid) { (void)Adapter; (void)Ssid; return 0; }
static NDIS_STATUS NwifiProgramDesiredBssid(PNWIFI_ADAPTER Adapter, PUCHAR Bssid) { (void)Adapter; (void)Bssid; return 0; }
static NDIS_STATUS NwifiProgramAuthAlgorithm(PNWIFI_ADAPTER Adapter, DOT11_AUTH_ALGORITHM Auth) { (void)Adapter; (void)Auth; return 0; }
static NDIS_STATUS NwifiProgramCipherAlgorithm(PNWIFI_ADAPTER Adapter, NDIS_OID Oid, DOT11_CIPHER_ALGORITHM Cipher)
{
    (void)Adapter; (void)Oid; (void)Cipher;
    return 0;
}

#define PRODUCTION_UNDER_TEST 1

static int Failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)

static long FindRequest(NDIS_OID Oid)
{
    ULONG i;

    for (i = 0; i < RequestCount; i++)
    {
        if (RequestOid[i] == Oid)
            return (long)i;
    }
    return -1;
}

static void TestConnect(BOOLEAN Secure)
{
    NWIFI_ADAPTER Adapter = { 0 };
    NWIFI_MSM Msm;
    NWIFI_CONNECT_PARAMS Params;
    long Exclude, Connect;

    memset(&Msm, 0, sizeof(Msm));
    memset(&Params, 0, sizeof(Params));
    Msm.Adapter = &Adapter;
    Params.AuthAlgorithm = Secure ? DOT11_AUTH_ALGO_RSNA_PSK : DOT11_AUTH_ALGO_80211_OPEN;
    Params.UnicastCipher = Secure ? DOT11_CIPHER_ALGO_CCMP : DOT11_CIPHER_ALGO_NONE;
    Params.MulticastCipher = Params.UnicastCipher;
    Params.Secure = Secure;
    RequestCount = 0;

    CHECK(NwifiMsmConnect(&Msm, &Params) == NDIS_STATUS_SUCCESS);
    CHECK(!Msm.Lock.Held);
    Exclude = FindRequest(OID_DOT11_EXCLUDE_UNENCRYPTED);
    Connect = FindRequest(OID_DOT11_CONNECT_REQUEST);
    CHECK(Exclude >= 0);
    CHECK(Connect >= 0);
    CHECK(Exclude < Connect);
    if (Exclude >= 0)
    {
        CHECK(RequestLength[Exclude] == sizeof(BOOLEAN));
        CHECK(RequestData[Exclude][0] == (Secure ? TRUE : FALSE));
    }
}

static void TestGroupKeyRsc(DOT11_CIPHER_ALGORITHM Algorithm, ULONG KeyLength)
{
    static const UCHAR Rsc[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    NWIFI_ADAPTER Adapter = { 0 };
    UCHAR Key[32];
    PDOT11_CIPHER_DEFAULT_KEY_VALUE Value;
    long Index;

    memset(Key, 0x5a, sizeof(Key));
    RequestCount = 0;
    CHECK(INSTALL_GROUP_KEY(&Adapter, Algorithm, 1, Key, KeyLength, Rsc) == NDIS_STATUS_SUCCESS);
    Index = FindRequest(OID_DOT11_CIPHER_DEFAULT_KEY);
    CHECK(Index >= 0);
    if (Index < 0)
        return;
    Value = (PDOT11_CIPHER_DEFAULT_KEY_VALUE)RequestData[Index];
    CHECK(Value->uKeyIndex == 1);
    CHECK(memcmp(Value->ucKey, Rsc, 6) == 0);
}

int main(void)
{
    TestConnect(TRUE);
    TestConnect(FALSE);
    TestGroupKeyRsc(DOT11_CIPHER_ALGO_CCMP, 16);
    TestGroupKeyRsc(DOT11_CIPHER_ALGO_TKIP, 32);
    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    return 0;
}
