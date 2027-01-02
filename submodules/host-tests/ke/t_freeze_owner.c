/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Only the processor that holds a freeze nests it; the next owner starts from a clean state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ke/freezecpu.c"
#include <hostrt.h>
#include <setjmp.h>

enum { RUNNING, FREEZING, FROZEN, THAWING };

static VOID NTAPI Halted(VOID);
#pragma push_macro("HalHaltSystem")
#undef HalHaltSystem
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable = { .HalHaltSystem = Halted };
#pragma pop_macro("HalHaltSystem")

/* One thread plays both processors: each has its own control region, level and interrupt flag */
static KIPCR Pcr[2];
static KIRQL Irql[2];
static BOOLEAN Interrupts[2];
static ULONG Current;
static PKPRCB ArchOwner;
static ULONG Freezes, Thaws, Debugs;
static int Others;
static BOOLEAN TimeFrozen, NoArchOwner, DebugWhileFreezing, DebugWhileThawing, ArriveDuringThaw, ArrivedDuringThaw;
static sigjmp_buf WaitForOwner;

static VOID Play(ULONG Cpu)
{
    Irql[Current] = (KIRQL)HostIrql;
    Current = Cpu;
    HostUseProcessorBlock(&Pcr[Cpu]);
    HostIrql = Irql[Cpu];
}

static VOID SetCpu(ULONG Cpu, KIRQL Level, BOOLEAN Enabled)
{
    if (Cpu == Current)
        HostIrql = Level;
    Irql[Cpu] = Level;
    Interrupts[Cpu] = Enabled;
}

static KIRQL CpuIrql(ULONG Cpu)
{
    return (Cpu == Current) ? (KIRQL)HostIrql : Irql[Cpu];
}

#ifdef _M_ARM64
LONG64 _ReadStatusReg(int Register) { HOST_CHECK(Register == ARM64_SR_DAIF); return Interrupts[Current] ? 0 : ARM64_PSTATE_IRQ_MASK; }
VOID __emit(unsigned int Instruction)
{
    HOST_CHECK(Instruction == ARM64_OP_MSR_DAIFSET(2) || Instruction == ARM64_OP_MSR_DAIFCLR(2));
    Interrupts[Current] = Instruction == ARM64_OP_MSR_DAIFCLR(2);
}
#endif
unsigned __int64 __readeflags(void) { return Interrupts[Current] ? EFLAGS_INTERRUPT_MASK : 0; }
VOID _disable(VOID) { Interrupts[Current] = FALSE; }
VOID _enable(VOID) { Interrupts[Current] = TRUE; }

static VOID NTAPI Halted(VOID)
{
    HOST_CHECK_MSG(FALSE, "processor %u halted", Current);
    abort();
}

VOID KiFreezeInterruptTime(VOID) { TimeFrozen = TRUE; }
VOID KiThawInterruptTime(VOID) { TimeFrozen = FALSE; }
BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb) { (void)Prcb; return FALSE; }

/* The architecture layer answers for the owner it keeps; some keep none */
BOOLEAN NTAPI KxIsFreezeOwner(PKPRCB Prcb) { return !NoArchOwner && ArchOwner == Prcb; }

/* A breakpoint or a failed assertion on the owner enters the debugger again, which freezes and thaws in turn */
static VOID DebugException(VOID)
{
    BOOLEAN Inner = KeFreezeExecution(NULL, NULL);

    Debugs++;
    HOST_CHECK(Inner == FALSE && KeGetCurrentIrql() == HIGH_LEVEL && ArchOwner == KeGetCurrentPrcb());
    KeThawExecution(Inner);
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && !Interrupts[Current]);
}

/* The owner is taken first and let go last, and the owner coming back comes straight back out; anyone else waits
   there until the owner lets the machine go */
VOID NTAPI KxFreezeExecution(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && !Interrupts[Current]);
    if (NoArchOwner)
    {
        Freezes++;
        return;
    }
    if (ArchOwner == KeGetCurrentPrcb())
        return;
    if (ArchOwner != NULL)
        siglongjmp(WaitForOwner, 1);
    ArchOwner = KeGetCurrentPrcb();
    Freezes++;
    HOST_CHECK(Others == RUNNING);
    Others = FREEZING;
    if (DebugWhileFreezing)
    {
        DebugWhileFreezing = FALSE;
        DebugException();
    }
    HOST_CHECK(ArchOwner == KeGetCurrentPrcb() && Others == FREEZING);
    Others = FROZEN;
}

VOID NTAPI KxThawExecution(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && !Interrupts[Current]);
    if (NoArchOwner)
    {
        Thaws++;
        return;
    }
    HOST_CHECK(ArchOwner == KeGetCurrentPrcb() && Others == FROZEN);
    Others = THAWING;
    if (DebugWhileThawing)
    {
        DebugWhileThawing = FALSE;
        DebugException();
    }
    HOST_CHECK(ArchOwner == KeGetCurrentPrcb() && Others == THAWING);
    Others = RUNNING;
    ArchOwner = NULL;
    Thaws++;

    /* Another processor that was waiting takes the machine as soon as it is let go */
    if (ArriveDuringThaw)
    {
        ULONG Self = Current;

        ArriveDuringThaw = FALSE;
        Play(1);
        SetCpu(1, DISPATCH_LEVEL, TRUE);
        (void)KeFreezeExecution(NULL, NULL);
        ArrivedDuringThaw = TRUE;
        Play(Self);
    }
}

