/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native Wi-Fi power saving level: setting values, AP APSD support, the level per mode and when it is sent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define _Inout_opt_
#define _In_opt_
#define _In_reads_bytes_(x)
#define FALSE 0
#define TRUE 1
#define STATUS_SUCCESS ((NTSTATUS)0)
#define NDIS_STATUS_SUCCESS ((NDIS_STATUS)0)
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define RtlCompareMemory(a, b, n) (memcmp((a), (b), (n)) == 0 ? (size_t)(n) : (size_t)0)
#define IsEqualGUID(a, b) (memcmp((a), (b), sizeof(GUID)) == 0)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) \
    ({ LONG _Expected = (c); __atomic_compare_exchange_n((p), &_Expected, (v), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); _Expected; })
#define DOT11_POWER_SAVING_NO_POWER_SAVING 0
#define DOT11_POWER_SAVING_FAST_PSP 8
#define DOT11_POWER_SAVING_MAX_PSP 16
#define DOT11_POWER_SAVING_MAXIMUM_LEVEL 24
#define OID_DOT11_POWER_MGMT_REQUEST 0x0E01017BU
#define IEEE80211_ADDR_LEN 6

typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, NTSTATUS, NDIS_STATUS;
typedef unsigned char KIRQL;
typedef void *PVOID, *NDIS_HANDLE;
typedef struct { ULONG Data1; USHORT Data2; USHORT Data3; UCHAR Data4[8]; } GUID;
typedef const GUID *LPCGUID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Held; } NDIS_SPIN_LOCK, KMUTEX;
typedef enum { NdisRequestQueryInformation, NdisRequestSetInformation } NDIS_REQUEST_TYPE;
typedef ULONG NDIS_OID;
typedef VOID (NTAPI *NDIS_IO_WORKITEM_ROUTINE)(PVOID, NDIS_HANDLE);
enum { Executive, KernelMode };

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

#include "nwifi_power_defs.h"
#include "nwifi_power_msm.h"

typedef struct _NWIFI_BSS_CACHE_ENTRY
{
    BOOLEAN Valid;
    UCHAR Bssid[IEEE80211_ADDR_LEN];
    USHORT CapabilityInformation;
    ULONG IeLength;
    UCHAR Ie[NWIFI_MAX_BSS_IE];
} NWIFI_BSS_CACHE_ENTRY, *PNWIFI_BSS_CACHE_ENTRY;

struct _NWIFI_ADAPTER;

typedef struct _NWIFI_MSM
{
    struct _NWIFI_ADAPTER *Adapter;
    NDIS_SPIN_LOCK Lock;
    NWIFI_MSM_STATE State;
    UCHAR CurrentBssid[IEEE80211_ADDR_LEN];
    NWIFI_BSS_CACHE_ENTRY BssCache[4];
    ULONG BssCount;
    KMUTEX PowerMutex;
    volatile LONG PowerUpdateQueued;
    ULONG PowerLevel;
    BOOLEAN PowerLevelKnown;
} NWIFI_MSM, *PNWIFI_MSM;

typedef struct _NWIFI_ADAPTER
{
    LIST_ENTRY Link;
    PVOID MsmContext;
    ULONG Requests;
    ULONG LastOid;
    ULONG LastLevel;
} NWIFI_ADAPTER, *PNWIFI_ADAPTER;

static struct
{
    LIST_ENTRY AdapterList;
    NDIS_SPIN_LOCK AdapterLock;
    volatile LONG PowerMode;
    PVOID PowerSettingHandle;
} gNwifi;

/* The work items the code queued and not yet run, and what the fakes are told to answer */
static struct { NDIS_IO_WORKITEM_ROUTINE Routine; PVOID Context; } Pending[8];
static ULONG PendingCount, Completed;
static BOOLEAN QueueRefused;
static NDIS_STATUS RequestStatus;
static KIRQL CurrentIrql = PASSIVE_LEVEL;

