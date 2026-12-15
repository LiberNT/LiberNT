/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NT implementation of the host services the bhyve engine uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"

#define TAG_HYPERVISOR 'pvyH'

typedef struct _HV_CRITICAL
{
    ULONG Depth;
    KIRQL OldIrql;
} HV_CRITICAL;

static HV_CRITICAL HvpCritical[KE_MAXIMUM_PROCESSORS];
static uint32_t HvpTscAux[KE_MAXIMUM_PROCESSORS];

u_int cpu_feature2, cpu_stdext_feature, cpu_stdext_feature2, cpu_stdext_feature3;
u_int HvpStdextSubleaf2;
u_int cpu_id, cpu_high, cpu_exthigh, amd_feature, amd_feature2, amd_extended_feature2;
uint64_t cpu_ia32_arch_caps;
uint64_t tsc_freq;
u_int vm_maxcpu = HV_MAXIMUM_VPS;
int nmi_flush_l1d_sw;
int HvpCpuVendor;

DECLSPEC_NORETURN
void
HvpPanic(
    const char *Function,
    int Line)
{
    DPRINT1("Hypervisor: fatal error in %s at line %d\n", Function, Line);
    KeBugCheckEx(HYPERVISOR_ERROR, (ULONG_PTR)Function, Line, 0, 0);
}

void *
HvpMemcpy(
    void *To,
    const void *From,
    size_t Length)
{
    __movsb(To, From, Length);
    return To;
}

void *
HvpMemset(
    void *To,
    int Value,
    size_t Length)
{
    __stosb(To, (unsigned char)Value, Length);
    return To;
}

int
HvpMemcmp(
    const void *First,
    const void *Second,
    size_t Length)
{
    const unsigned char *A = First, *B = Second;

    for (; Length != 0; Length--, A++, B++)
    {
        if (*A != *B)
            return *A - *B;
    }
    return 0;
}

void *
HvpAllocate(
    size_t Size)
{
    void *Pointer = ExAllocatePoolWithTag(NonPagedPoolNx, Size, TAG_HYPERVISOR);

    if (Pointer == NULL)
        ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
    ASSERT(Size < PAGE_SIZE || BYTE_OFFSET(Pointer) == 0);
    HvpMemset(Pointer, 0, Size);
    return Pointer;
}

void
HvpFree(
    void *Pointer)
{
    if (Pointer != NULL)
        ExFreePoolWithTag(Pointer, TAG_HYPERVISOR);
}

void *
HvpAllocateContiguous(
    size_t Size)
{
    PHYSICAL_ADDRESS Highest;
    void *Pointer;

    Highest.QuadPart = MAXLONGLONG;
    Pointer = MmAllocateContiguousMemory(Size, Highest);
    if (Pointer == NULL)
        ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
    HvpMemset(Pointer, 0, Size);
    return Pointer;
}

void
HvpFreeContiguous(
    void *Pointer)
{
    if (Pointer != NULL)
        MmFreeContiguousMemory(Pointer);
}

void
critical_enter(void)
{
    KIRQL OldIrql = KeGetCurrentIrql();
    HV_CRITICAL *Critical;

    if (OldIrql < DISPATCH_LEVEL)
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Critical = &HvpCritical[KeGetCurrentProcessorNumberEx(NULL)];
    if (Critical->Depth++ == 0)
        Critical->OldIrql = OldIrql;
}

void
critical_exit(void)
{
    HV_CRITICAL *Critical = &HvpCritical[KeGetCurrentProcessorNumberEx(NULL)];
    KIRQL OldIrql = Critical->OldIrql;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Critical->Depth != 0);
    if (--Critical->Depth == 0 && OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);
}

void
binuptime(
    struct bintime *bt)
{
    ULONG64 Tsc = __rdtsc();

    bt->sec = Tsc / tsc_freq;
    bt->frac = HvpDivide128(Tsc % tsc_freq, 0, tsc_freq);
}

sbintime_t
sbinuptime(void)
{
    struct bintime Now;

    binuptime(&Now);
    return bttosbt(Now);
}

