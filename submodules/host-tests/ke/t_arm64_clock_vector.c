/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARM64 clock moves to the interrupt the HAL names once it has read the firmware tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/arm64/interrupt.c"
#include "ntos/ke/intobj.c"
#include <libernt/hal/halext.h>
#include <hostrt.h>

static ULONG FirmwareVector = 27;
static ULONG Lines, Accesses;
static LONG64 Daif, Control;

static BOOLEAN StartClock(ULONG Number, PULONG Vector) { (void)Number; *Vector = FirmwareVector; return TRUE; }
static const HAL_ARM64_TIMER Timer = { .Name = "test", .StartClock = StartClock };
const HAL_ARM64_TIMER *NTAPI HalArm64GetTimer(VOID) { return &Timer; }

LONG64 _ReadStatusReg(int Register)
{
    switch (Register)
    {
        case ARM64_SR_DAIF: return Daif;
        case ARM64_SR_CNTFRQ_EL0: return 24000000;
        case ARM64_SR_CNTVCT_EL0: return 1000;
        case ARM64_SR_CNTV_CTL_EL0: return Control;
    }
    HostFail("read of system register %#x", Register);
    return 0;
}
VOID _WriteStatusReg(int Register, LONG64 Value)
{
    if (Register == ARM64_SR_DAIF)
        Daif = Value;
    else if (Register == ARM64_SR_CNTV_CTL_EL0)
        Control = Value;
    else
        HOST_CHECK(Register == ARM64_SR_CNTV_CVAL_EL0);
}
VOID __emit(unsigned int Instruction) { (void)Instruction; Daif |= ARM64_PSTATE_IRQ_MASK | ARM64_PSTATE_FIQ_MASK; }
#undef KeGetCurrentProcessorNumber
ULONG NTAPI KeGetCurrentProcessorNumber(VOID) { return 0; }

ULONG KeMaximumIncrement = 156250, KeMinimumIncrement = 156250, KeTimeIncrement = 156250;
ULONGLONG NTAPI KiQueryInterruptTimePrecise(PULONGLONG QpcTimeStamp, BOOLEAN Update) { (void)QpcTimeStamp; (void)Update; return 0; }
KAFFINITY NTAPI KeSetSystemAffinityThreadEx(KAFFINITY Affinity) { HOST_CHECK(Affinity == 1); return 0; }
VOID NTAPI KeRevertToUserAffinityThreadEx(KAFFINITY Affinity) { HOST_CHECK(Affinity == 0); }
VOID NTAPI HalArm64ConnectInterrupt(ULONG Vector) { (void)Vector; }
VOID NTAPI HalArm64DisconnectInterrupt(ULONG Vector) { (void)Vector; }
BOOLEAN NTAPI HalEnableSystemInterrupt(ULONG Vector, KIRQL Irql, KINTERRUPT_MODE Mode)
{
    HOST_CHECK(Vector < 32 && Irql == CLOCK_LEVEL && Mode == LevelSensitive);
    Lines |= 1u << Vector;
    Accesses++;
    return TRUE;
}
VOID NTAPI HalDisableSystemInterrupt(ULONG Vector, KIRQL Irql)
{
    HOST_CHECK(Vector < 32 && Irql == CLOCK_LEVEL);
    Lines &= ~(1u << Vector);
}

static BOOLEAN ClockIsOn(ULONG Vector)
{
    return Lines == (1u << Vector) && KiArm64QueryInterrupt(Vector) == &KiArm64TimerInterrupt[0] &&
           KiArm64TimerInterrupt[0].Connected && KiArm64TimerInterrupt[0].Vector == Vector && Control == 1;
}

int main(void)
{
    HostIrql = DISPATCH_LEVEL;

    /* The first processor starts its clock before the HAL has the firmware tables */
    KeStartArm64ProcessorTimer();
    HOST_CHECK(ClockIsOn(27));

    HostIrql = PASSIVE_LEVEL;
    FirmwareVector = 20;
    KeReenableTimerInterrupt();
    HOST_CHECK(ClockIsOn(20) && KiArm64QueryInterrupt(27) == NULL);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);

    Accesses = 0;
    KeReenableTimerInterrupt();
    HOST_CHECK(ClockIsOn(20) && Accesses == 1);

    return HOST_CHECK_DONE();
}
