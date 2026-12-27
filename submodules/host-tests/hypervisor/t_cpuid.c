/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A guest sees its own topology and only the processor features the engine provides, never the host's
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "hvcompat.h"

static void TestCpuid(u_int Leaf, u_int Index, u_int *Regs);

#ifndef HVREGS_SOURCE
#define HVREGS_SOURCE "../../../ntos/hypervisor/amd64/hvregs.c"
#endif
#ifndef UNALIGNED
#define UNALIGNED
#endif
#ifndef ROUND_UP
#define ROUND_UP(Value, Step) (((Value) + (Step) - 1) & ~((Step) - 1))
#endif
#ifndef STATUS_BUFFER_TOO_SMALL
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#endif
#define cpuid_count TestCpuid
#include HVREGS_SOURCE

/* The engine routes printf to the debugger */
#undef printf
int printf(const char *Format, ...);

unsigned long HostAssertFailures;

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }

#define TOPOLOGY_LEAVES 0x00400000

u_int cpu_high = 0x28, cpu_exthigh = 0x80000028, cpu_stdext_feature3, amd_feature2 = 0xFFFFFFFF, HvpStdextSubleaf2;
int HvpCpuVendor;

static struct vm Vm;
static struct vcpu Vcpu;
static ULONG Checks, Failures;

#define CHECK_REG(Name, Value, Expected) \
    do { \
        Checks++; \
        if ((Value) != (Expected)) \
        { \
            Failures++; \
            printf("vendor %d, leaf 0x%x.%u: %s = 0x%08x, not 0x%08x\n", HvpCpuVendor, Leaf, Index, Name, (Value), (Expected)); \
        } \
    } while (0)

void HostStep(void) {}
ULONG64 HostRdtsc(void) { return 0; }
static uint64_t States = 0xE7;
uint64_t vmm_get_host_xcr0(void) { return States; }
BOOLEAN HvpEnlightenedCpuid(struct vcpu *vcpu, uint32_t Leaf, uint32_t Regs[4]) { return FALSE; }

/* A processor that claims everything a leaf can say, but describes its caches as a real one: 8 cores with 2 threads each */
static void TestCpuid(u_int Leaf, u_int Index, u_int *Regs)
{
    static const u_int Types[] = { 0x121, 0x122, 0x143, 0x163 };

    Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0xFFFFFFFF;
    if (Leaf != 4 && Leaf != 0x8000001D)
        return;
    if (Index >= RTL_NUMBER_OF(Types) || (Leaf == 4) != vmm_is_intel())
    {
        Regs[0] = Regs[1] = Regs[2] = Regs[3] = 0;
        return;
    }
    Regs[0] = Types[Index] | ((Index == 3 ? 15 : 1) << 14) | (Leaf == 4 ? 7 << 26 : 0);
    Regs[1] = 0x01C0003F;
    Regs[2] = 0x3F + Index;
    Regs[3] = 2;
}

static void Expect(uint32_t Leaf, uint32_t Index, uint32_t Eax, uint32_t Ebx, uint32_t Ecx, uint32_t Edx)
{
    uint32_t Regs[4] = { 0x55555555, 0x55555555, 0x55555555, 0x55555555 };

    HvpDefaultCpuid(&Vcpu, Leaf, Index, Regs);
    CHECK_REG("EAX", Regs[0], Eax);
    CHECK_REG("EBX", Regs[1], Ebx);
    CHECK_REG("ECX", Regs[2], Ecx);
    CHECK_REG("EDX", Regs[3], Edx);
}

static void ExpectNothing(uint32_t Leaf)
{
    uint32_t Index;

    for (Index = 0; Index < 3; Index++)
        Expect(Leaf, Index, 0, 0, 0, 0);
}

