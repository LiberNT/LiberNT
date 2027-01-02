/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Drive the Pi 4 worker/ISR/DPC through deterministic interleavings
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>

static ULONG ReadRegister(volatile ULONG *Register);
static VOID WriteRegister(volatile ULONG *Register, ULONG Value);

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_ULONG ReadRegister
#define WRITE_REGISTER_ULONG WriteRegister
#include "drivers/directx/rpi4v3d/wddm.c"
#include <hostrt.h>

enum { BeforeSleep, InSleep, StaleDpc, LostIrq, Never, MaskFault, Disconnect };
static V3D42_ADAPTER A;
static ULONG Regs[0x400 / 4], Wanted, Counter;
static unsigned Mode, Arms, Waits, Delays, Isrs, Clears, Overflows;
static uint32_t BinOwner;
static V3D42_EXECUTION X = {&A, 5000000, 0};

static ULONG ReadRegister(volatile ULONG *Register)
{
    HOST_CHECK(Register >= Regs && Register < Regs + RTL_NUMBER_OF(Regs));
    return *Register;
}

static VOID WriteRegister(volatile ULONG *P, ULONG Value)
{
    if (P == Regs + Ct1Bpoa / 4 || P == Regs + Ct1Bpos / 4)
    {
        *P = Value;
        return;
    }
    if (P == Regs + Ct1IrqClear / 4 && Value == Ct1OutOfMemory)
    {
        HOST_CHECK(Regs[Ct1Bpoa / 4] == V3D42_OVERFLOW_VA && Regs[Ct1Bpos / 4] == V3D42_OVERFLOW_CHUNK);
        ++Overflows;
        Regs[Ct1IrqStatus / 4] &= ~Value;
        return;
    }
    HOST_CHECK(Value == Wanted);
    if (P == Regs + Ct1IrqMaskClear / 4) { ++Arms; Regs[Ct1IrqMask / 4] &= ~Value; }
    else if (P == Regs + Ct1IrqMaskSet / 4)
    {
        if (Mode != MaskFault) Regs[Ct1IrqMask / 4] |= Value;
    }
    else { HOST_CHECK(P == Regs + Ct1IrqClear / 4); Regs[Ct1IrqStatus / 4] &= ~Value; ++Clears; }
}

static void CompleteCounter(void)
{
    Regs[Counter / 4] = Counter == Ct1IrqStatus ? Wanted : 1;
}

static void Advance(LONGLONG Interval)
{
    HostSetInterruptTime(HostGetInterruptTime() - Interval);
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER t)
{
    HOST_CHECK(WaitMode == KernelMode && !Alertable && t->QuadPart < 0);
    Advance(t->QuadPart);
    ++Delays;
    CompleteCounter();
    return STATUS_SUCCESS;
}

/* A binner that ran out of memory: the pool still has a chunk for it, or has none left */
static void OutOfMemory(BOOLEAN ChunkLeft)
{
    Regs[Ct1IrqStatus / 4] = Ct1OutOfMemory;
    A.Overflow = (CT1_OVERFLOW){V3D42_OVERFLOW_VA, V3D42_OVERFLOW_CHUNK, 1, ChunkLeft ? 0 : 1};
    X.BinOwner = &BinOwner;
}

