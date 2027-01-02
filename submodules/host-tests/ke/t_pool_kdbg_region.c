/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     !pool on an address outside the pool says which region holds it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef KDBG
#define KDBG 1
#endif

#include "ntos/mm/pool/debug/poolkdbg.c"
#include <hostrt.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static char Printed[1024];
static ULONG_PTR Described;
static int DescribeCalls;
static UCHAR PoolBlock[64];
static POOL_HEAP FakeHeap;

VOID KdbpPrint(_In_ PSTR Format, ...)
{
    size_t Used = strlen(Printed);
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Printed + Used, sizeof(Printed) - Used, Format, Args);
    va_end(Args);
}

BOOLEAN NTAPI KdbpGetHexNumber(_In_ PCHAR Text, _Out_ ULONG_PTR *Value)
{
    *Value = (ULONG_PTR)strtoull(Text, NULL, 16);
    return TRUE;
}

PPOOL_HEAP ExpPoolHeapFromAddress(_In_ PVOID Block, _Out_ PULONG HeapIndex)
{
    if (Block == PoolBlock)
    {
        *HeapIndex = EX_POOL_HEAP_NONPAGED;
        return &FakeHeap;
    }

    *HeapIndex = EX_POOL_HEAP_COUNT;
    return NULL;
}

BOOLEAN PoolHeapDescribe(_In_ PPOOL_HEAP Heap, _In_ PVOID Address, _Out_ PVOID *Block,
                         _Out_ PPOOL_BLOCK_INFO Info, _Out_ PBOOLEAN Allocated)
{
    RtlZeroMemory(Info, sizeof(*Info));
    *Block = Address;
    Info->Kind = PoolBlockLfh;
    Info->Size = sizeof(PoolBlock);
    Info->Tag = 'tseT';
    *Allocated = TRUE;
    return TRUE;
}

BOOLEAN ExpKdbgExtAddress(ULONG Argc, PCHAR Argv[])
{
    HOST_CHECK(Argc == 2);
    Described = (ULONG_PTR)strtoull(Argv[1], NULL, 16);
    DescribeCalls++;
    KdbpPrint("ffff808000000000 - ffff80ffffffffff system   prot 04 commit 0\n");
    return TRUE;
}

static void RunPool(ULONG_PTR Address)
{
    char Text[32];
    PCHAR Argv[2] = { "!pool", Text };

    snprintf(Text, sizeof(Text), "%llx", (unsigned long long)Address);
    Printed[0] = 0;
    Described = 0;
    DescribeCalls = 0;
    HOST_CHECK(ExpKdbgExtPool(2, Argv));
}

int main(void)
{
    /* A queued timer outside every pool heap */
    RunPool(0xffff8080015dcbe0ULL);
    HOST_CHECK(strstr(Printed, "is not inside a pool region") != NULL);
    HOST_CHECK_MSG(DescribeCalls == 1, "!pool does not say which region holds an address outside the pool");
    HOST_CHECK(Described == 0xffff8080015dcbe0ULL);
    HOST_CHECK(strstr(Printed, " system ") != NULL);

    RunPool((ULONG_PTR)PoolBlock);
    HOST_CHECK(strstr(Printed, "nonpaged heap, lfh block") != NULL);
    HOST_CHECK(strstr(Printed, "tag Test") != NULL);
    HOST_CHECK_MSG(DescribeCalls == 0, "!pool describes the region of a pool block as well");

    return HOST_CHECK_DONE();
}
