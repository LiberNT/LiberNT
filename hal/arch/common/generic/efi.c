/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI runtime variable services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/extypes.h>
#include <ndk/halfuncs.h>
#include "../include/halefi.h"

#define NDEBUG
#include <debug.h>

#define HALP_EFI_ERROR(Code)        (((ULONG_PTR)1 << (sizeof(ULONG_PTR) * 8 - 1)) | (Code))
#define HALP_EFI_SUCCESS            0
#define HALP_EFI_INVALID_PARAMETER  HALP_EFI_ERROR(2)
#define HALP_EFI_UNSUPPORTED        HALP_EFI_ERROR(3)
#define HALP_EFI_BUFFER_TOO_SMALL   HALP_EFI_ERROR(5)
#define HALP_EFI_OUT_OF_RESOURCES   HALP_EFI_ERROR(9)
#define HALP_EFI_NOT_FOUND          HALP_EFI_ERROR(14)

#define HALP_EFI_UNSPECIFIED_TIMEZONE 0x07FF

typedef struct _HALP_EFI_TIME
{
    USHORT Year;
    UCHAR Month;
    UCHAR Day;
    UCHAR Hour;
    UCHAR Minute;
    UCHAR Second;
    UCHAR Pad1;
    ULONG Nanosecond;
    SHORT TimeZone;
    UCHAR Daylight;
    UCHAR Pad2;
} HALP_EFI_TIME, *PHALP_EFI_TIME;

C_ASSERT(sizeof(HALP_EFI_TIME) == 16);

static VIRTUAL_EFI_RUNTIME_SERVICES HalpEfiRuntimeServices;
static KGUARDED_MUTEX HalpEfiRuntimeLock;
static KSPIN_LOCK HalpEfiTimeLock;
static BOOLEAN HalpEfiFirmwareResources;
static LONG HalpEfiRuntimeFaulted;

VOID
NTAPI
HalpInitializeEfiRuntime(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PVIRTUAL_EFI_RUNTIME_SERVICES Services;
    PLIST_ENTRY Resources;

    KeInitializeGuardedMutex(&HalpEfiRuntimeLock);
    KeInitializeSpinLock(&HalpEfiTimeLock);

    if (!LoaderBlock->FirmwareInformation.FirmwareTypeEfi)
        return;

    Services = LoaderBlock->FirmwareInformation.u.EfiInformation.VirtualEfiRuntimeServices;
    if (Services)
        HalpEfiRuntimeServices = *Services;

    Resources = &LoaderBlock->FirmwareInformation.u.EfiInformation.FirmwareResourceList;
    HalpEfiFirmwareResources = Resources->Flink && !IsListEmpty(Resources);
}

BOOLEAN
NTAPI
HalpEfiHasFirmwareResources(VOID)
{
    return HalpEfiFirmwareResources;
}

static
BOOLEAN
HalpEfiCall(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status)
{
    ASSERT(Service != NULL);

    if (ReadAcquire(&HalpEfiRuntimeFaulted) != 0)
        return FALSE;

    if (HalpArchCallEfiRuntime(Service, Arguments, Status))
        return TRUE;

    if (InterlockedExchange(&HalpEfiRuntimeFaulted, 1) == 0)
        DPRINT1("UEFI runtime service %p faulted; runtime services are disabled\n", Service);
    return FALSE;
}

static
NTSTATUS
HalpEfiStatusToNtStatus(
    _In_ ULONG_PTR Status)
{
    switch (Status)
    {
        case HALP_EFI_SUCCESS:
            return STATUS_SUCCESS;
        case HALP_EFI_BUFFER_TOO_SMALL:
            return STATUS_BUFFER_TOO_SMALL;
        case HALP_EFI_NOT_FOUND:
            return STATUS_VARIABLE_NOT_FOUND;
        case HALP_EFI_INVALID_PARAMETER:
            return STATUS_INVALID_PARAMETER;
        case HALP_EFI_OUT_OF_RESOURCES:
            return STATUS_INSUFFICIENT_RESOURCES;
        case HALP_EFI_UNSUPPORTED:
            return STATUS_NOT_IMPLEMENTED;
        default:
            return STATUS_UNSUCCESSFUL;
    }
}

