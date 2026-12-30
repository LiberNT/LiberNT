/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The completion port a thread waits on for finished requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

VOID
IopFreeMiniPacket(
    _In_ PIOP_MINI_COMPLETION_PACKET Packet)
{
    if (Packet->PacketType == IopCompletionPacketUser)
    {
        PIO_MINI_COMPLETION_PACKET_USER User = (PIO_MINI_COMPLETION_PACKET_USER)Packet;

        /* The caller owns the packet: it is handed back through its routine once consumed */
        ASSERT(User->MiniPacketCallback != NULL);
        User->MiniPacketCallback(User, User->Context);
        return;
    }

    if (Packet->PacketType == IopCompletionPacketQuota)
    {
        ExFreePoolWithTag(Packet, TAG_IO);
        return;
    }

    InterlockedIncrement((PLONG)&IoCompletionPacketLookaside.TotalFrees);

    if (ExQueryDepthSList(&IoCompletionPacketLookaside.ListHead) <
        IoCompletionPacketLookaside.Depth)
    {
        InterlockedPushEntrySList(&IoCompletionPacketLookaside.ListHead,
                                  (PSLIST_ENTRY)Packet);
        return;
    }

    InterlockedIncrement((PLONG)&IoCompletionPacketLookaside.FreeMisses);
    ExFreePoolWithTag(Packet, TAG_IO);
}

static
PIOP_MINI_COMPLETION_PACKET
IopAllocateMiniPacket(
    _In_ BOOLEAN Quota)
{
    PIOP_MINI_COMPLETION_PACKET Packet;

    if (Quota)
    {
        Packet = ExAllocatePoolWithQuotaTag(
            NonPagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
            sizeof(IOP_MINI_COMPLETION_PACKET),
            TAG_IO);
        if (Packet == NULL) return NULL;

        Packet->PacketType = IopCompletionPacketQuota;
        return Packet;
    }

    InterlockedIncrement((PLONG)&IoCompletionPacketLookaside.TotalAllocates);

    Packet = (PIOP_MINI_COMPLETION_PACKET)
        InterlockedPopEntrySList(&IoCompletionPacketLookaside.ListHead);
    if (Packet == NULL)
    {
        InterlockedIncrement((PLONG)&IoCompletionPacketLookaside.AllocateMisses);
        Packet = ExAllocatePoolWithTag(NonPagedPool,
                                       sizeof(IOP_MINI_COMPLETION_PACKET),
                                       TAG_IO);
        if (Packet == NULL) return NULL;
    }

    Packet->PacketType = IopCompletionPacketMini;

    return Packet;
}

VOID
NTAPI
IopDeleteIoCompletion(
    PVOID ObjectBody)
{
    PKQUEUE Queue = ObjectBody;
    PIOP_MINI_COMPLETION_PACKET Packet;
    PLIST_ENTRY FirstEntry;
    PLIST_ENTRY Entry;
    PIRP Irp;

    while (TRUE)
    {
        Entry = KeRundownQueue(Queue);
        if (Entry == NULL) return;

        FirstEntry = Entry;
        while (Entry != NULL)
        {
            PLIST_ENTRY Next = Entry->Flink;

            Packet = CONTAINING_RECORD(Entry,
                                       IOP_MINI_COMPLETION_PACKET,
                                       ListEntry);

            if (Packet->PacketType == IopCompletionPacketIrp)
            {
                Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
                IopFinishPortIrp(Irp, FALSE, NULL);
            }
            else if (Packet->PacketType == IopCompletionPacketWait)
            {
                IopReleaseWaitCompletionPacket(Packet);
            }
            else
            {
                IopFreeMiniPacket(Packet);
            }

            if (Next == FirstEntry) return;
            Entry = Next;
        }

        return;
    }
}

BOOLEAN
IopInsertPortEntry(
    _Inout_ PKQUEUE Port,
    _Inout_ PLIST_ENTRY Entry)
{
    KIRQL OldIrql;
    BOOLEAN Inserted;

    ASSERT_QUEUE(Port);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    OldIrql = KeRaiseIrqlToSynchLevel();
    KiAcquireDispatcherObject(&Port->Header);
    Inserted = !Port->Header.Abandoned;
    if (Inserted) KiInsertQueue(Port, Entry, FALSE);
    KiReleaseDispatcherObject(&Port->Header);
    KiExitDispatcher(OldIrql);

    return Inserted;
}

