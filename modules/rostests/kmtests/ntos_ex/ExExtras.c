/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test cache-aware rundown with pool flags, firmware table enumeration, RCU pool frees and secure pool entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define SIG(a, b, c, d) ((ULONG)(a) | ((ULONG)(b) << 8) | ((ULONG)(c) << 16) | ((ULONG)(d) << 24))

static
VOID
TestFirmwareTables(VOID)
{
    ULONG Length = 0;

    ok_eq_hex(ExEnumerateSystemFirmwareTables(SIG('A', 'C', 'P', 'I'), NULL, 0, &Length), STATUS_NOT_IMPLEMENTED);
    ok_eq_hex(ExEnumerateSystemFirmwareTables(SIG('R', 'S', 'M', 'B'), NULL, 0, &Length), STATUS_NOT_IMPLEMENTED);
    ok_eq_hex(ExEnumerateSystemFirmwareTables(SIG('L', 'N', 'T', 'X'), NULL, 0, &Length), STATUS_NOT_IMPLEMENTED);
}

static
VOID
TestRcuFree(VOID)
{
    EX_RCU_FREE_POOL_CONTEXT *Context;
    PVOID Block;

    Context = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Context), 'cfTK');
    Block = ExAllocatePoolZero(NonPagedPoolNx, 64, 'bfTK');
    if (Context && Block)
    {
        KIRQL Irql;

        KeRaiseIrql(DISPATCH_LEVEL, &Irql);
        ExRcuFreePool(Context, Block);
        KeLowerIrql(Irql);
        KeRcuSynchronize();
    }
    else if (Block)
        ExFreePoolWithTag(Block, 'bfTK');
}

START_TEST(ExExtrasRundownClassic)
{
    PEX_RUNDOWN_REF_CACHE_AWARE RunRef;
    SIZE_T Size = ExSizeOfRundownProtectionCacheAware();

    RunRef = ExAllocatePoolZero(NonPagedPoolNx, Size, 'rcTK');
    if (!RunRef) return;
    ExInitializeRundownProtectionCacheAware(RunRef, Size);
    ok(ExAcquireRundownProtectionCacheAware(RunRef), "acquiring a fresh reference failed\n");
    ok(ExAcquireRundownProtectionCacheAwareEx(RunRef, 3), "acquiring three more failed\n");
    ExReleaseRundownProtectionCacheAwareEx(RunRef, 3);
    ExReleaseRundownProtectionCacheAware(RunRef);
    ExWaitForRundownProtectionReleaseCacheAware(RunRef);
    ok(!ExAcquireRundownProtectionCacheAware(RunRef), "acquiring after the rundown succeeded\n");
    ExReInitializeRundownProtectionCacheAware(RunRef);
    ok(ExAcquireRundownProtectionCacheAware(RunRef), "acquiring after reinitializing failed\n");
    ExReleaseRundownProtectionCacheAware(RunRef);
    ExFreePoolWithTag(RunRef, 'rcTK');
}

START_TEST(ExExtrasFirmware)
{
    TestFirmwareTables();
}

START_TEST(ExExtrasRcu)
{
    TestRcuFree();
}

START_TEST(ExExtrasPool)
{
    HANDLE Pool = (HANDLE)1;
    NTSTATUS Status;

    Status = ExCreatePool(0, 'tpTK', NULL, &Pool);
    trace("ExCreatePool: %lx, %p\n", Status, Pool);
    if (NT_SUCCESS(Status))
        ExDestroyPool(Pool);
    else
        ok(Pool == (HANDLE)1, "a failed ExCreatePool wrote %p\n", Pool);
}