NTSTATUS
NTAPI
HalGetEnvironmentVariableEx(
    _In_ PWSTR VariableName,
    _In_ LPCGUID VendorGuid,
    _Out_writes_bytes_opt_(*ValueLength) PVOID Value,
    _Inout_ PULONG ValueLength,
    _Out_opt_ PULONG Attributes)
{
    PVOID GetVariable = (PVOID)HalpEfiRuntimeServices.GetVariable;
    ULONG_PTR Arguments[HALP_EFI_ARGUMENTS];
    ULONG_PTR DataSize;
    ULONG_PTR Status;
    ULONG EfiAttributes = 0;
    BOOLEAN Returned;

    PAGED_CODE();

    if (!GetVariable)
        return STATUS_NOT_IMPLEMENTED;

    if (!VariableName || !VendorGuid || !ValueLength)
        return STATUS_INVALID_PARAMETER;

    DataSize = Value ? *ValueLength : 0;

    Arguments[0] = (ULONG_PTR)VariableName;
    Arguments[1] = (ULONG_PTR)VendorGuid;
    Arguments[2] = (ULONG_PTR)&EfiAttributes;
    Arguments[3] = (ULONG_PTR)&DataSize;
    Arguments[4] = (ULONG_PTR)Value;

    KeAcquireGuardedMutex(&HalpEfiRuntimeLock);
    Returned = HalpEfiCall(GetVariable, Arguments, &Status);
    KeReleaseGuardedMutex(&HalpEfiRuntimeLock);

    if (!Returned)
        return STATUS_UNSUCCESSFUL;

    if (Status == HALP_EFI_SUCCESS || Status == HALP_EFI_BUFFER_TOO_SMALL)
    {
        if (DataSize > MAXULONG)
            return STATUS_UNSUCCESSFUL;

        *ValueLength = (ULONG)DataSize;
        if (Status == HALP_EFI_SUCCESS && Attributes)
            *Attributes = EfiAttributes;
    }

    return HalpEfiStatusToNtStatus(Status);
}

NTSTATUS
NTAPI
HalSetEnvironmentVariableEx(
    _In_ PWSTR VariableName,
    _In_ LPCGUID VendorGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _In_ ULONG Attributes)
{
    PVOID SetVariable = (PVOID)HalpEfiRuntimeServices.SetVariable;
    ULONG_PTR Arguments[HALP_EFI_ARGUMENTS];
    ULONG_PTR Status;
    BOOLEAN Returned;

    PAGED_CODE();

    if (!SetVariable)
        return STATUS_NOT_IMPLEMENTED;

    if (!VariableName || !VendorGuid || (!Value && ValueLength))
        return STATUS_INVALID_PARAMETER;

    Attributes |= VARIABLE_ATTRIBUTE_BOOTSERVICE_ACCESS | VARIABLE_ATTRIBUTE_RUNTIME_ACCESS;

    Arguments[0] = (ULONG_PTR)VariableName;
    Arguments[1] = (ULONG_PTR)VendorGuid;
    Arguments[2] = Attributes;
    Arguments[3] = ValueLength;
    Arguments[4] = (ULONG_PTR)Value;

    KeAcquireGuardedMutex(&HalpEfiRuntimeLock);
    Returned = HalpEfiCall(SetVariable, Arguments, &Status);
    KeReleaseGuardedMutex(&HalpEfiRuntimeLock);

    if (!Returned)
        return STATUS_UNSUCCESSFUL;

    return HalpEfiStatusToNtStatus(Status);
}

