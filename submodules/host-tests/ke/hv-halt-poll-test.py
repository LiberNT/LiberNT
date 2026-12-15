# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A virtual processor that polls for the end of a halt never misses an interrupt sent to it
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


def body(name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


poll = re.search(r'#define HV_POLL_MICROSECONDS (\d+)', source).group(1)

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
#define HV_POLL_MICROSECONDS ''' + poll + r'''
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CHECK(x) do { if (!(x)) { printf("%s, sender at step %d:%d: %s failed\n", Scenario, SenderStep, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define HvpMemoryBarrier() Step()
#define curcpu 0
typedef unsigned char BOOLEAN, KIRQL;
typedef int LONG;
typedef unsigned int ULONG;
typedef unsigned long long ULONG64;
enum vcpu_state { VCPU_IDLE, VCPU_FROZEN, VCPU_RUNNING, VCPU_SLEEPING };
typedef struct { BOOLEAN Signaled; } KEVENT;
struct vm { int LocalApic; volatile int suspend; };
struct vlapic { int Unused; };
struct vcpu
{
    struct vm *vm;
    struct vlapic *vlapic;
    volatile LONG state;
    int hostcpu;
    KEVENT WakeEvent;
    volatile int HaltInGuest;
    volatile LONG Polling;
    volatile int reqidle;
};

static const char *Scenario;
static uint64_t tsc_freq = 1000000000;
static ULONG64 Tsc;
static int Steps, SenderStep, Ipis, Pending, Idle;
static struct vm Vm = { 1, 0 };
static struct vlapic Vlapic;
static struct vcpu Vcpu = { &Vm, &Vlapic, VCPU_RUNNING, 1, { FALSE }, 0, 0, 0 };
void vcpu_notify_event(struct vcpu *vcpu);
static int HvpNotifyFromInterrupt(struct vcpu *vcpu);

/* The other side acts at one step of the polling processor: an interrupt and its notification, or a reason to end the run */
static void Step(void)
{
    if (Steps++ != SenderStep)
        return;
    if (Idle)
    {
        Vcpu.reqidle = 1;
        return;
    }
    Pending = 1;
    if (SenderStep & 1)
        vcpu_notify_event(&Vcpu);
    else
        CHECK(HvpNotifyFromInterrupt(&Vcpu));
}

static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old; Step(); Old = __sync_lock_test_and_set(Target, Value); Step(); return Old; }
static LONG ReadAcquire(volatile LONG *Source) { return __atomic_load_n(Source, __ATOMIC_ACQUIRE); }
static ULONG64 __rdtsc(void) { Step(); return Tsc += 1000; }
static void YieldProcessor(void) { Step(); }
static void KeRaiseIrql(KIRQL New, KIRQL *Old) { (void)New; *Old = 0; }
static void KeLowerIrql(KIRQL Old) { (void)Old; }
static void KeSetEvent(KEVENT *Event, int Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = TRUE; }
static void ipi_cpu(int Processor, int Vector) { CHECK(Processor == 1); (void)Vector; Ipis++; }
static void HvpTimeLeft(struct vcpu *vcpu) { (void)vcpu; Step(); }
static int vm_nmi_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
static int vm_extint_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
static int vlapic_pending_intr(struct vlapic *vlapic, int *Vector) { (void)vlapic; (void)Vector; Step(); return Pending; }
static int vcpu_should_yield(struct vcpu *vcpu) { (void)vcpu; return 0; }
static ULONG64 HvpMicroseconds(ULONG Count) { return tsc_freq / 1000000 * Count; }

void vcpu_notify_event(struct vcpu *vcpu)
{
''' + body('vcpu_notify_event') + r'''
}

static int HvpNotifyFromInterrupt(struct vcpu *vcpu)
{
''' + body('HvpNotifyFromInterrupt') + r'''
}

static BOOLEAN HvpGuestWakes(struct vcpu *vcpu, BOOLEAN InterruptsEnabled)
{
''' + body('HvpGuestWakes') + r'''
}

static int HvpPollHalt(struct vcpu *vcpu, int InterruptsEnabled)
{
''' + body('HvpPollHalt') + r'''
}

static int Poll(int Step, BOOLEAN Reqidle, BOOLEAN InterruptsEnabled)
{
    int Wake;

    Steps = 0;
    SenderStep = Step;
    Idle = Reqidle;
    Ipis = Pending = 0;
    Tsc = 1000000000000ULL;
    Vcpu.state = VCPU_RUNNING;
    Vcpu.HaltInGuest = 1;
    Vcpu.Polling = 0;
    Vcpu.reqidle = 0;
    Wake = HvpPollHalt(&Vcpu, InterruptsEnabled);
    CHECK(Vcpu.Polling == 0);
    CHECK(Vcpu.HaltInGuest == !Wake);
    return Wake;
}

int main(void)
{
    int Step, Wake, Sent = 0, Quiet = 0, Total;

    /* Nothing arrives: the wait ends after its time and the guest stays halted */
    Scenario = "nothing arrives";
    CHECK(!Poll(-1, FALSE, TRUE));
    Total = Steps;
    CHECK(Total > 8);

    /* An interrupt at any step: either the wait sees it or the sender sends an IPI, and none while the flag is up */
    Scenario = "interrupt";
    for (Step = 0; Step < Total; Step++)
    {
        Wake = Poll(Step, FALSE, TRUE);
        CHECK(Wake || Ipis == 1);
        CHECK(Ipis <= 1);
        if (Ipis)
            Sent++;
        else
            Quiet++;
    }
    CHECK(Quiet > 0);

    /* With interrupts off the interrupt does not end the halt, and the sender's IPI is what reaches the processor later */
    Scenario = "interrupts off";
    for (Step = 0; Step < Total; Step++)
        CHECK(!Poll(Step, FALSE, FALSE));

    /* A reason to end the run is not a reason to end the halt */
    Scenario = "end of the run";
    for (Step = 0; Step < Total; Step++)
        CHECK(!Poll(Step, TRUE, TRUE));

    printf("%d steps: %d interrupts seen by the wait without an IPI, %d sent an IPI\n", Total, Quiet, Sent);
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-o', path / 'test', path / 'test.c'], check=True)
    subprocess.run([path / 'test'], check=True)
