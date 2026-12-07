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

typedef struct _RCU_TEST_BLOCK
{
    EX_RCU_FREE_POOL_CONTEXT Free;
    ULONG Data[16];
} RCU_TEST_BLOCK, *PRCU_TEST_BLOCK;

static
VOID
TestRcuReadLock(VOID)
{
    ok_irql(PASSIVE_LEVEL);
    KeRcuReadLock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadLock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadUnlock();
    ok_irql(DISPATCH_LEVEL);
    KeRcuReadUnlock();
    ok_irql(PASSIVE_LEVEL);

    KeRcuSynchronize();
    ok_irql(PASSIVE_LEVEL);
}

static
VOID
TestRcuFree(VOID)
{
    PRCU_TEST_BLOCK Block;
    KIRQL Irql;

    Block = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Block), 'bfTK');
    ok(Block != NULL, "allocating the block failed\n");
    if (!Block)
        return;

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    ExRcuFreePool(&Block->Free, Block);
    ok_irql(DISPATCH_LEVEL);
    KeLowerIrql(Irql);

    KeRcuSynchronize();
    ok_irql(PASSIVE_LEVEL);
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
    TestRcuReadLock();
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

#include <prminterface.h>

START_TEST(ExExtrasPrm)
{
    static GUID Handler = { 0x12345678, 0x1234, 0x1234, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    static const ULONG Versions[] = { 0, PRM_INTERFACE_V1, 2, 0x99 };
    PRM_INTERFACE Interface;
    BOOLEAN Found;
    ULONG64 EfiStatus;
    UCHAR Parameters[16] = { 0 };
    ULONG Index;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ExGetPrmInterface");
    NTSTATUS (*pExGetPrmInterface)(ULONG, PPRM_INTERFACE);

    pExGetPrmInterface = (NTSTATUS (*)(ULONG, PPRM_INTERFACE))MmGetSystemRoutineAddress(&Name);
    if (skip(pExGetPrmInterface != NULL, "ExGetPrmInterface is not exported\n"))
        return;

    ok_eq_hex(pExGetPrmInterface(PRM_INTERFACE_V1, NULL), STATUS_INVALID_PARAMETER_2);
    for (Index = 0; Index < RTL_NUMBER_OF(Versions); Index++)
    {
        RtlFillMemory(&Interface, sizeof(Interface), 0xCC);
        ok_eq_hex(pExGetPrmInterface(Versions[Index], &Interface), STATUS_SUCCESS);
        ok_eq_ulong(Interface.Version, Versions[Index]);
        ok(Interface.UnlockModule != NULL && Interface.UnlockModule != (PVOID)(ULONG_PTR)0xCCCCCCCCCCCCCCCCULL &&
           Interface.LockModule != NULL && Interface.InvokeHandler != NULL && Interface.QueryHandler != NULL,
           "version %lu: a handler is missing\n", Versions[Index]);
    }

    RtlZeroMemory(&Interface, sizeof(Interface));
    if (!NT_SUCCESS(pExGetPrmInterface(PRM_INTERFACE_V1, &Interface)) || Interface.QueryHandler == NULL)
        return;
    Found = 0x55;
    ok_eq_hex(Interface.QueryHandler(&Handler, &Found), STATUS_PRM_INTERFACE_INACCESSIBLE);
    ok_eq_uint(Found, 0x55);
    EfiStatus = 0x5555;
    ok_eq_hex(Interface.InvokeHandler(&Handler, Parameters, 0, &EfiStatus), STATUS_PRM_INTERFACE_INACCESSIBLE);
    ok_eq_ulonglong(EfiStatus, 0x5555);
    ok_eq_hex(Interface.InvokeHandler(&Handler, Parameters, 1, &EfiStatus), STATUS_PRM_INTERFACE_INACCESSIBLE);
    ok_eq_hex(Interface.LockModule(&Handler), STATUS_PRM_INTERFACE_INACCESSIBLE);
    ok_eq_hex(Interface.UnlockModule(&Handler), STATUS_PRM_INTERFACE_INACCESSIBLE);
    ok_eq_hex(Interface.UnlockModule(&Handler), STATUS_PRM_INTERFACE_INACCESSIBLE);
}
