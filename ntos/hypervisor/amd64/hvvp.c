/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Virtual processor run loop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "hvrun.h"
#include "hvops.h"
#include "hvslat.h"
#include "vmm_host.h"
#include "vmm_lapic.h"
#include "vlapic.h"
#include "vlapic_priv.h"
#include "x86.h"

/* A halted guest keeps its processor, asleep in the guest, for this long; then the thread sleeps instead */
#define HV_HALT_MICROSECONDS 500
/* Kernel timers come up to a clock tick late, so the thread wakes this much before the guest's timer is due */
#define HV_WAKE_AHEAD_MICROSECONDS 1500
#define HV_POLL_MICROSECONDS 50

#define HV_ARCH_CAP_ITS_NO (1ULL << 62)

/* The bits that only say which processor defects are absent, or which VERW and IRET clear buffers */
#define HV_ARCH_CAPABILITIES (0x1ULL | 0x2ULL | 0x4ULL | 0x8ULL | 0x10ULL | 0x20ULL | 0x40ULL | 0x100ULL | 0x2000ULL | 0x4000ULL | \
                              0x8000ULL | 0x20000ULL | 0x80000ULL | 0x100000ULL | 0x1000000ULL | 0x4000000ULL | 0x8000000ULL | \
                              0x10000000ULL | HV_ARCH_CAP_ITS_NO)

const struct vmm_ops *HvpOps;

static EXT_CALLBACK HvpSleepTimerRoutine;

static ULONG HvpFpuSize = sizeof(XSAVE_FORMAT);
static ULONG64 HvpFpuMask;

C_ASSERT(FIELD_OFFSET(XSAVE_AREA, Header) == 512);

static
void
HvpSaveFpu(
    _Out_ PVOID Area)
{
    if (HvpFpuMask != 0)
        _xsave64(Area, HvpFpuMask);
    else
        _fxsave64(Area);
}

static
void
HvpRestoreFpu(
    _In_ PVOID Area)
{
    if (HvpFpuMask != 0)
        _xrstor64(Area, HvpFpuMask);
    else
        _fxrstor64(Area);
}

/*
 * The guest's FPU state stays in the processor from here until HvpUnloadFpu, across every VM exit
 * the engine handles. The files of the hypervisor are built without FPU instructions for that reason.
 */
static
void
HvpLoadFpu(
    _In_ struct vcpu *vcpu)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!vcpu->FpuLoaded);
    HvpSaveFpu(vcpu->HostFpu);
    HvpRestoreFpu(vcpu->GuestFpu);
    if (HvpFpuMask != 0 && vcpu->guest_xcr0 != HvpFpuMask)
        load_xcr(0, vcpu->guest_xcr0);
    vcpu->FpuLoaded = TRUE;
}

static
void
HvpUnloadFpu(
    _In_ struct vcpu *vcpu)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(vcpu->FpuLoaded);
    if (HvpFpuMask != 0)
    {
        vcpu->guest_xcr0 = rxcr(0);
        if (vcpu->guest_xcr0 != HvpFpuMask)
            load_xcr(0, HvpFpuMask);
    }
    HvpSaveFpu(vcpu->GuestFpu);
    HvpRestoreFpu(vcpu->HostFpu);
    vcpu->FpuLoaded = FALSE;
}

ULONG
HvpXsaveSize(void)
{
    return HvpFpuSize;
}