NTSTATUS
NTAPI
HalpEfiQueryTime(
    _Out_ PTIME_FIELDS TimeFields)
{
    PVOID GetTime = (PVOID)HalpEfiRuntimeServices.GetTime;
    ULONG_PTR Arguments[HALP_EFI_ARGUMENTS] = { 0 };
    HALP_EFI_TIME Time;
    ULONG_PTR Status;
    KIRQL OldIrql;
    BOOLEAN Returned;

    if (!GetTime)
        return STATUS_NOT_IMPLEMENTED;

    RtlZeroMemory(&Time, sizeof(Time));
    Arguments[0] = (ULONG_PTR)&Time;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&HalpEfiTimeLock);
    Returned = HalpEfiCall(GetTime, Arguments, &Status);
    KeReleaseSpinLockFromDpcLevel(&HalpEfiTimeLock);
    KeLowerIrql(OldIrql);

    if (!Returned)
        return STATUS_UNSUCCESSFUL;

    if (Status != HALP_EFI_SUCCESS)
        return HalpEfiStatusToNtStatus(Status);

    if (Time.Year < 1900 || Time.Month < 1 || Time.Month > 12 || Time.Day < 1 || Time.Day > 31 ||
        Time.Hour > 23 || Time.Minute > 59 || Time.Second > 59)
    {
        return STATUS_UNSUCCESSFUL;
    }

    TimeFields->Year = (CSHORT)Time.Year;
    TimeFields->Month = Time.Month;
    TimeFields->Day = Time.Day;
    TimeFields->Hour = Time.Hour;
    TimeFields->Minute = Time.Minute;
    TimeFields->Second = Time.Second;
    TimeFields->Milliseconds = (CSHORT)(Time.Nanosecond / 1000000);
    TimeFields->Weekday = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalpEfiSetTime(
    _In_ PTIME_FIELDS TimeFields)
{
    PVOID SetTime = (PVOID)HalpEfiRuntimeServices.SetTime;
    ULONG_PTR Arguments[HALP_EFI_ARGUMENTS] = { 0 };
    HALP_EFI_TIME Time;
    ULONG_PTR Status;
    KIRQL OldIrql;
    BOOLEAN Returned;

    if (!SetTime)
        return STATUS_NOT_IMPLEMENTED;

    RtlZeroMemory(&Time, sizeof(Time));
    Time.Year = (USHORT)TimeFields->Year;
    Time.Month = (UCHAR)TimeFields->Month;
    Time.Day = (UCHAR)TimeFields->Day;
    Time.Hour = (UCHAR)TimeFields->Hour;
    Time.Minute = (UCHAR)TimeFields->Minute;
    Time.Second = (UCHAR)TimeFields->Second;
    Time.Nanosecond = (ULONG)TimeFields->Milliseconds * 1000000;
    Time.TimeZone = HALP_EFI_UNSPECIFIED_TIMEZONE;

    Arguments[0] = (ULONG_PTR)&Time;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&HalpEfiTimeLock);
    Returned = HalpEfiCall(SetTime, Arguments, &Status);
    KeReleaseSpinLockFromDpcLevel(&HalpEfiTimeLock);
    KeLowerIrql(OldIrql);

    if (!Returned)
        return STATUS_UNSUCCESSFUL;

    return HalpEfiStatusToNtStatus(Status);
}

VOID
NTAPI
HalpEfiResetSystem(
    _In_ ULONG ResetType)
{
    PVOID ResetSystem = (PVOID)HalpEfiRuntimeServices.ResetSystem;
    ULONG_PTR Arguments[HALP_EFI_ARGUMENTS] = { 0 };
    ULONG_PTR Status;

    ASSERT(ResetType == HALP_EFI_RESET_COLD || ResetType == HALP_EFI_RESET_SHUTDOWN);

    if (!ResetSystem)
        return;

    Arguments[0] = ResetType;
    Arguments[1] = HALP_EFI_SUCCESS;

    /* Tried even after another service faulted: this is the last call, and a fault only leaves the caller to halt. */
    if (!HalpArchCallEfiRuntime(ResetSystem, Arguments, &Status))
        DPRINT1("UEFI ResetSystem(%lu) faulted\n", ResetType);
}
