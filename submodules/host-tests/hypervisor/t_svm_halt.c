/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A halted guest on an AMD processor is entered only with something to take, whatever ends its wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#ifndef HVVP_SOURCE
#define HVVP_SOURCE "../../../ntos/hypervisor/amd64/hvvp.c"
#endif
#ifndef SVM_SOURCE
#define SVM_SOURCE "../../../ntos/hypervisor/amd64/amd/svm.c"
#endif
#ifndef VMCB_SOURCE
#define VMCB_SOURCE "../../../ntos/hypervisor/amd64/amd/vmcb.c"
#endif
#include HVVP_SOURCE
#include SVM_SOURCE
#include VMCB_SOURCE

/* The engine routes printf to the debugger */
#undef printf
int printf(const char *Format, ...);

/* The run loop's CLGI, STGI and VMSAVE, of three bytes each, do nothing here */
typedef struct _SIGNAL_CONTEXT
{
    unsigned long Flags;
    void *Link;
    unsigned long Stack[3];
    unsigned long long Registers[23];
} SIGNAL_CONTEXT;
#define SIGNAL_RIP 16
#define SIGNAL_ILLEGAL 4
#define SIGNAL_SEGMENT 11
#define SIGNAL_INFO 4
struct sigaction
{
    void (*Handler)(int, void *, void *);
    unsigned long Mask[16];
    int Flags;
    void (*Restorer)(void);
};
int sigaction(int Signal, const struct sigaction *New, struct sigaction *Old);

unsigned long HostAssertFailures;

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }
uint64_t tsc_freq = 1000000000;

#define VECTOR 0xFB
#define GUEST_RIP 0x401000

static const char *Scenario;
static ULONG Checks, Failures;
static ULONG64 Tsc;
static ULONG YieldAsked, YieldFrom, YieldCount, PendingAfter, Entries, Leaves;
static struct vm Vm;
static struct vlapic Vlapic;
static struct vcpu Vcpu;
static struct vmcb Vmcb __attribute__((aligned(4096)));
static struct svm_softc Softc;
static struct svm_vcpu SvmVcpu;
static struct pmap Pmap;
static UCHAR HostVmcb[PAGE_SIZE] __attribute__((aligned(4096)));
static KTHREAD Thread;