NTSTATUS
HvpStartEngine(void)
{
    static EX_PUSH_LOCK StartLock;
    static BOOLEAN Started;
    NTSTATUS Status = STATUS_SUCCESS;
    u_int Regs[4];

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&StartLock);
    if (!Started)
    {
        HvpInitializeProcessorFeatures();
        vmm_host_state_init();
        if (rcr4() & CR4_XSAVE)
        {
            HvpFpuMask = rxcr(0);
            cpuid_count(0xD, 0, Regs);
            HvpFpuSize = Regs[1];
        }

        if (vmm_is_intel())
            HvpOps = &vmm_ops_intel;
        else if (HvpCpuVendor == 2)
            HvpOps = &vmm_ops_amd;

        if (HvpOps == NULL)
        {
            Status = STATUS_HV_FEATURE_UNAVAILABLE;
        }
        else
        {
            _SEH2_TRY
            {
                if (vmmops_modinit(0) != 0)
                    Status = STATUS_HV_FEATURE_UNAVAILABLE;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        Started = NT_SUCCESS(Status);
    }
    ExReleasePushLockExclusive(&StartLock);
    KeLeaveCriticalRegion();
    return Status;
}

enum vcpu_state
vcpu_get_state(
    struct vcpu *vcpu,
    int *hostcpu)
{
    enum vcpu_state State = vcpu->state;

    if (hostcpu != NULL)
        *hostcpu = State == VCPU_RUNNING ? vcpu->hostcpu : NOCPU;
    return State;
}

static
void
HvpSetState(
    _In_ struct vcpu *vcpu,
    _In_ enum vcpu_state State)
{
    if (State == VCPU_RUNNING)
        vcpu->hostcpu = curcpu;
    InterlockedExchange((volatile LONG *)&vcpu->state, State);
}

/*
 * Callers make the event visible before they come here. The virtual processor publishes its state
 * before it looks for events, so either it sees the event or the state seen here tells how to reach it.
 */
void
vcpu_notify_event(
    struct vcpu *vcpu)
{
    KIRQL OldIrql;
    LONG State;

    HvpMemoryBarrier();
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    State = ReadAcquire((volatile LONG *)&vcpu->state);
    if (State == VCPU_RUNNING)
    {
        int Processor = vcpu->hostcpu;

        if (Processor != curcpu && ReadAcquire(&vcpu->Polling) == 0)
            ipi_cpu(Processor, 0);
    }
    else if (State == VCPU_SLEEPING)
    {
        KeSetEvent(&vcpu->WakeEvent, IO_NO_INCREMENT, FALSE);
    }
    KeLowerIrql(OldIrql);
}

/* The part of vcpu_notify_event that works at any IRQL. Returns false when the thread sleeps and has to be woken. */
bool
HvpNotifyFromInterrupt(
    struct vcpu *vcpu)
{
    LONG State;

    HvpMemoryBarrier();
    State = ReadAcquire((volatile LONG *)&vcpu->state);
    if (State == VCPU_RUNNING)
    {
        int Processor = vcpu->hostcpu;

        if (Processor != curcpu && ReadAcquire(&vcpu->Polling) == 0)
            ipi_cpu(Processor, 0);
    }
    return State != VCPU_SLEEPING;
}

void
vcpu_notify_lapic(
    struct vcpu *vcpu)
{
    vcpu_notify_event(vcpu);
}

void
HvpQueueEvent(
    struct vcpu *vcpu,
    LONG event)
{
    InterlockedOr(&vcpu->Events, event);
    InterlockedExchange((volatile LONG *)&vcpu->reqidle, 1);
    vcpu_notify_event(vcpu);
}

void
HvpSignalApicEoi(
    struct vcpu *vcpu,
    int vector)
{
    InterlockedOr(&vcpu->EoiMask[vector / 32], 1 << (vector % 32));
    InterlockedExchange((volatile LONG *)&vcpu->reqidle, 1);
}

int
vcpu_debugged(
    struct vcpu *vcpu)
{
    UNREFERENCED_PARAMETER(vcpu);
    return 0;
}

int
vcpu_trace_exceptions(
    struct vcpu *vcpu)
{
    UNREFERENCED_PARAMETER(vcpu);
    return 0;
}

int
vcpu_trap_wbinvd(
    struct vcpu *vcpu)
{
    UNREFERENCED_PARAMETER(vcpu);
    return 0;
}

int
vcpu_should_yield(
    struct vcpu *vcpu)
{
    PKTHREAD Thread = KeGetCurrentThread();

    UNREFERENCED_PARAMETER(vcpu);
    return KeShouldYieldProcessor() ||
           Thread->ApcState.KernelApcPending ||
           Thread->ApcState.UserApcPending;
}

cpuset_t
vm_active_cpus(
    struct vm *vm)
{
    cpuset_t Active;

    CPU_COPY(&vm->active_cpus, &Active);
    return Active;
}

uint16_t
vm_get_maxcpus(
    struct vm *vm)
{
    return vm->maxcpus;
}

int
vm_apicid2vcpuid(
    struct vm *vm,
    int apicid)
{
    int i;

    for (i = 0; i < HV_MAXIMUM_VPS; i++)
    {
        struct vcpu *vcpu = vm->vcpu[i];

        if (vcpu != NULL && vcpu->ApicId == (ULONG)apicid)
            return i;
    }
    return -1;
}

int
vm_suspend(
    struct vm *vm,
    enum vm_suspend_how how)
{
    InterlockedCompareExchange((volatile LONG *)&vm->suspend, how, VM_SUSPEND_NONE);
    return 0;
}

bool
HvpLocalApicMsrAllowed(
    struct vcpu *vcpu)
{
    return vcpu->vm->LocalApic && (vlapic_get_apicbase(vcpu->vlapic) & APICBASE_X2APIC) != 0;
}

int
HvpMapApicAccessPage(
    struct vm *vm,
    void *page)
{
    PFN_NUMBER Page = (PFN_NUMBER)(vtophys(page) >> PAGE_SHIFT);

    return NT_SUCCESS(HvpSlatMapPages(&vm->pmap,
                                      DEFAULT_APIC_BASE,
                                      &Page,
                                      1,
                                      HV_ACCESS_READ | HV_ACCESS_WRITE)) ? 0 : ENOMEM;
}

NTSTATUS
HvpCreateVm(
    struct vm *vm)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    vm->maxcpus = HV_MAXIMUM_VPS;
    _SEH2_TRY
    {
        vm->cookie = vmmops_init(vm, &vm->pmap);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

void
HvpDestroyVm(
    struct vm *vm)
{
    if (vm->cookie != NULL)
    {
        vmmops_cleanup(vm->cookie);
        vm->cookie = NULL;
    }
}

static
void
HvpResetFpu(
    _In_ struct vcpu *vcpu)
{
    PXSAVE_FORMAT Legacy = vcpu->GuestFpu;

    memset(vcpu->GuestFpu, 0, max(HvpFpuSize, sizeof(XSAVE_AREA)));
    Legacy->ControlWord = 0x037F;
    Legacy->MxCsr = 0x1F80;
    vcpu->guest_xcr0 = HvpFpuMask != 0 ? XFEATURE_ENABLED_X87 : 0;
}

static
void
HvpSetSegment(
    _In_ struct vcpu *vcpu,
    _In_ int Register,
    _In_ ULONG64 Base,
    _In_ ULONG Limit,
    _In_ ULONG Access,
    _In_ ULONG Selector)
{
    struct seg_desc Segment = { Base, Limit, Access };
    int Error;

    Error = vm_set_seg_desc(vcpu, Register, &Segment);
    if (Error == 0 && Register != VM_REG_GUEST_GDTR && Register != VM_REG_GUEST_IDTR)
        Error = vm_set_register(vcpu, Register, Selector);
    ASSERT(Error == 0);
}

/* The state after RESET, and after INIT except for the registers INIT keeps (Intel SDM volume 3, 11.1.1) */
static
void
HvpResetRegisters(
    _In_ struct vcpu *vcpu,
    _In_ BOOLEAN Init)
{
    static const int Zero[] =
    {
        VM_REG_GUEST_RAX, VM_REG_GUEST_RBX, VM_REG_GUEST_RCX, VM_REG_GUEST_RSI, VM_REG_GUEST_RDI,
        VM_REG_GUEST_RBP, VM_REG_GUEST_R8, VM_REG_GUEST_R9, VM_REG_GUEST_R10, VM_REG_GUEST_R11,
        VM_REG_GUEST_R12, VM_REG_GUEST_R13, VM_REG_GUEST_R14, VM_REG_GUEST_R15, VM_REG_GUEST_CR2,
        VM_REG_GUEST_CR3, VM_REG_GUEST_CR4, VM_REG_GUEST_RSP, VM_REG_GUEST_DR0, VM_REG_GUEST_DR1,
        VM_REG_GUEST_DR2, VM_REG_GUEST_DR3, VM_REG_GUEST_EFER, VM_REG_GUEST_INTR_SHADOW
    };
    static const int Data[] =
    {
        VM_REG_GUEST_DS, VM_REG_GUEST_ES, VM_REG_GUEST_FS, VM_REG_GUEST_GS, VM_REG_GUEST_SS
    };
    ULONG Index;

    vm_set_register(vcpu, VM_REG_GUEST_CR0, CR0_ET | CR0_NW | CR0_CD);
    for (Index = 0; Index < RTL_NUMBER_OF(Zero); Index++)
        vm_set_register(vcpu, Zero[Index], 0);
    WriteNoFence64(&vcpu->KnownCr4, 0);
    vm_set_register(vcpu, VM_REG_GUEST_RDX, cpu_id & 0x0FFF0FFF);
    vm_set_register(vcpu, VM_REG_GUEST_RFLAGS, 2);
    vm_set_register(vcpu, VM_REG_GUEST_RIP, 0xFFF0);
    vm_set_register(vcpu, VM_REG_GUEST_DR6, 0xFFFF0FF0);
    vm_set_register(vcpu, VM_REG_GUEST_DR7, 0x400);

    HvpSetSegment(vcpu, VM_REG_GUEST_CS, 0xFFFF0000, 0xFFFF, 0x9B, 0xF000);
    for (Index = 0; Index < RTL_NUMBER_OF(Data); Index++)
        HvpSetSegment(vcpu, Data[Index], 0, 0xFFFF, 0x93, 0);
    HvpSetSegment(vcpu, VM_REG_GUEST_LDTR, 0, 0xFFFF, 0x82, 0);
    HvpSetSegment(vcpu, VM_REG_GUEST_TR, 0, 0xFFFF, 0x8B, 0);
    HvpSetSegment(vcpu, VM_REG_GUEST_GDTR, 0, 0xFFFF, 0, 0);
    HvpSetSegment(vcpu, VM_REG_GUEST_IDTR, 0, 0xFFFF, 0, 0);

    vcpu->exitintinfo = 0;
    vcpu->nmi_pending = 0;
    vcpu->extint_pending = 0;
    vcpu->exception_pending = 0;
    vcpu->InterruptWindow = HV_WINDOW_CLOSED;
    vcpu->Halted = FALSE;
    vcpu->DeepHalt = FALSE;
    vcpu->SpecCtrl = 0;
    if (!Init)
        HvpResetFpu(vcpu);
}

NTSTATUS
HvpCreateVp(
    struct vm *vm,
    ULONG Index)
{
    NTSTATUS Status = STATUS_SUCCESS;
    struct vcpu *vcpu = NULL;
    SIZE_T FpuSize = max(HvpFpuSize, PAGE_SIZE);

    PAGED_CODE();

    if (Index >= HV_MAXIMUM_VPS)
        return STATUS_INVALID_PARAMETER;
    if (vm->vcpu[Index] != NULL)
    {
        if (!vm->vcpu[Index]->Deleted)
            return STATUS_OBJECT_NAME_COLLISION;
        Status = HvpResetVp(vm->vcpu[Index]);
        if (NT_SUCCESS(Status))
        {
            vm->vcpu[Index]->Deleted = FALSE;
            CPU_SET_ATOMIC(Index, &vm->active_cpus);
        }
        return Status;
    }

    _SEH2_TRY
    {
        vcpu = HvpAllocate(sizeof(*vcpu));
        mtx_init(&vcpu->mtx, "", NULL, 0);
        KeInitializeEvent(&vcpu->WakeEvent, SynchronizationEvent, FALSE);
        vcpu->vcpuid = Index;
        vcpu->ApicId = Index;
        vcpu->vm = vm;
        vcpu->state = VCPU_FROZEN;
        vcpu->hostcpu = NOCPU;
        vcpu->GuestFpu = HvpAllocate(FpuSize);
        vcpu->HostFpu = HvpAllocate(FpuSize);
        vcpu->SleepTimer = ExAllocateTimer(HvpSleepTimerRoutine, vcpu, EX_TIMER_HIGH_RESOLUTION);
        if (vcpu->SleepTimer == NULL)
            ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
        vcpu->cookie = vmmops_vcpu_init(vm->cookie, vcpu, Index);
        vcpu->vlapic = vmmops_vlapic_init(vcpu->cookie);
        HvpResetLocalApic(vcpu);
        vm_set_capability(vcpu, VM_CAP_HALT_EXIT, 1);
        vm_set_capability(vcpu, VM_CAP_UNRESTRICTED_GUEST, 1);
        vm_set_capability(vcpu, VM_CAP_ENABLE_INVPCID, 1);
        HvpResetRegisters(vcpu, FALSE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        if (vcpu != NULL)
        {
            if (vcpu->vlapic != NULL)
                vmmops_vlapic_cleanup(vcpu->vlapic);
            if (vcpu->cookie != NULL)
                vmmops_vcpu_cleanup(vcpu->cookie);
            if (vcpu->SleepTimer != NULL)
                ExDeleteTimer(vcpu->SleepTimer, TRUE, TRUE, NULL);
            HvpFree(vcpu->HostFpu);
            HvpFree(vcpu->GuestFpu);
            HvpFree(vcpu);
        }
        return Status;
    }

    InterlockedExchangePointer((PVOID *)&vm->vcpu[Index], vcpu);
    CPU_SET_ATOMIC(Index, &vm->active_cpus);
    return STATUS_SUCCESS;
}

/* The owner guarantees that nothing runs the virtual processor or sends to it any more */
void
HvpDeleteVp(
    struct vm *vm,
    ULONG Index)
{
    struct vcpu *vcpu = vm->vcpu[Index];

    PAGED_CODE();
    ASSERT(vcpu->state == VCPU_FROZEN);

    CPU_CLR_ATOMIC(Index, &vm->active_cpus);
    InterlockedExchangePointer((PVOID *)&vm->vcpu[Index], NULL);
    vmmops_vlapic_cleanup(vcpu->vlapic);
    vmmops_vcpu_cleanup(vcpu->cookie);
    ExDeleteTimer(vcpu->SleepTimer, TRUE, TRUE, NULL);
    HvpFree(vcpu->HostFpu);
    HvpFree(vcpu->GuestFpu);
    HvpFree(vcpu);
}

/* Whoever runs a virtual processor or touches its registers has to own it */
BOOLEAN
HvpClaimVp(
    struct vcpu *vcpu)
{
    return InterlockedCompareExchange(&vcpu->Claimed, 1, 0) == 0;
}

void
HvpReleaseVp(
    struct vcpu *vcpu)
{
    LONG Previous = InterlockedExchange(&vcpu->Claimed, 0);

    ASSERT(Previous == 1);
    UNREFERENCED_PARAMETER(Previous);
}

/*
 * While time is suspended, the time stamp counters of all virtual processors can be set from one
 * point in time, which is what keeps them in step with each other.
 */
void
HvpSuspendTime(
    struct vm *vm)
{
    InterlockedCompareExchange64(&vm->TscFrozenAt, (LONG64)__rdtsc(), 0);
}

void
HvpResumeTime(
    struct vm *vm)
{
    LONG64 FrozenAt, Elapsed;
    ULONG Index;

    if (ReadNoFence64(&vm->TscFrozenAt) == 0)
        return;
    FrozenAt = InterlockedExchange64(&vm->TscFrozenAt, 0);
    if (FrozenAt == 0)
        return;
    Elapsed = (LONG64)__rdtsc() - FrozenAt;
    for (Index = 0; Index < HV_MAXIMUM_VPS; Index++)
    {
        struct vcpu *vcpu = ReadPointerAcquire((PVOID *)&vm->vcpu[Index]);

        if (vcpu != NULL)
            InterlockedExchangeAdd64(&vcpu->TscAdjust, -Elapsed);
    }
}

NTSTATUS
HvpResetVp(
    struct vcpu *vcpu)
{
    if (!HvpClaimVp(vcpu))
        return STATUS_DEVICE_BUSY;
    InterlockedExchange(&vcpu->Events, 0);
    HvpResetRegisters(vcpu, FALSE);
    HvpResetLocalApic(vcpu);
    vcpu->WaitForSipi = FALSE;
    HvpReleaseVp(vcpu);
    return STATUS_SUCCESS;
}

/*
 * Other virtual processors may be about to send to this one, so the object stays until the virtual
 * machine goes. Creating the virtual processor again takes the same object.
 */
NTSTATUS
HvpRetireVp(
    struct vcpu *vcpu)
{
    if (!HvpClaimVp(vcpu))
        return STATUS_DEVICE_BUSY;
    CPU_CLR_ATOMIC(vcpu->vcpuid, &vcpu->vm->active_cpus);
    vcpu->Deleted = TRUE;
    HvpReleaseVp(vcpu);
    return HvpResetVp(vcpu);
}

static
void
HvpProcessEvents(
    _In_ struct vcpu *vcpu)
{
    LONG Events = InterlockedAnd(&vcpu->Events, ~(HV_EVENT_INIT | HV_EVENT_SIPI));

    if (Events & HV_EVENT_INIT)
    {
        HvpResetRegisters(vcpu, TRUE);
        HvpResetLocalApic(vcpu);
        vcpu->WaitForSipi = vcpu->vcpuid != 0;
    }
    if ((Events & HV_EVENT_SIPI) && vcpu->WaitForSipi)
    {
        ULONG Vector = vcpu->SipiVector & 0xFF;

        HvpSetSegment(vcpu, VM_REG_GUEST_CS, Vector << 12, 0xFFFF, 0x9B, Vector << 8);
        vm_set_register(vcpu, VM_REG_GUEST_RIP, 0);
        vcpu->WaitForSipi = FALSE;
        vcpu->Halted = FALSE;
    }
}

/* Whether the guest has an NMI or an interrupt it can take, which ends its halt */
static
BOOLEAN
HvpGuestWakes(
    _In_ struct vcpu *vcpu,
    _In_ BOOLEAN InterruptsEnabled)
{
    if (vm_nmi_pending(vcpu))
        return TRUE;
    return InterruptsEnabled &&
           (vm_extint_pending(vcpu) || (vcpu->vm->LocalApic && vlapic_pending_intr(vcpu->vlapic, NULL)));
}

static
BOOLEAN
HvpWakeConditionMet(
    _In_ struct vcpu *vcpu,
    _In_ BOOLEAN InterruptsEnabled)
{
    if (vcpu->reqidle || vcpu->vm->suspend)
        return TRUE;
    if (vcpu->WaitForSipi)
        return FALSE;
    return HvpGuestWakes(vcpu, InterruptsEnabled);
}

static
ULONG64
HvpMicroseconds(
    _In_ ULONG Count)
{
    return tsc_freq / 1000000 * Count;
}

/*
 * Runs the guest's timer when it is due, and returns how many ticks the guest may run at most before
 * the engine has to come back here. Called with interrupts disabled, right before the guest is entered.
 */
int64_t
HvpTimeLeft(
    struct vcpu *vcpu)
{
    struct callout *Timer = &vcpu->vlapic->callout;
    ULONG64 Now, Limit = MAXLONG64;

    if (Timer->Pending)
    {
        HvpRunCallout(Timer);
        if (Timer->Pending)
            Limit = Timer->Deadline;
    }
    if (vcpu->HaltInGuest)
    {
        Now = __rdtsc();
        if (Now >= vcpu->HaltLimit)
        {
            vcpu->reqidle = 1;
            return 0;
        }
        Limit = min(Limit, vcpu->HaltLimit);
    }
    if (Limit == MAXLONG64)
        return MAXLONG64;
    Now = __rdtsc();
    return Limit > Now ? (int64_t)(Limit - Now) : 0;
}

/* The guest stays in its HLT state for a while, and past its timer's deadline when that comes first */
static
void
HvpBeginHalt(
    _In_ struct vcpu *vcpu)
{
    ULONG64 Deadline;

    ASSERT(vcpu->Halted);
    vcpu->HaltInGuest = 1;
    vcpu->HaltLimit = __rdtsc() + HvpMicroseconds(HV_HALT_MICROSECONDS);
    if (vcpu->vlapic->callout.Pending)
    {
        Deadline = vcpu->vlapic->callout.Deadline;
        if (Deadline < vcpu->HaltLimit + HvpMicroseconds(HV_WAKE_AHEAD_MICROSECONDS))
            vcpu->HaltLimit = max(vcpu->HaltLimit, Deadline + HvpMicroseconds(10));
    }
}

/*
 * Called by the engine on a halt of the guest, before it leaves its run loop. A guest with a local APIC
 * halts in place; anything its owner has to see sets reqidle, which ends the run as before.
 */
bool
HvpHaltInPlace(
    struct vcpu *vcpu)
{
    if (!vcpu->vm->LocalApic)
        return false;
    vcpu->Halted = TRUE;
    HvpBeginHalt(vcpu);
    return true;
}

/*
 * Waits a short while in the host for a guest that has just halted to be woken, which then takes no IPI:
 * a sender that sees Polling leaves the event to this loop. Returns true when the halt is over because the
 * guest has an NMI or an interrupt to take; anything else that ends the wait leaves the guest halted.
 */
bool
HvpPollHalt(
    struct vcpu *vcpu,
    bool InterruptsEnabled)
{
    ULONG64 End = __rdtsc() + HvpMicroseconds(HV_POLL_MICROSECONDS);
    BOOLEAN Wake;
    LONG Previous;

    ASSERT(vcpu->HaltInGuest);
    Previous = InterlockedExchange(&vcpu->Polling, 1);
    ASSERT(Previous == 0);
    for (;;)
    {
        HvpTimeLeft(vcpu);
        Wake = HvpGuestWakes(vcpu, InterruptsEnabled);
        if (Wake || vcpu->reqidle || vcpu->vm->suspend || vcpu_should_yield(vcpu) || __rdtsc() >= End)
            break;
        YieldProcessor();
    }
    Previous = InterlockedExchange(&vcpu->Polling, 0);
    ASSERT(Previous == 1);
    /* A sender that still saw the flag sent no IPI, so look again now that it is clear */
    if (!Wake)
        Wake = HvpGuestWakes(vcpu, InterruptsEnabled);
    if (Wake)
        vcpu->HaltInGuest = 0;
    return Wake;
}

static
VOID
NTAPI
HvpSleepTimerRoutine(
    _In_ PEX_TIMER Timer,
    _In_opt_ PVOID Context)
{
    struct vcpu *vcpu = Context;

    UNREFERENCED_PARAMETER(Timer);
    InterlockedExchange64((volatile LONG64 *)&vcpu->TimerDeadline, 0);
    vcpu_notify_event(vcpu);
}

void
HvpArmTimer(
    struct vcpu *vcpu,
    ULONG64 Deadline,
    ULONG64 Cycles)
{
    ASSERT((LONG64)Cycles > 0);
    vcpu->TimerDeadline = Deadline;
    ExSetTimer(vcpu->SleepTimer, -(LONG64)HvpDivide128(__umulh(Cycles, 10000000), Cycles * 10000000, tsc_freq) - 1, 0, NULL);
}

/*
 * Sleeps until there is something for the guest or for its owner, or until its timer is nearly due.
 * Returns anything but STATUS_SUCCESS when the thread has to go back to user mode.
 */
static
NTSTATUS
HvpWaitForWork(
    _In_ struct vcpu *vcpu)
{
    struct callout *Timer = &vcpu->vlapic->callout;
    ULONG64 RFlags, Now, Ahead = HvpMicroseconds(HV_WAKE_AHEAD_MICROSECONDS);
    BOOLEAN InterruptsEnabled, Armed = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    vm_get_register(vcpu, VM_REG_GUEST_RFLAGS, &RFlags);
    InterruptsEnabled = (RFlags & PSL_I) != 0;

    for (;;)
    {
        HvpSetState(vcpu, VCPU_SLEEPING);
        if (HvpWakeConditionMet(vcpu, InterruptsEnabled))
            break;
        if (Timer->Pending)
        {
            Now = __rdtsc();
            if ((ULONG64)Timer->Deadline <= Now + Ahead)
                break;
            /* Interrupt time may run ahead of the TSC, so the sleep timer can go off early: arm it for what is left */
            HvpArmTimer(vcpu, 0, Timer->Deadline - Ahead - Now);
            Armed = TRUE;
        }
        /* A critical region holds back the APCs that end or suspend the thread */
        KeLeaveCriticalRegion();
        ASSERT(!KeAreApcsDisabled());
        Status = KeWaitForSingleObject(&vcpu->WakeEvent, UserRequest, UserMode, FALSE, NULL);
        KeEnterCriticalRegion();
        if (Status != STATUS_SUCCESS)
            break;
    }
    if (Armed)
        ExCancelTimer(vcpu->SleepTimer, NULL);
    HvpSetState(vcpu, VCPU_FROZEN);
    return Status;
}

static
void
HvpFillSegment(
    _In_ struct vcpu *vcpu,
    _In_ int Register,
    _Out_ WHV_X64_SEGMENT_REGISTER *Segment)
{
    struct seg_desc Descriptor = { 0 };
    ULONG64 Selector = 0;

    vm_get_seg_desc(vcpu, Register, &Descriptor);
    vm_get_register(vcpu, Register, &Selector);
    Segment->Base = Descriptor.base;
    Segment->Limit = Descriptor.limit;
    Segment->Selector = (UINT16)Selector;
    Segment->Attributes = SEG_DESC_UNUSABLE(Descriptor.access) ? 0 : (UINT16)Descriptor.access;
}

static
void
HvpFillExitContext(
    _In_ struct vcpu *vcpu,
    _In_ WHV_RUN_VP_EXIT_REASON Reason,
    _In_ ULONG InstructionLength,
    _Out_ WHV_RUN_VP_EXIT_CONTEXT *Exit)
{
    WHV_X64_VP_EXECUTION_STATE State = { 0 };
    ULONG64 Cr0 = 0, Efer = 0, Shadow = 0, Dr7 = 0;

    RtlZeroMemory(Exit, sizeof(*Exit));
    Exit->ExitReason = Reason;

    HvpNoteCr4(vcpu);
    HvpFillSegment(vcpu, VM_REG_GUEST_CS, &Exit->VpContext.Cs);
    vm_get_register(vcpu, VM_REG_GUEST_CR0, &Cr0);
    vm_get_register(vcpu, VM_REG_GUEST_EFER, &Efer);
    if (vcpu->DebugRegisters)
        vm_get_register(vcpu, VM_REG_GUEST_DR7, &Dr7);
    vm_get_register(vcpu, VM_REG_GUEST_INTR_SHADOW, &Shadow);
    vm_get_register(vcpu, VM_REG_GUEST_RFLAGS, &Exit->VpContext.Rflags);

    State.Cpl = Exit->VpContext.Cs.DescriptorPrivilegeLevel;
    if ((Cr0 & CR0_PE) == 0)
        State.Cpl = 0;
    else if (Exit->VpContext.Rflags & PSL_VM)
        State.Cpl = 3;
    State.Cr0Pe = (Cr0 & CR0_PE) != 0;
    State.Cr0Am = (Cr0 & CR0_AM) != 0;
    State.EferLma = (Efer & EFER_LMA) != 0;
    State.DebugActive = (Dr7 & 0xFF) != 0;
    State.InterruptionPending = (vcpu->exitintinfo & VM_INTINFO_VALID) != 0;
    State.InterruptShadow = Shadow != 0;
    Exit->VpContext.ExecutionState = State;
    Exit->VpContext.InstructionLength = (UINT8)InstructionLength;
    Exit->VpContext.Cr8 = (UINT8)vlapic_get_cr8(vcpu->vlapic);
    Exit->VpContext.Rip = vcpu->nextrip;
}

static
void
HvpDescribePaging(
    _In_ struct vcpu *vcpu,
    _Out_ struct vm_guest_paging *Paging)
{
    WHV_X64_SEGMENT_REGISTER Cs, Ss;
    ULONG64 Cr0, Cr4, Efer, RFlags;

    vm_get_register(vcpu, VM_REG_GUEST_CR0, &Cr0);
    vm_get_register(vcpu, VM_REG_GUEST_CR3, &Paging->cr3);
    vm_get_register(vcpu, VM_REG_GUEST_CR4, &Cr4);
    vm_get_register(vcpu, VM_REG_GUEST_EFER, &Efer);
    vm_get_register(vcpu, VM_REG_GUEST_RFLAGS, &RFlags);
    HvpFillSegment(vcpu, VM_REG_GUEST_CS, &Cs);
    HvpFillSegment(vcpu, VM_REG_GUEST_SS, &Ss);

    if ((Cr0 & CR0_PE) == 0)
        Paging->cpu_mode = CPU_MODE_REAL;
    else if ((Efer & EFER_LMA) == 0)
        Paging->cpu_mode = CPU_MODE_PROTECTED;
    else
        Paging->cpu_mode = Cs.Long ? CPU_MODE_64BIT : CPU_MODE_COMPATIBILITY;

    if ((Cr0 & CR0_PG) == 0)
        Paging->paging_mode = PAGING_MODE_FLAT;
    else if ((Cr4 & CR4_PAE) == 0)
        Paging->paging_mode = PAGING_MODE_32;
    else if (Efer & EFER_LME)
        Paging->paging_mode = (Cr4 & CR4_LA57) ? PAGING_MODE_64_LA57 : PAGING_MODE_64;
    else
        Paging->paging_mode = PAGING_MODE_PAE;

    if ((Cr0 & CR0_PE) == 0)
        Paging->cpl = 0;
    else
        Paging->cpl = (RFlags & PSL_VM) ? 3 : Ss.DescriptorPrivilegeLevel;
}

/* Copies the instruction at the guest's instruction pointer, as far as its pages can be read */
static
ULONG
HvpCopyInstruction(
    _In_ struct vcpu *vcpu,
    _In_ const WHV_VP_EXIT_CONTEXT *Context,
    _Out_writes_(16) PUCHAR Bytes)
{
    struct vm_guest_paging Paging;
    ULONG64 Address, Gpa;
    ULONG Copied = 0, Step;
    int Fault;
    PVOID Source, Cookie;

    HvpDescribePaging(vcpu, &Paging);
    Address = Context->Rip;
    if (Paging.cpu_mode != CPU_MODE_64BIT)
        Address = (ULONG)(Address + Context->Cs.Base);

    while (Copied < VIE_INST_SIZE)
    {
        Fault = 0;
        if (vm_gla2gpa_nofault(vcpu, &Paging, Address + Copied, VM_PROT_EXECUTE, &Gpa, &Fault) != 0 || Fault)
            break;
        Step = min((ULONG)VIE_INST_SIZE - Copied, PAGE_SIZE - BYTE_OFFSET(Gpa));
        Source = vm_gpa_hold(vcpu, Gpa, Step, VM_PROT_READ, &Cookie);
        if (Source == NULL)
            break;
        memcpy(Bytes + Copied, Source, Step);
        vm_gpa_release(Cookie);
        Copied += Step;
    }
    return Copied;
}

static
BOOLEAN
HvpTakeEoi(
    _In_ struct vcpu *vcpu,
    _Out_ PULONG Vector)
{
    ULONG Index, Bit;

    for (Index = 0; Index < RTL_NUMBER_OF(vcpu->EoiMask); Index++)
    {
        if (BitScanForward(&Bit, vcpu->EoiMask[Index]))
        {
            InterlockedAnd(&vcpu->EoiMask[Index], ~(1L << Bit));
            *Vector = Index * 32 + Bit;
            return TRUE;
        }
    }
    return FALSE;
}

/* Emulates an access to the xAPIC registers. Returns FALSE when the address is not the local APIC's. */
static
BOOLEAN
HvpEmulateLocalApic(
    _In_ struct vcpu *vcpu,
    _In_ struct vm_exit *vme,
    _Out_ NTSTATUS *Status)
{
    struct vm_guest_paging *Paging = &vme->u.inst_emul.paging;
    struct vie *Vie = &vme->u.inst_emul.vie;
    uint64_t Gpa = vme->u.inst_emul.gpa;
    int Error = 0, Fault = 0;
    bool Return = false;

    if (!vcpu->vm->LocalApic || trunc_page(Gpa) != DEFAULT_APIC_BASE)
        return FALSE;
    if ((vlapic_get_apicbase(vcpu->vlapic) & (APICBASE_ENABLED | APICBASE_X2APIC)) != APICBASE_ENABLED)
        return FALSE;

    *Status = STATUS_SUCCESS;
    if (Vie->num_valid == 0)
        Error = vmm_fetch_instruction(vcpu, Paging, vme->rip + vme->u.inst_emul.cs_base, VIE_INST_SIZE, Vie, &Fault);
    if (Error == 0 && Fault)
        return TRUE;
    if (Error == 0)
        Error = vmm_decode_instruction(vcpu, vme->u.inst_emul.gla, Paging->cpu_mode, vme->u.inst_emul.cs_d, Vie);
    if (Error == 0)
    {
        vcpu->nextrip += Vie->num_processed;
        Error = vmm_emulate_instruction(vcpu, Gpa, Vie, Paging, lapic_mmio_read, lapic_mmio_write, &Return);
    }
    if (Error != 0)
        *Status = STATUS_UNSUCCESSFUL;
    return TRUE;
}

static
void
HvpFillMemoryAccess(
    _In_ struct vcpu *vcpu,
    _In_ ULONG64 Gpa,
    _In_ ULONG64 Gva,
    _In_ BOOLEAN GvaValid,
    _In_ ULONG Access,
    _In_ BOOLEAN Unmapped,
    _Out_ WHV_RUN_VP_EXIT_CONTEXT *Exit)
{
    HvpFillExitContext(vcpu, WHvRunVpExitReasonMemoryAccess, 0, Exit);
    Exit->MemoryAccess.AccessInfo.AccessType = (Access & HV_ACCESS_WRITE) ? WHvMemoryAccessWrite :
                                               (Access & HV_ACCESS_EXECUTE) ? WHvMemoryAccessExecute :
                                               WHvMemoryAccessRead;
    Exit->MemoryAccess.AccessInfo.GpaUnmapped = Unmapped;
    Exit->MemoryAccess.AccessInfo.GvaValid = GvaValid;
    Exit->MemoryAccess.Gpa = Gpa;
    Exit->MemoryAccess.Gva = Gva;
    if ((Access & HV_ACCESS_EXECUTE) == 0)
        Exit->MemoryAccess.InstructionByteCount = (UINT8)HvpCopyInstruction(vcpu, &Exit->VpContext, Exit->MemoryAccess.InstructionBytes);
}

static
void
HvpFinishMsrRead(
    _In_ struct vcpu *vcpu,
    _In_ ULONG64 Value)
{
    vm_set_register(vcpu, VM_REG_GUEST_RAX, (ULONG)Value);
    vm_set_register(vcpu, VM_REG_GUEST_RDX, Value >> 32);
    vcpu->nextrip += 2;
}

static
ULONG64
HvpSpecCtrlMask(void)
{
    ULONG64 Mask = 1;

    if (cpu_stdext_feature3 & CPUID_STDEXT3_STIBP)
        Mask |= 2;
    if (cpu_stdext_feature3 & CPUID_STDEXT3_SSBD)
        Mask |= 4;
    if (HvpStdextSubleaf2 & HV_CPUID_BHI_CTRL)
        Mask |= HV_SPEC_CTRL_BHI_DIS_S;
    return Mask;
}

/* Processors with the indirect target selection defect (Intel, INTEL-SA-01153); others can say that they lack it */
static
BOOLEAN
HvpIndirectTargetDefect(void)
{
    ULONG Model = ((cpu_id >> 4) & 0xF) | ((cpu_id >> 12) & 0xF0);

    if (((cpu_id >> 8) & 0xF) != 6)
        return FALSE;
    switch (Model)
    {
        case 0x55: case 0x6A: case 0x6C: case 0x7D: case 0x7E: case 0x8C: case 0x8D:
        case 0x8E: case 0x9E: case 0xA5: case 0xA6: case 0xA7:
            return TRUE;
        default:
            return FALSE;
    }
}

/* MSRs the engine leaves alone. Returns FALSE when the owner of the virtual machine has to see the access. */
static
BOOLEAN
HvpHandleMsr(
    _In_ struct vcpu *vcpu,
    _In_ ULONG Msr,
    _In_ BOOLEAN Write,
    _In_ ULONG64 Value)
{
    WHV_X64_MSR_EXIT_BITMAP Exits = { .AsUINT64 = vcpu->vm->MsrExitBitmap };
    BOOLEAN Unhandled = (vcpu->vm->ExtendedVmExits & 2) != 0;

    if (HvpEnlightenedMsr(vcpu, Msr, Write, Value))
        return TRUE;

    if (Msr == MSR_APICBASE && Write)
    {
        if (Exits.ApicBaseMsrWrite)
            return FALSE;
        if (!vcpu->vm->LocalApic || HvpSetApicBase(vcpu, Value) != 0)
        {
            vm_inject_gp(vcpu);
            return TRUE;
        }
        vcpu->nextrip += 2;
        return TRUE;
    }

    if (Msr == MSR_IA32_ARCH_CAP && !Write && (cpu_stdext_feature3 & CPUID_STDEXT3_ARCH_CAP))
    {
        Value = cpu_ia32_arch_caps;
        if (!HvpIndirectTargetDefect())
            Value |= HV_ARCH_CAP_ITS_NO;
        HvpFinishMsrRead(vcpu, Value & HV_ARCH_CAPABILITIES);
        return TRUE;
    }

    if (Msr == MSR_IA32_SPEC_CTRL && (cpu_stdext_feature3 & CPUID_STDEXT3_IBPB))
    {
        if (!Write)
        {
            HvpFinishMsrRead(vcpu, vcpu->SpecCtrl);
            return TRUE;
        }
        if (Value & ~HvpSpecCtrlMask())
        {
            vm_inject_gp(vcpu);
            return TRUE;
        }
        vcpu->SpecCtrl = Value;
        vcpu->nextrip += 2;
        return TRUE;
    }

    if (Unhandled)
        return FALSE;

    vm_inject_gp(vcpu);
    return TRUE;
}

NTSTATUS
HvpRunVp(
    struct vcpu *vcpu,
    WHV_RUN_VP_EXIT_CONTEXT *Exit)
{
    struct vm *vm = vcpu->vm;
    struct vm_exit *vme = &vcpu->exitinfo;
    struct vm_eventinfo Info = { &vm->rendezvous_req_cpus, &vm->suspend, &vcpu->reqidle };
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Done = FALSE;
    ULONG Vector, Access;
    ULONG64 Value;
    int Error;

    PAGED_CODE();

    ASSERT(vcpu->Claimed);
    KeEnterCriticalRegion();

    while (!Done && NT_SUCCESS(Status))
    {
        /* Let a suspension or another kernel APC in */
        KeLeaveCriticalRegion();
        KeEnterCriticalRegion();

        InterlockedExchange((volatile LONG *)&vcpu->reqidle, 0);
        HvpMemoryBarrier();
        if (vcpu->Events != 0)
            HvpProcessEvents(vcpu);

        if (vm->suspend != 0)
        {
            HvpFillExitContext(vcpu, WHvRunVpExitReasonUnrecoverableException, 0, Exit);
            break;
        }
        if (HvpTakeEoi(vcpu, &Vector))
        {
            HvpFillExitContext(vcpu, WHvRunVpExitReasonX64ApicEoi, 0, Exit);
            Exit->ApicEoi.InterruptVector = Vector;
            break;
        }
        if (vcpu->InterruptWindow == HV_WINDOW_OPEN)
        {
            vcpu->InterruptWindow = HV_WINDOW_CLOSED;
            HvpFillExitContext(vcpu, WHvRunVpExitReasonX64InterruptWindow, 0, Exit);
            Exit->InterruptWindow.DeliverableType = WHvX64PendingInterrupt;
            break;
        }
        if (InterlockedAnd(&vcpu->Events, ~HV_EVENT_CANCEL) & HV_EVENT_CANCEL)
        {
            HvpFillExitContext(vcpu, WHvRunVpExitReasonCanceled, 0, Exit);
            Exit->CancelReason.CancelReason = WHvRunVpCancelReasonUser;
            break;
        }
        if (KeGetCurrentThread()->ApcState.UserApcPending || PsIsThreadTerminating(PsGetCurrentThread()))
        {
            HvpFillExitContext(vcpu, WHvRunVpExitReasonCanceled, 0, Exit);
            Exit->CancelReason.CancelReason = WHvRunVpCancelReasonUser;
            break;
        }

        if (vcpu->WaitForSipi || vcpu->DeepHalt)
        {
            /* Success means that the guest may have something to do, which halting in the guest finds out */
            vcpu->DeepHalt = HvpWaitForWork(vcpu) != STATUS_SUCCESS;
            continue;
        }
        if (vcpu->Halted)
            HvpBeginHalt(vcpu);

        HvpResumeTime(vm);
        if (ReadNoFence64(&vcpu->TscAdjust) != 0)
        {
            Value = __rdtsc() + vcpu->tsc_offset + InterlockedExchange64(&vcpu->TscAdjust, 0);
            if (vmm_is_intel())
                vmx_hv_msr(vcpu->cookie, MSR_TSC, &Value, true);
            else
                svm_hv_msr(vcpu->cookie, MSR_TSC, &Value, true);
        }

        critical_enter();
        HvpLoadFpu(vcpu);
        HvpSetState(vcpu, VCPU_RUNNING);
        Value = __rdtsc();
        Error = vmmops_run(vcpu->cookie, vcpu->nextrip, &vm->pmap, &Info);
        HvpSetState(vcpu, VCPU_FROZEN);
        vcpu->RunCycles += __rdtsc() - Value;
        HvpUnloadFpu(vcpu);
        critical_exit();

        if (Error != 0)
        {
            Status = STATUS_HV_INVALID_VP_STATE;
            break;
        }

        vcpu->nextrip = vme->rip + vme->inst_length;
        if (vcpu->Halted)
        {
            vcpu->Halted = vcpu->HaltInGuest != 0;
            vcpu->DeepHalt = vcpu->Halted && __rdtsc() >= vcpu->HaltLimit;
            vcpu->HaltInGuest = 0;
        }
        switch (vme->exitcode)
        {
            case VM_EXITCODE_BOGUS:
            case VM_EXITCODE_REQIDLE:
            case VM_EXITCODE_RENDEZVOUS:
            case VM_EXITCODE_SUSPENDED:
                break;

            case VM_EXITCODE_HLT:
                if (vm->LocalApic)
                {
                    vcpu->Halted = TRUE;
                    break;
                }
                HvpFillExitContext(vcpu, WHvRunVpExitReasonX64Halt, vme->inst_length, Exit);
                Done = TRUE;
                break;

            case VM_EXITCODE_IOAPIC_EOI:
                HvpSignalApicEoi(vcpu, vme->u.ioapic_eoi.vector);
                break;

            case VM_EXITCODE_PAGING:
                Access = vme->u.paging.fault_type == VM_PROT_WRITE ? HV_ACCESS_WRITE :
                         vme->u.paging.fault_type == VM_PROT_EXECUTE ? HV_ACCESS_EXECUTE : HV_ACCESS_READ;
                Status = HvpResolveGuestFault(vm, vme->u.paging.gpa, Access);
                if (Status == STATUS_ACCESS_DENIED || Status == STATUS_NOT_FOUND)
                {
                    HvpFillMemoryAccess(vcpu, vme->u.paging.gpa, 0, FALSE, Access, Status == STATUS_NOT_FOUND, Exit);
                    Status = STATUS_SUCCESS;
                    Done = TRUE;
                }
                break;

            case VM_EXITCODE_INST_EMUL:
                if (HvpEmulateLocalApic(vcpu, vme, &Status))
                    break;
                HvpFillMemoryAccess(vcpu,
                                    vme->u.inst_emul.gpa,
                                    vme->u.inst_emul.gla,
                                    vme->u.inst_emul.gla != ~0ULL,
                                    vme->u.inst_emul.access == VM_PROT_WRITE ? HV_ACCESS_WRITE :
                                    vme->u.inst_emul.access == VM_PROT_EXECUTE ? HV_ACCESS_EXECUTE : HV_ACCESS_READ,
                                    TRUE,
                                    Exit);
                Done = TRUE;
                break;

            case VM_EXITCODE_INOUT:
            case VM_EXITCODE_INOUT_STR:
                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonX64IoPortAccess, vme->inst_length, Exit);
                Exit->IoPortAccess.AccessInfo.IsWrite = !vme->u.inout.in;
                Exit->IoPortAccess.AccessInfo.AccessSize = vme->u.inout.bytes;
                Exit->IoPortAccess.AccessInfo.StringOp = vme->u.inout.string;
                Exit->IoPortAccess.AccessInfo.RepPrefix = vme->u.inout.rep;
                Exit->IoPortAccess.PortNumber = vme->u.inout.port;
                vm_get_register(vcpu, VM_REG_GUEST_RAX, &Exit->IoPortAccess.Rax);
                if (vme->u.inout.string)
                {
                    vm_get_register(vcpu, VM_REG_GUEST_RCX, &Exit->IoPortAccess.Rcx);
                    vm_get_register(vcpu, VM_REG_GUEST_RSI, &Exit->IoPortAccess.Rsi);
                    vm_get_register(vcpu, VM_REG_GUEST_RDI, &Exit->IoPortAccess.Rdi);
                    HvpFillSegment(vcpu, VM_REG_GUEST_DS, &Exit->IoPortAccess.Ds);
                    HvpFillSegment(vcpu, VM_REG_GUEST_ES, &Exit->IoPortAccess.Es);
                    Exit->IoPortAccess.InstructionByteCount = (UINT8)HvpCopyInstruction(vcpu,
                                                                                        &Exit->VpContext,
                                                                                        Exit->IoPortAccess.InstructionBytes);
                }
                Done = TRUE;
                break;

            case VM_EXITCODE_RDMSR:
            case VM_EXITCODE_WRMSR:
                Value = vme->exitcode == VM_EXITCODE_WRMSR ? vme->u.msr.wval : 0;
                vcpu->nextrip = vme->rip;
                if (HvpHandleMsr(vcpu, vme->u.msr.code, vme->exitcode == VM_EXITCODE_WRMSR, Value))
                    break;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonX64MsrAccess, vme->inst_length, Exit);
                Exit->MsrAccess.AccessInfo.IsWrite = vme->exitcode == VM_EXITCODE_WRMSR;
                Exit->MsrAccess.MsrNumber = vme->u.msr.code;
                vm_get_register(vcpu, VM_REG_GUEST_RAX, &Exit->MsrAccess.Rax);
                vm_get_register(vcpu, VM_REG_GUEST_RDX, &Exit->MsrAccess.Rdx);
                Done = TRUE;
                break;

            case VM_EXITCODE_HV_CPUID:
            {
                uint32_t Regs[4];

                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonX64Cpuid, vme->inst_length, Exit);
                vm_get_register(vcpu, VM_REG_GUEST_RAX, &Exit->CpuidAccess.Rax);
                vm_get_register(vcpu, VM_REG_GUEST_RBX, &Exit->CpuidAccess.Rbx);
                vm_get_register(vcpu, VM_REG_GUEST_RCX, &Exit->CpuidAccess.Rcx);
                vm_get_register(vcpu, VM_REG_GUEST_RDX, &Exit->CpuidAccess.Rdx);
                HvpDefaultCpuid(vcpu, (uint32_t)Exit->CpuidAccess.Rax, (uint32_t)Exit->CpuidAccess.Rcx, Regs);
                Exit->CpuidAccess.DefaultResultRax = Regs[0];
                Exit->CpuidAccess.DefaultResultRbx = Regs[1];
                Exit->CpuidAccess.DefaultResultRcx = Regs[2];
                Exit->CpuidAccess.DefaultResultRdx = Regs[3];
                Done = TRUE;
                break;
            }

            case VM_EXITCODE_HV_EXCEPTION:
                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonException, vme->inst_length, Exit);
                Exit->VpException.ExceptionType = (UINT8)vme->u.hv_exception.vector;
                Exit->VpException.ExceptionInfo.ErrorCodeValid = vme->u.hv_exception.errcode_valid;
                Exit->VpException.ExceptionInfo.SoftwareException = vme->u.hv_exception.software;
                Exit->VpException.ErrorCode = vme->u.hv_exception.errcode;
                Exit->VpException.ExceptionParameter = vme->u.hv_exception.parameter;
                Done = TRUE;
                break;

            case VM_EXITCODE_MONITOR:
            case VM_EXITCODE_MWAIT:
            case VM_EXITCODE_VMINSN:
                vcpu->nextrip = vme->rip;
                if (vme->exitcode == VM_EXITCODE_VMINSN && HvpEnlightenedCall(vcpu))
                    break;
                vm_inject_ud(vcpu);
                break;

            case VM_EXITCODE_VMX:
                DPRINT1("Hypervisor: VP %d stopped, status %d reason %u qualification 0x%llx error %d at 0x%llx\n",
                        vcpu->vcpuid,
                        vme->u.vmx.status,
                        vme->u.vmx.exit_reason,
                        vme->u.vmx.exit_qualification,
                        vme->u.vmx.inst_error,
                        vme->rip);
                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonInvalidVpRegisterValue, 0, Exit);
                Done = TRUE;
                break;

            case VM_EXITCODE_SVM:
                DPRINT1("Hypervisor: VP %d stopped, exit code 0x%llx information 0x%llx 0x%llx at 0x%llx\n",
                        vcpu->vcpuid,
                        vme->u.svm.exitcode,
                        vme->u.svm.exitinfo1,
                        vme->u.svm.exitinfo2,
                        vme->rip);
                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonInvalidVpRegisterValue, 0, Exit);
                Done = TRUE;
                break;

            /* TODO: hardware task switches are not emulated */
            default:
                vcpu->nextrip = vme->rip;
                HvpFillExitContext(vcpu, WHvRunVpExitReasonUnsupportedFeature, vme->inst_length, Exit);
                Done = TRUE;
                break;
        }
    }

    ASSERT(!vcpu->FpuLoaded && vcpu->state == VCPU_FROZEN);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
