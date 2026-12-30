/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The effective power mode drivers are told about
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define POP_EPM_TAG 'mEoP'
#define POP_EPM_NOT_TOLD (-1)

typedef struct _POP_EPM_REGISTRATION
{
    LIST_ENTRY Link;
    PPO_EFFECTIVE_POWER_MODE_CALLBACK Callback;
    PVOID Context;
    LONG Told;
} POP_EPM_REGISTRATION, *PPOP_EPM_REGISTRATION;

static const GUID PopEpmBestEfficiency = {0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};
static const GUID PopEpmPerformance = {0x3af9b8d9, 0x7c97, 0x431d, {0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f}};
static const GUID PopEpmBestPerformance = {0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}};

/* The list and every delivery are serialized by one recursive mutex, so a callback may unregister itself */
static LIST_ENTRY PopEpmRegistrations;
static KMUTEX PopEpmMutex;
static BOOLEAN PopEpmWatching;
static HANDLE PopEpmKey;
static IO_STATUS_BLOCK PopEpmKeyIoStatus;
static WORK_QUEUE_ITEM PopEpmKeyWorkItem;
static WORK_QUEUE_ITEM PopEpmDeliveryWorkItem;
static volatile LONG PopEpmDeliveryQueued;
static PVOID PopEpmPersonalityWatch;
static PVOID PopEpmSourceWatch;
static PVOID PopEpmSaverWatch;

/* The power mode kept for the source in use, as powrprof stores it: a GUID without braces */
static
PO_EFFECTIVE_POWER_MODE
PopEpmOverlayMode(
    _In_ BOOLEAN AcPower)
{
    UNICODE_STRING ValueName;
    UNICODE_STRING Text;
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 40 * sizeof(WCHAR)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PVOID)Buffer;
    WCHAR Braced[40];
    ULONG Length;
    GUID Overlay;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(PopEpmMutex.OwnerThread == KeGetCurrentThread());

    /* Without the power schemes key there is no power mode stored for either source */
    if (PopEpmKey == NULL)
        return PoEffectivePowerModeBalanced;

    RtlInitUnicodeString(&ValueName, AcPower ? L"ActiveOverlayAcPowerScheme" : L"ActiveOverlayDcPowerScheme");
    Status = ZwQueryValueKey(PopEpmKey, &ValueName, KeyValuePartialInformation, Info, sizeof(Buffer), &Length);
    if (!NT_SUCCESS(Status) || (Info->Type != REG_SZ) || (Info->DataLength < 36 * sizeof(WCHAR)))
        return PoEffectivePowerModeBalanced;

    Braced[0] = L'{';
    RtlCopyMemory(&Braced[1], Info->Data, 36 * sizeof(WCHAR));
    Braced[37] = L'}';
    Braced[38] = UNICODE_NULL;
    RtlInitUnicodeString(&Text, Braced);
    if (!NT_SUCCESS(RtlGUIDFromString(&Text, &Overlay)))
        return PoEffectivePowerModeBalanced;

    if (IsEqualGUID(&Overlay, &PopEpmBestEfficiency))
        return PoEffectivePowerModeBetterBattery;
    if (IsEqualGUID(&Overlay, &PopEpmPerformance))
        return PoEffectivePowerModeHighPerformance;
    if (IsEqualGUID(&Overlay, &PopEpmBestPerformance))
        return PoEffectivePowerModeMaxPerformance;
    return PoEffectivePowerModeBalanced;
}

/* A plan other than Balanced sets the mode itself; on Balanced, the power mode of the source in use does */
static
PO_EFFECTIVE_POWER_MODE
PopEpmCurrentMode(VOID)
{
    GUID Personality;
    ULONG Source = PoAc, Saver = ENERGY_SAVER_OFF;

    PAGED_CODE();

    if (PopReadPowerSetting(&GUID_ENERGY_SAVER_STATUS, &Saver, sizeof(Saver)) && Saver == ENERGY_SAVER_HIGH_SAVINGS)
        return PoEffectivePowerModeEnergySaverHighSavings;
    if (PopReadPowerSetting(&GUID_ENERGY_SAVER_STATUS, &Saver, sizeof(Saver)) && Saver == ENERGY_SAVER_STANDARD)
        return PoEffectivePowerModeEnergySaverStandard;
    if (!PopReadPowerSetting(&GUID_POWERSCHEME_PERSONALITY, &Personality, sizeof(Personality)))
        return PoEffectivePowerModeBalanced;
    if (IsEqualGUID(&Personality, &GUID_MAX_POWER_SAVINGS))
        return PoEffectivePowerModeBetterBattery;
    if (IsEqualGUID(&Personality, &GUID_MIN_POWER_SAVINGS))
        return PoEffectivePowerModeHighPerformance;
    if (!IsEqualGUID(&Personality, &GUID_TYPICAL_POWER_SAVINGS))
        return PoEffectivePowerModeBalanced;

    (VOID)PopReadPowerSetting(&GUID_ACDC_POWER_SOURCE, &Source, sizeof(Source));
    return PopEpmOverlayMode(Source == PoAc);
}

static
VOID
NTAPI
PopEpmDeliveryWorker(
    _In_ PVOID Context)
{
    PPOP_EPM_REGISTRATION Registration;
    PLIST_ENTRY Entry, Next;
    PO_EFFECTIVE_POWER_MODE Mode;

    UNREFERENCED_PARAMETER(Context);
    PAGED_CODE();

    InterlockedExchange(&PopEpmDeliveryQueued, FALSE);

    KeWaitForSingleObject(&PopEpmMutex, Executive, KernelMode, FALSE, NULL);
    Mode = PopEpmCurrentMode();
    for (Entry = PopEpmRegistrations.Flink; Entry != &PopEpmRegistrations; Entry = Next)
    {
        Next = Entry->Flink;
        Registration = CONTAINING_RECORD(Entry, POP_EPM_REGISTRATION, Link);
        if (Registration->Told == (LONG)Mode)
            continue;
        Registration->Told = (LONG)Mode;
        Registration->Callback(Mode, Registration->Context);
    }
    KeReleaseMutex(&PopEpmMutex, FALSE);
}

