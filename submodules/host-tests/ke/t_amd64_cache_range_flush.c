/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A cache range flush uses the unordered line flush when the processor has it, fenced on both sides
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

/* amd64/intrin_i.h includes clang's immintrin.h, which defines _mm_clflushopt as a static inline function.
   Reached after the include below, the host intrinsics stub's rename macro has already rewritten that
   definition into the replacement this test defines further down, and the two collide. Read first, the
   definition keeps its real name */
#include <immintrin.h>
#include "ntos/ke/amd64/cpu.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <stdio.h>

/* Each flushed line is a page of its own that starts inaccessible: where the processor checks access for a flush, its own
   unordered flush faults on it once */
#define LINES 17

static ULONG MaxLeaf, Leaf1Edx, Leaf7Ebx;
static ULONG Ordered, Unordered, Faulted, Wbinvd, Fences, FencesAfterLast;
static ULONG_PTR FirstLine, LastLine;
static PUCHAR Pages, Probe;
static BOOLEAN FlushFaults;

VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
    if (Function == 0)
        CpuInfo[0] = (int)MaxLeaf;
    else if (Function == 1)
        CpuInfo[3] = (int)Leaf1Edx;
    else if (Function == 7 && SubFunction == 0)
    {
        HOST_CHECK_MSG(MaxLeaf >= 7, "leaf 7 read from a processor whose highest leaf is %u", MaxLeaf);
        CpuInfo[1] = (int)Leaf7Ebx;
    }
}

VOID __cpuid(int CpuInfo[4], int Function) { __cpuidex(CpuInfo, Function, 0); }

static VOID Line(ULONG_PTR Address)
{
    ULONG Index = Ordered + Unordered;

    HOST_CHECK_MSG(Address == (ULONG_PTR)Pages + (ULONG_PTR)Index * PAGE_SIZE,
                   "flush %u went to %p instead of the next line of the range %p", (unsigned)Index, (void *)Address,
                   (void *)(Pages + (ULONG_PTR)Index * PAGE_SIZE));
    if (Ordered + Unordered == 0)
        FirstLine = Address;
    LastLine = Address;
    FencesAfterLast = 0;
    HOST_CHECK_MSG(Fences != 0, "a line is flushed before the leading fence");
}

void _mm_clflush(void const *Address)
{
    Line((ULONG_PTR)Address);
    Ordered++;
}

void _mm_mfence(void)
{
    Fences++;
    FencesAfterLast++;
}

VOID __wbinvd(VOID) { Wbinvd++; }

static VOID ProcessorFlush(void const *Address)
{
#if defined(__x86_64__)
    __asm__ __volatile__(".byte 0x66; clflush %0" : "+m"(*(volatile char *)Address));
#endif
}

void _mm_clflushopt(void const *Address)
{
    Line((ULONG_PTR)Address);
    Unordered++;
    ProcessorFlush(Address);
}

static BOOLEAN UnorderedFault(PVOID Address)
{
    PUCHAR Page = (PUCHAR)((ULONG_PTR)Address & ~((ULONG_PTR)PAGE_SIZE - 1));

    if (Page < Pages || Page >= Pages + LINES * PAGE_SIZE)
        return FALSE;
    Faulted++;
    return mprotect(Page, PAGE_SIZE, PROT_READ | PROT_WRITE) == 0;
}

/* Emulated x86 such as Rosetta runs cache flushes without the read access check, so they never fault there, and a host
   of another architecture has none */
static BOOLEAN ProbeFault(PVOID Address)
{
    if (((ULONG_PTR)Address & ~((ULONG_PTR)PAGE_SIZE - 1)) != (ULONG_PTR)Probe)
        return FALSE;
    FlushFaults = TRUE;
    return mprotect(Probe, PAGE_SIZE, PROT_READ | PROT_WRITE) == 0;
}

static VOID Run(ULONG Max, ULONG Edx, ULONG Ebx)
{
    HOST_CHECK(mprotect(Pages, LINES * PAGE_SIZE, PROT_NONE) == 0);
    MaxLeaf = Max;
    Leaf1Edx = Edx;
    Leaf7Ebx = Ebx;
    Ordered = Unordered = Faulted = Wbinvd = Fences = FencesAfterLast = 0;
    KeInvalidateRangeAllCaches(Pages + 0x20, (LINES - 1) * PAGE_SIZE);
}

int main(void)
{
    Pages = mmap(NULL, LINES * PAGE_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    Probe = mmap(NULL, PAGE_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);
    HOST_CHECK(Probe != MAP_FAILED);
    if (Pages == MAP_FAILED || Probe == MAP_FAILED)
        return HOST_CHECK_DONE();
    HostFaultHook = ProbeFault;
    ProcessorFlush(Probe);
    KeLargestCacheLine = PAGE_SIZE;
    HostFaultHook = UnorderedFault;

    Run(0x20, 1u << 19, 1u << 23);
    HOST_CHECK_MSG(Unordered == LINES && Ordered == 0 && Wbinvd == 0,
                   "a processor with the unordered flush flushes every line with it: %u unordered, %u ordered, %u write-backs",
                   Unordered, Ordered, Wbinvd);
    HOST_CHECK_MSG(FirstLine == (ULONG_PTR)Pages && LastLine == (ULONG_PTR)Pages + (LINES - 1) * PAGE_SIZE, "the flush covers the lines the range touches");
    HOST_CHECK_MSG(FencesAfterLast == 1 && Fences == 2, "the unordered flushes are fenced on both sides: %u fences, %u after the last line",
                   Fences, FencesAfterLast);
    if (FlushFaults)
        HOST_CHECK_MSG(Faulted == LINES, "the processor's own unordered flush ran on %u of %u lines", Faulted, LINES);
    else
        printf("note: this host runs cache flushes without a page fault, so the processor's own flushes cannot be seen\n");

    Run(0x20, 1u << 19, 0);
    HOST_CHECK_MSG(Ordered == LINES && Unordered == 0, "without the unordered flush every line is flushed in order");
    HOST_CHECK(FencesAfterLast == 1);

    Run(6, 1u << 19, 1u << 23);
    HOST_CHECK_MSG(Ordered == LINES && Unordered == 0, "a processor without leaf 7 flushes in order");

    Run(0x20, 0, 1u << 23);
    HOST_CHECK_MSG(Wbinvd == 1 && Ordered + Unordered == 0, "without a line flush the whole cache is written back");

    HostFaultHook = NULL;
    return HOST_CHECK_DONE();
}