VOID
NTAPI
IopCloseIoCompletion(
    IN PEPROCESS Process OPTIONAL,
    IN PVOID Object,
    IN ULONG_PTR ProcessHandleCount,
    IN ULONG_PTR SystemHandleCount)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(ProcessHandleCount);

    if (SystemHandleCount != 1) return;

    IopDeleteIoCompletion(Object);
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
IoSetIoCompletion(
    IN PVOID IoCompletion,
    IN PVOID KeyContext,
    IN PVOID ApcContext,
    IN NTSTATUS IoStatus,
    IN ULONG_PTR IoStatusInformation,
    IN BOOLEAN Quota)
{
    PIOP_MINI_COMPLETION_PACKET Packet;

    Packet = IopAllocateMiniPacket(Quota);
    if (Packet == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Packet->KeyContext = KeyContext;
    Packet->ApcContext = ApcContext;
    Packet->IoStatus = IoStatus;
    Packet->IoStatusInformation = IoStatusInformation;

    /* A packet charged to a process and left on a port nobody can read would keep that process alive */
    if (!IopInsertPortEntry((PKQUEUE)IoCompletion, &Packet->ListEntry))
    {
        IopFreeMiniPacket(Packet);
    }

    return STATUS_SUCCESS;
}

VOID
NTAPI
IoInitializeMiniCompletionPacket(
    _Inout_ PIO_MINI_COMPLETION_PACKET_USER MiniPacket,
    _In_ PIO_MINI_PACKET_CALLBACK_ROUTINE CallbackRoutine,
    _In_opt_ PVOID Context)
{
    ASSERT(CallbackRoutine != NULL);

    MiniPacket->PacketType = IopCompletionPacketUser;
    MiniPacket->MiniPacketCallback = CallbackRoutine;
    MiniPacket->Context = Context;
    MiniPacket->Allocated = FALSE;
}

PIO_MINI_COMPLETION_PACKET_USER
NTAPI
IoAllocateMiniCompletionPacket(
    _In_ PIO_MINI_PACKET_CALLBACK_ROUTINE CallbackRoutine,
    _In_opt_ PVOID Context)
{
    PIO_MINI_COMPLETION_PACKET_USER MiniPacket;

    MiniPacket = ExAllocatePoolWithTag(NonPagedPool, sizeof(*MiniPacket), TAG_IO);
    if (MiniPacket == NULL) return NULL;

    IoInitializeMiniCompletionPacket(MiniPacket, CallbackRoutine, Context);
    MiniPacket->Allocated = TRUE;
    return MiniPacket;
}

VOID
NTAPI
IoFreeMiniCompletionPacket(
    _Inout_ PIO_MINI_COMPLETION_PACKET_USER MiniPacket)
{
    ASSERT(MiniPacket->PacketType == IopCompletionPacketUser);
    ASSERT(MiniPacket->Allocated);

    if (MiniPacket->Allocated)
        ExFreePoolWithTag(MiniPacket, TAG_IO);
}

NTSTATUS
NTAPI
IoSetIoCompletionEx(
    _In_ PVOID IoCompletion,
    _In_opt_ PVOID KeyContext,
    _In_opt_ PVOID ApcContext,
    _In_ NTSTATUS IoStatus,
    _In_ ULONG_PTR IoStatusInformation,
    _In_ BOOLEAN Quota,
    _In_opt_ PIO_MINI_COMPLETION_PACKET_USER MiniPacket)
{
    if (MiniPacket == NULL)
        return IoSetIoCompletion(IoCompletion, KeyContext, ApcContext, IoStatus, IoStatusInformation, Quota);

    ASSERT(MiniPacket->PacketType == IopCompletionPacketUser);

    MiniPacket->KeyContext = KeyContext;
    MiniPacket->ApcContext = ApcContext;
    MiniPacket->IoStatus = IoStatus;
    MiniPacket->IoStatusInformation = IoStatusInformation;

    if (!IopInsertPortEntry((PKQUEUE)IoCompletion, &MiniPacket->ListEntry))
        IopFreeMiniPacket((PIOP_MINI_COMPLETION_PACKET)MiniPacket);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtCreateIoCompletion(
    _Out_ PHANDLE IoCompletionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG NumberOfConcurrentThreads)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    PKQUEUE Queue;
    HANDLE Handle;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(IoCompletionHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObCreateObject(PreviousMode,
                            IoCompletionType,
                            ObjectAttributes,
                            PreviousMode,
                            NULL,
                            sizeof(KQUEUE),
                            0,
                            0,
                            (PVOID *)&Queue);
    if (!NT_SUCCESS(Status)) return Status;

    KeInitializeQueue(Queue, NumberOfConcurrentThreads);

    Status = ObInsertObject(Queue,
                            NULL,
                            DesiredAccess,
                            0,
                            NULL,
                            &Handle);
    if (!NT_SUCCESS(Status)) return Status;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *IoCompletionHandle = Handle;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) NtClose(Handle);
    }
    else
    {
        *IoCompletionHandle = Handle;
    }

    return Status;
}

