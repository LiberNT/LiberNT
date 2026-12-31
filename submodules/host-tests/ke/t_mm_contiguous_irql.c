/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A failed contiguous allocation reclaims memory only where it may wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(e) do { if (!(e)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
#define NTAPI
#define _In_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE 4096
#define PAGE_READWRITE 0x04
#define PAGE_GUARD 0x100
#define PAGE_NOCACHE 0x200
#define PAGE_WRITECOMBINE 0x400
#define MI_PROT_READWRITE 4
#define MI_PROT_EXECUTE_READWRITE 6
#define MI_PROT_ACCESS_MASK 7
#define MI_PROT_IS_GUARD(p) FALSE
#define MM_ANY_NODE_OK 0x80000000
#define APC_LEVEL 1
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define NT_SUCCESS(s) ((s) >= 0)

typedef void *PVOID;
typedef unsigned char BOOLEAN, KIRQL;
typedef int NTSTATUS;
typedef uint32_t ULONG, NODE_REQUIREMENT;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef union
{
    int64_t QuadPart;
} PHYSICAL_ADDRESS;
typedef enum
{
    MiCacheFull,
    MiCacheNone,
    MiCacheWriteCombined
} MI_CACHE_TYPE;
typedef struct
{
    BOOLEAN MemoryMaker;
} ETHREAD;

static KIRQL Irql;
static ETHREAD Thread;
static int MiSystem, MiProcessManager;
static ULONG KeNumberNodes = 1;
static ULONG Tries, Balances, Reliefs;

#define KeGetCurrentIrql() Irql
#define PsGetCurrentThread() (&Thread)

static BOOLEAN MiProtectionFromWin32(ULONG Protect, ULONG *Protection)
{
    CHECK(Protect == (PAGE_READWRITE | PAGE_NOCACHE));
    *Protection = MI_PROT_READWRITE;
    return TRUE;
}

static NTSTATUS MiAllocateContiguousMemory(int *System, ULONG64 Bytes, ULONG64 Low, ULONG64 High, ULONG64 Boundary,
                                           MI_CACHE_TYPE CacheType, ULONG Protection, ULONG64 *Va)
{
    CHECK(Bytes == PAGE_SIZE && CacheType == MiCacheNone);
    CHECK(++Tries < 16);
    *Va = 0;
    return STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS MiWaitForMemory(NTSTATUS Status, ULONG *Attempts)
{
    return Status == STATUS_NO_MEMORY ? STATUS_NO_MEMORY : STATUS_SUCCESS;
}

static ULONG MiBalanceMemory(int *System, int *Manager)
{
    CHECK(Irql <= APC_LEVEL);
    Balances++;
    return 1;
}

static BOOLEAN MiRelieveFragmentation(int *System, int *Manager, ULONG *Pass)
{
    CHECK(Irql <= APC_LEVEL);
    Reliefs++;
    return (*Pass)++ < 1;
}

#include "mm_contiguous_code.h"

int main(void)
{
    PHYSICAL_ADDRESS Zero = {0}, Highest = {0xFFFFFFFF};

    CHECK(!MmAllocateContiguousNodeMemory(PAGE_SIZE, Zero, Highest, Zero, PAGE_READWRITE | PAGE_NOCACHE, MM_ANY_NODE_OK));
    CHECK(Tries == 4 && Balances == 2 && Reliefs == 2);

    Tries = Balances = Reliefs = 0;
    Irql = APC_LEVEL + 1;
    CHECK(!MmAllocateContiguousNodeMemory(PAGE_SIZE, Zero, Highest, Zero, PAGE_READWRITE | PAGE_NOCACHE, MM_ANY_NODE_OK));
    CHECK(Tries == 1 && Balances == 0 && Reliefs == 0);
    printf("ok\n");
    return 0;
}
