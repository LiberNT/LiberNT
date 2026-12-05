/*
 * PROJECT:     LiberNT HAL extensions
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     BCM2835 power-management watchdog restart
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <arc/arc.h>
#include "../lib/halextlib.h"
#include "bcm2837.h"

#define NDEBUG
#include <debug.h>

#define BCM2835_PM_PASSWORD                 0x5a000000
#define BCM2835_PM_PASSWORD_MASK            0xff000000
#define BCM2835_PM_RSTC                     0x1c
#define BCM2835_PM_WDOG                     0x24
#define BCM2835_PM_RSTC_WRCFG_MASK          0x00000030
#define BCM2835_PM_RSTC_WRCFG_FULL_RESET    0x00000020
#define BCM2835_PM_WDOG_RESET_TICKS         10

static ULONGLONG Bcm2837WdtPhysical;
static ULONGLONG Bcm2837WdtBase;

static
VOID
Bcm2837WdtRestart(VOID)
{
    ULONG Rstc;
    ULONG Spin;

    if (!Bcm2837WdtBase)
        return;

    *HalpMmio((ULONG_PTR)Bcm2837WdtBase, BCM2835_PM_WDOG) = BCM2835_PM_PASSWORD | BCM2835_PM_WDOG_RESET_TICKS;
    Rstc = *HalpMmio((ULONG_PTR)Bcm2837WdtBase, BCM2835_PM_RSTC);
    Rstc &= ~(BCM2835_PM_PASSWORD_MASK | BCM2835_PM_RSTC_WRCFG_MASK);
    *HalpMmio((ULONG_PTR)Bcm2837WdtBase, BCM2835_PM_RSTC) =
        BCM2835_PM_PASSWORD | Rstc | BCM2835_PM_RSTC_WRCFG_FULL_RESET;
    for (Spin = 0; Spin < 50; Spin++)
        KeStallExecutionProcessor(1000);
}

static const HAL_ARM64_SYSTEM_RESET Bcm2837WdtSystemReset =
{
    "BCM2835 PM watchdog",
    Bcm2837WdtRestart,
};

VOID
Bcm2837WdtProbe(
    _In_ PFDT Fdt)
{
    static const PCSTR Compatibles[] = { "brcm,bcm2835-pm-wdt", "brcm,bcm2835-pm" };
    ULONGLONG Base, Length;
    ULONG Node, Parent, Match;

    ASSERT(Fdt != NULL);

    if (!HalpArm64FindDeviceTreeNode(Fdt, Compatibles, RTL_NUMBER_OF(Compatibles), &Node, &Parent, &Match) ||
        !FdtReadReg(Fdt, Node, Parent, 0, &Base, &Length) ||
        Length < BCM2835_PM_WDOG + sizeof(ULONG) ||
        !FdtTranslateAddress(Fdt, Parent, &Base))
    {
        DPRINT1("[BCM2837] no PM watchdog in the device tree, restart will halt\n");
        return;
    }
    Bcm2837WdtPhysical = Base;
    Bcm2837WdtBase = Base;
    HalpArm64RegisterSystemReset(&Bcm2837WdtSystemReset);
}

VOID
Bcm2837WdtPhase1MapRuntimeMmio(VOID)
{
    PHYSICAL_ADDRESS Physical;
    PVOID Mapped;

    if (!Bcm2837WdtPhysical)
        return;
    Physical.QuadPart = (LONGLONG)Bcm2837WdtPhysical;
    Mapped = MmMapIoSpace(Physical, BCM2835_PM_WDOG + sizeof(ULONG), MmNonCached);
    if (!Mapped)
    {
        DPRINT1("[BCM2837] cannot map the PM watchdog at %I64x, restart will halt\n", Bcm2837WdtPhysical);
        Bcm2837WdtBase = 0;
        return;
    }
    Bcm2837WdtBase = (ULONGLONG)(ULONG_PTR)Mapped;
}