NTSTATUS
NTAPI
NtOpenIoCompletion(
    _Out_ PHANDLE IoCompletionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(IoCompletionHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObOpenObjectByName(ObjectAttributes,
                                IoCompletionType,
                                PreviousMode,
                                NULL,
                                DesiredAccess,
                                NULL,
                                &Handle);
    if (!NT_SUCCESS(Status)) return Status;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *IoCompletionHandle = Handle;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) NtClose(Handle);
    }
    else
    {
        *IoCompletionHandle = Handle;
    }

    return Status;
}

NTSTATUS
NTAPI
NtQueryIoCompletion(
    _In_ HANDLE IoCompletionHandle,
    _In_ IO_COMPLETION_INFORMATION_CLASS IoCompletionInformationClass,
    _Out_ PVOID IoCompletionInformation,
    _In_ ULONG IoCompletionInformationLength,
    _Out_opt_ PULONG ResultLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    PKQUEUE Queue;
    LONG Depth;

    PAGED_CODE();

    if (IoCompletionInformationClass != IoCompletionBasicInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IoCompletionInformationLength < sizeof(IO_COMPLETION_BASIC_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWrite(IoCompletionInformation,
                          sizeof(IO_COMPLETION_BASIC_INFORMATION),
                          sizeof(ULONG));
            if (ResultLength != NULL) ProbeForWriteUlong(ResultLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(IoCompletionHandle,
                                       IO_COMPLETION_QUERY_STATE,
                                       IoCompletionType,
                                       PreviousMode,
                                       (PVOID *)&Queue,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Depth = KeReadStateQueue(Queue);

    _SEH2_TRY
    {
        ((PIO_COMPLETION_BASIC_INFORMATION)IoCompletionInformation)->Depth =
            Depth;
        if (ResultLength != NULL)
        {
            *ResultLength = sizeof(IO_COMPLETION_BASIC_INFORMATION);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ObDereferenceObject(Queue);

    return Status;
}

NTSTATUS
NTAPI
NtSetIoCompletion(
    _In_ HANDLE IoCompletionPortHandle,
    _In_ PVOID CompletionKey,
    _In_ PVOID CompletionContext,
    _In_ NTSTATUS CompletionStatus,
    _In_ SIZE_T CompletionInformation)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    PKQUEUE Queue;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(IoCompletionPortHandle,
                                       IO_COMPLETION_MODIFY_STATE,
                                       IoCompletionType,
                                       PreviousMode,
                                       (PVOID *)&Queue,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IoSetIoCompletion(Queue,
                               CompletionKey,
                               CompletionContext,
                               CompletionStatus,
                               CompletionInformation,
                               TRUE);

    ObDereferenceObject(Queue);

    return Status;
}

NTSTATUS
NTAPI
NtSetIoCompletionEx(
    _In_ HANDLE IoCompletionPortHandle,
    _In_ HANDLE IoCompletionReserveHandle,
    _In_ PVOID CompletionKey,
    _In_ PVOID CompletionContext,
    _In_ NTSTATUS CompletionStatus,
    _In_ SIZE_T CompletionInformation)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID Reserve;
    NTSTATUS Status;
    PKQUEUE Queue;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(IoCompletionPortHandle,
                                       IO_COMPLETION_MODIFY_STATE,
                                       IoCompletionType,
                                       PreviousMode,
                                       (PVOID *)&Queue,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObReferenceObjectByHandle(IoCompletionReserveHandle,
                                       0,
                                       ExIoCompletionReserveObjectType,
                                       PreviousMode,
                                       &Reserve,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Queue);
        return Status;
    }

    /* FIXME: the packet comes from pool instead of the reserve object, so it can still fail for lack of memory */
    Status = IoSetIoCompletion(Queue,
                               CompletionKey,
                               CompletionContext,
                               CompletionStatus,
                               CompletionInformation,
                               TRUE);

    ObDereferenceObject(Reserve);
    ObDereferenceObject(Queue);

    return Status;
}

static
VOID
IopUnpackCompletionEntry(
    _In_ PLIST_ENTRY Entry,
    _Out_ PVOID *Key,
    _Out_ PVOID *Context,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock)
{
    PIOP_MINI_COMPLETION_PACKET Packet;
    PIRP Irp;

    Packet = CONTAINING_RECORD(Entry, IOP_MINI_COMPLETION_PACKET, ListEntry);

    if (Packet->PacketType == IopCompletionPacketIrp)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

        *Key = Irp->Tail.CompletionKey;
        *Context = Irp->Overlay.AsynchronousParameters.UserApcContext;

        IopFinishPortIrp(Irp, TRUE, IoStatusBlock);
        return;
    }

    *Key = Packet->KeyContext;
    *Context = Packet->ApcContext;
    IoStatusBlock->Pointer = NULL;
    IoStatusBlock->Status = Packet->IoStatus;
    IoStatusBlock->Information = Packet->IoStatusInformation;

    if (Packet->PacketType == IopCompletionPacketWait)
    {
        IopReleaseWaitCompletionPacket(Packet);
        return;
    }

    IopFreeMiniPacket(Packet);
}

NTSTATUS
NTAPI
NtRemoveIoCompletion(
    _In_ HANDLE IoCompletionHandle,
    _Out_ PVOID *CompletionKey,
    _Out_ PVOID *CompletionContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    LARGE_INTEGER CapturedTimeout;
    IO_STATUS_BLOCK KernelIosb;
    PVOID Key = NULL;
    PVOID Context = NULL;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    PKQUEUE Queue;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWritePointer(CompletionKey);
            ProbeForWritePointer(CompletionContext);
            ProbeForWriteIoStatusBlock(IoStatusBlock);

            if (Timeout != NULL)
            {
                CapturedTimeout = ProbeForReadLargeInteger(Timeout);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else if (Timeout != NULL)
    {
        CapturedTimeout = *Timeout;
    }

    Status = ObReferenceObjectByHandle(IoCompletionHandle,
                                       IO_COMPLETION_MODIFY_STATE,
                                       IoCompletionType,
                                       PreviousMode,
                                       (PVOID *)&Queue,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Entry = KeRemoveQueue(Queue,
                          PreviousMode,
                          (Timeout != NULL) ? &CapturedTimeout : NULL);

    if ((NTSTATUS)(ULONG_PTR)Entry == STATUS_TIMEOUT ||
        (NTSTATUS)(ULONG_PTR)Entry == STATUS_USER_APC ||
        (NTSTATUS)(ULONG_PTR)Entry == STATUS_ABANDONED)
    {
        ObDereferenceObject(Queue);
        return (NTSTATUS)(ULONG_PTR)Entry;
    }

    IopUnpackCompletionEntry(Entry, &Key, &Context, &KernelIosb);

    ObDereferenceObject(Queue);

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *CompletionKey = Key;
            *CompletionContext = Context;
            *IoStatusBlock = KernelIosb;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        *CompletionKey = Key;
        *CompletionContext = Context;
        *IoStatusBlock = KernelIosb;
    }

    return Status;
}

/*
 * Takes completions off a port for a caller that already holds it. The
 * entries may be written to user memory, so every store is guarded.
 */
NTSTATUS
NTAPI
IoRemoveIoCompletion(
    _In_ PVOID IoCompletion,
    _Out_writes_to_(Count, *NumEntriesRemoved) PFILE_IO_COMPLETION_INFORMATION IoCompletionInformation,
    _Out_writes_(Count) PLIST_ENTRY *Entries,
    _In_ ULONG Count,
    _Out_ PULONG NumEntriesRemoved,
    _In_ KPROCESSOR_MODE WaitMode,
    _In_opt_ PLARGE_INTEGER Timeout,
    _In_ BOOLEAN Alertable)
{
    PKQUEUE Queue = IoCompletion;
    NTSTATUS Status = STATUS_SUCCESS;
    IO_STATUS_BLOCK KernelIosb;
    LARGE_INTEGER NoWait;
    ULONG Removed = 0;
    PLIST_ENTRY Entry;
    PVOID Context;
    PVOID Key;

    ASSERT(Count != 0);

    NoWait.QuadPart = 0;

    while (Removed < Count)
    {
        Entry = KiRemoveQueue(Queue,
                              WaitMode,
                              (Removed == 0) ? Alertable : FALSE,
                              (Removed == 0) ? Timeout : &NoWait);
        if ((NTSTATUS)(ULONG_PTR)Entry == STATUS_TIMEOUT ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_USER_APC ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_ALERTED ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_ABANDONED)
        {
            if (Removed == 0) Status = (NTSTATUS)(ULONG_PTR)Entry;
            break;
        }

        Entries[Removed] = Entry;
        IopUnpackCompletionEntry(Entry, &Key, &Context, &KernelIosb);

        _SEH2_TRY
        {
            IoCompletionInformation[Removed].KeyContext = Key;
            IoCompletionInformation[Removed].ApcContext = Context;
            IoCompletionInformation[Removed].IoStatusBlock = KernelIosb;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) break;

        Removed++;
    }

    *NumEntriesRemoved = Removed;
    return Status;
}

NTSTATUS
NTAPI
NtRemoveIoCompletionEx(
    _In_ HANDLE IoCompletionHandle,
    _Out_writes_to_(Count, *NumEntriesRemoved)
        struct _FILE_IO_COMPLETION_INFORMATION *IoCompletionInformation,
    _In_ ULONG Count,
    _Out_ PULONG NumEntriesRemoved,
    _In_opt_ PLARGE_INTEGER Timeout,
    _In_ BOOLEAN Alertable)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    LARGE_INTEGER CapturedTimeout;
    IO_STATUS_BLOCK KernelIosb;
    SIZE_T Size;
    ULONG Removed = 0;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    PKQUEUE Queue;
    PVOID Key;
    PVOID Context;

    PAGED_CODE();

    if (Count == 0) return STATUS_INVALID_PARAMETER;

    /* The size of the record array is told in 32 bits; a count whose size does not fit them is invalid */
    if (PreviousMode != KernelMode &&
        Count > MAXULONG / sizeof(FILE_IO_COMPLETION_INFORMATION))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Size = (SIZE_T)Count * sizeof(FILE_IO_COMPLETION_INFORMATION);

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWrite(IoCompletionInformation, Size, sizeof(ULONG_PTR));
            ProbeForWriteUlong(NumEntriesRemoved);

            if (Timeout != NULL)
            {
                CapturedTimeout = ProbeForReadLargeInteger(Timeout);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else if (Timeout != NULL)
    {
        CapturedTimeout = *Timeout;
    }

    Status = ObReferenceObjectByHandle(IoCompletionHandle,
                                       IO_COMPLETION_MODIFY_STATE,
                                       IoCompletionType,
                                       PreviousMode,
                                       (PVOID *)&Queue,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = STATUS_SUCCESS;

    while (Removed < Count)
    {
        LARGE_INTEGER NoWait;

        NoWait.QuadPart = 0;

        Entry = KiRemoveQueue(Queue,
                              PreviousMode,
                              (Removed == 0) ? Alertable : FALSE,
                              (Removed == 0)
                                  ? ((Timeout != NULL) ? &CapturedTimeout
                                                       : NULL)
                                  : &NoWait);
        if ((NTSTATUS)(ULONG_PTR)Entry == STATUS_TIMEOUT ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_USER_APC ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_ALERTED ||
            (NTSTATUS)(ULONG_PTR)Entry == STATUS_ABANDONED)
        {
            if (Removed == 0) Status = (NTSTATUS)(ULONG_PTR)Entry;
            break;
        }

        IopUnpackCompletionEntry(Entry, &Key, &Context, &KernelIosb);

        _SEH2_TRY
        {
            IoCompletionInformation[Removed].KeyContext = Key;
            IoCompletionInformation[Removed].ApcContext = Context;
            IoCompletionInformation[Removed].IoStatusBlock = KernelIosb;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) break;

        Removed++;
    }

    ObDereferenceObject(Queue);

    _SEH2_TRY
    {
        *NumEntriesRemoved = Removed;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}