void
callout_init(
    struct callout *c,
    int mpsafe)
{
    UNREFERENCED_PARAMETER(mpsafe);
    c->Pending = 0;
    c->Active = 0;
    c->Deadline = 0;
}

int
callout_stop(
    struct callout *c)
{
    InterlockedExchange(&c->Active, 0);
    return InterlockedExchange(&c->Pending, 0);
}

void
callout_drain(
    struct callout *c)
{
    callout_stop(c);
}

void
callout_reset_sbt_curcpu(
    struct callout *c,
    sbintime_t sbt,
    sbintime_t pr,
    callout_func_t *f,
    void *arg,
    int flags)
{
    ULONG64 Ticks;

    UNREFERENCED_PARAMETER(pr);
    UNREFERENCED_PARAMETER(flags);

    /* Rounded up, so that the function never finds itself early */
    Ticks = (sbt >> 32) * tsc_freq + (((sbt & 0xffffffff) * tsc_freq) >> 32) + 2;
    c->Function = f;
    c->Argument = arg;
    c->Deadline = __rdtsc() + Ticks;
    InterlockedExchange(&c->Active, 1);
    InterlockedExchange(&c->Pending, 1);
}

void
HvpRunCallout(
    struct callout *c)
{
    if (c->Pending != 0 && __rdtsc() >= (ULONG64)c->Deadline && InterlockedExchange(&c->Pending, 0) != 0)
        c->Function(c->Argument);
}

struct unrhdr
{
    RTL_BITMAP Bitmap;
    KSPIN_LOCK Lock;
    int Low;
    ULONG Bits[ANYSIZE_ARRAY];
};

struct unrhdr *
new_unrhdr(
    int low,
    int high,
    void *mutex)
{
    ULONG Count = high - low + 1;
    struct unrhdr *uh;

    UNREFERENCED_PARAMETER(mutex);
    uh = HvpAllocate(FIELD_OFFSET(struct unrhdr, Bits) + ROUND_UP(Count, 32) / 8);
    uh->Low = low;
    KeInitializeSpinLock(&uh->Lock);
    RtlInitializeBitMap(&uh->Bitmap, uh->Bits, Count);
    return uh;
}

void
delete_unrhdr(
    struct unrhdr *uh)
{
    HvpFree(uh);
}

int
alloc_unr(
    struct unrhdr *uh)
{
    KIRQL OldIrql;
    ULONG Index;

    KeAcquireSpinLock(&uh->Lock, &OldIrql);
    Index = RtlFindClearBitsAndSet(&uh->Bitmap, 1, 0);
    KeReleaseSpinLock(&uh->Lock, OldIrql);
    return Index == MAXULONG ? -1 : uh->Low + (int)Index;
}

void
free_unr(
    struct unrhdr *uh,
    u_int item)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&uh->Lock, &OldIrql);
    ASSERT(RtlTestBit(&uh->Bitmap, item - uh->Low));
    RtlClearBits(&uh->Bitmap, item - uh->Low, 1);
    KeReleaseSpinLock(&uh->Lock, OldIrql);
}

typedef struct _HV_RENDEZVOUS
{
    void (*Action)(void *);
    void *Argument;
} HV_RENDEZVOUS;

static
ULONG_PTR
NTAPI
HvpRendezvousWorker(
    _In_ ULONG_PTR Argument)
{
    HV_RENDEZVOUS *Rendezvous = (HV_RENDEZVOUS *)Argument;

    Rendezvous->Action(Rendezvous->Argument);
    return 0;
}

void
smp_rendezvous(
    void (*setup)(void *),
    void (*action)(void *),
    void (*teardown)(void *),
    void *arg)
{
    HV_RENDEZVOUS Rendezvous = { action, arg };

    ASSERT(setup == NULL && teardown == NULL);
    UNREFERENCED_PARAMETER(setup);
    UNREFERENCED_PARAMETER(teardown);
    KeIpiGenericCall(HvpRendezvousWorker, (ULONG_PTR)&Rendezvous);
}

void
ipi_cpu(
    int cpu,
    u_int ipi)
{
    UNREFERENCED_PARAMETER(ipi);
    KiIpiSendProcessor(cpu, IPI_DPC);
}

