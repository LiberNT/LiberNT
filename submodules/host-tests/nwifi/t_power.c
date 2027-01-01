/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native Wi-Fi power saving level: setting values, AP APSD support, the level per mode and when it is sent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>
#include "drivers/network/nwifi/power.c"
#include <hostrt.h>

#define CHECK HOST_CHECK

NWIFI_GLOBALS gNwifi;

/* The work items the code queued and not yet run, and what the fakes are told to answer */
static struct { NDIS_IO_WORKITEM_ROUTINE Routine; PVOID Context; } Pending[8];
static ULONG PendingCount, Completed;
static BOOLEAN QueueRefused;
static NDIS_STATUS RequestStatus;
static PVOID HeldMutex;

/* What each adapter was asked */
static NWIFI_ADAPTER Adapter1, Adapter2;
static struct { ULONG Requests, LastOid, LastLevel; } Asked1, Asked2;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    CHECK(HeldMutex == NULL && Timeout == NULL);
    HeldMutex = Object;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    CHECK(HeldMutex == Mutex);
    HeldMutex = NULL;
    return 0;
}

NDIS_STATUS NwifiDoRequest(PNWIFI_ADAPTER Adapter, NDIS_REQUEST_TYPE Type, NDIS_OID Oid, PVOID Buffer, ULONG Length,
                                  PULONG BytesProcessed)
{
    PNWIFI_MSM Msm = Adapter->MsmContext;

    CHECK(Type == NdisRequestSetInformation);
    CHECK(Length == sizeof(ULONG));
    CHECK(BytesProcessed == NULL);
    CHECK(HeldMutex == &Msm->PowerMutex);
    CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !Msm->Lock.SpinLock);
    if (Adapter == &Adapter1)
    {
        Asked1.Requests++;
        Asked1.LastOid = Oid;
        Asked1.LastLevel = *(PULONG)Buffer;
    }
    else
    {
        CHECK(Adapter == &Adapter2);
        Asked2.Requests++;
        Asked2.LastOid = Oid;
        Asked2.LastLevel = *(PULONG)Buffer;
    }
    return RequestStatus;
}

BOOLEAN NwifiMsmQueueWorkItem(PNWIFI_MSM Msm, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    if (QueueRefused)
        return FALSE;
    CHECK(PendingCount < 8);
    Pending[PendingCount].Routine = Routine;
    Pending[PendingCount].Context = Context;
    PendingCount++;
    return TRUE;
}

VOID NwifiMsmCompleteWorkItem(PNWIFI_MSM Msm, NDIS_HANDLE WorkItem)
{
    CHECK(WorkItem == (NDIS_HANDLE)&Pending);
    Completed++;
}

static void RunWorkItems(void)
{
    ULONG Index, Count = PendingCount;

    PendingCount = 0;
    for (Index = 0; Index < Count; Index++)
        Pending[Index].Routine(Pending[Index].Context, (NDIS_HANDLE)&Pending);
}

static NWIFI_MSM Msm1, Msm2;
static const UCHAR ApBssid[IEEE80211_ADDR_LEN] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
#define WMM_AC_PARAMETERS 0x03, 0xa4, 0x00, 0x00, 0x27, 0xa4, 0x00, 0x00, 0x42, 0x43, 0x5e, 0x00, 0x62, 0x32, 0x2f, 0x00
static const UCHAR WmmParameterUapsd[] = {0x00, 0x03, 'a', 'b', 'c', 221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80, 0x00, WMM_AC_PARAMETERS};
static const UCHAR WmmParameter[] = {221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x05, 0x00, WMM_AC_PARAMETERS};
static const UCHAR WmmInfoUapsd[] = {221, 7, 0x00, 0x50, 0xF2, 0x02, 0x00, 0x01, 0x80};
static const UCHAR OtherVendor[] = {221, 7, 0x00, 0x10, 0x18, 0x02, 0x00, 0x01, 0x80};
static const UCHAR WmmTruncated[] = {221, 24, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80};
/* The byte after the element has the bit a longer one would have there */
static const UCHAR WmmShort[] = {221, 6, 0x00, 0x50, 0xF2, 0x02, 0x01, 0x01, 0x80, 0x00};

