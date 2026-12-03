/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     End of file lock and header mutex of a file control block
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* Layout from ntosifs.h */
typedef struct _FSRTL_EOF_LOCK
{
    PETHREAD LockOwner;
    LIST_ENTRY EofListHead;
    PFSRTL_ADVANCED_FCB_HEADER Header;
    KPRIORITY OwnerPriority;
    BOOLEAN IsIoPriorityBoosted;
    BOOLEAN Unused;
    USHORT OwnerCount;
} FSRTL_EOF_LOCK, *PFSRTL_EOF_LOCK;

typedef struct _FSRTL_EOF_WAITER
{
    LIST_ENTRY Links;
    KEVENT Event;
} FSRTL_EOF_WAITER, *PFSRTL_EOF_WAITER;

VOID
NTAPI
FsRtlInitializeEofLock(
    _Out_ PFSRTL_EOF_LOCK EofLock,
    _In_ PFSRTL_ADVANCED_FCB_HEADER Header)
{
    EofLock->LockOwner = NULL;
    InitializeListHead(&EofLock->EofListHead);
    EofLock->Header = Header;
    EofLock->OwnerPriority = 0;
    EofLock->IsIoPriorityBoosted = FALSE;
    EofLock->Unused = FALSE;
    EofLock->OwnerCount = 0;
}

/* Windows 11 passes a second argument to these: a counter bumped each time the mutex changes hands */
VOID
NTAPI
FsRtlAcquireHeaderMutex(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    ExAcquireFastMutex(EofLock->Header->FastMutex);
    if (Sequence != NULL) InterlockedIncrement(Sequence);
}

BOOLEAN
NTAPI
FsRtlTryToAcquireHeaderMutex(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    if (!ExTryToAcquireFastMutex(EofLock->Header->FastMutex))
        return FALSE;

    if (Sequence != NULL) InterlockedIncrement(Sequence);
    return TRUE;
}

VOID
NTAPI
FsRtlReleaseHeaderMutex(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    if (Sequence != NULL) InterlockedIncrement(Sequence);
    ExReleaseFastMutex(EofLock->Header->FastMutex);
}

static
VOID
FsRtlpWakeEofWaiter(
    _Inout_ PFSRTL_EOF_LOCK EofLock)
{
    PFSRTL_EOF_WAITER Waiter;

    ASSERT(EofLock->LockOwner == NULL);

    if (IsListEmpty(&EofLock->EofListHead))
        return;

    Waiter = CONTAINING_RECORD(RemoveHeadList(&EofLock->EofListHead), FSRTL_EOF_WAITER, Links);
    KeSetEvent(&Waiter->Event, IO_NO_INCREMENT, FALSE);
}

/* Called and returns with the header mutex held; waits with it released */
static
VOID
FsRtlpWaitForEofLock(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    FSRTL_EOF_WAITER Waiter;

    ASSERT(EofLock->LockOwner != NULL);
    ASSERT(EofLock->LockOwner != PsGetCurrentThread());

    KeInitializeEvent(&Waiter.Event, NotificationEvent, FALSE);
    InsertTailList(&EofLock->EofListHead, &Waiter.Links);

    FsRtlReleaseHeaderMutex(EofLock, Sequence);
    KeWaitForSingleObject(&Waiter.Event, Executive, KernelMode, FALSE, NULL);
    FsRtlAcquireHeaderMutex(EofLock, Sequence);
}

static
VOID
FsRtlpOwnEofLock(
    _Inout_ PFSRTL_EOF_LOCK EofLock)
{
    ASSERT(EofLock->LockOwner == NULL);
    ASSERT(EofLock->OwnerCount == 0);

    EofLock->LockOwner = PsGetCurrentThread();
    EofLock->OwnerCount = 1;
}

/* The caller holds the header mutex */
NTSTATUS
NTAPI
FsRtlGetIoAtEof(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence,
    _In_ LONGLONG StartingVbo,
    _In_ LONGLONG ByteCount,
    _In_ BOOLEAN Wait,
    _Out_ PBOOLEAN DoingIoAtEof)
{
    LONGLONG BeyondLastByte = (StartingVbo < 0) ? StartingVbo : StartingVbo + ByteCount;

    if (EofLock->LockOwner == PsGetCurrentThread())
    {
        EofLock->OwnerCount++;
        *DoingIoAtEof = TRUE;
        return STATUS_SUCCESS;
    }

    if (EofLock->LockOwner == NULL)
    {
        FsRtlpOwnEofLock(EofLock);
        *DoingIoAtEof = TRUE;
        return STATUS_SUCCESS;
    }

    if (!Wait)
        return STATUS_FILE_LOCK_CONFLICT;

    do
    {
        FsRtlpWaitForEofLock(EofLock, Sequence);

        /* Whoever held the lock may have moved the valid data past this request, which then needs no lock */
        if (BeyondLastByte >= 0 && BeyondLastByte <= EofLock->Header->ValidDataLength.QuadPart)
        {
            if (EofLock->LockOwner == NULL) FsRtlpWakeEofWaiter(EofLock);
            *DoingIoAtEof = FALSE;
            return STATUS_SUCCESS;
        }
    } while (EofLock->LockOwner != NULL);

    FsRtlpOwnEofLock(EofLock);
    *DoingIoAtEof = TRUE;
    return STATUS_SUCCESS;
}

VOID
NTAPI
FsRtlAcquireEofLock(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    FsRtlAcquireHeaderMutex(EofLock, Sequence);

    if (EofLock->LockOwner == PsGetCurrentThread())
    {
        EofLock->OwnerCount++;
    }
    else
    {
        while (EofLock->LockOwner != NULL)
            FsRtlpWaitForEofLock(EofLock, Sequence);

        FsRtlpOwnEofLock(EofLock);
    }

    FsRtlReleaseHeaderMutex(EofLock, Sequence);
}

VOID
NTAPI
FsRtlReleaseEofLock(
    _Inout_ PFSRTL_EOF_LOCK EofLock,
    _Inout_opt_ volatile LONG *Sequence)
{
    FsRtlAcquireHeaderMutex(EofLock, Sequence);

    ASSERT(EofLock->LockOwner == PsGetCurrentThread());
    ASSERT(EofLock->OwnerCount != 0);

    /* TODO: the owner's I/O priority is not boosted for its waiters, so there is nothing to give back */
    if (--EofLock->OwnerCount == 0)
    {
        EofLock->LockOwner = NULL;
        FsRtlpWakeEofWaiter(EofLock);
    }

    FsRtlReleaseHeaderMutex(EofLock, Sequence);
}
