/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An extra create parameter context too large for its lookaside list comes from system pool, charged against quota when asked
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/fsrtl/ecp.c"
#include <hostrt.h>

#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* The lookaside hands out blocks that hold a header and 16 bytes of context */
#define LOOKASIDE_BLOCK (FSRTL_ECP_HEADER_SIZE + 16u)
#define CANARY 16u

/* The one block of the lookaside ends a few bytes before a guard page, so a write past it stops at once */
static UCHAR *LookasideBlock;
static int LookasideAllocs, LookasideFrees, PoolAllocs, QuotaAllocs, PoolFrees;
static POOL_TYPE PoolTypeAsked;
static BOOLEAN PoolFails, LookasideFails;

static void FillLookasideBlock(void)
{
    memset(LookasideBlock, 0x5A, LOOKASIDE_BLOCK);
    memset(LookasideBlock + LOOKASIDE_BLOCK, 0xC5, CANARY);
}

static PVOID AllocPool(SIZE_T NumberOfBytes)
{
    PVOID Block = malloc(NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
        memset(Block, 0xA5, NumberOfBytes);
    return Block;
}

static PVOID NTAPI ExAllocateFromLookasideListEx(PLOOKASIDE_LIST_EX Lookaside)
{
    (void)Lookaside;
    if (LookasideFails)
        return NULL;
    ++LookasideAllocs;
    FillLookasideBlock();
    return LookasideBlock;
}

static VOID NTAPI ExFreeToLookasideListEx(PLOOKASIDE_LIST_EX Lookaside, PVOID Entry)
{
    (void)Lookaside;
    if (Entry != LookasideBlock)
        HostFail("lookaside block %p freed though it was not handed out", Entry);
    ++LookasideFrees;
}

static PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    (void)Tag;
    ++PoolAllocs;
    PoolTypeAsked = PoolType;
    return PoolFails ? NULL : AllocPool(NumberOfBytes);
}

static PVOID NTAPI ExAllocatePoolWithQuotaTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    (void)Tag;
    ++QuotaAllocs;
    PoolTypeAsked = PoolType;
    return PoolFails ? NULL : AllocPool(NumberOfBytes);
}

static VOID NTAPI ExFreePool(PVOID Block)
{
    ++PoolFrees;
    free(Block);
}

static const GUID TestGuid = { 0x1f2568a3, 0x7b41, 0x4c2e, { 0x9d, 0x55, 0x12, 0x30, 0xaa, 0x0e, 0x5c, 0x71 } };
static int Cleanups;
static PVOID CleanedContext;
static const GUID *CleanedType;

static VOID NTAPI Cleanup(PVOID Context, LPCGUID EcpType)
{
    ++Cleanups;
    CleanedContext = Context;
    CleanedType = EcpType;
}

static BOOLEAN IsZero(const UCHAR *Data, size_t Size)
{
    size_t i;
    for (i = 0; i < Size; i++)
        if (Data[i])
            return FALSE;
    return TRUE;
}

static BOOLEAN LookasideBlockUntouched(void)
{
    int i;
    for (i = 0; i < LOOKASIDE_BLOCK; i++)
        if (LookasideBlock[i] != 0x5A)
            return FALSE;
    for (i = LOOKASIDE_BLOCK; i < LOOKASIDE_BLOCK + CANARY; i++)
        if (LookasideBlock[i] != 0xC5)
            return FALSE;
    return TRUE;
}

static void Reset(void)
{
    LookasideAllocs = LookasideFrees = PoolAllocs = QuotaAllocs = PoolFrees = Cleanups = 0;
    PoolFails = LookasideFails = FALSE;
}