static void Irq(void)
{
    HOST_CHECK(A.ArmedSource == Wanted && !(Regs[Ct1IrqMask / 4] & Wanted));
    if (Counter != Ct1IrqStatus) Regs[Ct1IrqStatus / 4] |= 4;
    HOST_CHECK(!V3dInterrupt(&A, 0));
    Regs[Ct1IrqStatus / 4] |= Wanted;
    HOST_CHECK(!V3dInterrupt(&A, 1));
    HOST_CHECK(V3dInterrupt(&A, 0));
    ++Isrs;
}
static void Dispatch(void)
{
    HostRunDpc(&A.PhaseDpc);
}
static NTSTATUS APIENTRY Sync(HANDLE device, PKSYNCHRONIZE_ROUTINE f, PVOID ctx, ULONG msg, PBOOLEAN result)
{
    HOST_CHECK(!device && !msg && ctx == &X);
    if (f == V3dDisarmPhase && Mode == Disconnect) return -1;
    *result = f(ctx);
    if (*result && f == V3dArmPhase && Mode == BeforeSleep && A.ArmedSource)
    {
        Irq();
        Dispatch();
    }
    return 0;
}
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON reason, KPROCESSOR_MODE mode, BOOLEAN alert, PLARGE_INTEGER t)
{
    LONG *p = &A.PhaseEvent.Header.SignalState;

    HOST_CHECK(Object == &A.PhaseEvent && reason == Executive && mode == KernelMode && !alert);
    HOST_CHECK(t->QuadPart < 0 && (ULONGLONG)-t->QuadPart <= X.Deadline - HostGetInterruptTime());
    ++Waits;
    if (Mode == StaleDpc && Waits == 1) Dispatch();
    else if (Mode == InSleep || Mode == MaskFault || (Mode == StaleDpc && Waits == 2))
    {
        HOST_CHECK(!*p);
        Irq();
        Dispatch();
        CompleteCounter();
    }
    if (*p)
    {
        *p = 0;
        if (Mode == BeforeSleep) CompleteCounter();
    }
    else
    {
        Advance(t->QuadPart);
        if (Mode == LostIrq || Mode == Disconnect) CompleteCounter();
        return STATUS_TIMEOUT;
    }
    return STATUS_SUCCESS;
}
static void Begin(unsigned mode, ULONG reg)
{
    memset(&A, 0, sizeof(A));
    memset(Regs, 0, sizeof(Regs));
    A.Hardware.Core = Regs;
    A.Interface.DxgkCbSynchronizeExecution = Sync;
    Regs[Ct1IrqMask / 4] = 7;
    Counter = reg;
    Wanted = reg == Ct1Bfc ? Ct1FlushDone : Ct1FrameDone;
    Mode = mode;
    Waits = Arms = Isrs = Clears = Delays = Overflows = 0;
    HostSetInterruptTime(0);
    KeInitializeEvent(&A.PhaseEvent, SynchronizationEvent, FALSE);
    KeInitializeDpc(&A.PhaseDpc, V3dPhaseWake, &A);
    A.DrainThread = KeGetCurrentThread();
    BinOwner = 0;
    X.BinOwner = NULL;
}
static int Run(void)
{
    return Counter == Ct1IrqStatus ? V3dWait(&X, 1, Counter, Wanted, Wanted) :
                                    V3dWait(&X, 1, Counter, 255, 1);
}
int main(void)
{
    for (unsigned mode = BeforeSleep; mode <= Disconnect; ++mode)
    {
        Begin(mode, mode & 1 ? Ct1Bfc : Ct1Rfc);
        KeSetEvent(&A.PhaseEvent, IO_NO_INCREMENT, FALSE);
        if (mode == StaleDpc) KeInsertQueueDpc(&A.PhaseDpc, NULL, NULL);
        HOST_CHECK(Run() == (mode < Never));
        HOST_CHECK(Arms == 1 && !Delays);
        if (mode != Disconnect) HOST_CHECK(!A.ArmedSource);
        if (mode != MaskFault) HOST_CHECK(Regs[Ct1IrqMask / 4] == 7 && !Clears);
        else HOST_CHECK(Clears == 1 && A.PhaseMaskFailed && Regs[Ct1IrqStatus / 4] == 4);
        if (mode <= StaleDpc) HOST_CHECK(Isrs == 1 && Waits == (mode == StaleDpc ? 2u : 1u));
        if (mode == Never) HOST_CHECK(HostGetInterruptTime() == 5000000 && Waits == 500 && !Isrs);
    }
    for (ULONG source = Ct1FrameDone; source <= Ct1FlushDone; ++source)
        for (unsigned mode = BeforeSleep; mode <= Disconnect; ++mode)
        {
            Begin(mode, Ct1IrqStatus);
            Wanted = source;
            KeSetEvent(&A.PhaseEvent, IO_NO_INCREMENT, FALSE);
            if (mode == StaleDpc) KeInsertQueueDpc(&A.PhaseDpc, NULL, NULL);
            HOST_CHECK(Run() == (mode < Never));
            HOST_CHECK(Arms == 1 && !Delays);
            if (mode != Disconnect) HOST_CHECK(!A.ArmedSource);
            if (mode != MaskFault) HOST_CHECK(Regs[Ct1IrqMask / 4] == 7 && !Clears);
            else HOST_CHECK(Clears == 1 && A.PhaseMaskFailed);
            if (mode == Never) HOST_CHECK(HostGetInterruptTime() == 5000000 && !Isrs);
        }
    Begin(InSleep, Ct1IrqStatus);
    Regs[Ct1IrqStatus / 4] = 4;
    HOST_CHECK(!Run() && !Arms && !Waits && !HostGetInterruptTime());
    Begin(InSleep, Ct1Rfc);
    Regs[Ct1IrqStatus / 4] = 5;
    HOST_CHECK(Run() && !Arms && !Waits && Delays == 1 && Regs[Ct1IrqStatus / 4] == 5);
    Begin(InSleep, Ct1Cs1Current);
    HOST_CHECK(Run() && !Arms && !Waits && Delays == 1);
    Begin(InSleep, Ct1Cs1Current);
    OutOfMemory(TRUE);
    HOST_CHECK(Run() && Overflows == 1 && BinOwner == 1 && A.Overflow.Used == 1 && !Regs[Ct1IrqStatus / 4] && Delays == 1);
    Begin(InSleep, Ct1Cs1Current);
    OutOfMemory(FALSE);
    HOST_CHECK(!Run() && !Overflows && !Delays && !HostGetInterruptTime());
    Begin(InSleep, Ct1IrqStatus);
    Wanted = Ct1FlushDone;
    OutOfMemory(TRUE);
    HOST_CHECK(Run() && Overflows == 1 && BinOwner == 1 && A.Overflow.Used == 1 && Arms == 1 && Isrs == 1);
    A.Hardware.Core = NULL;
    HOST_CHECK(!V3dInterrupt(&A, 0));
    return HOST_CHECK_DONE();
}
