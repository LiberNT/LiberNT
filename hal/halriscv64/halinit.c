/*
 * PROJECT:     LiberNT RISC-V HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     Bootstrap HAL initialization
 */

#include <ntifs.h>
#include <arc/arc.h>
#include "halp.h"
#include "../arch/common/include/halefi.h"

typedef enum _RISCV_HAL_INITIALIZATION_FAILURE
{
    RiscvHalNoFailure = 0,
    RiscvHalInvalidBootPhase,
    RiscvHalInvalidLoaderContract,
    RiscvHalInvalidDeviceTree,
    RiscvHalSbiUnavailable,
    RiscvHalPciMappingFailed,
    RiscvHalPlicMappingFailed,
    RiscvHalRtcMappingFailed,
    RiscvHalExternalCacheMappingFailed
} RISCV_HAL_INITIALIZATION_FAILURE;

volatile ULONG HalpRiscvInitializationPhase;
volatile ULONG HalpRiscvInitializationFailure;
ULONG64 HalpRiscvTimebaseFrequency;
const VOID *HalpRiscvDeviceTree;
SIZE_T HalpRiscvDeviceTreeSize;
ULONG64 HalpRiscvBootCounter;
ULONG HalpRiscvCurrentTimeIncrement = RISCV_HAL_MAXIMUM_INCREMENT;

VOID NTAPI KeSetTimeIncrement(ULONG MaximumIncrement, ULONG MinimumIncrement);

BOOLEAN
NTAPI
HalInitSystem(
    _In_ ULONG BootPhase,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PRISCV64_LOADER_BLOCK RiscvBlock;

    if (BootPhase == 0 && KeGetCurrentProcessorNumber() != 0)
        return HalpRiscvInitializationPhase == 1 || HalpRiscvInitializationPhase == 2;

    if (BootPhase == 1)
    {
        if (KeGetCurrentProcessorNumber() != 0)
            return HalpRiscvInitializationPhase == 2;
        if (HalpRiscvInitializationPhase != 1)
        {
            HalpRiscvInitializationFailure = RiscvHalInvalidBootPhase;
            return FALSE;
        }

        if (!HalpRiscvMapPciConfig())
        {
            HalpRiscvInitializationFailure = RiscvHalPciMappingFailed;
            return FALSE;
        }
        if (!HalpRiscvMapRtc())
        {
            HalpRiscvInitializationFailure = RiscvHalRtcMappingFailed;
            return FALSE;
        }
        if (!HalpRiscvMapPlic())
        {
            HalpRiscvInitializationFailure = RiscvHalPlicMappingFailed;
            return FALSE;
        }
        if (!HalpRiscvMapExternalCache())
        {
            HalpRiscvInitializationFailure = RiscvHalExternalCacheMappingFailed;
            return FALSE;
        }

        /* Arm the first deadline, then unmask STIE through the kernel's
         * IRQL-owned `sie` model. Only then enable supervisor interrupts
         * globally: the phase-1 thread inherited SIE clear from the idle
         * loop, which unmasks around wfi only once a source is enabled.
         * Requests already recorded in Pcr->SoftwareInterrupts (DPCs
         * queued during phase 0/1) are taken as soon as SIE is set. */
        HalpRiscvStartClock();
        KiRiscvSetInterruptEnabled(RISCV_HAL_SIE_STIE | RISCV_HAL_SIE_SSIE, TRUE);
        HalpRiscvEnableProfileInterrupt();
        HalpRiscvInitializationPhase = 2;
        __asm__ __volatile__("csrsi sstatus, 2" ::: "memory");
        return TRUE;
    }
    if ((BootPhase != 0) || (HalpRiscvInitializationPhase != 0))
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidBootPhase;
        return FALSE;
    }
    if (LoaderBlock == NULL)
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidLoaderContract;
        return FALSE;
    }

    HalpInitializeEfiRuntime(LoaderBlock);

    RiscvBlock = &LoaderBlock->u.Riscv64;
    if ((RiscvBlock->Version != RISCV64_LOADER_BLOCK_VERSION) ||
        (RiscvBlock->Size != sizeof(*RiscvBlock)) ||
        ((RiscvBlock->Flags & RISCV64_LOADER_REQUIRED_FLAGS) !=
         RISCV64_LOADER_REQUIRED_FLAGS) ||
        (RiscvBlock->Flags &
         ~(RISCV64_LOADER_REQUIRED_FLAGS | RISCV64_LOADER_OPTIONAL_FLAGS)) ||
        (RiscvBlock->DeviceTree == 0) ||
        (RiscvBlock->DeviceTreeSize > MAXULONG))
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidLoaderContract;
        return FALSE;
    }

    if (!HalpRiscvReadTimebaseFrequency(
            (const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree,
            (SIZE_T)RiscvBlock->DeviceTreeSize,
            &HalpRiscvTimebaseFrequency))
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidDeviceTree;
        return FALSE;
    }
    if (!HalpRiscvInitializePlic((const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree,
                                 (SIZE_T)RiscvBlock->DeviceTreeSize,
                                 RiscvBlock->BootHartId))
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidDeviceTree;
        return FALSE;
    }
    if (!HalpRiscvInitializeRtc((const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree,
                                (SIZE_T)RiscvBlock->DeviceTreeSize) ||
        !HalpRiscvInitializePci((const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree, (SIZE_T)RiscvBlock->DeviceTreeSize))
    {
        HalpRiscvInitializationFailure = RiscvHalInvalidDeviceTree;
        return FALSE;
    }
    HalpRiscvInitializeExternalCache((const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree,
                                     (SIZE_T)RiscvBlock->DeviceTreeSize);
    if (HalpRiscvPciDmaCoherent())
        KeSetDmaIoCoherency(1);
    HalpRiscvDeviceTree = (const VOID *)(ULONG_PTR)RiscvBlock->DeviceTree;
    HalpRiscvDeviceTreeSize = (SIZE_T)RiscvBlock->DeviceTreeSize;
    HalInitPnpDriver = HaliInitPnpDriver;
    HalpRiscvInitializeDma(LoaderBlock);
    if (!HalpRiscvInitializeSbi() || !HalpRiscvDiscoverHarts(LoaderBlock))
    {
        HalpRiscvInitializationFailure = RiscvHalSbiUnavailable;
        return FALSE;
    }

    /* Reading time is part of the selected supervisor platform contract. An
     * unavailable CSR traps instead of silently substituting an invented QPC. */
    HalpRiscvInitializeProfile();
    HalpRiscvRegisterProfileInformation();
    HalpSecondaryInitializeDispatch();

    HalpRiscvBootCounter = HalpRiscvReadTime();
    HalpRiscvInitializationFailure = RiscvHalNoFailure;
    HalpRiscvInitializationPhase = 1;

    /* The kernel sizes its quantum from the performance counter frequency. */
    KeSetTimeIncrement(RISCV_HAL_MAXIMUM_INCREMENT,
                       RISCV_HAL_MINIMUM_INCREMENT);
    return TRUE;
}

BOOLEAN
NTAPI
HalpArchCallEfiRuntime(
    _In_ PVOID Service,
    _In_reads_(HALP_EFI_ARGUMENTS) const ULONG_PTR *Arguments,
    _Out_ PULONG_PTR Status)
{
    *Status = ((PHALP_EFI_RUNTIME_SERVICE)Service)(Arguments[0], Arguments[1], Arguments[2], Arguments[3], Arguments[4]);
    return TRUE;
}