int main(void)
{
    static LOOKASIDE_LIST_EX Lookaside;
    PVOID Context;
    PECP_HEADER Header;
    NTSTATUS Status, Other;
    UCHAR *Pages;
    long Page = sysconf(_SC_PAGESIZE);

    Pages = mmap(NULL, 2 * (size_t)Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);
    if (Pages == MAP_FAILED)
        return HOST_CHECK_DONE();
    HOST_CHECK(mprotect(Pages + Page, Page, PROT_NONE) == 0);
    LookasideBlock = Pages + Page - CANARY - LOOKASIDE_BLOCK;
    Lookaside.L.Type = PagedPool;
    Lookaside.L.Size = LOOKASIDE_BLOCK;

    /* 1. A context that fits the lookaside block comes from it; the quota flag is ignored there. */
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 16, FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA, Cleanup, &Lookaside, &Context);
    Header = FsRtlpEcpHeaderOf(Context);
    HOST_CHECK(Status == STATUS_SUCCESS && Context == LookasideBlock + FSRTL_ECP_HEADER_SIZE);
    HOST_CHECK(LookasideAllocs == 1 && PoolAllocs == 0 && QuotaAllocs == 0);
    HOST_CHECK(Header && Header->TotalSize == LOOKASIDE_BLOCK);
    HOST_CHECK(Header && Header->Flags == FSRTL_ECP_FLAG_FROM_LOOKASIDE && Header->ListAllocatedFrom == (PVOID)&Lookaside && Header->PoolTag == FSRTL_ECP_TAG);
    HOST_CHECK(Header && Header->CleanupCallback == Cleanup && memcmp(&Header->EcpType, &TestGuid, sizeof(GUID)) == 0);
    HOST_CHECK(Context && IsZero(Context, 16));
    FsRtlFreeExtraCreateParameter(Context);
    HOST_CHECK(LookasideFrees == 1 && PoolFrees == 0);
    HOST_CHECK(Cleanups == 1 && CleanedContext == Context && Header && CleanedType == &Header->EcpType);

    /* 2. A context too large for the block comes from system pool; the block is left alone. */
    Reset();
    FillLookasideBlock();
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 4096, 0, NULL, &Lookaside, &Context);
    Header = FsRtlpEcpHeaderOf(Context);
    HOST_CHECK(Status == STATUS_SUCCESS && Context != NULL && Context != LookasideBlock + FSRTL_ECP_HEADER_SIZE);
    HOST_CHECK(PoolAllocs == 1 && QuotaAllocs == 0 && LookasideAllocs == 0 && PoolTypeAsked == PagedPool);
    HOST_CHECK(Header && Header->TotalSize == FSRTL_ECP_HEADER_SIZE + 4096);
    HOST_CHECK(Header && Header->Flags == 0 && Header->ListAllocatedFrom == NULL && Header->CleanupCallback == NULL);
    HOST_CHECK(Context && IsZero(Context, 4096));
    HOST_CHECK(LookasideBlockUntouched());
    FsRtlFreeExtraCreateParameter(Context);
    HOST_CHECK(PoolFrees == 1 && LookasideFrees == 0 && Cleanups == 0);

    /* 3. The same with the quota flag: the pool block is charged against quota. */
    Reset();
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 4096, FSRTL_ALLOCATE_ECP_FLAG_CHARGE_QUOTA, Cleanup, &Lookaside, &Context);
    Header = FsRtlpEcpHeaderOf(Context);
    HOST_CHECK(Status == STATUS_SUCCESS && Context != NULL);
    HOST_CHECK(QuotaAllocs == 1 && PoolAllocs == 0 && LookasideAllocs == 0 && PoolTypeAsked == PagedPool);
    HOST_CHECK(Header && Header->Flags == FSRTL_ECP_FLAG_QUOTA && Header->ListAllocatedFrom == NULL);
    FsRtlFreeExtraCreateParameter(Context);
    HOST_CHECK(PoolFrees == 1 && LookasideFrees == 0 && Cleanups == 1);

    /* 4. One byte more than the block holds is already too much. */
    Reset();
    FillLookasideBlock();
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 17, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_SUCCESS && PoolAllocs == 1 && LookasideAllocs == 0);
    FsRtlFreeExtraCreateParameter(Context);
    HOST_CHECK(PoolFrees == 1 && LookasideBlockUntouched());

    /* 5. The fallback takes the pool type of the lookaside list. */
    Reset();
    Lookaside.L.Type = NonPagedPool;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 4096, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_SUCCESS && PoolAllocs == 1 && PoolTypeAsked == NonPagedPool);
    FsRtlFreeExtraCreateParameter(Context);
    Lookaside.L.Type = PagedPool;

    /* 6. The non-paged request flag is kept wherever the context came from. */
    Reset();
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 16, FSRTL_ALLOCATE_ECP_FLAG_NONPAGED_POOL, NULL, &Lookaside, &Context);
    Header = FsRtlpEcpHeaderOf(Context);
    HOST_CHECK(Status == STATUS_SUCCESS && Header && Header->Flags == (FSRTL_ECP_FLAG_FROM_LOOKASIDE | FSRTL_ECP_FLAG_NONPAGED));
    FsRtlFreeExtraCreateParameter(Context);
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 4096, FSRTL_ALLOCATE_ECP_FLAG_NONPAGED_POOL, NULL, &Lookaside, &Context);
    Header = FsRtlpEcpHeaderOf(Context);
    HOST_CHECK(Status == STATUS_SUCCESS && Header && Header->Flags == FSRTL_ECP_FLAG_NONPAGED);
    FsRtlFreeExtraCreateParameter(Context);

    /* 7. The pool has no room: the request fails and nothing is handed out. */
    Reset();
    PoolFails = TRUE;
    Context = &Lookaside;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 4096, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && Context == NULL && LookasideAllocs == 0);

    /* 8. The lookaside has no block: the same for a context that would fit. */
    Reset();
    LookasideFails = TRUE;
    Context = &Lookaside;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 16, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && Context == NULL && PoolAllocs == 0);

    /* 9. A missing argument is refused before anything is allocated, the output as it was; a size that overflows with the output cleared. */
    Reset();
    Context = &Lookaside;
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 16, 0, NULL, &Lookaside, NULL);
    Other = FsRtlAllocateExtraCreateParameterFromLookasideList(NULL, 16, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && Other == STATUS_INVALID_PARAMETER && Context == &Lookaside);
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, 16, 0, NULL, NULL, &Context);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && Context == &Lookaside);
    Status = FsRtlAllocateExtraCreateParameterFromLookasideList(&TestGuid, MAXULONG, 0, NULL, &Lookaside, &Context);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && Context == NULL);
    HOST_CHECK(PoolAllocs == 0 && QuotaAllocs == 0 && LookasideAllocs == 0);

    /* Every block that was handed out is given back. */
    HOST_CHECK(PoolAllocs + QuotaAllocs == PoolFrees);
    HOST_CHECK(LookasideAllocs == LookasideFrees);
    (void)munmap(Pages, 2 * (size_t)Page);
    return HOST_CHECK_DONE();
}
