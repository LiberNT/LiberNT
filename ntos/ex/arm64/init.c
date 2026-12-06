/*
 * PROJECT:         LiberNT Kernel (ARM64)
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Executive initialization helpers for ARM64
 */

#include <ntoskrnl.h>

CODE_SEG("INIT")
VOID
NTAPI
ExArm64PostHalInitSystemPhase0(
    VOID)
{
    /*
     * HAL phase 0 has initialized enough GIC state for direct HAL use, but
     * MM phase 0 still runs on bootstrap page tables. Keep ARM64 IRQL
     * transitions on the DAIF-only path until HAL phase 1 re-enables the
     * timer PPI after MmArmInitSystem completes.
     */
    KiArm64DiscoverNumaTopology(KeLoaderBlock);
    KiArm64InitializeBranchPredictorHardening();
}

CODE_SEG("INIT")
VOID
NTAPI
ExArm64PostHalInitSystemPhase1(
    VOID)
{
    KIRQL CurrentIrql;
    PKPROCESS Process;

    KeReenableTimerInterrupt();

    /* HAL has moved interrupt MMIO to kernel VAs; retire its low aliases. */
    MiArm64UnmapEarlyDeviceAliases(KeLoaderBlock);

    /* The bootstrap identity map in TTBR0 goes with them: walk the process root, as the other processors do */
    Process = &PsGetCurrentProcess()->Pcb;
    KiArm64WriteUserTtbr(KPROCESS_DTB0(Process) & ARM64_PTE_ADDR_MASK,
                         KiArm64KernelTtbrBase(KPROCESS_DTB0(Process)),
                         0,
                         TRUE);

    /*
     * From this point the MM bootstrap mappings are in place and the timer
     * PPI has been re-enabled, so IRQL transitions may use HAL's GIC PMR path.
     * HAL phase 1 ran while KiHalInitialized was FALSE; its HIGH_LEVEL sections
     * therefore lowered through the DAIF-only bootstrap path and can leave
     * DAIF.I set. Open the normal interrupt window explicitly here.
     */
    CurrentIrql = KeGetCurrentIrql();
    KiHalInitialized = TRUE;
    HalSetGicPriorityMask(CurrentIrql);
    ARM64_DSB(SY);

    if (CurrentIrql < HIGH_LEVEL)
    {
        ARM64_DAIFCLR(0xb);
        ARM64_ISB();
    }
    else
    {
        ARM64_ISB();
    }
}