/* Leaves that stand for something the guest cannot use, and those nobody knows yet */
static void TestAbsent(void)
{
    static const uint32_t Leaves[] =
    {
        3, 5, 6, 8, 9, 0xA, 0xC, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E,
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x80000009, 0x8000000A, 0x8000000B, 0x80000018,
        0x8000001B, 0x8000001C, 0x8000001F, 0x80000020, 0x80000022, 0x80000023, 0x80000024, 0x80000025, 0x80000026,
        0x80000027, 0x80000028, 0x80000029
    };
    ULONG Entry;

    for (Entry = 0; Entry < RTL_NUMBER_OF(Leaves); Entry++)
        ExpectNothing(Leaves[Entry]);
}

/* AMD64 Architecture Programmer's Manual, volume 3, appendix E.4 */
static void TestAmdFeatures(void)
{
    /* LAHF, CMP legacy, CR8, ABM, SSE4A, misaligned SSE, PREFETCHW, XOP, FMA4, TCE, TBM, topology leaves; no MCE and MCA */
    Expect(0x80000001, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x006309F3, 0xFFFFBF7F);
    /* CLZERO, FP error pointers, WBNOINVD, interruptible WBINVD, no LMSLE, not affected by SSB and by branch type confusion */
    Expect(0x80000008, 0, 0x0000FFFF, 0x24102205, 0x00007000 | (Vm.ProcessorCount - 1), 0);
    /* Nothing that needs HWCR, a prefetch, branch predictor or SMM register, or upper address ignore */
    Expect(0x80000021, 0, 0x609DCF67, 0, 0x00000106, 0);
    /* One processor has no legacy multi-core mode */
    Vm.ProcessorCount = 1;
    Expect(0x80000001, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x006309F1, 0xFFFFBF7F);
    Expect(0x80000008, 0, 0x0000FFFF, 0x24102205, 0x00007000, 0);
    Vm.ProcessorCount = 4;
    /* Without the registers of AVX and AVX-512 also none of their instructions */
    States = 3;
    Expect(0x80000001, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0x006201F3, 0xFFFFBF7F);
    Expect(0x80000021, 0, 0x601DCF67, 0, 0x00000106, 0);
    States = 0xE7;
}

static void TestAmdTopology(void)
{
    Expect(0x8000001D, 0, 0x121, 0x01C0003F, 0x3F, 2);
    Expect(0x8000001D, 1, 0x122, 0x01C0003F, 0x40, 2);
    Expect(0x8000001D, 2, 0x143, 0x01C0003F, 0x41, 2);
    Expect(0x8000001D, 3, 0x163 | (3 << 14), 0x01C0003F, 0x42, 2);
    Expect(0x8000001D, 4, 0, 0, 0, 0);
    Expect(0x8000001E, 0, Vcpu.ApicId, Vcpu.ApicId, 0, 0);
    Expect(0xB, 0, 0, 1, 0x100, Vcpu.ApicId);
    Expect(0xB, 1, 7, 4, 0x201, Vcpu.ApicId);

    amd_feature2 &= ~TOPOLOGY_LEAVES;
    ExpectNothing(0x8000001E);
    amd_feature2 |= TOPOLOGY_LEAVES;
}

static void TestIntel(void)
{
    Expect(4, 0, 0x121 | (3 << 26), 0x01C0003F, 0x3F, 2);
    Expect(4, 2, 0x143 | (3 << 26), 0x01C0003F, 0x41, 2);
    Expect(4, 3, 0x163 | (3 << 14) | (3 << 26), 0x01C0003F, 0x42, 2);
    Expect(4, 4, 0, 0, 0, 0);
    /* An Intel processor reserves the number of processors there */
    Expect(0x80000008, 0, 0x0000FFFF, 0x24102205, 0, 0);
}

int main(void)
{
    Vm.ProcessorCount = 4;
    Vcpu.vm = &Vm;
    Vcpu.ApicId = 2;
    Vcpu.guest_xcr0 = 1;

    HvpCpuVendor = 2;
    TestAbsent();
    TestAmdFeatures();
    TestAmdTopology();
    HvpCpuVendor = 1;
    TestAbsent();
    TestIntel();

    printf("%lu checks, %lu failures\n", (unsigned long)Checks, (unsigned long)(Failures + HostAssertFailures));
    return Failures + HostAssertFailures != 0;
}
