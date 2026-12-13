/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Drive the Pi 4 worker/ISR/DPC through deterministic interleavings
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <assert.h>
#include <string.h>
#include "../../../drivers/directx/rpi4v3d/ct1_clear.h"

#define VOID void
#define NTAPI
#define APIENTRY
#define NT_ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define MAXULONG UINT32_MAX
#define FALSE 0
#define TRUE 1
#define IO_NO_INCREMENT 0
#define Executive 0
#define KernelMode 0
#define min(a,b) ((a) < (b) ? (a) : (b))
typedef void *PVOID;
typedef int BOOLEAN, NTSTATUS, *PKDPC;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef BOOLEAN (*PKSYNCHRONIZE_ROUTINE)(PVOID);
typedef struct {
    void *DeviceHandle;
    NTSTATUS (*DxgkCbSynchronizeExecution)(void *, PKSYNCHRONIZE_ROUTINE, void *, ULONG, BOOLEAN *);
} DXGKRNL_INTERFACE;
typedef struct {
    DXGKRNL_INTERFACE Interface;
    struct { PULONG Core; } Hardware;
    int PhaseEvent, PhaseDpc;
    ULONG ArmedSource;
    BOOLEAN PhaseMaskFailed;
} V3D42_ADAPTER;
typedef struct {
    V3D42_ADAPTER *Adapter;
    ULONGLONG Deadline;
    ULONG PhaseSource;
} V3D42_EXECUTION;
enum { BeforeSleep, InSleep, StaleDpc, LostIrq, Never, MaskFault, Disconnect };
static V3D42_ADAPTER A;
static ULONG Regs[0x140 / 4], Wanted, Counter;
static unsigned Mode, Arms, Waits, Delays, Isrs, Clears;
static ULONGLONG Now;
static V3D42_EXECUTION X = {&A, 5000000, 0};

static void Write(ULONG *P, ULONG Value)
{
    assert(Value == Wanted);
    if (P == Regs + Ct1IrqMaskClear / 4) { ++Arms; Regs[Ct1IrqMask / 4] &= ~Value; }
    else if (P == Regs + Ct1IrqMaskSet / 4)
    {
        if (Mode != MaskFault) Regs[Ct1IrqMask / 4] |= Value;
    }
    else { assert(P == Regs + Ct1IrqClear / 4); Regs[Ct1IrqStatus / 4] &= ~Value; ++Clears; }
}
#define READ_REGISTER_ULONG(p) (*(p))
#define WRITE_REGISTER_ULONG Write
static ULONG V3dRead(V3D42_EXECUTION *x, int core, unsigned reg)
{ assert(x == &X && core); return Regs[reg / 4]; }
static void V3dWrite(V3D42_EXECUTION *x, int core, unsigned reg, ULONG value)
{ assert(x == &X && core); Write(Regs + reg / 4, value); }
static ULONGLONG KeQueryInterruptTime(void) { return Now; }
static void KeStallExecutionProcessor(unsigned Microseconds) { Now += Microseconds * 10; }
#define KeClearEvent(p) (*(p) = 0)
#define KeSetEvent(p,boost,wait) (*(p) = 1)
#define KeInsertQueueDpc(p,a,b) (*(p) = 1)
static void KeWaitForSingleObject(int *, int, int, int, LARGE_INTEGER *);
static void CompleteCounter(void)
{
    Regs[Counter / 4] = Counter == Ct1IrqStatus ? Wanted : 1;
}
static void KeDelayExecutionThread(int mode, int alert, LARGE_INTEGER *t)
{
    assert(!mode && !alert && t->QuadPart < 0);
    Now -= t->QuadPart;
    ++Delays;
    CompleteCounter();
}
static int OverflowResult;
static unsigned Overflows;
static int V3dOverflow(V3D42_EXECUTION *x)
{
    assert(x == &X);
    if (!(Regs[Ct1IrqStatus / 4] & Ct1OutOfMemory) || !OverflowResult) return 0;
    ++Overflows;
    if (OverflowResult > 0) Regs[Ct1IrqStatus / 4] &= ~Ct1OutOfMemory;
    return OverflowResult;
}
#include "../../../drivers/directx/rpi4v3d/phase_wait.h"

