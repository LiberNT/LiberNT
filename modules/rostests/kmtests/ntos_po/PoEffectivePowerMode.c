/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel-Mode Test Suite effective power mode notifications for drivers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define EPM_WAIT_MS 1000

static const GUID PersonalitySetting = {0x245d8541, 0x3943, 0x4422, {0xb0, 0x25, 0x13, 0xa7, 0x84, 0xf6, 0x79, 0xb7}};
static const GUID AcDcSetting = {0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};
static const GUID Balanced = {0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}};

static KEVENT ModeEvent;
static volatile LONG ModeCount;
static volatile LONG LastMode;
static KEVENT SettingEvent;
static GUID Personality;
static ULONG PowerSource;

static
VOID
NTAPI
ModeCallback(
    _In_ PO_EFFECTIVE_POWER_MODE Mode,
    _In_opt_ PVOID Context)
{
    ok(KeGetCurrentIrql() == PASSIVE_LEVEL, "The callback runs at IRQL %u\n", KeGetCurrentIrql());
    ok(Context == &ModeEvent, "The callback context is %p\n", Context);
    InterlockedExchange(&LastMode, (LONG)Mode);
    InterlockedIncrement(&ModeCount);
    KeSetEvent(&ModeEvent, IO_NO_INCREMENT, FALSE);
}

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

    if (IsEqualGUID(SettingGuid, &PersonalitySetting) && ValueLength == sizeof(GUID))
        Personality = *(GUID *)Value;
    else if (IsEqualGUID(SettingGuid, &AcDcSetting) && ValueLength == sizeof(ULONG))
        PowerSource = *(PULONG)Value;
    KeSetEvent(&SettingEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

/* The power mode stored for AC: the overlay value powrprof writes, as a GUID without braces */
static
LONG
StoredAcMode(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Power\\User\\PowerSchemes");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"ActiveOverlayAcPowerScheme");
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 80];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PVOID)Buffer;
    OBJECT_ATTRIBUTES Attributes;
    WCHAR Text[40];
    HANDLE Key;
    ULONG Length;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return PoEffectivePowerModeBalanced;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, sizeof(Buffer) - sizeof(WCHAR), &Length);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Info->Type != REG_SZ || Info->DataLength > sizeof(Text) - sizeof(WCHAR))
        return PoEffectivePowerModeBalanced;
    RtlZeroMemory(Text, sizeof(Text));
    RtlCopyMemory(Text, Info->Data, Info->DataLength);
    if (!_wcsicmp(Text, L"961cc777-2547-4f9d-8174-7d86181b8a7a"))
        return PoEffectivePowerModeBetterBattery;
    if (!_wcsicmp(Text, L"3af9b8d9-7c97-431d-ad78-34a8bfea439f"))
        return PoEffectivePowerModeHighPerformance;
    if (!_wcsicmp(Text, L"ded574b5-45a0-4f42-8737-46345c09c238"))
        return PoEffectivePowerModeMaxPerformance;
    return PoEffectivePowerModeBalanced;
}

START_TEST(PoEffectivePowerMode)
{
    PVOID PersonalityHandle = NULL, SourceHandle = NULL;
    PO_EPM_HANDLE Handle = NULL, Second = NULL;
    LARGE_INTEGER Timeout;
    LONG Expected;
    NTSTATUS Status;

    KeInitializeEvent(&ModeEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&SettingEvent, SynchronizationEvent, FALSE);
    Timeout.QuadPart = -10000LL * EPM_WAIT_MS;

    Status = PoRegisterForEffectivePowerModeNotifications(0, ModeCallback, &ModeEvent, &Handle, NULL);
    trace("version 0: 0x%08lx\n", Status);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = PoRegisterForEffectivePowerModeNotifications(PO_EFFECTIVE_POWER_MODE_VMAX + 1, ModeCallback, &ModeEvent, &Handle, NULL);
    trace("version %u: 0x%08lx\n", PO_EFFECTIVE_POWER_MODE_VMAX + 1, Status);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = PoRegisterForEffectivePowerModeNotifications(PO_EFFECTIVE_POWER_MODE_V2, NULL, &ModeEvent, &Handle, NULL);
    trace("no callback: 0x%08lx\n", Status);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    PoRegisterPowerSettingCallback(NULL, &PersonalitySetting, SettingCallback, NULL, &PersonalityHandle);
    PoRegisterPowerSettingCallback(NULL, &AcDcSetting, SettingCallback, NULL, &SourceHandle);

    ModeCount = 0;
    LastMode = -1;
    Status = PoRegisterForEffectivePowerModeNotifications(PO_EFFECTIVE_POWER_MODE_V2, ModeCallback, &ModeEvent, &Handle, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(KeWaitForSingleObject(&ModeEvent, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        trace("first mode %ld after registration, %ld callback(s)\n", LastMode, ModeCount);
        ok_eq_long(ModeCount, 1L);

        if (!IsEqualGUID(&Personality, &Balanced) || PowerSource != PoAc)
        {
            skip(FALSE, "The plan is not Balanced on AC power\n");
        }
        else
        {
            Expected = StoredAcMode();
            ok_eq_long(LastMode, Expected);
        }

        ok_eq_hex(PoRegisterForEffectivePowerModeNotifications(PO_EFFECTIVE_POWER_MODE_V1, ModeCallback, &ModeEvent, &Second, NULL),
                  STATUS_SUCCESS);
        if (Second)
        {
            ok_eq_hex(KeWaitForSingleObject(&ModeEvent, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
            ok_eq_long(ModeCount, 2L);
            ok_eq_hex(PoUnregisterFromEffectivePowerModeNotifications(Second), STATUS_SUCCESS);
        }
        ok_eq_hex(PoUnregisterFromEffectivePowerModeNotifications(Handle), STATUS_SUCCESS);
    }

    if (PersonalityHandle)
        PoUnregisterPowerSettingCallback(PersonalityHandle);
    if (SourceHandle)
        PoUnregisterPowerSettingCallback(SourceHandle);
}
