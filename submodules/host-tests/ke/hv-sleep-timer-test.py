# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A halted virtual processor whose guest timer is pending never sleeps without a way to wake up
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/hypervisor/amd64/hvvp.c').read_text()
svm = (pathlib.Path(args.root) / 'ntos/hypervisor/amd64/amd/svm.c').read_text()


def body(name, source=source):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


ahead = re.search(r'#define HV_WAKE_AHEAD_MICROSECONDS (\d+)', source).group(1)

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define NTAPI
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define HV_WAKE_AHEAD_MICROSECONDS ''' + ahead + r'''
#define STATUS_SUCCESS 0
#define PSL_I 0x200
#define VM_REG_GUEST_RFLAGS 1
#define UserRequest 0
#define UserMode 1
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define InterlockedExchange(p, v) __sync_lock_test_and_set((p), (v))
#define InterlockedExchange64(p, v) __sync_lock_test_and_set((p), (v))
#define ReadNoFence64(p) (*(p))
#define ReadAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define HvpMemoryBarrier() __sync_synchronize()
#define curcpu 0
typedef unsigned char BOOLEAN, KIRQL;
typedef int LONG, NTSTATUS;
typedef unsigned int ULONG;
typedef long long LONG64, LONGLONG;
typedef unsigned long long ULONG64;
typedef void *PVOID;
enum vcpu_state { VCPU_IDLE, VCPU_FROZEN, VCPU_RUNNING, VCPU_SLEEPING };
typedef struct { BOOLEAN Signaled; } KEVENT;
typedef struct _EX_TIMER { BOOLEAN Armed; ULONG64 FireTsc; } EX_TIMER, *PEX_TIMER;
struct callout { volatile LONG Pending; volatile LONG64 Deadline; };
struct vlapic { struct callout callout; };
struct vcpu
{
    struct vlapic *vlapic;
    volatile LONG state;
    int hostcpu;
    KEVENT WakeEvent;
    PEX_TIMER SleepTimer;
    ULONG64 TimerDeadline;
    volatile LONG Polling;
};

static const char *Scenario;
static uint64_t tsc_freq = 1000000000;
static ULONG64 Tsc;
static ULONG64 SkewPpm;
static ULONG Waits, Fired, Ipis;
static BOOLEAN SpuriousWake;
static EX_TIMER SleepTimer;
static struct vlapic Vlapic;
static struct vcpu Vcpu = { &Vlapic, VCPU_FROZEN, 0, { FALSE }, &SleepTimer, 0, 0 };

static ULONG64 __rdtsc(void) { return Tsc; }
static ULONG64 rdtsc(void) { return Tsc; }
static ULONG64 __umulh(ULONG64 a, ULONG64 b) { return (ULONG64)(((unsigned __int128)a * b) >> 64); }
static ULONG64 HvpDivide128(ULONG64 High, ULONG64 Low, ULONG64 Divisor)
{
    CHECK(High < Divisor);
    return (ULONG64)((((unsigned __int128)High << 64) | Low) / Divisor);
}
static void KeRaiseIrql(KIRQL New, KIRQL *Old) { (void)New; *Old = 0; }
static void KeLowerIrql(KIRQL Old) { (void)Old; }
static void ipi_cpu(int Processor, int Vector) { (void)Processor; (void)Vector; Ipis++; }
static void KeSetEvent(KEVENT *Event, int Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = TRUE; }
static void vm_get_register(struct vcpu *vcpu, int Register, ULONG64 *Value) { (void)vcpu; (void)Register; *Value = PSL_I; }
static BOOLEAN HvpWakeConditionMet(struct vcpu *vcpu, BOOLEAN InterruptsEnabled) { (void)vcpu; (void)InterruptsEnabled; return FALSE; }