#define CHECK(x) \
    do { Checks++; if (!(x)) { Failures++; printf("%s:%d: check failed: %s\n", Scenario, __LINE__, #x); } } while (0)

static void SkipInstruction(int Signal, void *Info, void *Context)
{
    SIGNAL_CONTEXT *Interrupted = Context;
    const UCHAR *Code = (const UCHAR *)Interrupted->Registers[SIGNAL_RIP];

    (void)Signal;
    (void)Info;
    if (Code[0] != 0x0F || Code[1] != 0x01 || (Code[2] != 0xDB && Code[2] != 0xDC && Code[2] != 0xDD))
        abort();
    Interrupted->Registers[SIGNAL_RIP] += 3;
}

void HostStep(void) {}
ULONG64 HostRdtsc(void) { return Tsc += 100; }
ULONG64 __readdr(ULONG Register) { (void)Register; return 0; }
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID BaseAddress) { PHYSICAL_ADDRESS Address; Address.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress; return Address; }
ULONG KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER ProcNumber) { (void)ProcNumber; return 0; }
PKTHREAD KeGetCurrentThread(void) { return &Thread; }

/* A thread waits for this processor for a moment, until another processor takes it */
BOOLEAN KeShouldYieldProcessor(void)
{
    ULONG Asked = YieldAsked++;

    if (YieldAsked > 1000)
        abort();
    return Asked >= YieldFrom && Asked < YieldFrom + YieldCount;
}

int vlapic_pending_intr(struct vlapic *vlapic, int *vecptr)
{
    CHECK(vlapic == &Vlapic);
    if (YieldAsked < PendingAfter)
        return 0;
    if (vecptr != NULL)
        *vecptr = VECTOR;
    return 1;
}

void vlapic_intr_accepted(struct vlapic *vlapic, int vector) { CHECK(vlapic == &Vlapic); CHECK(vector == VECTOR); }
uint64_t vlapic_get_cr8(struct vlapic *vlapic) { (void)vlapic; return 0; }
void vlapic_set_cr8(struct vlapic *vlapic, uint64_t val) { (void)vlapic; (void)val; }
struct vlapic *vm_lapic(struct vcpu *vcpu) { CHECK(vcpu == &Vcpu); return &Vlapic; }
struct vm_exit *vm_exitinfo(struct vcpu *vcpu) { return &vcpu->exitinfo; }
int vm_nmi_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
int vm_extint_pending(struct vcpu *vcpu) { (void)vcpu; return 0; }
int vm_entry_intinfo(struct vcpu *vcpu, uint64_t *info) { (void)vcpu; (void)info; return 0; }
void svm_msr_guest_enter(struct svm_vcpu *vcpu) { (void)vcpu; }
void svm_msr_guest_exit(struct svm_vcpu *vcpu) { (void)vcpu; }
void HvpRunCallout(struct callout *c) { (void)c; CHECK(!"no guest timer runs in this test"); }

void vm_exit_astpending(struct vcpu *vcpu, uint64_t rip)
{
    CHECK(rip == GUEST_RIP);
    vcpu->exitinfo.rip = rip;
    vcpu->exitinfo.inst_length = 0;
    vcpu->exitinfo.exitcode = VM_EXITCODE_BOGUS;
    Leaves++;
}

/* The guest was halted, so it may only go on with the interrupt */
__attribute__((sysv_abi)) void svm_launch(uint64_t pa, struct svm_regctx *gctx, uint64_t host_pa)
{
    (void)gctx;
    (void)host_pa;
    CHECK(pa == (ULONG_PTR)&Vmcb);
    Entries++;
    CHECK(Vmcb.ctrl.eventinj == (VMCB_EVENTINJ_VALID | VECTOR));
    CHECK(!Vcpu.HaltInGuest);
    Vmcb.ctrl.eventinj = 0;
    Vmcb.ctrl.exitcode = VMCB_EXIT_HLT;
    Vmcb.ctrl.nrip = Vmcb.state.rip + 1;
}

/* A thread of higher priority is there when the engine asks for the YieldFrom-th time, and gone YieldCount questions later */
static void Run(const char *Name, ULONG From, ULONG Count, ULONG Pending)
{
    struct vm_eventinfo Info = { &Vm.rendezvous_req_cpus, &Vm.suspend, &Vcpu.reqidle };
    ULONG Rounds = 0;

    Scenario = Name;
    YieldAsked = Entries = Leaves = 0;
    YieldFrom = From;
    YieldCount = Count;
    PendingAfter = Pending;
    memset(&Vmcb, 0, sizeof(Vmcb));
    SvmVcpu.asid.gen = 0;
    Vmcb.state.rflags = PSL_I;
    Vcpu.exitinfo.exitcode = VM_EXITCODE_HLT;
    Vcpu.Halted = TRUE;
    SvmVcpu.nextrip = GUEST_RIP - 1;

    while (Entries == 0)
    {
        if (++Rounds > 100)
            abort();
        CHECK(Vcpu.Halted);
        HvpBeginHalt(&Vcpu);
        CHECK(svm_run(&SvmVcpu, GUEST_RIP, &Pmap, &Info) == 0);
        Vcpu.Halted = Vcpu.HaltInGuest != 0;
        if (Entries == 0 && !Vcpu.Halted)
        {
            /* It left with the interrupt still to take, which the next run delivers */
            CHECK(vlapic_pending_intr(&Vlapic, NULL));
            CHECK(svm_run(&SvmVcpu, GUEST_RIP, &Pmap, &Info) == 0);
            Vcpu.Halted = Vcpu.HaltInGuest != 0;
        }
    }
    CHECK(Entries == 1);
    CHECK(!Vcpu.Halted);
    CHECK(Vcpu.exitinfo.exitcode == VM_EXITCODE_HLT);
    CHECK(HostAssertFailures == 0);
}

int main(void)
{
    struct sigaction Action = { SkipInstruction, { 0 }, SIGNAL_INFO, NULL };
    ULONG From, Count;

    if (sigaction(SIGNAL_ILLEGAL, &Action, NULL) != 0 || sigaction(SIGNAL_SEGMENT, &Action, NULL) != 0)
        return 1;

    Vm.LocalApic = TRUE;
    Vcpu.vm = &Vm;
    Vcpu.vlapic = &Vlapic;
    Softc.vm = &Vm;
    SvmVcpu.sc = &Softc;
    SvmVcpu.vcpu = &Vcpu;
    SvmVcpu.vmcb = &Vmcb;
    SvmVcpu.vmcb_pa = (ULONG_PTR)&Vmcb;
    host_vmcb = HostVmcb;
    nasid = 16;
    asid[0].gen = 1;
    asid[0].num = 1;

    Run("interrupt at once", 0, 0, 0);
    Run("interrupt after a while", 0, 0, 20);
    /* Every place where the thread can come, and every place where it can go again */
    for (From = 0; From < 6; From++)
    {
        for (Count = 1; Count < 6; Count++)
            Run("yield that is over again", From, Count, 20);
    }
    CHECK(Leaves != 0);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
