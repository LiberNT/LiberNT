/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A virtual processor that polls for the end of a halt never misses an interrupt sent to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#ifndef HVVP_SOURCE
#define HVVP_SOURCE "../../../ntos/hypervisor/amd64/hvvp.c"
#endif
#include HVVP_SOURCE

/* The engine routes printf to the debugger */
#undef printf
int printf(const char *Format, ...);

unsigned long HostAssertFailures;

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }
uint64_t tsc_freq = 1000000000;

static const char *Scenario;
static ULONG64 Tsc;
static int Steps, SenderStep, Ipis, Pending, Idle, InSender;
static struct vm Vm;
static struct vlapic Vlapic;
static struct vcpu Vcpu;
static KTHREAD Thread;

#define CHECK(x) \
    do { if (!(x)) { printf("%s, sender at step %d:%d: %s failed\n", Scenario, SenderStep, __LINE__, #x); exit(1); } } while (0)

/* The other side acts at one step of the polling processor: an interrupt and its notification, or a reason to end the run */
void HostStep(void)
{
    if (InSender || Steps++ != SenderStep)
        return;
    InSender = 1;
    if (Idle)
    {
        Vcpu.reqidle = 1;
    }
    else
    {
        Pending = 1;
        if (SenderStep & 1)
            vcpu_notify_event(&Vcpu);
        else
            CHECK(HvpNotifyFromInterrupt(&Vcpu));
    }
    InSender = 0;
}

ULONG64 HostRdtsc(void)
{
    HostStep();
    return Tsc += 1000;
}

int vlapic_pending_intr(struct vlapic *vlapic, int *vecptr)
{
    CHECK(vlapic == &Vlapic);
    (void)vecptr;
    HostStep();
    return Pending;
}

int vm_nmi_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
int vm_extint_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
void ipi_cpu(int cpu, u_int ipi) { CHECK(cpu == 1); (void)ipi; Ipis++; }
void HvpRunCallout(struct callout *c) { (void)c; CHECK(!"no guest timer runs in this test"); }
void KeRaiseIrql(KIRQL NewIrql, PKIRQL OldIrql) { (void)NewIrql; *OldIrql = PASSIVE_LEVEL; }
void KeLowerIrql(KIRQL NewIrql) { (void)NewIrql; }
LONG KeSetEvent(PKEVENT Event, LONG Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = 1; return 0; }
ULONG KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER ProcNumber) { (void)ProcNumber; return 0; }
BOOLEAN KeShouldYieldProcessor(void) { return FALSE; }
PKTHREAD KeGetCurrentThread(void) { return &Thread; }

static int Poll(int Step, BOOLEAN Reqidle, BOOLEAN InterruptsEnabled)
{
    int Wake;

    Steps = 0;
    SenderStep = Step;
    Idle = Reqidle;
    Ipis = Pending = 0;
    Tsc = 1000000000000ULL;
    Vcpu.state = VCPU_RUNNING;
    Vcpu.hostcpu = 1;
    Vcpu.HaltInGuest = 1;
    Vcpu.HaltLimit = Tsc + 1000000000000ULL;
    Vcpu.Polling = 0;
    Vcpu.reqidle = 0;
    Wake = HvpPollHalt(&Vcpu, InterruptsEnabled);
    CHECK(Vcpu.Polling == 0);
    CHECK(Vcpu.HaltInGuest == !Wake);
    CHECK(HostAssertFailures == 0);
    return Wake;
}

int main(void)
{
    int Step, Wake, Sent = 0, Quiet = 0, Total;

    Vm.LocalApic = TRUE;
    Vcpu.vm = &Vm;
    Vcpu.vlapic = &Vlapic;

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