static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
static void NdisAcquireSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 0); L->Held = 1; }
static void NdisReleaseSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 1); L->Held = 0; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *M, int R, int Mode, BOOLEAN A, PVOID T)
{
    (void)R; (void)Mode; (void)A; (void)T;
    CHECK(M->Held == 0);
    M->Held = 1;
    return STATUS_SUCCESS;
}
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait) { (void)Wait; CHECK(M->Held == 1); M->Held = 0; return 0; }

static NDIS_STATUS NwifiDoRequest(PNWIFI_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid, PVOID Buffer, ULONG Length,
                                  PULONG BytesProcessed)
{
    PNWIFI_MSM Msm = Adapter->MsmContext;

    CHECK(Type == NdisRequestSetInformation);
    CHECK(Length == sizeof(ULONG));
    CHECK(BytesProcessed == NULL);
    CHECK(Msm->PowerMutex.Held == 1);
    CHECK(Msm->Lock.Held == 0);
    Adapter->Requests++;
    Adapter->LastOid = Oid;
    Adapter->LastLevel = *(PULONG)Buffer;
    return RequestStatus;
}

static BOOLEAN NwifiMsmQueueWorkItem(PNWIFI_MSM Msm, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    (void)Msm;
    if (QueueRefused)
        return FALSE;
    CHECK(PendingCount < 8);
    Pending[PendingCount].Routine = Routine;
    Pending[PendingCount].Context = Context;
    PendingCount++;
    return TRUE;
}

static VOID NwifiMsmCompleteWorkItem(PNWIFI_MSM Msm, NDIS_HANDLE WorkItem)
{
    (void)Msm;
    CHECK(WorkItem == (NDIS_HANDLE)&Pending);
    Completed++;
}

static VOID NwifiPowerQueueUpdate(PNWIFI_MSM Msm);

#include "nwifi_power_code.h"

static void RunWorkItems(void)
{
    ULONG Index, Count = PendingCount;

    PendingCount = 0;
    for (Index = 0; Index < Count; Index++)
        Pending[Index].Routine(Pending[Index].Context, (NDIS_HANDLE)&Pending);
}

static NWIFI_ADAPTER Adapter1, Adapter2;
static NWIFI_MSM Msm1, Msm2;
static const UCHAR ApBssid[IEEE80211_ADDR_LEN] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
#define WMM_AC_PARAMETERS 0x03, 0xa4, 0x00, 0x00, 0x27, 0xa4, 0x00, 0x00, 0x42, 0x43, 0x5e, 0x00, 0x62, 0x32, 0x2f, 0x00
static const UCHAR WmmParameterUapsd[] = {0x00, 0x03, 'a', 'b', 'c', 221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80, 0x00, WMM_AC_PARAMETERS};
static const UCHAR WmmParameter[] = {221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x05, 0x00, WMM_AC_PARAMETERS};
static const UCHAR WmmInfoUapsd[] = {221, 7, 0x00, 0x50, 0xF2, 0x02, 0x00, 0x01, 0x80};
static const UCHAR OtherVendor[] = {221, 7, 0x00, 0x10, 0x18, 0x02, 0x00, 0x01, 0x80};
static const UCHAR WmmTruncated[] = {221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80};
static const UCHAR WmmShort[] = {221, 6, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01};

static void Reset(void)
{
    memset(&Adapter1, 0, sizeof(Adapter1));
    memset(&Adapter2, 0, sizeof(Adapter2));
    memset(&Msm1, 0, sizeof(Msm1));
    memset(&Msm2, 0, sizeof(Msm2));
    memset(&gNwifi, 0, sizeof(gNwifi));
    Adapter1.MsmContext = &Msm1;
    Adapter2.MsmContext = &Msm2;
    Msm1.Adapter = &Adapter1;
    Msm2.Adapter = &Adapter2;
    gNwifi.AdapterList.Flink = gNwifi.AdapterList.Blink = &gNwifi.AdapterList;
    PendingCount = 0;
    Completed = 0;
    QueueRefused = FALSE;
    RequestStatus = NDIS_STATUS_SUCCESS;
}

