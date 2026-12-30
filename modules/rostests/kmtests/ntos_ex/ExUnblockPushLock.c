/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ExUnblockPushLockEx and ExUnblockOnAddressPushLockEx behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (FASTCALL *PBLOCK_ON_ADDRESS)(PEX_PUSH_LOCK, volatile VOID *, PVOID, SIZE_T, PLARGE_INTEGER);
typedef VOID (FASTCALL *PUNBLOCK)(PEX_PUSH_LOCK, ULONG);

static PBLOCK_ON_ADDRESS pBlock;

typedef struct _UNBLOCK_CONTEXT
{
    EX_PUSH_LOCK PushLock;
    volatile LONG Address;
    NTSTATUS Status;
} UNBLOCK_CONTEXT, *PUNBLOCK_CONTEXT;

static
VOID
NTAPI
Waiter(
    _In_ PVOID Parameter)
{
    PUNBLOCK_CONTEXT Context = Parameter;
    LONG Compare = 0;
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
    Context->Status = pBlock(&Context->PushLock, &Context->Address, &Compare, sizeof(Compare), &Timeout);
}

static
VOID
TestWake(
    _In_ PUNBLOCK Unblock,
    _In_ ULONG Flags)
{
    UNBLOCK_CONTEXT Context;
    PKTHREAD Thread;
    ULONG Spins;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.Status = 0x5a5a5a5a;
    Thread = KmtStartThread(Waiter, &Context);
    for (Spins = 0; ReadPointerAcquire(&Context.PushLock.Ptr) == NULL && Spins < 1000000; Spins++)
        ZwYieldExecution();
    ok(Context.PushLock.Ptr != NULL, "waiter never queued\n");
    InterlockedExchange(&Context.Address, 1);
    Unblock(&Context.PushLock, Flags);
    KmtFinishThread(Thread, NULL);
    ok_eq_hex(Context.Status, STATUS_SUCCESS);
    ok_eq_pointer(Context.PushLock.Ptr, NULL);
}

START_TEST(ExUnblockPushLock)
{
    UNICODE_STRING Name;
    PUNBLOCK pUnblock, pUnblockOnAddress;
    EX_PUSH_LOCK PushLock;

    RtlInitUnicodeString(&Name, L"ExBlockOnAddressPushLock");
    pBlock = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ExUnblockPushLockEx");
    pUnblock = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ExUnblockOnAddressPushLockEx");
    pUnblockOnAddress = MmGetSystemRoutineAddress(&Name);
    if (!pBlock || !pUnblock || !pUnblockOnAddress)
    {
        skip(FALSE, "push lock unblock routines missing\n");
        return;
    }
    ok(pUnblock == pUnblockOnAddress, "two routines %p %p\n", pUnblock, pUnblockOnAddress);

    PushLock.Value = 0;
    pUnblock(&PushLock, 0);
    ok_eq_pointer(PushLock.Ptr, NULL);
    pUnblockOnAddress(&PushLock, 7);
    ok_eq_pointer(PushLock.Ptr, NULL);

    TestWake(pUnblockOnAddress, 0);
    TestWake(pUnblockOnAddress, 7);
    TestWake(pUnblock, 2);
}
