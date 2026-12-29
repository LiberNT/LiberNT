/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 constant frequency counter and processor delays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/ldrtypes.h>
#include <ndk/halfuncs.h>
#include <Uefi.h>
#include <mm/arch/loongarch64/bootmap.h>

extern const UCHAR __ImageBase;
static const UCHAR *volatile HalpImageBase = &__ImageBase;
static ULONG64 HalpFrequency;
static EFI_GET_TIME HalpGetTime;

static ULONG
HalpCpuConfig(ULONG Index)
{
    ULONG Result;

    __asm__ volatile ("cpucfg %0, %1" : "=r"(Result) : "r"(Index));
    return Result;
}

static ULONG64
HalpCounter(VOID)
{
    ULONG64 Value;

    __asm__ volatile ("rdtime.d %0, $zero" : "=r"(Value) : : "memory");
    return Value;
}

BOOLEAN
NTAPI
HalInitSystem(ULONG BootPhase, PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLIST_ENTRY Head, Link;
    PEFI_FIRMWARE_INFORMATION Firmware;
    ULONG Ratio, Clock, Multiplier, Divisor;

    ASSERT(LoaderBlock != NULL);
    if (!LoaderBlock || BootPhase != 0 || HalpFrequency)
        return FALSE;

    Head = &LoaderBlock->LoadOrderListHead;
    Link = Head->Flink;
    if (Link == Head || Link->Flink == Head || HalpImageBase != &__ImageBase ||
        CONTAINING_RECORD(Link->Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks)->DllBase != HalpImageBase)
    {
        return FALSE;
    }

    if (!(HalpCpuConfig(2) & (1UL << 14)))
        return FALSE;

    Clock = HalpCpuConfig(4);
    Ratio = HalpCpuConfig(5);
    Multiplier = Ratio & 0xFFFF;
    Divisor = Ratio >> 16;
    if (!Clock || !Multiplier || !Divisor)
        return FALSE;

    HalpFrequency = (ULONG64)Clock * Multiplier / Divisor;
    if (!HalpFrequency)
        return FALSE;

    Firmware = &LoaderBlock->FirmwareInformation.u.EfiInformation;
    if (LoaderBlock->FirmwareInformation.FirmwareTypeEfi && !Firmware->SetVirtualAddressMapStatus &&
        !Firmware->MissedMappingsCount && Firmware->VirtualEfiRuntimeServices &&
        Firmware->VirtualEfiRuntimeServices->GetTime >= MI_LA_KERNEL_BASE)
    {
        HalpGetTime = (EFI_GET_TIME)Firmware->VirtualEfiRuntimeServices->GetTime;
    }
    else
    {
        DbgPrint("HAL: EFI runtime map status %lx missed %lu services %p\r\n",
                 Firmware->SetVirtualAddressMapStatus,
                 Firmware->MissedMappingsCount,
                 Firmware->VirtualEfiRuntimeServices);
    }

    return TRUE;
}

LARGE_INTEGER
NTAPI
KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;

    ASSERT(HalpFrequency != 0);
    if (PerformanceFrequency)
        PerformanceFrequency->QuadPart = HalpFrequency;
    Counter.QuadPart = HalpCounter();
    return Counter;
}

VOID
NTAPI
KeStallExecutionProcessor(ULONG Microseconds)
{
    ULONG64 Start, Ticks;

    ASSERT(HalpFrequency != 0);
    if (!Microseconds)
        return;

    Start = HalpCounter();
    Ticks = (HalpFrequency / 1000000) * Microseconds +
            ((HalpFrequency % 1000000) * Microseconds + 999999) / 1000000;
    while (HalpCounter() - Start < Ticks)
        YieldProcessor();
}

BOOLEAN
NTAPI
HalQueryRealTimeClock(PTIME_FIELDS RtcTime)
{
    EFI_TIME Time;
    EFI_STATUS Status;
    TIME_FIELDS Fields = {0};
    LARGE_INTEGER Value;

    ASSERT(RtcTime != NULL);
    if (!HalpGetTime)
        return FALSE;

    Status = HalpGetTime(&Time, NULL);
    if (EFI_ERROR(Status) || Time.Year < 1900 || Time.Year > 9999 || Time.Month < 1 || Time.Month > 12 ||
        !Time.Day || Time.Day > 31 || Time.Hour > 23 || Time.Minute > 59 || Time.Second > 59 ||
        Time.Nanosecond > 999999999)
    {
        return FALSE;
    }

    Fields.Year = Time.Year;
    Fields.Month = Time.Month;
    Fields.Day = Time.Day;
    Fields.Hour = Time.Hour;
    Fields.Minute = Time.Minute;
    Fields.Second = Time.Second;
    Fields.Milliseconds = (CSHORT)(Time.Nanosecond / 1000000);
    if (!RtlTimeFieldsToTime(&Fields, &Value))
        return FALSE;
    RtlTimeToTimeFields(&Value, RtcTime);
    return TRUE;
}
