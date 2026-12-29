/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     HAL initialization phases and processor bring-up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/halfuncs.h>
#include <ndk/kefuncs.h>
#include "halp.h"
#include <halefi.h>

volatile ULONG HalpLaInitializationPhase;
volatile LA_HAL_FAILURE HalpLaInitializationFailure;

BOOLEAN
NTAPI
HalInitSystem(
    _In_ ULONG BootPhase,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    LA_HAL_FAILURE Failure;

    if (BootPhase == 0 && KeGetCurrentProcessorNumber() != 0)
        return HalpLaInitializationPhase != 0;

    if (BootPhase == 1)
    {
        if (HalpLaInitializationPhase != 1)
        {
            HalpLaInitializationFailure = LaHalInvalidBootPhase;
            return FALSE;
        }
        if (LoaderBlock)
            HalpLaInitializeAcpi(LoaderBlock);
        HalpLaInitializeInterrupts();
        HalInitPnpDriver = HaliInitPnpDriver;
        HalGetDmaAdapter = HalpLaGetDmaAdapter;
        HalpLaStartClock();
        KiLaSetInterruptEnabled(LA_HAL_INT_TI, TRUE);
        HalpLaEnableIpi();
        HalpLaInitializationPhase = 2;
        return TRUE;
    }

    if (BootPhase != 0 || HalpLaInitializationPhase != 0 || !LoaderBlock)
    {
        HalpLaInitializationFailure = LaHalInvalidBootPhase;
        return FALSE;
    }

    Failure = HalpLaInitializeClock();
    if (Failure != LaHalNoFailure)
    {
        HalpLaInitializationFailure = Failure;
        return FALSE;
    }
    HalpInitializeEfiRuntime(LoaderBlock);
    if (HalpLaPciDmaCoherent())
        KeSetDmaIoCoherency(1);
    KeSetTimeIncrement(LA_HAL_MAXIMUM_INCREMENT, LA_HAL_MINIMUM_INCREMENT);
    HalpLaInitializationPhase = 1;
    return TRUE;
}

VOID
NTAPI
HalInitializeProcessor(
    _In_ ULONG ProcessorNumber,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);
    if (ProcessorNumber == 0)
        return;
    HalpLaStartClock();
    KiLaSetInterruptEnabled(LA_HAL_INT_TI, TRUE);
    HalpLaEnableIpi();
}

BOOLEAN
NTAPI
HalAllProcessorsStarted(VOID)
{
    return TRUE;
}

static
VOID
HalpLaSetInterrupts(_In_ BOOLEAN Enable)
{
    ULONG_PTR Value = Enable ? 4 : 0;

    __asm__ __volatile__("csrxchg %0, %1, 0x0" : "+r"(Value) : "r"((ULONG_PTR)4) : "memory");
}

VOID
NTAPI
HalProcessorIdle(VOID)
{
    HalpLaSetInterrupts(TRUE);
    __asm__ __volatile__("idle 0" ::: "memory");
}

NTSTATUS
NTAPI
HalGetProcessorIdByNtNumber(
    _In_ ULONG ProcessorNumber,
    _Out_ PULONG ProcessorId)
{
    ULONG CpuId;

    if (!ProcessorId)
        return STATUS_INVALID_PARAMETER;
    if (ProcessorNumber != KeGetCurrentProcessorNumber())
        return HalpLaQueryProcessorCore(ProcessorNumber, ProcessorId) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    __asm__ __volatile__("csrrd %0, 0x20" : "=r"(CpuId));
    *ProcessorId = CpuId & 0x1FF;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
HalpArchCallEfiRuntime(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status)
{
    PHALP_EFI_RUNTIME_SERVICE Call = (PHALP_EFI_RUNTIME_SERVICE)Service;

    C_ASSERT(HALP_EFI_ARGUMENTS == 5);
    ASSERT(Call != NULL);
    ASSERT(Arguments != NULL);
    ASSERT(Status != NULL);
    *Status = Call(Arguments[0], Arguments[1], Arguments[2], Arguments[3], Arguments[4]);
    return TRUE;
}

VOID
NTAPI
HalReturnToFirmware(_In_ FIRMWARE_REENTRY Action)
{
    switch (Action)
    {
        case HalPowerDownRoutine:
            HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
            break;
        case HalRestartRoutine:
        case HalRebootRoutine:
            HalpEfiResetSystem(HALP_EFI_RESET_COLD);
            break;
        default:
            break;
    }

    HalpLaSetInterrupts(FALSE);
    for (;;)
        __asm__ __volatile__("idle 0" ::: "memory");
}

VOID
NTAPI
HalCalibratePerformanceCounter(
    _In_ volatile PLONG Count,
    _In_ ULONGLONG NewCount)
{
    UNREFERENCED_PARAMETER(NewCount);
    InterlockedDecrement(Count);
    while (*Count)
        YieldProcessor();
}

BOOLEAN
NTAPI
HalQueryRealTimeClock(_Out_ PTIME_FIELDS RtcTime)
{
    return RtcTime && NT_SUCCESS(HalpEfiQueryTime(RtcTime));
}

BOOLEAN
NTAPI
HalSetRealTimeClock(_In_ PTIME_FIELDS RtcTime)
{
    return RtcTime && NT_SUCCESS(HalpEfiSetTime(RtcTime));
}