static void Attach(PNWIFI_ADAPTER Adapter)
{
    Adapter->Link.Flink = &gNwifi.AdapterList;
    Adapter->Link.Blink = gNwifi.AdapterList.Blink;
    gNwifi.AdapterList.Blink->Flink = &Adapter->Link;
    gNwifi.AdapterList.Blink = &Adapter->Link;
}

static void Associate(PNWIFI_MSM Msm, USHORT Capability, const UCHAR *Ie, ULONG IeLength)
{
    Msm->State = NwifiMsmConnectedSecure;
    memcpy(Msm->CurrentBssid, ApBssid, sizeof(ApBssid));
    memset(&Msm->BssCache[1], 0, sizeof(Msm->BssCache[1]));
    Msm->BssCache[0].Valid = TRUE;
    Msm->BssCache[0].Bssid[0] = 0x02;
    Msm->BssCache[0].CapabilityInformation = NWIFI_CAPABILITY_INFO_APSD;
    Msm->BssCache[1].Valid = TRUE;
    memcpy(Msm->BssCache[1].Bssid, ApBssid, sizeof(ApBssid));
    Msm->BssCache[1].CapabilityInformation = Capability;
    memcpy(Msm->BssCache[1].Ie, Ie, IeLength);
    Msm->BssCache[1].IeLength = IeLength;
    Msm->BssCount = 2;
}

static NTSTATUS Notify(ULONG Index)
{
    return NwifiPowerSettingCallback(&NwifiPowerSavingModeSetting, (PVOID)&NwifiPowerSavingModeValues[Index], sizeof(GUID), NULL);
}

static void TestModeFromValue(void)
{
    static const GUID Unknown = {0x12345678, 0x9abc, 0xdef0, {1, 2, 3, 4, 5, 6, 7, 8}};
    static const UCHAR Values[4][16] =
    {
        {0x4f, 0x16, 0xab, 0xc1, 0x4f, 0x83, 0x3d, 0x46, 0x85, 0x44, 0xa4, 0x0e, 0x93, 0xab, 0x54, 0x72},
        {0xcb, 0xbc, 0x7c, 0x78, 0x4b, 0xcd, 0x76, 0x47, 0x8b, 0xe5, 0x5f, 0x8a, 0xe4, 0x72, 0x6f, 0x2b},
        {0x12, 0xe4, 0x28, 0x67, 0xd1, 0x40, 0xb0, 0x4a, 0x8d, 0x15, 0xf3, 0xc5, 0x6f, 0x30, 0x3e, 0xb5},
        {0x0f, 0xdc, 0x12, 0xe0, 0x97, 0x83, 0xb5, 0x46, 0xa0, 0x60, 0x0d, 0xe8, 0x4f, 0x96, 0x38, 0x8e}
    };
    NWIFI_POWER_MODE Mode;
    ULONG Index;

    /* The SettingValue bytes of the setting's indexes 0 to 3 in the Windows 11 registry */
    for (Index = 0; Index < 4; Index++)
    {
        Mode = NwifiPowerModeCount;
        CHECK(NwifiPowerModeFromValue(Values[Index], sizeof(GUID), &Mode));
        CHECK(Mode == (NWIFI_POWER_MODE)Index);
    }
    CHECK(NwifiPowerMaximumPerformance == 0 && NwifiPowerMaximumSaving == 3);
    CHECK(!NwifiPowerModeFromValue(Values[2], sizeof(GUID) - 1, &Mode));
    CHECK(!NwifiPowerModeFromValue(Values[2], sizeof(ULONG), &Mode));
    CHECK(!NwifiPowerModeFromValue(&Unknown, sizeof(GUID), &Mode));
    CHECK(!NwifiPowerModeFromValue(NULL, sizeof(GUID), &Mode));
}

