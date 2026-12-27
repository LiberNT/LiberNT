/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A virtual processor waiting for its guest's timer is woken in time even when the sleep timer fires early
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#ifndef HVVP_SOURCE
#define HVVP_SOURCE "../../../ntos/hypervisor/amd64/hvvp.c"
#endif
#ifndef SVM_SOURCE
#define SVM_SOURCE "../../../ntos/hypervisor/amd64/amd/svm.c"
#endif
#include HVVP_SOURCE
#include SVM_SOURCE

/* The engine routes printf to the debugger */
#undef printf
int printf(const char *Format, ...);

struct _EX_TIMER
{
    BOOLEAN Armed;
    ULONG64 FireTsc;
};

unsigned long HostAssertFailures;

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }
uint64_t tsc_freq = 1000000000;

static const char *Scenario;
static ULONG64 Tsc;
static ULONG64 SkewPpm;
static ULONG Waits, Fired, CriticalRegions;
static BOOLEAN SpuriousWake;
static struct _EX_TIMER SleepTimer;
static struct vm Vm;
static struct vlapic Vlapic;
static struct vcpu Vcpu;
static KTHREAD Thread;

#define CHECK(x) \
    do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)

void HostStep(void) {}
ULONG64 HostRdtsc(void) { return Tsc; }

int vm_get_register(struct vcpu *vcpu, int reg, uint64_t *retval)
{
    CHECK(vcpu == &Vcpu);
    CHECK(reg == VM_REG_GUEST_RFLAGS);
    *retval = PSL_I;
    return 0;
}

int vlapic_pending_intr(struct vlapic *vlapic, int *vecptr) { (void)vlapic; (void)vecptr; return 0; }
int vm_nmi_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
int vm_extint_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
void ipi_cpu(int cpu, u_int ipi) { (void)cpu; (void)ipi; CHECK(!"the processor that runs the guest is this one"); }
void HvpRunCallout(struct callout *c) { (void)c; CHECK(!"the guest's timer is not due"); }
void KeRaiseIrql(KIRQL NewIrql, PKIRQL OldIrql) { (void)NewIrql; *OldIrql = PASSIVE_LEVEL; }
void KeLowerIrql(KIRQL NewIrql) { (void)NewIrql; }
LONG KeSetEvent(PKEVENT Event, LONG Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = 1; return 0; }
ULONG KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER ProcNumber) { (void)ProcNumber; return 0; }
BOOLEAN KeShouldYieldProcessor(void) { return FALSE; }
PKTHREAD KeGetCurrentThread(void) { return &Thread; }
void KeEnterCriticalRegion(void) { CriticalRegions++; }
void KeLeaveCriticalRegion(void) { CHECK(CriticalRegions != 0); CriticalRegions--; }
BOOLEAN KeAreApcsDisabled(void) { return CriticalRegions != 0; }

/* Interrupt time runs SkewPpm faster than the TSC divided by tsc_freq, so the timer goes off that much early */
BOOLEAN ExSetTimer(PEX_TIMER Timer, LONGLONG DueTime, LONGLONG Period, PEXT_SET_PARAMETERS Parameters)
{
    ULONG64 Cycles;
    BOOLEAN WasSet = Timer->Armed;

    CHECK(Timer == &SleepTimer);
    CHECK(DueTime < 0);
    CHECK(Period == 0);
    CHECK(Parameters == NULL);
    Cycles = (ULONG64)(-DueTime) * (tsc_freq / 10000000);
    Timer->Armed = TRUE;
    Timer->FireTsc = Tsc + Cycles - Cycles / 1000000 * SkewPpm;
    return WasSet;
}

BOOLEAN ExCancelTimer(PEX_TIMER Timer, PVOID Parameters)
{
    BOOLEAN WasSet = Timer->Armed;

    CHECK(Timer == &SleepTimer);
    CHECK(Parameters == NULL);
    Timer->Armed = FALSE;
    return WasSet;
}

/* The thread waits until something signals the event: the sleep timer, or nothing at all */
NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                               PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    CHECK(Event == &Vcpu.WakeEvent);
    CHECK(WaitReason == UserRequest && WaitMode == UserMode && !Alertable && Timeout == NULL);
    CHECK(Vcpu.state == VCPU_SLEEPING);
    CHECK(CriticalRegions == 0);
    CHECK(++Waits < 64);
    if (SpuriousWake)
    {
        SpuriousWake = FALSE;
        vcpu_notify_event(&Vcpu);
    }
    if (!Event->Signaled && SleepTimer.Armed)
    {
        if (Tsc < SleepTimer.FireTsc)
            Tsc = SleepTimer.FireTsc;
        SleepTimer.Armed = FALSE;
        Fired++;
        HvpSleepTimerRoutine(&SleepTimer, &Vcpu);
    }
    /* Nothing is left that could signal the event, so the guest's timer would never be delivered */
    CHECK(Event->Signaled);
    Event->Signaled = 0;
    return STATUS_SUCCESS;
}

