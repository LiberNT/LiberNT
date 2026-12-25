/*
 * PROJECT:     LiberNT Native WiFi (802.11) stack
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power saving level from the wireless adapter power setting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "nwifi.h"

#define NDEBUG
#include <debug.h>

static const GUID NwifiPowerSavingModeSetting =
    {0x12bbebe6, 0x58d6, 0x4636, {0x95, 0xbb, 0x32, 0x17, 0xef, 0x86, 0x7c, 0x1a}};

static const GUID NwifiPowerSavingModeValues[NwifiPowerModeCount] =
{
    {0xc1ab164f, 0x834f, 0x463d, {0x85, 0x44, 0xa4, 0x0e, 0x93, 0xab, 0x54, 0x72}},
    {0x787cbccb, 0xcd4b, 0x4776, {0x8b, 0xe5, 0x5f, 0x8a, 0xe4, 0x72, 0x6f, 0x2b}},
    {0x6728e412, 0x40d1, 0x4ab0, {0x8d, 0x15, 0xf3, 0xc5, 0x6f, 0x30, 0x3e, 0xb5}},
    {0xe012dc0f, 0x8397, 0x46b5, {0xa0, 0x60, 0x0d, 0xe8, 0x4f, 0x96, 0x38, 0x8e}}
};

BOOLEAN
NwifiPowerModeFromValue(
    _In_reads_bytes_(Length) const VOID *Value,
    _In_ ULONG Length,
    _Out_ PNWIFI_POWER_MODE Mode)
{
    ULONG Index;

    if (Value == NULL || Length != sizeof(GUID))
        return FALSE;
    for (Index = 0; Index < NwifiPowerModeCount; Index++)
    {
        if (RtlCompareMemory(Value, &NwifiPowerSavingModeValues[Index], sizeof(GUID)) == sizeof(GUID))
        {
            *Mode = (NWIFI_POWER_MODE)Index;
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN
NwifiBssSupportsApsd(
    _In_ USHORT CapabilityInformation,
    _In_reads_bytes_(IeLength) const UCHAR *Ie,
    _In_ ULONG IeLength)
{
    ULONG Offset = 0;

    ASSERT(Ie != NULL || IeLength == 0);

    if (CapabilityInformation & NWIFI_CAPABILITY_INFO_APSD)
        return TRUE;
    while (Offset + 2 <= IeLength && Offset + 2 + Ie[Offset + 1] <= IeLength)
    {
        const UCHAR *Body = Ie + Offset + 2;
        UCHAR Length = Ie[Offset + 1];

        if (Ie[Offset] == NWIFI_ELEMENT_ID_VENDOR && Length >= 7 &&
            Body[0] == 0x00 && Body[1] == 0x50 && Body[2] == 0xF2 && Body[3] == NWIFI_WMM_OUI_TYPE &&
            (Body[4] == NWIFI_WMM_INFO_SUBTYPE || Body[4] == NWIFI_WMM_PARAM_SUBTYPE))
        {
            return (Body[6] & NWIFI_WMM_QOS_INFO_UAPSD) != 0;
        }
        Offset += 2 + Length;
    }
    return FALSE;
}

ULONG
NwifiPowerSavingLevel(
    _In_ NWIFI_POWER_MODE Mode,
    _In_ BOOLEAN Associated,
    _In_ BOOLEAN ApSupportsApsd)
{
    ASSERT(Mode < NwifiPowerModeCount);

    switch (Mode)
    {
        case NwifiPowerLowSaving:
            return DOT11_POWER_SAVING_FAST_PSP;
        case NwifiPowerMediumSaving:
            return (!Associated || ApSupportsApsd) ? DOT11_POWER_SAVING_MAX_PSP : DOT11_POWER_SAVING_FAST_PSP;
        case NwifiPowerMaximumSaving:
            return DOT11_POWER_SAVING_MAXIMUM_LEVEL;
        case NwifiPowerMaximumPerformance:
        default:
            return DOT11_POWER_SAVING_NO_POWER_SAVING;
    }
}

static
BOOLEAN
NwifiMsmIsAssociatedLocked(
    _In_ PNWIFI_MSM Msm)
{
    return Msm->State == NwifiMsmConnectedOpen || Msm->State == NwifiMsmConnectedSecure;
}

static
BOOLEAN
NwifiMsmCurrentBssSupportsApsdLocked(
    _In_ PNWIFI_MSM Msm)
{
    ULONG Index;

    ASSERT(Msm->BssCount <= NWIFI_MAX_BSS_CACHE);

    for (Index = 0; Index < Msm->BssCount; Index++)
    {
        PNWIFI_BSS_CACHE_ENTRY Entry = &Msm->BssCache[Index];

        if (Entry->Valid &&
            RtlCompareMemory(Entry->Bssid, Msm->CurrentBssid, IEEE80211_ADDR_LEN) == IEEE80211_ADDR_LEN)
        {
            ASSERT(Entry->IeLength <= NWIFI_MAX_BSS_IE);
            return NwifiBssSupportsApsd(Entry->CapabilityInformation, Entry->Ie, Entry->IeLength);
        }
    }
    return FALSE;
}

static
VOID
NTAPI
NwifiPowerWorker(
    _In_opt_ PVOID WorkItemContext,
    _In_ NDIS_HANDLE NdisIoWorkItemHandle)
{
    PNWIFI_MSM Msm = (PNWIFI_MSM)WorkItemContext;
    NWIFI_POWER_MODE Mode;
    BOOLEAN Associated;
    BOOLEAN ApSupportsApsd;
    NDIS_STATUS Status;
    ULONG Level;
    LONG Queued;

    ASSERT(Msm != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Queued = InterlockedExchange(&Msm->PowerUpdateQueued, 0);
    ASSERT(Queued == 1);

    KeWaitForSingleObject(&Msm->PowerMutex, Executive, KernelMode, FALSE, NULL);

    Mode = (NWIFI_POWER_MODE)InterlockedCompareExchange(&gNwifi.PowerMode, 0, 0);
    ASSERT((ULONG)Mode < NwifiPowerModeCount);

    NdisAcquireSpinLock(&Msm->Lock);
    Associated = NwifiMsmIsAssociatedLocked(Msm);
    ApSupportsApsd = Associated && NwifiMsmCurrentBssSupportsApsdLocked(Msm);
    NdisReleaseSpinLock(&Msm->Lock);

    Level = NwifiPowerSavingLevel(Mode, Associated, ApSupportsApsd);
    if (!Msm->PowerLevelKnown || Msm->PowerLevel != Level)
    {
        Status = NwifiDoRequest(Msm->Adapter, NdisRequestSetInformation, OID_DOT11_POWER_MGMT_REQUEST,
                                &Level, sizeof(Level), NULL);
        if (Status == NDIS_STATUS_SUCCESS)
        {
            Msm->PowerLevel = Level;
            Msm->PowerLevelKnown = TRUE;
        }
        else
        {
            DPRINT1("NWIFI: power saving level %lu failed 0x%08X\n", Level, Status);
        }
    }

    KeReleaseMutex(&Msm->PowerMutex, FALSE);
    NwifiMsmCompleteWorkItem(Msm, NdisIoWorkItemHandle);
}

VOID
NwifiPowerQueueUpdate(
    _In_ PNWIFI_MSM Msm)
{
    ASSERT(Msm != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (InterlockedCompareExchange(&Msm->PowerUpdateQueued, 1, 0) != 0)
        return;
    if (!NwifiMsmQueueWorkItem(Msm, NwifiPowerWorker, Msm))
    {
        LONG Queued = InterlockedExchange(&Msm->PowerUpdateQueued, 0);

        ASSERT(Queued == 1);
        DPRINT1("NWIFI: cannot queue the power saving update\n");
    }
}

VOID
NwifiPowerLevelReset(
    _In_ PNWIFI_MSM Msm)
{
    ASSERT(Msm != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Msm->PowerMutex, Executive, KernelMode, FALSE, NULL);
    Msm->PowerLevelKnown = FALSE;
    KeReleaseMutex(&Msm->PowerMutex, FALSE);
    NwifiPowerQueueUpdate(Msm);
}

static
NTSTATUS
NTAPI
NwifiPowerSettingCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    NWIFI_POWER_MODE Mode;
    PLIST_ENTRY Entry;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IsEqualGUID(SettingGuid, &NwifiPowerSavingModeSetting));

    if (!NwifiPowerModeFromValue(Value, ValueLength, &Mode))
    {
        DPRINT1("NWIFI: unknown power saving mode value, %lu bytes\n", ValueLength);
        return STATUS_SUCCESS;
    }
    InterlockedExchange(&gNwifi.PowerMode, (LONG)Mode);

    NdisAcquireSpinLock(&gNwifi.AdapterLock);
    for (Entry = gNwifi.AdapterList.Flink; Entry != &gNwifi.AdapterList; Entry = Entry->Flink)
    {
        PNWIFI_ADAPTER Adapter = CONTAINING_RECORD(Entry, NWIFI_ADAPTER, Link);
        PNWIFI_MSM Msm = (PNWIFI_MSM)Adapter->MsmContext;

        ASSERT(Msm != NULL);
        NwifiPowerQueueUpdate(Msm);
    }
    NdisReleaseSpinLock(&gNwifi.AdapterLock);
    return STATUS_SUCCESS;
}

VOID
NwifiPowerRegister(VOID)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(gNwifi.PowerSettingHandle == NULL);

    Status = PoRegisterPowerSettingCallback(NULL, &NwifiPowerSavingModeSetting, NwifiPowerSettingCallback, NULL,
                                            &gNwifi.PowerSettingHandle);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NWIFI: power saving mode callback not registered 0x%08lx\n", Status);
        gNwifi.PowerSettingHandle = NULL;
    }
}

VOID
NwifiPowerUnregister(VOID)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (gNwifi.PowerSettingHandle == NULL)
        return;
    Status = PoUnregisterPowerSettingCallback(gNwifi.PowerSettingHandle);
    ASSERT(NT_SUCCESS(Status));
    gNwifi.PowerSettingHandle = NULL;
}