static void TestApsd(void)
{
    UCHAR Ie[64];

    CHECK(NwifiBssSupportsApsd(NWIFI_CAPABILITY_INFO_APSD, NULL, 0));
    CHECK(NwifiBssSupportsApsd(NWIFI_CAPABILITY_INFO_APSD | 0x0011, WmmParameter, sizeof(WmmParameter)));
    CHECK(!NwifiBssSupportsApsd(0x0411, NULL, 0));
    CHECK(NwifiBssSupportsApsd(0x0011, WmmParameterUapsd, sizeof(WmmParameterUapsd)));
    CHECK(NwifiBssSupportsApsd(0x0011, WmmInfoUapsd, sizeof(WmmInfoUapsd)));
    CHECK(!NwifiBssSupportsApsd(0x0011, WmmParameter, sizeof(WmmParameter)));
    CHECK(!NwifiBssSupportsApsd(0x0011, OtherVendor, sizeof(OtherVendor)));
    CHECK(!NwifiBssSupportsApsd(0x0011, WmmTruncated, sizeof(WmmTruncated)));
    CHECK(!NwifiBssSupportsApsd(0x0011, WmmShort, sizeof(WmmShort)));
    CHECK(!NwifiBssSupportsApsd(0x0011, WmmParameterUapsd, 5));

    /* Another vendor element ahead of the WMM one does not hide it */
    memcpy(Ie, OtherVendor, sizeof(OtherVendor));
    memcpy(Ie + sizeof(OtherVendor), WmmInfoUapsd, sizeof(WmmInfoUapsd));
    CHECK(NwifiBssSupportsApsd(0x0011, Ie, sizeof(OtherVendor) + sizeof(WmmInfoUapsd)));
    CHECK(!NwifiBssSupportsApsd(0x0011, Ie, sizeof(OtherVendor) + sizeof(WmmInfoUapsd) - 1));
}

static void TestLevel(void)
{
    CHECK(NwifiPowerSavingLevel(NwifiPowerMaximumPerformance, FALSE, FALSE) == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMaximumPerformance, TRUE, TRUE) == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(NwifiPowerSavingLevel(NwifiPowerLowSaving, FALSE, FALSE) == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerLowSaving, TRUE, FALSE) == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerLowSaving, TRUE, TRUE) == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMediumSaving, FALSE, FALSE) == DOT11_POWER_SAVING_MAX_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMediumSaving, TRUE, TRUE) == DOT11_POWER_SAVING_MAX_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMediumSaving, TRUE, FALSE) == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMaximumSaving, FALSE, FALSE) == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMaximumSaving, TRUE, FALSE) == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(NwifiPowerSavingLevel(NwifiPowerMaximumSaving, TRUE, TRUE) == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
}

/* No value yet: the miniport is told its default level once, at restart, and not again for the same level */
static void TestRestart(void)
{
    Reset();
    Attach(&Adapter1);

    NwifiPowerQueueUpdate(&Msm1);
    CHECK(PendingCount == 1);
    RunWorkItems();
    CHECK(Completed == 1);
    CHECK(Msm1.PowerUpdateQueued == 0);
    CHECK(Adapter1.Requests == 1);
    CHECK(Adapter1.LastOid == OID_DOT11_POWER_MGMT_REQUEST);
    CHECK(Adapter1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Msm1.PowerLevelKnown && Msm1.PowerLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);

    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Completed == 2);
    CHECK(Adapter1.Requests == 1);
    CHECK(Msm1.PowerMutex.Held == 0 && Msm1.Lock.Held == 0 && gNwifi.AdapterLock.Held == 0);
}

