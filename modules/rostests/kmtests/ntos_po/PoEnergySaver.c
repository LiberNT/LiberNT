/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel-Mode Test Suite energy saver below its battery threshold on battery power
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define ES_WAIT_MS 3000

static const GUID ThresholdSetting = {0xE69653CA, 0xCF7F, 0x4F05, {0xAA, 0x73, 0xCB, 0x83, 0x3F, 0xA9, 0x0A, 0xD4}};
static const GUID StatusSetting = {0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
static const GUID LegacySetting = {0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

static volatile LONG Threshold = -1;
static volatile LONG Status = -1;
static volatile LONG Legacy = -1;
static volatile LONG Mode = -1;

static
NTSTATUS
NTAPI
SettingCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    if (ValueLength != sizeof(ULONG))
        return STATUS_SUCCESS;
    if (IsEqualGUID(SettingGuid, &ThresholdSetting))
        InterlockedExchange(&Threshold, *(PLONG)Value);
    else if (IsEqualGUID(SettingGuid, &StatusSetting))
        InterlockedExchange(&Status, *(PLONG)Value);
    else if (IsEqualGUID(SettingGuid, &LegacySetting))
        InterlockedExchange(&Legacy, *(PLONG)Value);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
ModeCallback(
    _In_ PO_EFFECTIVE_POWER_MODE NewMode,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedExchange(&Mode, (LONG)NewMode);
}

/* The status is 2 (high savings) and the legacy setting 1 while energy saver is on, the effective mode battery saver */
START_TEST(PoEnergySaver)
{
    SYSTEM_BATTERY_STATE Battery;
    PVOID Handles[3] = {NULL, NULL, NULL};
    PO_EPM_HANDLE ModeHandle = NULL;
    ULONG Percent, Index;
    BOOLEAN Engaged;
    LARGE_INTEGER Interval;

    ok_eq_hex(ZwPowerInformation(SystemBatteryState, NULL, 0, &Battery, sizeof(Battery)), STATUS_SUCCESS);
    if (!Battery.BatteryPresent || Battery.MaxCapacity == 0)
    {
        skip(FALSE, "No system battery\n");
        return;
    }
    Percent = (ULONG)((100ULL * Battery.RemainingCapacity + Battery.MaxCapacity / 2) / Battery.MaxCapacity);

    ok_eq_hex(PoRegisterPowerSettingCallback(NULL, &ThresholdSetting, SettingCallback, NULL, &Handles[0]), STATUS_SUCCESS);
    ok_eq_hex(PoRegisterPowerSettingCallback(NULL, &StatusSetting, SettingCallback, NULL, &Handles[1]), STATUS_SUCCESS);
    ok_eq_hex(PoRegisterPowerSettingCallback(NULL, &LegacySetting, SettingCallback, NULL, &Handles[2]), STATUS_SUCCESS);
    ok_eq_hex(PoRegisterForEffectivePowerModeNotifications(PO_EFFECTIVE_POWER_MODE_V2, ModeCallback, NULL, &ModeHandle, NULL), STATUS_SUCCESS);

    Interval.QuadPart = -10000LL * ES_WAIT_MS;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);

    trace("AC %u, battery %lu%%: threshold %ld, status %ld, legacy %ld, mode %ld\n", Battery.AcOnLine, Percent, Threshold, Status,
          Legacy, Mode);
    Engaged = !Battery.AcOnLine && Threshold >= 0 && Percent <= (ULONG)Threshold;
    ok_eq_long(Status, Engaged ? 2L : 0L);
    ok_eq_long(Legacy, Engaged ? 1L : 0L);
    if (Engaged)
        ok_eq_long(Mode, (LONG)PoEffectivePowerModeBatterySaver);
    else
        ok(Mode != (LONG)PoEffectivePowerModeBatterySaver, "The effective mode is battery saver without energy saver\n");

    if (ModeHandle)
        PoUnregisterFromEffectivePowerModeNotifications(ModeHandle);
    for (Index = 0; Index < RTL_NUMBER_OF(Handles); Index++)
    {
        if (Handles[Index])
            PoUnregisterPowerSettingCallback(Handles[Index]);
    }
}