static void Irq(void)
{
    assert(A.ArmedSource == Wanted && !(Regs[Ct1IrqMask / 4] & Wanted));
    if (Counter != Ct1IrqStatus) Regs[Ct1IrqStatus / 4] |= 4;
    assert(!V3dInterrupt(&A, 0));
    Regs[Ct1IrqStatus / 4] |= Wanted;
    assert(!V3dInterrupt(&A, 1));
    assert(V3dInterrupt(&A, 0));
    ++Isrs;
}
static void Dispatch(void)
{
    assert(A.PhaseDpc);
    A.PhaseDpc = 0;
    V3dPhaseWake(NULL, &A, NULL, NULL);
}
static NTSTATUS Sync(void *device, PKSYNCHRONIZE_ROUTINE f, void *ctx, ULONG msg, BOOLEAN *result)
{
    assert(!device && !msg && ctx == &X);
    if (f == V3dDisarmPhase && Mode == Disconnect) return -1;
    *result = f(ctx);
    if (*result && f == V3dArmPhase && Mode == BeforeSleep && A.ArmedSource)
    {
        Irq();
        Dispatch();
    }
    return 0;
}
static void KeWaitForSingleObject(int *p, int reason, int mode, int alert, LARGE_INTEGER *t)
{
    assert(p == &A.PhaseEvent && !reason && !mode && !alert);
    assert(t->QuadPart < 0 && (ULONGLONG)-t->QuadPart <= X.Deadline - Now);
    ++Waits;
    if (Mode == StaleDpc && Waits == 1) Dispatch();
    else if (Mode == InSleep || Mode == MaskFault || (Mode == StaleDpc && Waits == 2))
    {
        assert(!*p);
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
        Now -= t->QuadPart;
        if (Mode == LostIrq || Mode == Disconnect) CompleteCounter();
    }
}
static void Init(unsigned mode, ULONG reg)
{
    memset(&A, 0, sizeof(A));
    memset(Regs, 0, sizeof(Regs));
    A.Hardware.Core = Regs;
    A.Interface.DxgkCbSynchronizeExecution = Sync;
    Regs[Ct1IrqMask / 4] = 7;
    Counter = reg;
    Wanted = reg == Ct1Bfc ? Ct1FlushDone : Ct1FrameDone;
    Mode = mode;
    Now = Waits = Arms = Isrs = Clears = Delays = 0;
    OverflowResult = 0;
    Overflows = 0;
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
        Init(mode, mode & 1 ? Ct1Bfc : Ct1Rfc);
        A.PhaseEvent = 1;
        A.PhaseDpc = mode == StaleDpc;
        assert(Run() == (mode < Never));
        assert(Arms == 1 && !Delays);
        if (mode != Disconnect) assert(!A.ArmedSource);
        if (mode != MaskFault) assert(Regs[Ct1IrqMask / 4] == 7 && !Clears);
        else assert(Clears == 1 && A.PhaseMaskFailed && Regs[Ct1IrqStatus / 4] == 4);
        if (mode <= StaleDpc) assert(Isrs == 1 && Waits == (mode == StaleDpc ? 2u : 1u));
        if (mode == Never) assert(Now == 5000000 && Waits == 500 && !Isrs);
    }
    for (ULONG source = Ct1FrameDone; source <= Ct1FlushDone; ++source)
        for (unsigned mode = BeforeSleep; mode <= Disconnect; ++mode)
        {
            Init(mode, Ct1IrqStatus);
            Wanted = source;
            A.PhaseEvent = 1;
            A.PhaseDpc = mode == StaleDpc;
            assert(Run() == (mode < Never));
            assert(Arms == 1 && !Delays);
            if (mode != Disconnect) assert(!A.ArmedSource);
            if (mode != MaskFault) assert(Regs[Ct1IrqMask / 4] == 7 && !Clears);
            else assert(Clears == 1 && A.PhaseMaskFailed);
            if (mode == Never) assert(Now == 5000000 && !Isrs);
        }
    Init(InSleep, Ct1IrqStatus);
    Regs[Ct1IrqStatus / 4] = 4;
    assert(!Run() && !Arms && !Waits && !Now);
    Init(InSleep, Ct1Rfc);
    Regs[Ct1IrqStatus / 4] = 5;
    assert(Run() && !Arms && !Waits && Delays == 1 && Regs[Ct1IrqStatus / 4] == 5);
    Init(InSleep, Ct1Cs1Current);
    assert(Run() && !Arms && !Waits && Delays == 1);
    Init(InSleep, Ct1Cs1Current);
    Regs[Ct1IrqStatus / 4] = Ct1OutOfMemory;
    OverflowResult = 1;
    assert(Run() && Overflows == 1 && !Regs[Ct1IrqStatus / 4] && Delays == 1);
    Init(InSleep, Ct1Cs1Current);
    Regs[Ct1IrqStatus / 4] = Ct1OutOfMemory;
    OverflowResult = -1;
    assert(!Run() && Overflows == 1 && !Delays && !Now);
    Init(InSleep, Ct1IrqStatus);
    Wanted = Ct1FlushDone;
    Regs[Ct1IrqStatus / 4] = Ct1OutOfMemory;
    OverflowResult = 1;
    assert(Run() && Overflows == 1 && Arms == 1 && Isrs == 1);
    A.Hardware.Core = NULL;
    assert(!V3dInterrupt(&A, 0));
}