HvpRequestInterrupt(
    struct vm *vm,
    const WHV_INTERRUPT_CONTROL *Interrupt)
{
    BOOLEAN Physical = Interrupt->DestinationMode == WHvX64InterruptDestinationModePhysical;
    cpuset_t Targets;
    int Index;

    if (!vm->LocalApic)
        return STATUS_INVALID_DEVICE_REQUEST;

    switch (Interrupt->Type)
    {
        case WHvX64InterruptTypeFixed:
        case WHvX64InterruptTypeLowestPriority:
        case 7:
            if (Interrupt->Vector > 0xFF || (Interrupt->Type != 7 && Interrupt->Vector < 16))
                return STATUS_INVALID_PARAMETER;
            vlapic_deliver_intr(vm,
                                Interrupt->TriggerMode == WHvX64InterruptTriggerModeLevel,
                                Interrupt->Destination,
                                Physical,
                                (int)Interrupt->Type << 8,
                                Interrupt->Vector);
            return STATUS_SUCCESS;

        case WHvX64InterruptTypeNmi:
        case WHvX64InterruptTypeInit:
        case WHvX64InterruptTypeSipi:
            HvpCalculateDestination(vm, Interrupt->Destination, Physical, &Targets);
            CPU_FOREACH_ISSET(Index, &Targets)
            {
                struct vcpu *vcpu = vm->vcpu[Index];

                if (Interrupt->Type == WHvX64InterruptTypeNmi)
                {
                    vm_inject_nmi(vcpu);
                    continue;
                }
                if (Interrupt->Type == WHvX64InterruptTypeSipi)
                    InterlockedExchange(&vcpu->SipiVector, Interrupt->Vector);
                HvpQueueEvent(vcpu, Interrupt->Type == WHvX64InterruptTypeInit ? HV_EVENT_INIT : HV_EVENT_SIPI);
            }
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
HvpTranslateGva(
    struct vcpu *vcpu,
    ULONG64 Gva,
    ULONG Flags,
    WHV_TRANSLATE_GVA_RESULT *Result,
    ULONG64 *Gpa)
{
    struct vm_guest_paging Paging;
    int Protection, Fault = 0, Error;

    HvpDescribePaging(vcpu, &Paging);
    if (Flags & WHvTranslateGvaFlagPrivilegeExempt)
        Paging.cpl = 0;
    if (Flags & WHvTranslateGvaFlagValidateWrite)
        Protection = VM_PROT_WRITE;
    else if (Flags & WHvTranslateGvaFlagValidateExecute)
        Protection = VM_PROT_EXECUTE;
    else
        Protection = VM_PROT_READ;

    RtlZeroMemory(Result, sizeof(*Result));
    *Gpa = 0;
    Error = vm_gla2gpa_nofault(vcpu, &Paging, Gva, Protection, Gpa, &Fault);
    if (Error != 0)
        Result->ResultCode = WHvTranslateGvaResultGpaNoReadAccess;
    else if (Fault)
        Result->ResultCode = WHvTranslateGvaResultPageNotPresent;
    else
        Result->ResultCode = WHvTranslateGvaResultSuccess;
    return STATUS_SUCCESS;
}
