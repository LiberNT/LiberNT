/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FsRtlAllocateExtraCreateParameterFromLookasideList must fall back
 *              to system pool when the context outgrows the lookaside block
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Contract basis: MS Learn, ntifs.h page of
 * FsRtlAllocateExtraCreateParameterFromLookasideList (updated 2024-12-03):
 * "If the value of the SizeOfContext parameter is larger than the size, in
 * bytes, of the lookaside list that the LookasideList parameter points to,
 * FsRtlAllocateExtraCreateParameterFromLookasideList allocates the ECP context
 * structure from system pool instead of the lookaside list. In this case, if
 * the Flags parameter contains the FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA bit
 * flag value, system pool allocated ... is charged against the current
 * process' memory quota. In the more typical case, when ... allocates memory
 * ... from the lookaside list, ... ignores the FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA
 * bit flag."
 *
 * The function under test is extracted verbatim from the production
 * ntos/fsrtl/ecp.c by extract_ecpalloc.py at build time; this file supplies
 * only the shim types and the allocator mocks around it. The harness hands the
 * lookaside a 64-byte block with a canary immediately after it: an
 * implementation that zeroes TotalSize bytes into an undersized block either
 * corrupts the canary or crashes outright, while the documented behavior
 * leaves the lookaside block untouched and serves the request from pool.
 * The shim lookaside mirrors only the two header fields the implementation
 * legitimately reads (block size and pool type); the allocation logic under
 * test does not depend on the rest of the kernel lookaside layout.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

typedef int NTSTATUS;
typedef unsigned long ULONG;
typedef void *PVOID;
typedef int POOL_TYPE;
typedef ULONG FSRTL_ALLOCATE_ECP_FLAGS;

#define NT_SUCCESS(S) ((NTSTATUS)(S) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define NTAPI
#define PAGED_CODE()
#define _In_
#define _Outptr_
#define _Inout_
#define _In_opt_
#define MAXULONG 0xffffffffUL
#define FSRTL_ECP_HEADER_SIZE 0x30u
#define FSRTL_ECP_SIGNATURE 0x30545045u
#define FSRTL_ECP_TAG 'pCEF'
#define FSRTL_ECP_FLAG_FROM_LOOKASIDE 0x1u
#define FSRTL_ECP_FLAG_NONPAGED 0x2u
#define FSRTL_ECP_FLAG_QUOTA 0x4u
#define FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA 0x1u
#define FSRTL_ALLOCATE_ECP_FLAG_NONPAGED_POOL 0x2u
#define NonPagedPool 0
#define PagedPool 1

typedef struct GUID_ { uint32_t a; uint16_t b, c; uint8_t d[8]; } GUID_;
typedef const GUID_ *LPCGUID;
typedef void *PFSRTL_EXTRA_CREATE_PARAMETER_CLEANUP_CALLBACK;
#define FlagOn(F, SF) ((F) & (SF))
typedef struct LIST_ENTRY_M { struct LIST_ENTRY_M *Flink, *Blink; } LIST_ENTRY;
#define InitializeListHead(e) do { (e)->Flink = (LIST_ENTRY*)(e); (e)->Blink = (LIST_ENTRY*)(e); } while (0)

/* The lookaside shim: fixed-size blocks with a canary behind each one. */
#define LOOKASIDE_BLOCK 64u
typedef struct GENERAL_LOOKASIDE_SHIM
{
    unsigned long Type;
    size_t Size;
} GENERAL_LOOKASIDE_SHIM;
typedef struct LOOKASIDE_LIST_EX_SHIM { GENERAL_LOOKASIDE_SHIM L; } LOOKASIDE_LIST_EX_SHIM;
typedef LOOKASIDE_LIST_EX_SHIM *PLOOKASIDE_LIST_EX;

typedef struct ECP_HEADER_SHIM
{
    LIST_ENTRY Links;
    uint32_t Signature;
    GUID_ EcpType;
    uint32_t TotalSize;
    void *CleanupCallback;
    void *ListAllocatedFrom;
    uint32_t PoolTag;
    uint32_t Flags;
    /* the context follows at FSRTL_ECP_HEADER_SIZE */
} ECP_HEADER_SHIM;
typedef ECP_HEADER_SHIM *PECP_HEADER;