static void Setup(const char *Name, ULONG64 Skew)
{
    Scenario = Name;
    Tsc = 1000000000000ULL;
    SkewPpm = Skew;
    Waits = Fired = 0;
    SleepTimer.Armed = FALSE;
    Vm.LocalApic = TRUE;
    Vcpu.vm = &Vm;
    Vcpu.vlapic = &Vlapic;
    Vcpu.SleepTimer = &SleepTimer;
    Vcpu.TimerDeadline = 0;
    Vcpu.WakeEvent.Signaled = 0;
    Vcpu.state = VCPU_FROZEN;
}

/* An AMD processor has no timer that ends a run by itself: only the sleep timer ends it before the guest's timer is due */
static void Run(const char *Name, ULONG64 Skew, ULONG64 Microseconds)
{
    ULONG64 Deadline;
    ULONG Entries = 0;

    Setup(Name, Skew);
    Deadline = Tsc + HvpMicroseconds((ULONG)Microseconds);
    Vlapic.callout.Pending = TRUE;
    Vlapic.callout.Deadline = (LONG64)Deadline;

    while (Tsc < Deadline)
    {
        CHECK(++Entries < 64);
        svm_arm_timer(&Vcpu, &Vlapic);
        /* The guest is entered with its timer pending and not due: without the sleep timer it runs until the host's next clock tick */
        CHECK(SleepTimer.Armed);
        Vcpu.state = VCPU_RUNNING;
        if (Tsc < SleepTimer.FireTsc)
            Tsc = SleepTimer.FireTsc;
        SleepTimer.Armed = FALSE;
        Fired++;
        HvpSleepTimerRoutine(&SleepTimer, &Vcpu);
        Vcpu.state = VCPU_FROZEN;
    }
    CHECK(Tsc - Deadline < HvpMicroseconds(1));
    CHECK(HostAssertFailures == 0);
    printf("%s: left the guest %llu cycles after its timer was due, %u entries\n", Name, Tsc - Deadline, Entries);
}

static void Sleep(const char *Name, ULONG64 Skew, ULONG64 Microseconds, BOOLEAN Spurious)
{
    ULONG64 Deadline, Ahead;

    Setup(Name, Skew);
    SpuriousWake = Spurious;
    Deadline = Tsc + HvpMicroseconds((ULONG)Microseconds);
    Vlapic.callout.Pending = TRUE;
    Vlapic.callout.Deadline = (LONG64)Deadline;
    Ahead = HvpMicroseconds(HV_WAKE_AHEAD_MICROSECONDS);

    KeEnterCriticalRegion();
    CHECK(HvpWaitForWork(&Vcpu) == STATUS_SUCCESS);
    KeLeaveCriticalRegion();
    CHECK(CriticalRegions == 0);
    /* It wakes in time to halt in the guest until its timer is due, and not before it has to */
    CHECK(Tsc + Ahead >= Deadline);
    CHECK(Tsc <= Deadline);
    CHECK(Fired >= 1);
    CHECK(!SleepTimer.Armed);
    CHECK(Vcpu.state == VCPU_FROZEN);
    CHECK(HostAssertFailures == 0);
    printf("%s: woke %llu cycles before the guest's timer after %u waits\n", Name, Deadline - Tsc, Waits);
}

int main(void)
{
    Sleep("on time", 0, 1000000, FALSE);
    Sleep("spurious wake", 0, 1000000, TRUE);
    Sleep("timer 1 ppm early", 1, 1000000, FALSE);
    Sleep("timer 100 ppm early", 100, 1000000, FALSE);
    Sleep("timer 1000 ppm early, short sleep", 1000, 20000, FALSE);
    Sleep("timer early after a spurious wake", 100, 1000000, TRUE);
    Run("running guest, on time", 0, 1000000);
    Run("running guest, timer 1 ppm early", 1, 1000000);
    Run("running guest, timer 100 ppm early", 100, 1000000);
    Run("running guest, timer 1000 ppm early, short run", 1000, 20000);
    return 0;
}