/* Each change of the setting reaches every adapter once, whatever the number of changes before the update runs */
static void TestSettingChange(void)
{
    Reset();
    Attach(&Adapter1);
    Attach(&Adapter2);

    CHECK(Notify(NwifiPowerMediumSaving) == STATUS_SUCCESS);
    CHECK(gNwifi.PowerMode == NwifiPowerMediumSaving);
    CHECK(Notify(NwifiPowerMaximumSaving) == STATUS_SUCCESS);
    CHECK(PendingCount == 2);
    CHECK(Pending[0].Context == &Msm1 && Pending[1].Context == &Msm2);
    RunWorkItems();
    CHECK(Adapter1.Requests == 1 && Adapter1.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(Adapter2.Requests == 1 && Adapter2.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    CHECK(Notify(NwifiPowerMaximumPerformance) == STATUS_SUCCESS);
    RunWorkItems();
    CHECK(Adapter1.Requests == 2 && Adapter1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Adapter2.Requests == 2 && Adapter2.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);

    /* A value that is none of the four leaves the mode and the adapters alone */
    CHECK(NwifiPowerSettingCallback(&NwifiPowerSavingModeSetting, (PVOID)&NwifiPowerSavingModeValues[1], sizeof(ULONG), NULL) ==
          STATUS_SUCCESS);
    CHECK(gNwifi.PowerMode == NwifiPowerMaximumPerformance);
    CHECK(PendingCount == 0);
    CHECK(gNwifi.AdapterLock.Held == 0);
}

/* Medium: maximum saving while not associated, then the level the AP's APSD support allows once the link is up */
static void TestAssociation(void)
{
    Reset();
    Attach(&Adapter1);

    Notify(NwifiPowerMediumSaving);
    RunWorkItems();
    CHECK(Adapter1.Requests == 1 && Adapter1.LastLevel == DOT11_POWER_SAVING_MAX_PSP);

    Associate(&Msm1, 0x0411, WmmParameter, sizeof(WmmParameter));
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 2 && Adapter1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);

    Msm1.State = NwifiMsmIdle;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 3 && Adapter1.LastLevel == DOT11_POWER_SAVING_MAX_PSP);

    Associate(&Msm1, 0x0411, WmmParameterUapsd, sizeof(WmmParameterUapsd));
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 3);

    /* Associating or in the key handshake is not associated yet */
    Associate(&Msm1, 0x0411, WmmParameter, sizeof(WmmParameter));
    Msm1.State = NwifiMsmHandshaking;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 3);
    Msm1.State = NwifiMsmConnectedOpen;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 4 && Adapter1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);

    /* An AP missing from the scan cache counts as one without APSD */
    Msm1.BssCount = 1;
    Notify(NwifiPowerMaximumPerformance);
    RunWorkItems();
    Notify(NwifiPowerMediumSaving);
    RunWorkItems();
    CHECK(Adapter1.Requests == 6 && Adapter1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
}

/* A reset of the miniport sends the level again; a refused request is retried on the next update */
static void TestResetAndFailure(void)
{
    Reset();
    Attach(&Adapter1);

    Notify(NwifiPowerMaximumSaving);
    RunWorkItems();
    CHECK(Adapter1.Requests == 1);
    NwifiPowerLevelReset(&Msm1);
    CHECK(!Msm1.PowerLevelKnown);
    RunWorkItems();
    CHECK(Adapter1.Requests == 2 && Adapter1.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(Msm1.PowerLevelKnown);

    RequestStatus = NDIS_STATUS_FAILURE;
    Notify(NwifiPowerLowSaving);
    RunWorkItems();
    CHECK(Adapter1.Requests == 3 && Adapter1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(Msm1.PowerLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    RequestStatus = NDIS_STATUS_SUCCESS;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 4 && Adapter1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(Msm1.PowerLevelKnown && Msm1.PowerLevel == DOT11_POWER_SAVING_FAST_PSP);

    /* An update that cannot be queued does not block the next one */
    QueueRefused = TRUE;
    Notify(NwifiPowerMaximumPerformance);
    CHECK(PendingCount == 0);
    CHECK(Msm1.PowerUpdateQueued == 0);
    QueueRefused = FALSE;
    NwifiPowerQueueUpdate(&Msm1);
    CHECK(PendingCount == 1);
    RunWorkItems();
    CHECK(Adapter1.Requests == 5 && Adapter1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
}

int main(void)
{
    TestModeFromValue();
    TestApsd();
    TestLevel();
    TestRestart();
    TestSettingChange();
    TestAssociation();
    TestResetAndFailure();
    printf("nwifi.power: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