typedef char AssertHeaderFitsInBlock[(sizeof(ECP_HEADER_SHIM) <= LOOKASIDE_BLOCK) ? 1 : -1];

static int LookasideAllocs;
static int PoolAllocs;
static int QuotaAllocs;
static unsigned char LastBlock[LOOKASIDE_BLOCK + 16];

static void ResetCanary(void)
{
    memset(LastBlock, 0xC5, sizeof(LastBlock));
}

static bool CanaryIntact(void)
{
    int i;
    for (i = LOOKASIDE_BLOCK; i < LOOKASIDE_BLOCK + 16; i++)
        if (LastBlock[i] != 0xC5) return false;
    return true;
}

static void *ExAllocateFromLookasideListEx(PLOOKASIDE_LIST_EX Lookaside)
{
    (void)Lookaside;
    ++LookasideAllocs;
    ResetCanary();
    memset(LastBlock, 0, LOOKASIDE_BLOCK);
    return LastBlock;
}

static void *PoolBlocks[8];
static int PoolBlockCount;

static void *PoolAlloc(size_t Size)
{
    void *Block = calloc(1, Size);
    if (PoolBlockCount < 8)
        PoolBlocks[PoolBlockCount++] = Block;
    return Block;
}

static void *ExAllocatePoolWithTag(int Type, size_t Size, unsigned long Tag)
{
    (void)Type; (void)Tag;
    ++PoolAllocs;
    return PoolAlloc(Size);
}

static void *ExAllocatePoolWithQuotaTag(int Type, size_t Size, unsigned long Tag)
{
    (void)Type; (void)Tag;
    ++QuotaAllocs;
    return PoolAlloc(Size);
}

static void RtlZeroMemoryShim(void *Ptr, size_t Size) { memset(Ptr, 0, Size); }
#define RtlZeroMemory RtlZeroMemoryShim

static void *FsRtlpEcpContextOf(PECP_HEADER Header)
{
    return (unsigned char *)Header + FSRTL_ECP_HEADER_SIZE;
}

static const GUID_ TestGuid = { 1, 2, 3, { 4 } };

#include "ecpalloc_extracted.inc"

static int Failures;
static void Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        ++Failures;
    }
}

int main(void)
{
    LOOKASIDE_LIST_EX_SHIM Lookaside = { { 0, 0 } };
    void *Context = NULL;
    NTSTATUS Status;

    Lookaside.L.Type = PagedPool;
    Lookaside.L.Size = LOOKASIDE_BLOCK;

    /* 1. A small context fits the lookaside: served from it, quota flag ignored. */
    LookasideAllocs = PoolAllocs = QuotaAllocs = 0;
    ResetCanary();
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(
        &TestGuid, 16, FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA, NULL, &Lookaside, &Context);
    Check(Status == STATUS_SUCCESS && Context != NULL, "small: success expected");
    Check(LookasideAllocs == 1 && PoolAllocs == 0 && QuotaAllocs == 0,
          "small: must come from the lookaside, quota flag ignored");

    /* 2. An oversized context: documented pool fallback, lookaside untouched. */
    LookasideAllocs = PoolAllocs = QuotaAllocs = 0;
    ResetCanary();
    Context = NULL;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(
        &TestGuid, 4096, 0, NULL, &Lookaside, &Context);
    Check(Status == STATUS_SUCCESS && Context != NULL, "oversize: success expected");
    Check(PoolAllocs == 1 && LookasideAllocs == 0,
          "oversize: must come from system pool, not the lookaside");
    Check(CanaryIntact(), "oversize: lookaside block and canary must be untouched");

    /* 3. Oversized with the quota flag: system pool charged against quota. */
    PoolAllocs = QuotaAllocs = 0;
    Context = NULL;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(
        &TestGuid, 4096, FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA, NULL, &Lookaside, &Context);
    Check(QuotaAllocs == 1 && PoolAllocs == 0,
          "oversize+quota: system pool must be quota-charged");

    while (PoolBlockCount > 0)
        free(PoolBlocks[--PoolBlockCount]);

    if (Failures)
    {
        fprintf(stderr, "fsrtl_ecp_lookaside: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: ECP lookaside allocation honors the documented pool fallback\n");
    return 0;
}