static void Reset(void)
{
    memset(&Adapter1, 0, sizeof(Adapter1));
    memset(&Adapter2, 0, sizeof(Adapter2));
    memset(&Asked1, 0, sizeof(Asked1));
    memset(&Asked2, 0, sizeof(Asked2));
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
    CHECK(Asked1.Requests == 1);
    CHECK(Asked1.LastOid == OID_DOT11_POWER_MGMT_REQUEST);
    CHECK(Asked1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Msm1.PowerLevelKnown && Msm1.PowerLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);

    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Completed == 2);
    CHECK(Asked1.Requests == 1);
    CHECK(!HeldMutex && !Msm1.Lock.SpinLock && !gNwifi.AdapterLock.SpinLock && KeGetCurrentIrql() == PASSIVE_LEVEL);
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
    CHECK(Asked1.Requests == 1 && Asked1.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(Asked2.Requests == 1 && Asked2.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    CHECK(Notify(NwifiPowerMaximumPerformance) == STATUS_SUCCESS);
    RunWorkItems();
    CHECK(Asked1.Requests == 2 && Asked1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Asked2.Requests == 2 && Asked2.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);

    /* A value that is none of the four leaves the mode and the adapters alone */
    CHECK(NwifiPowerSettingCallback(&NwifiPowerSavingModeSetting, (PVOID)&NwifiPowerSavingModeValues[1], sizeof(ULONG), NULL) ==
          STATUS_SUCCESS);
    CHECK(gNwifi.PowerMode == NwifiPowerMaximumPerformance);
    CHECK(PendingCount == 0);
    CHECK(!gNwifi.AdapterLock.SpinLock && KeGetCurrentIrql() == PASSIVE_LEVEL);
}

/* Medium: maximum saving while not associated, then the level the AP's APSD support allows once the link is up */
static void TestAssociation(void)
{
    Reset();
    Attach(&Adapter1);

    Notify(NwifiPowerMediumSaving);
    RunWorkItems();
    CHECK(Asked1.Requests == 1 && Asked1.LastLevel == DOT11_POWER_SAVING_MAX_PSP);

    Associate(&Msm1, 0x0411, WmmParameter, sizeof(WmmParameter));
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 2 && Asked1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);

    Msm1.State = NwifiMsmIdle;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 3 && Asked1.LastLevel == DOT11_POWER_SAVING_MAX_PSP);

    Associate(&Msm1, 0x0411, WmmParameterUapsd, sizeof(WmmParameterUapsd));
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 3);

    /* Associating or in the key handshake is not associated yet */
    Associate(&Msm1, 0x0411, WmmParameter, sizeof(WmmParameter));
    Msm1.State = NwifiMsmHandshaking;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 3);
    Msm1.State = NwifiMsmConnectedOpen;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 4 && Asked1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);

    /* An AP missing from the scan cache counts as one without APSD */
    Msm1.BssCount = 1;
    Notify(NwifiPowerMaximumPerformance);
    RunWorkItems();
    Notify(NwifiPowerMediumSaving);
    RunWorkItems();
    CHECK(Asked1.Requests == 6 && Asked1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
}

/* A reset of the miniport sends the level again; a refused request is retried on the next update */
static void TestResetAndFailure(void)
{
    Reset();
    Attach(&Adapter1);

    Notify(NwifiPowerMaximumSaving);
    RunWorkItems();
    CHECK(Asked1.Requests == 1);
    NwifiPowerLevelReset(&Msm1);
    CHECK(!Msm1.PowerLevelKnown);
    RunWorkItems();
    CHECK(Asked1.Requests == 2 && Asked1.LastLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    CHECK(Msm1.PowerLevelKnown);

    RequestStatus = NDIS_STATUS_FAILURE;
    Notify(NwifiPowerLowSaving);
    RunWorkItems();
    CHECK(Asked1.Requests == 3 && Asked1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
    CHECK(Msm1.PowerLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);
    RequestStatus = NDIS_STATUS_SUCCESS;
    NwifiPowerQueueUpdate(&Msm1);
    RunWorkItems();
    CHECK(Asked1.Requests == 4 && Asked1.LastLevel == DOT11_POWER_SAVING_FAST_PSP);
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
    CHECK(Asked1.Requests == 5 && Asked1.LastLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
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
    return HOST_CHECK_DONE();
}