/* Interrupt time runs SkewPpm faster than the TSC divided by tsc_freq, so the timer goes off that much early */
static int ExSetTimer(PEX_TIMER Timer, LONGLONG DueTime, LONGLONG Period, PVOID Parameters)
{
    ULONG64 Cycles;
    BOOLEAN WasSet = Timer->Armed;

    CHECK(DueTime < 0);
    CHECK(Period == 0);
    CHECK(Parameters == NULL);
    Cycles = (ULONG64)(-DueTime) * (tsc_freq / 10000000);
    Timer->Armed = TRUE;
    Timer->FireTsc = Tsc + Cycles - Cycles / 1000000 * SkewPpm;
    return WasSet;
}

static int ExCancelTimer(PEX_TIMER Timer, PVOID Parameters)
{
    BOOLEAN WasSet = Timer->Armed;

    CHECK(Parameters == NULL);
    Timer->Armed = FALSE;
    return WasSet;
}

void vcpu_notify_event(struct vcpu *vcpu)
{
''' + body('vcpu_notify_event') + r'''
}

static VOID NTAPI HvpSleepTimerRoutine(PEX_TIMER Timer, PVOID Context)
{
''' + body('HvpSleepTimerRoutine') + r'''
}

/* The thread waits until something signals the event: the sleep timer, or nothing at all */
static NTSTATUS KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    CHECK(Event == &Vcpu.WakeEvent);
    CHECK(Reason == UserRequest && Mode == UserMode && !Alertable && Timeout == NULL);
    CHECK(Vcpu.state == VCPU_SLEEPING);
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
    Event->Signaled = FALSE;
    return STATUS_SUCCESS;
}

static void HvpSetState(struct vcpu *vcpu, enum vcpu_state State)
{
''' + body('HvpSetState') + r'''
}

static ULONG64 HvpMicroseconds(ULONG Count)
{
''' + body('HvpMicroseconds') + r'''
}

void HvpArmTimer(struct vcpu *vcpu, ULONG64 Deadline, ULONG64 Cycles)
{
''' + body('HvpArmTimer') + r'''
}

static NTSTATUS HvpWaitForWork(struct vcpu *vcpu)
{
''' + body('HvpWaitForWork') + r'''
}

static void svm_arm_timer(struct vcpu *vcpu, struct vlapic *vlapic)
{
''' + body('svm_arm_timer', svm) + r'''
}

/* An AMD processor has no timer that ends a run by itself: only the sleep timer ends it before the guest's timer is due */
static void Run(const char *Name, ULONG64 Skew, ULONG64 Microseconds)
{
    ULONG64 Deadline;
    ULONG Entries = 0;

    Scenario = Name;
    Tsc = 1000000000000ULL;
    SkewPpm = Skew;
    Fired = 0;
    SleepTimer.Armed = FALSE;
    Vcpu.TimerDeadline = 0;
    Vcpu.WakeEvent.Signaled = FALSE;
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
    printf("%s: left the guest %llu cycles after its timer was due, %u entries\n", Name, Tsc - Deadline, Entries);
}

static void Sleep(const char *Name, ULONG64 Skew, ULONG64 Microseconds, BOOLEAN Spurious)
{
    ULONG64 Deadline, Ahead;

    Scenario = Name;
    Tsc = 1000000000000ULL;
    SkewPpm = Skew;
    SpuriousWake = Spurious;
    Waits = Fired = 0;
    Vcpu.WakeEvent.Signaled = FALSE;
    SleepTimer.Armed = FALSE;
    Deadline = Tsc + HvpMicroseconds((ULONG)Microseconds);
    Vlapic.callout.Pending = TRUE;
    Vlapic.callout.Deadline = (LONG64)Deadline;
    Ahead = HvpMicroseconds(HV_WAKE_AHEAD_MICROSECONDS);

    CHECK(HvpWaitForWork(&Vcpu) == STATUS_SUCCESS);
    /* It wakes in time to halt in the guest until its timer is due, and not before it has to */
    CHECK(Tsc + Ahead >= Deadline);
    CHECK(Tsc <= Deadline);
    CHECK(Fired >= 1);
    CHECK(!SleepTimer.Armed);
    CHECK(Vcpu.state == VCPU_FROZEN);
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
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-o', path / 'test', path / 'test.c'], check=True)
    subprocess.run([path / 'test'], check=True)
