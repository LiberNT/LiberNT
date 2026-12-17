/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A cache range flush uses the unordered line flush when the processor has it, fenced on both sides
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ke/amd64/cpu.c"
#include <hostrt.h>
#include <sys/mman.h>

/* Each flushed line is a page of its own that starts inaccessible: the unordered flush, which runs as the processor's
   own instruction, faults on it once and shows which line it flushed */
#define LINES 17

static ULONG MaxLeaf, Leaf1Edx, Leaf7Ebx;
static ULONG Ordered, Unordered, Wbinvd, Fences, FencesAfterLast;
static ULONG_PTR FirstLine, LastLine;
static PUCHAR Pages;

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

static BOOLEAN UnorderedFlush(PVOID Address)
{
    PUCHAR Page = (PUCHAR)((ULONG_PTR)Address & ~((ULONG_PTR)PAGE_SIZE - 1));

    if (Page < Pages || Page >= Pages + LINES * PAGE_SIZE)
        return FALSE;
    Line((ULONG_PTR)Address);
    Unordered++;
    return mprotect(Page, PAGE_SIZE, PROT_READ | PROT_WRITE) == 0;
}

static VOID Run(ULONG Max, ULONG Edx, ULONG Ebx)
{
    HOST_CHECK(mprotect(Pages, LINES * PAGE_SIZE, PROT_NONE) == 0);
    MaxLeaf = Max;
    Leaf1Edx = Edx;
    Leaf7Ebx = Ebx;
    Ordered = Unordered = Wbinvd = Fences = FencesAfterLast = 0;
    KeInvalidateRangeAllCaches(Pages + 0x20, (LINES - 1) * PAGE_SIZE);
}

int main(void)
{
    Pages = mmap(NULL, LINES * PAGE_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);
    KeLargestCacheLine = PAGE_SIZE;
    HostFaultHook = UnorderedFlush;

    Run(0x20, 1u << 19, 1u << 23);
    HOST_CHECK_MSG(Unordered == LINES && Ordered == 0, "a processor with the unordered flush flushes every line with it: %u unordered, %u ordered", Unordered, Ordered);
    HOST_CHECK_MSG(FirstLine == (ULONG_PTR)Pages && LastLine == (ULONG_PTR)Pages + (LINES - 1) * PAGE_SIZE, "the flush covers the lines the range touches");
    HOST_CHECK_MSG(FencesAfterLast == 1, "the unordered flushes are fenced before returning");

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