int main(void)
{
    BOOLEAN Enable, Inner;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Pcr[i].Self = (PVOID)&Pcr[i];
        Pcr[i].CurrentPrcb = &Pcr[i].Prcb;
        Pcr[i].Prcb.Number = i;
    }
    Play(0);
    SetCpu(0, PASSIVE_LEVEL, TRUE);
    SetCpu(1, DISPATCH_LEVEL, TRUE);

    /* nested on the processor that holds the machine */
    Enable = KeFreezeExecution(NULL, NULL);
    Inner = KeFreezeExecution(NULL, NULL);
    HOST_CHECK(Enable == TRUE && Inner == FALSE && Freezes == 1 && TimeFrozen && KeGetCurrentIrql() == HIGH_LEVEL);
    KeThawExecution(Inner);
    HOST_CHECK(Thaws == 0 && TimeFrozen && ArchOwner == &Pcr[0].Prcb);
    KeThawExecution(Enable);
    HOST_CHECK(Thaws == 1 && !TimeFrozen && ArchOwner == NULL && KeGetCurrentIrql() == PASSIVE_LEVEL && Interrupts[0]);

    /* a second processor while the first holds the machine */
    Freezes = Thaws = 0;
    Enable = KeFreezeExecution(NULL, NULL);
    Play(1);
    if (sigsetjmp(WaitForOwner, 0) == 0)
    {
        (void)KeFreezeExecution(NULL, NULL);
        HOST_CHECK_MSG(FALSE, "the second processor took the freeze as its own");
    }
    HOST_CHECK(CpuIrql(1) == HIGH_LEVEL && !Interrupts[1]);
    SetCpu(1, DISPATCH_LEVEL, TRUE);
    Play(0);
    KeThawExecution(Enable);
    HOST_CHECK(Thaws == 1 && ArchOwner == NULL && !TimeFrozen);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Interrupts[0]);

    /* the next owner arriving as the machine is let go */
    Freezes = Thaws = 0;
    Enable = KeFreezeExecution(NULL, NULL);
    ArriveDuringThaw = TRUE;
    KeThawExecution(Enable);
    HOST_CHECK(ArrivedDuringThaw && Thaws == 1 && Freezes == 2);
    HOST_CHECK(CpuIrql(0) == PASSIVE_LEVEL && Interrupts[0]);
    HOST_CHECK_MSG(ArchOwner == &Pcr[1].Prcb && TimeFrozen && KiFreezeFlag != 0, "the next owner found the machine let go");
    Play(1);
    KeThawExecution(TRUE);
    HOST_CHECK(Thaws == 2 && ArchOwner == NULL && !TimeFrozen && KiFreezeFlag == 0);
    HOST_CHECK(CpuIrql(1) == DISPATCH_LEVEL && Interrupts[1]);
    Play(0);

    /* a debug exception on the owner while it stops the others */
    Freezes = Thaws = 0;
    DebugWhileFreezing = TRUE;
    Enable = KeFreezeExecution(NULL, NULL);
    HOST_CHECK(Debugs == 1 && Freezes == 1 && Thaws == 0 && ArchOwner == &Pcr[0].Prcb && Others == FROZEN);
    HOST_CHECK(Enable == TRUE && TimeFrozen && KiFreezeFlag != 0 && KeGetCurrentIrql() == HIGH_LEVEL && !Interrupts[0]);
    KeThawExecution(Enable);
    HOST_CHECK(Thaws == 1 && ArchOwner == NULL && Others == RUNNING && !TimeFrozen && KiFreezeFlag == 0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Interrupts[0]);

    /* a debug exception on the owner while it lets the others go */
    Freezes = Thaws = Debugs = 0;
    Enable = KeFreezeExecution(NULL, NULL);
    DebugWhileThawing = TRUE;
    KeThawExecution(Enable);
    HOST_CHECK(Debugs == 1 && Freezes == 1 && Thaws == 1 && ArchOwner == NULL && Others == RUNNING);
    HOST_CHECK(!TimeFrozen && KiFreezeFlag == 0 && KeGetCurrentIrql() == PASSIVE_LEVEL && Interrupts[0]);

    /* nested where the architecture layer keeps no owner */
    Freezes = Thaws = 0;
    NoArchOwner = TRUE;
    Enable = KeFreezeExecution(NULL, NULL);
    Inner = KeFreezeExecution(NULL, NULL);
    HOST_CHECK(Enable == TRUE && Inner == FALSE && Freezes == 1 && TimeFrozen && KeGetCurrentIrql() == HIGH_LEVEL);
    KeThawExecution(Inner);
    HOST_CHECK(Thaws == 0 && TimeFrozen && KiFreezeFlag != 0);
    KeThawExecution(Enable);
    HOST_CHECK(Thaws == 1 && !TimeFrozen && KiFreezeFlag == 0 && KeGetCurrentIrql() == PASSIVE_LEVEL && Interrupts[0]);
    return HOST_CHECK_DONE();
}