/* TODO: posted interrupts need an interrupt vector of their own; without one the engine kicks the processor instead */
int
lapic_ipi_alloc(void)
{
    return -1;
}

void
lapic_ipi_free(
    int vector)
{
    UNREFERENCED_PARAMETER(vector);
}

uint32_t
cpu_auxmsr(void)
{
    return HvpTscAux[KeGetCurrentProcessorNumberEx(NULL)];
}

static
void
HvpReadTscAux(
    void *Argument)
{
    UNREFERENCED_PARAMETER(Argument);
    HvpTscAux[KeGetCurrentProcessorNumberEx(NULL)] = (uint32_t)__readmsr(MSR_TSC_AUX);
}

static ULONG64 HvpClockAnchor, HvpTscAnchor;

/* Pairs the time stamp counter with the performance counter at boot; the longer the distance, the better the ratio */
void
HvpStartClockCalibration(void)
{
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    HvpTscAnchor = __rdtsc();
    HvpClockAnchor = KeQueryPerformanceCounter(NULL).QuadPart;
    KeLowerIrql(OldIrql);
}

static
uint64_t
HvpMeasureTscFrequency(void)
{
    ULONG64 Tsc, Clock;
    LARGE_INTEGER Frequency;
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    Tsc = __rdtsc() - HvpTscAnchor;
    Clock = KeQueryPerformanceCounter(&Frequency).QuadPart - HvpClockAnchor;
    KeLowerIrql(OldIrql);

    /* Too early to tell, or a counter that is not running */
    if (Clock < (ULONG64)Frequency.QuadPart)
        return (uint64_t)KeGetCurrentPrcb()->MHz * 1000000;

    return HvpDivide128(__umulh(Tsc, Frequency.QuadPart), Tsc * Frequency.QuadPart, Clock);
}

void
HvpInitializeProcessorFeatures(void)
{
    u_int Regs[4];

    do_cpuid(0, Regs);
    cpu_high = Regs[0];
    if (Regs[1] == 0x756E6547 && Regs[3] == 0x49656E69 && Regs[2] == 0x6C65746E)
        HvpCpuVendor = 1;
    else if ((Regs[1] == 0x68747541 && Regs[3] == 0x69746E65 && Regs[2] == 0x444D4163) ||
             (Regs[1] == 0x6F677948 && Regs[3] == 0x6E65476E && Regs[2] == 0x656E6975))
        HvpCpuVendor = 2;

    do_cpuid(1, Regs);
    cpu_id = Regs[0];
    cpu_feature2 = Regs[2];
    if (cpu_high >= 7)
    {
        cpuid_count(7, 0, Regs);
        cpu_stdext_feature = Regs[1];
        cpu_stdext_feature2 = Regs[2];
        cpu_stdext_feature3 = Regs[3];
        if (Regs[0] >= 2)
        {
            cpuid_count(7, 2, Regs);
            HvpStdextSubleaf2 = Regs[3];
        }
    }
    do_cpuid(0x80000000, Regs);
    cpu_exthigh = Regs[0];
    if (cpu_exthigh >= 0x80000001)
    {
        do_cpuid(0x80000001, Regs);
        amd_feature = Regs[3];
        amd_feature2 = Regs[2];
    }
    if (cpu_exthigh >= 0x80000021)
    {
        do_cpuid(0x80000021, Regs);
        amd_extended_feature2 = Regs[0];
    }
    if (cpu_stdext_feature3 & CPUID_STDEXT3_ARCH_CAP)
        cpu_ia32_arch_caps = __readmsr(MSR_IA32_ARCH_CAP);

    tsc_freq = HvpMeasureTscFrequency();

    if ((amd_feature & AMDID_RDTSCP) || (cpu_stdext_feature2 & CPUID_STDEXT2_RDPID))
        smp_rendezvous(NULL, HvpReadTscAux, NULL, NULL);
}

bool
vmm_supports_1G_pages(void)
{
    return (amd_feature & AMDID_PAGE1GB) != 0;
}
