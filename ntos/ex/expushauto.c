/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Auto-expand push locks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define EXP_AUTO_EXPAND_VALID_FLAGS          0x7
#define EXP_AUTO_EXPAND_NONPAGED             0x1
#define EXP_AUTO_EXPAND_UNTRACKED            0x2
#define EXP_AUTO_EXPAND_TOKEN_LOCAL          0x1
#define EXP_AUTO_EXPAND_TOKEN_TRACKED        0x2
#define EXP_AUTO_EXPAND_TOKEN_MASK           0x3
#define TAG_AUTO_EXPAND_LOCK                 'LpxA'

C_ASSERT(FIELD_OFFSET(EX_PUSH_LOCK_AUTO_EXPAND, LocalLock) == 0);
C_ASSERT(FIELD_OFFSET(EX_PUSH_LOCK_AUTO_EXPAND, State) == sizeof(EX_PUSH_LOCK));
C_ASSERT(FIELD_OFFSET(EX_PUSH_LOCK_AUTO_EXPAND, Stats) == sizeof(EX_PUSH_LOCK) + sizeof(ULONG));
C_ASSERT(sizeof(EX_PUSH_LOCK_AUTO_EXPAND_STATE) == sizeof(ULONG));

BOOLEAN
FASTCALL
ExfTryAcquirePushLockShared(
    _Inout_ PEX_PUSH_LOCK PushLock);

static
VOID
ExpCheckAutoExpandFlags(
    _In_ PVOID Lock,
    _In_ ULONG Flags)
{
    if (Flags & ~EXP_AUTO_EXPAND_VALID_FLAGS)
        KeBugCheckEx(INVALID_PUSH_LOCK_FLAGS, Flags, (ULONG_PTR)Lock, 0, 0);
}

static
ULONG_PTR
ExpAutoExpandToken(
    _In_ PEX_PUSH_LOCK PushLock,
    _In_ ULONG Flags)
{
    ULONG_PTR Token = (ULONG_PTR)PushLock | EXP_AUTO_EXPAND_TOKEN_LOCAL;

    /* FIXME: owners are not tracked for priority boosting; the token only records that they would be */
    if (!(Flags & EXP_AUTO_EXPAND_UNTRACKED))
        Token |= EXP_AUTO_EXPAND_TOKEN_TRACKED;
    return Token;
}

SIZE_T
NTAPI
ExSizeOfAutoExpandPushLock(VOID)
{
    return sizeof(EX_PUSH_LOCK_AUTO_EXPAND);
}

VOID
NTAPI
ExInitializeAutoExpandPushLock(
    _Out_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ASSERT(PushLock != NULL);

    PushLock->State.Value = 0;
    PushLock->Stats = 0;
    if (!(Flags & EXP_AUTO_EXPAND_NONPAGED))
        PushLock->State.Pageable = 1;
    PushLock->LocalLock.Value = 0;
}

PEX_PUSH_LOCK_AUTO_EXPAND
NTAPI
ExAllocateAutoExpandPushLock(
    _In_ ULONG Flags)
{
    PEX_PUSH_LOCK_AUTO_EXPAND PushLock;

    PushLock = ExAllocatePool2((Flags & EXP_AUTO_EXPAND_NONPAGED) ? POOL_FLAG_NON_PAGED : POOL_FLAG_PAGED,
                               sizeof(*PushLock),
                               TAG_AUTO_EXPAND_LOCK);
    if (PushLock)
        ExInitializeAutoExpandPushLock(PushLock, Flags);
    return PushLock;
}

VOID
NTAPI
ExFreeAutoExpandPushLock(
    _In_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock)
{
    ExCleanupAutoExpandPushLock(PushLock);
    ExFreePoolWithTag(PushLock, TAG_AUTO_EXPAND_LOCK);
}

VOID
NTAPI
ExCleanupAutoExpandPushLock(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock)
{
    ASSERT(PushLock != NULL);
    /* FIXME: the lock never expands into per-processor locks, so there is nothing to release */
    ASSERT(!PushLock->State.Expanded);
}

VOID
NTAPI
ExAcquireAutoExpandPushLockExclusive(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ExpCheckAutoExpandFlags(PushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!PushLock->State.Expanded);

    ExAcquirePushLockExclusive(&PushLock->LocalLock);
}

VOID
NTAPI
ExReleaseAutoExpandPushLockExclusive(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ExpCheckAutoExpandFlags(PushLock, Flags);
    ASSERT(!PushLock->State.Expanded);
    ASSERT(PushLock->LocalLock.Locked);

    ExReleasePushLockExclusive(&PushLock->LocalLock);
}

PVOID
NTAPI
ExAcquireAutoExpandPushLockShared(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ExpCheckAutoExpandFlags(PushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!PushLock->State.Expanded);

    ExAcquirePushLockShared(&PushLock->LocalLock);
    return (PVOID)ExpAutoExpandToken(&PushLock->LocalLock, Flags);
}

VOID
NTAPI
ExReleaseAutoExpandPushLockShared(
    _In_ PVOID Token,
    _In_ ULONG Flags)
{
    PEX_PUSH_LOCK PushLock = (PEX_PUSH_LOCK)((ULONG_PTR)Token & ~(ULONG_PTR)EXP_AUTO_EXPAND_TOKEN_MASK);

    ExpCheckAutoExpandFlags(Token, Flags);
    if (((ULONG_PTR)Token & EXP_AUTO_EXPAND_TOKEN_TRACKED) && (Flags & EXP_AUTO_EXPAND_UNTRACKED))
        KeBugCheckEx(INVALID_PUSH_LOCK_FLAGS, Flags, (ULONG_PTR)Token, 0, 0);
    ASSERT((ULONG_PTR)Token & EXP_AUTO_EXPAND_TOKEN_LOCAL);
    ASSERT(PushLock->Locked);

    ExReleasePushLockShared(PushLock);
}

BOOLEAN
NTAPI
ExTryAcquireAutoExpandPushLockExclusive(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ExpCheckAutoExpandFlags(PushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!PushLock->State.Expanded);

    return ExTryToAcquirePushLockExclusive(&PushLock->LocalLock);
}

PVOID
NTAPI
ExTryAcquireAutoExpandPushLockShared(
    _Inout_ PEX_PUSH_LOCK_AUTO_EXPAND PushLock,
    _In_ ULONG Flags)
{
    ExpCheckAutoExpandFlags(PushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!PushLock->State.Expanded);

    if (!ExfTryAcquirePushLockShared(&PushLock->LocalLock))
        return NULL;
    return (PVOID)ExpAutoExpandToken(&PushLock->LocalLock, Flags);
}