static
VOID
PopEpmQueueDelivery(VOID)
{
    if (!InterlockedExchange(&PopEpmDeliveryQueued, TRUE))
        ExQueueWorkItem(&PopEpmDeliveryWorkItem, DelayedWorkQueue);
}

static
NTSTATUS
NTAPI
PopEpmSettingChanged(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(SettingGuid);
    UNREFERENCED_PARAMETER(Value);
    UNREFERENCED_PARAMETER(ValueLength);
    UNREFERENCED_PARAMETER(Context);

    PopEpmQueueDelivery();
    return STATUS_SUCCESS;
}

static
VOID
PopEpmArmKeyWatch(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = ZwNotifyChangeKey(PopEpmKey,
                               NULL,
                               (PIO_APC_ROUTINE)&PopEpmKeyWorkItem,
                               (PVOID)(ULONG_PTR)DelayedWorkQueue,
                               &PopEpmKeyIoStatus,
                               REG_NOTIFY_CHANGE_LAST_SET,
                               FALSE,
                               NULL,
                               0,
                               TRUE);
    if (!NT_SUCCESS(Status))
        DPRINT1("Power mode changes are not watched: 0x%08lx\n", Status);
}

static
VOID
NTAPI
PopEpmKeyChanged(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    PAGED_CODE();

    PopEpmArmKeyWatch();
    PopEpmQueueDelivery();
}

_Requires_lock_held_(PopEpmMutex)
static
VOID
PopEpmStartWatching(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Power\\User\\PowerSchemes");
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    PAGED_CODE();

    if (PopEpmWatching)
        return;
    PopEpmWatching = TRUE;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateKey(&PopEpmKey, KEY_QUERY_VALUE | KEY_NOTIFY, &Attributes, 0, NULL, 0, NULL);
    if (NT_SUCCESS(Status))
        PopEpmArmKeyWatch();
    else
        DPRINT1("The power mode is not readable: 0x%08lx\n", Status);

    (VOID)PoRegisterPowerSettingCallback(NULL, &GUID_POWERSCHEME_PERSONALITY, PopEpmSettingChanged, NULL, &PopEpmPersonalityWatch);
    (VOID)PoRegisterPowerSettingCallback(NULL, &GUID_ACDC_POWER_SOURCE, PopEpmSettingChanged, NULL, &PopEpmSourceWatch);
    (VOID)PoRegisterPowerSettingCallback(NULL, &GUID_ENERGY_SAVER_STATUS, PopEpmSettingChanged, NULL, &PopEpmSaverWatch);
}

NTSTATUS
NTAPI
PoRegisterForEffectivePowerModeNotifications(
    _In_ ULONG Version,
    _In_ PPO_EFFECTIVE_POWER_MODE_CALLBACK Callback,
    _In_opt_ PVOID Context,
    _Outptr_ PO_EPM_HANDLE *RegistrationHandle,
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    PPOP_EPM_REGISTRATION Registration;

    UNREFERENCED_PARAMETER(DeviceObject);
    PAGED_CODE();

    if ((Version < PO_EFFECTIVE_POWER_MODE_V1) || (Version > PO_EFFECTIVE_POWER_MODE_VMAX) ||
        (Callback == NULL) || (RegistrationHandle == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Registration = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Registration), POP_EPM_TAG);
    if (Registration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Registration->Callback = Callback;
    Registration->Context = Context;
    Registration->Told = POP_EPM_NOT_TOLD;

    KeWaitForSingleObject(&PopEpmMutex, Executive, KernelMode, FALSE, NULL);
    PopEpmStartWatching();
    InsertTailList(&PopEpmRegistrations, &Registration->Link);
    KeReleaseMutex(&PopEpmMutex, FALSE);

    *RegistrationHandle = (PO_EPM_HANDLE)Registration;
    PopEpmQueueDelivery();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PoUnregisterFromEffectivePowerModeNotifications(
    _In_ PO_EPM_HANDLE RegistrationHandle)
{
    PPOP_EPM_REGISTRATION Registration = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    KeWaitForSingleObject(&PopEpmMutex, Executive, KernelMode, FALSE, NULL);
    for (Entry = PopEpmRegistrations.Flink; Entry != &PopEpmRegistrations; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, POP_EPM_REGISTRATION, Link) == (PPOP_EPM_REGISTRATION)RegistrationHandle)
        {
            Registration = (PPOP_EPM_REGISTRATION)RegistrationHandle;
            RemoveEntryList(&Registration->Link);
            break;
        }
    }
    KeReleaseMutex(&PopEpmMutex, FALSE);

    if (Registration == NULL)
        return STATUS_INVALID_PARAMETER;
    ExFreePoolWithTag(Registration, POP_EPM_TAG);
    return STATUS_SUCCESS;
}

VOID
NTAPI
PopInitializeEffectivePowerMode(VOID)
{
    InitializeListHead(&PopEpmRegistrations);
    KeInitializeMutex(&PopEpmMutex, 0);
    ExInitializeWorkItem(&PopEpmDeliveryWorkItem, PopEpmDeliveryWorker, NULL);
    ExInitializeWorkItem(&PopEpmKeyWorkItem, PopEpmKeyChanged, NULL);
}
