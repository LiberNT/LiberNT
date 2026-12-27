/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Finishing a request and telling the requestor about it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

FORCEINLINE
VOID
IopClearStackLocation(
    _Inout_ PIO_STACK_LOCATION StackPtr)
{
    StackPtr->MinorFunction = 0;
    StackPtr->Flags = 0;
    StackPtr->Control &= SL_ERROR_RETURNED;
    StackPtr->Parameters.Others.Argument1 = NULL;
    StackPtr->Parameters.Others.Argument2 = NULL;
    StackPtr->Parameters.Others.Argument3 = NULL;
    StackPtr->FileObject = NULL;
}

static
VOID
IopFreeMdlChain(
    _Inout_ PIRP Irp)
{
    PMDL Mdl;

    while (Irp->MdlAddress != NULL)
    {
        Mdl = Irp->MdlAddress;
        Irp->MdlAddress = Mdl->Next;

        if (Mdl->MdlFlags & MDL_PAGES_LOCKED) MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
}

/* The buffers a request carried are given back; the output reaches the caller only from its own process */
static
VOID
IopReturnRequestBuffers(
    _Inout_ PIRP Irp,
    _In_ BOOLEAN CopyOut)
{
    /* A warning such as STATUS_BUFFER_OVERFLOW still returns the bytes it reports; a volume to verify returned none */
    if (CopyOut &&
        !NT_ERROR(Irp->IoStatus.Status) &&
        Irp->IoStatus.Status != STATUS_VERIFY_REQUIRED &&
        (Irp->Flags & (IRP_BUFFERED_IO | IRP_INPUT_OPERATION)) ==
            (IRP_BUFFERED_IO | IRP_INPUT_OPERATION))
    {
        _SEH2_TRY
        {
            RtlCopyMemory(Irp->UserBuffer,
                          Irp->AssociatedIrp.SystemBuffer,
                          Irp->IoStatus.Information);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Irp->IoStatus.Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    if (Irp->Flags & IRP_DEALLOCATE_BUFFER)
    {
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
        Irp->AssociatedIrp.SystemBuffer = NULL;
        Irp->Flags &= ~IRP_DEALLOCATE_BUFFER;
    }

    IopFreeMdlChain(Irp);
}

VOID
IopDeadIrp(VOID)
{
    KeBugCheckEx(NO_MORE_IRP_STACK_LOCATIONS, 0, 0, 0, 0);
}

VOID
IopDisassociateThreadIrp(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();
    PLIST_ENTRY Entry;
    PIRP Irp;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Thread->IrpListLock, &OldIrql);

    while (!IsListEmpty(&Thread->IrpList))
    {
        Entry = RemoveHeadList(&Thread->IrpList);
        Irp = CONTAINING_RECORD(Entry, IRP, ThreadListEntry);

        InitializeListHead(&Irp->ThreadListEntry);
        Irp->Tail.Overlay.Thread = NULL;
    }

    KeReleaseSpinLock(&Thread->IrpListLock, OldIrql);
}

/* A port-bound request with no event and no APC belongs to its file, not to the thread that issued it */
BOOLEAN
IopIsThreadAgnosticIrp(
    _In_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject)
{
    return FileObject != NULL &&
           FileObject->CompletionContext != NULL &&
           !(FileObject->Flags & FO_SYNCHRONOUS_IO) &&
           !(Irp->Flags & IRP_SYNCHRONOUS_API) &&
           Irp->UserEvent == NULL &&
           Irp->Overlay.AsynchronousParameters.UserApcRoutine == NULL &&
           Irp->Overlay.AsynchronousParameters.UserApcContext != NULL;
}

VOID
NTAPI
IopQueueThreadAgnosticIrp(
    IN PIRP Irp,
    IN PFILE_OBJECT FileObject)
{
    KIRQL OldIrql;

    /* The issuing thread may exit first; the packet keeps it so the requestor can still be named */
    ObReferenceObject(Irp->Tail.Overlay.Thread);

    KeAcquireSpinLock(&FileObject->IrpListLock, &OldIrql);
    InsertTailList(&FileObject->IrpList, &Irp->ThreadListEntry);
    KeReleaseSpinLock(&FileObject->IrpListLock, OldIrql);
}

/* Takes a finished request off its file; a request queued to its thread is not on the file's list */
static
BOOLEAN
IopTakeThreadAgnosticIrp(
    _In_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject)
{
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;
    KIRQL OldIrql;

    if (!IopIsThreadAgnosticIrp(Irp, FileObject)) return FALSE;

    KeAcquireSpinLock(&FileObject->IrpListLock, &OldIrql);

    for (Entry = FileObject->IrpList.Flink;
         Entry != &FileObject->IrpList;
         Entry = Entry->Flink)
    {
        if (Entry != &Irp->ThreadListEntry) continue;

        RemoveEntryList(Entry);
        InitializeListHead(Entry);
        Found = TRUE;
        break;
    }

    KeReleaseSpinLock(&FileObject->IrpListLock, OldIrql);

    return Found;
}

VOID
NTAPI
IopAbandonThreadAgnosticIrp(
    IN PIRP Irp)
{
    PFILE_OBJECT FileObject;
    KIRQL OldIrql;

    FileObject = Irp->Tail.Overlay.OriginalFileObject;
    if (FileObject == NULL) return;

    KeAcquireSpinLock(&FileObject->IrpListLock, &OldIrql);

    if (!IsListEmpty(&Irp->ThreadListEntry))
    {
        RemoveEntryList(&Irp->ThreadListEntry);
        InitializeListHead(&Irp->ThreadListEntry);
    }

    KeReleaseSpinLock(&FileObject->IrpListLock, OldIrql);
}

static
VOID
IopFreeCompletedIrp(
    _Inout_ PIRP Irp)
{
    /* The completion APC overlaid the extension pointer, freed before the APC was set up */
    Irp->Tail.Overlay.IrpExtension = NULL;
    IoFreeIrp(Irp);
}

VOID
NTAPI
IopFreeIrpKernelApc(
    _In_ PKAPC Apc)
{
    PIRP Irp = CONTAINING_RECORD(Apc, IRP, Tail.Apc);

    IopUnQueueIrpFromThread(Irp);
    IopFreeCompletedIrp(Irp);
}

VOID
NTAPI
IopAbortIrpKernelApc(
    _In_ PKAPC Apc)
{
    PIRP Irp = CONTAINING_RECORD(Apc, IRP, Tail.Apc);

    IopAbandonThreadAgnosticIrp(Irp);
    IopFreeIrpKernelApc(Apc);
}

VOID
IopCleanupAfterException(
    _In_ PFILE_OBJECT FileObject,
    _In_ PIRP Irp,
    _In_opt_ PKEVENT Event,
    _In_opt_ PKEVENT LocalEvent)
{
    if (Irp != NULL)
    {
        KeRaiseIrql(APC_LEVEL, &Irp->CancelIrql);
        IopUnQueueIrpFromThread(Irp);
        KeLowerIrql(Irp->CancelIrql);

        IoFreeIrp(Irp);
    }

    if (Event != NULL) ObDereferenceObject(Event);
    if (LocalEvent != NULL) ExFreePool(LocalEvent);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO) IopUnlockFileObject(FileObject);

    ObDereferenceObject(FileObject);
}

/* COMPLETION APC *************************************************************/

static
VOID
NTAPI
IopUserCompletion(
    _In_ PKAPC Apc,
    _Inout_ PKNORMAL_ROUTINE *NormalRoutine,
    _Inout_ PVOID *NormalContext,
    _Inout_ PVOID *SystemArgument1,
    _Inout_ PVOID *SystemArgument2)
{
    UNREFERENCED_PARAMETER(NormalRoutine);
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    IopFreeCompletedIrp(CONTAINING_RECORD(Apc, IRP, Tail.Apc));
}

static
VOID
NTAPI
IopUserRundown(
    _In_ PKAPC Apc)
{
    IopFreeCompletedIrp(CONTAINING_RECORD(Apc, IRP, Tail.Apc));
}

VOID
NTAPI
IopCompleteRequest(
    IN PKAPC Apc,
    IN PKNORMAL_ROUTINE *NormalRoutine,
    IN PVOID *NormalContext,
    IN PVOID *SystemArgument1,
    IN PVOID *SystemArgument2)
{
    PFILE_OBJECT FileObject;
    PIRP Irp;
    NTSTATUS Status;
    BOOLEAN Is32Bit;
    PVOID Port = NULL;
    PVOID Key = NULL;
    BOOLEAN Deliver;
    BOOLEAN DeliverApc;

    UNREFERENCED_PARAMETER(NormalRoutine);
    UNREFERENCED_PARAMETER(NormalContext);

    Irp = CONTAINING_RECORD(Apc, IRP, Tail.Apc);
    FileObject = (PFILE_OBJECT)*SystemArgument1;

    IopUnQueueIrpFromThread(Irp);

    /* A synchronous service's caller is still waiting, so its status block is written in its own form */
    Is32Bit = !(Irp->Flags & IRP_SYNCHRONOUS_API) &&
              IopIs32BitFileIo(FileObject, Irp->RequestorMode);

    /*
     * An error the driver gave straight back from its dispatch routine reaches
     * the caller as the return value of the call and as nothing else: the
     * status block is left as it was and nothing is signalled. An error on a
     * request the driver had pended has no other way to be heard.
     */
    Deliver = (BOOLEAN)(!NT_ERROR(Irp->IoStatus.Status) || Irp->PendingReturned);

    /* A synchronous caller waited for the request, so a pended error queues no completion APC */
    DeliverApc = (BOOLEAN)(Deliver &&
                           !(NT_ERROR(Irp->IoStatus.Status) &&
                             FileObject != NULL &&
                             (FileObject->Flags & FO_SYNCHRONOUS_IO)));

    IopReturnRequestBuffers(Irp, TRUE);

    Status = Irp->IoStatus.Status;

    if (!NT_ERROR(Status))
    {
        if (Irp->Flags & IRP_READ_OPERATION)
            IopUpdateTransferCount(IopReadTransfer, (ULONG)Irp->IoStatus.Information);
        else if (Irp->Flags & IRP_WRITE_OPERATION)
            IopUpdateTransferCount(IopWriteTransfer, (ULONG)Irp->IoStatus.Information);
    }

    if (FileObject != NULL) FileObject->FinalStatus = Status;

    if (Deliver && Irp->UserIosb != NULL)
    {
        if (Irp->RequestorMode == KernelMode)
        {
            IopWriteIoStatusBlock(Irp->UserIosb, &Irp->IoStatus, FALSE);
        }
        else
        {
            _SEH2_TRY
            {
                IopWriteIoStatusBlock(Irp->UserIosb, &Irp->IoStatus, Is32Bit);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }

    /* A request without an APC context, or one a skip-on-success file finished without pending it, leaves no packet */
    if (Deliver &&
        FileObject != NULL &&
        FileObject->CompletionContext != NULL &&
        Irp->Overlay.AsynchronousParameters.UserApcRoutine == NULL &&
        Irp->Overlay.AsynchronousParameters.UserApcContext != NULL &&
        (Irp->PendingReturned || !(FileObject->Flags & FO_SKIP_COMPLETION_PORT)) &&
        !(Irp->Flags & IRP_CREATE_OPERATION))
    {
        Port = FileObject->CompletionContext->Port;
        Key = FileObject->CompletionContext->Key;
    }

    if (Irp->UserEvent != NULL)
    {
        if (Deliver) KeSetEvent(Irp->UserEvent, 0, FALSE);

        /* An event named by the caller's handle was referenced; the I/O manager's own APIs wait on a stack event */
        if (FileObject != NULL && !(Irp->Flags & IRP_SYNCHRONOUS_API))
        {
            ObDereferenceObject(Irp->UserEvent);
        }
    }

    /* The file is the wait object of synchronous I/O and of I/O issued without an event of the caller's */
    if (FileObject != NULL &&
        ((FileObject->Flags & FO_SYNCHRONOUS_IO) ?
             (Deliver || Irp->PendingReturned) :
             (Deliver &&
              (Irp->UserEvent == NULL || (Irp->Flags & IRP_SYNCHRONOUS_API)) &&
              !(FileObject->Flags & FO_SKIP_SET_EVENT))))
    {
        KeSetEvent(&FileObject->Event, 0, FALSE);
    }

    if (Port != NULL)
    {
        NTSTATUS PortStatus;

        PortStatus = IoSetIoCompletion(Port,
                                       Key,
                                       Irp->Overlay.AsynchronousParameters.UserApcContext,
                                       Irp->IoStatus.Status,
                                       Irp->IoStatus.Information,
                                       TRUE);
        if (!NT_SUCCESS(PortStatus))
        {
            DPRINT1("I/O: the completion packet was dropped (%lx)\n",
                    PortStatus);
        }
    }

    *SystemArgument1 = NULL;
    *SystemArgument2 = NULL;

    if (FileObject != NULL) ObDereferenceObject(FileObject);

    /* The caller's routine runs in user mode; the packet lives until it is delivered */
    if (DeliverApc && Irp->Overlay.AsynchronousParameters.UserApcRoutine != NULL)
    {
        KeInitializeApc(&Irp->Tail.Apc,
                        KeGetCurrentThread(),
                        CurrentApcEnvironment,
                        IopUserCompletion,
                        IopUserRundown,
                        (PKNORMAL_ROUTINE)Irp->Overlay.AsynchronousParameters.UserApcRoutine,
                        UserMode,
                        Irp->Overlay.AsynchronousParameters.UserApcContext);

        if (KeInsertQueueApc(&Irp->Tail.Apc, Irp->UserIosb, NULL, IO_NO_INCREMENT)) return;
    }

    IopFreeCompletedIrp(Irp);
}

/* Finishes in the requestor's context a packet whose driver did not pend it */
VOID
IopCompleteDeferredIrp(
    _In_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject)
{
    PKNORMAL_ROUTINE NormalRoutine = NULL;
    PVOID NormalContext = NULL;
    PVOID SystemArgument1 = FileObject;
    PVOID SystemArgument2 = NULL;
    KIRQL OldIrql;

    KeRaiseIrql(APC_LEVEL, &OldIrql);
    IopCompleteRequest(&Irp->Tail.Apc,
                       &NormalRoutine,
                       &NormalContext,
                       &SystemArgument1,
                       &SystemArgument2);
    KeLowerIrql(OldIrql);
}

/* A request that reached its port by itself is finished by the thread taking it off; a port run down reports nothing */
VOID
IopFinishPortIrp(
    _In_ PIRP Irp,
    _In_ BOOLEAN Report,
    _Out_opt_ PIO_STATUS_BLOCK IoStatus)
{
    PFILE_OBJECT FileObject = Irp->Tail.Overlay.OriginalFileObject;
    PETHREAD Thread = Irp->Tail.Overlay.Thread;
    PEPROCESS Process = PsGetThreadProcess(Thread);
    BOOLEAN Attached = FALSE;
    KAPC_STATE ApcState;

    PAGED_CODE();

    /* The issuing process's memory is reached only while that process cannot run down its address space */
    if (Report && Process != PsGetCurrentProcess())
    {
        Report = ExAcquireRundownProtection(&Process->RundownProtect);
        if (Report)
        {
            KeStackAttachProcess(&Process->Pcb, &ApcState);
            Attached = TRUE;
        }
    }

    IopReturnRequestBuffers(Irp, Report);

    /* The bytes belong to the process that issued the request, which is the current one here */
    if (Report && !NT_ERROR(Irp->IoStatus.Status))
    {
        ASSERT(Process == PsGetCurrentProcess());
        if (Irp->Flags & IRP_READ_OPERATION)
            IopUpdateTransferCount(IopReadTransfer, (ULONG)Irp->IoStatus.Information);
        else if (Irp->Flags & IRP_WRITE_OPERATION)
            IopUpdateTransferCount(IopWriteTransfer, (ULONG)Irp->IoStatus.Information);
    }

    FileObject->FinalStatus = Irp->IoStatus.Status;

    if (Report && Irp->UserIosb != NULL)
    {
        if (Irp->RequestorMode == KernelMode)
        {
            IopWriteIoStatusBlock(Irp->UserIosb, &Irp->IoStatus, FALSE);
        }
        else
        {
            _SEH2_TRY
            {
                IopWriteIoStatusBlock(Irp->UserIosb,
                                      &Irp->IoStatus,
                                      IopIs32BitFileIo(FileObject,
                                                       Irp->RequestorMode));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Irp->IoStatus.Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }

    if (Attached)
    {
        KeUnstackDetachProcess(&ApcState);
        ExReleaseRundownProtection(&Process->RundownProtect);
    }

    if (!(FileObject->Flags & FO_SKIP_SET_EVENT))
    {
        KeSetEvent(&FileObject->Event, 0, FALSE);
    }

    if (IoStatus != NULL) *IoStatus = Irp->IoStatus;

    ObDereferenceObject(FileObject);
    ObDereferenceObject(Thread);
    IopFreeCompletedIrp(Irp);
}

static
VOID
IopDropPortIrp(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = Irp->Tail.Overlay.OriginalFileObject;
    PETHREAD Thread = Irp->Tail.Overlay.Thread;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(FileObject != NULL);
    ASSERT(Thread != NULL);
    ASSERT(IsListEmpty(&Irp->ThreadListEntry));

    IopReturnRequestBuffers(Irp, FALSE);
    FileObject->FinalStatus = Irp->IoStatus.Status;

    /* The completing driver may hold its own locks: a last reference must not close the file or delete the thread here */
    ObDereferenceObjectDeferDelete(FileObject);
    ObDereferenceObjectDeferDelete(Thread);
    IopFreeCompletedIrp(Irp);
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
FASTCALL
IofCompleteRequest(
    _In_ PIRP Irp,
    _In_ CCHAR PriorityBoost)
{
    PIO_COMPLETION_ROUTINE Routine;
    PIO_STACK_LOCATION StackPtr;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    PETHREAD Thread;
    PIRP MasterIrp;
    NTSTATUS Status;
    PVOID Context;
    BOOLEAN Invoke;
    UCHAR Control;

    ASSERT(Irp != NULL);
    ASSERT(Irp->Type == IO_TYPE_IRP);
    ASSERT(Irp->IoStatus.Status != STATUS_PENDING);
    ASSERT(Irp->CancelRoutine == NULL);

    if (Irp->CurrentLocation > (CCHAR)(Irp->StackCount + 1))
    {
        KeBugCheckEx(MULTIPLE_IRP_COMPLETE_REQUESTS, (ULONG_PTR)Irp, 0, 0, 0);
    }

    StackPtr = IoGetCurrentIrpStackLocation(Irp);

    while (Irp->CurrentLocation <= Irp->StackCount)
    {
        Irp->PendingReturned = (StackPtr->Control & SL_PENDING_RETURNED) != 0;

        Routine = StackPtr->CompletionRoutine;
        Context = StackPtr->Context;
        Control = StackPtr->Control;

        IopClearStackLocation(StackPtr);

        Irp->CurrentLocation++;
        Irp->Tail.Overlay.CurrentStackLocation++;
        StackPtr++;

        Invoke = FALSE;
        if (Routine != NULL)
        {
            if (NT_SUCCESS(Irp->IoStatus.Status) &&
                (Control & SL_INVOKE_ON_SUCCESS))
            {
                Invoke = TRUE;
            }
            else if (!NT_SUCCESS(Irp->IoStatus.Status) &&
                     (Control & SL_INVOKE_ON_ERROR))
            {
                Invoke = TRUE;
            }
            else if (Irp->Cancel && (Control & SL_INVOKE_ON_CANCEL))
            {
                Invoke = TRUE;
            }
        }

        if (Invoke)
        {
            DeviceObject = (Irp->CurrentLocation > Irp->StackCount)
                               ? NULL
                               : StackPtr->DeviceObject;

            Status = Routine(DeviceObject, Irp, Context);
            if (Status == STATUS_MORE_PROCESSING_REQUIRED) return;

            continue;
        }

        if (Irp->PendingReturned && Irp->CurrentLocation <= Irp->StackCount)
        {
            IoMarkIrpPending(Irp);
        }
    }

    if (Irp->Flags & IRP_ASSOCIATED_IRP)
    {
        MasterIrp = Irp->AssociatedIrp.MasterIrp;

        IopFreeMdlChain(Irp);
        IoFreeIrp(Irp);

        if (InterlockedDecrement(&MasterIrp->AssociatedIrp.IrpCount) == 0)
        {
            IofCompleteRequest(MasterIrp, PriorityBoost);
        }

        return;
    }

    if (Irp->Flags & (IRP_PAGING_IO | IRP_CLOSE_OPERATION))
    {
        if (Irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)
        {
            PKEVENT Event = Irp->UserEvent;

            if (Irp->UserIosb != NULL) *Irp->UserIosb = Irp->IoStatus;

            /* The issuer of synchronous paging I/O never sees the packet, and its
             * memory descriptor list belongs to the issuer */
            IoFreeIrp(Irp);

            if (Event != NULL) KeSetEvent(Event, PriorityBoost, FALSE);

            return;
        }

        /* TODO: no Mm page-write callback; the packet is retired here */
        if (Irp->UserIosb != NULL) *Irp->UserIosb = Irp->IoStatus;
        if (Irp->UserEvent != NULL)
        {
            KeSetEvent(Irp->UserEvent, PriorityBoost, FALSE);
        }

        IopFreeMdlChain(Irp);
        IoFreeIrp(Irp);

        return;
    }

    Thread = Irp->Tail.Overlay.Thread;
    if (Thread == NULL) IopDeadIrp();

    FileObject = Irp->Tail.Overlay.OriginalFileObject;

    /* The completion APC overlays the auxiliary buffer and extension pointers */
    if (Irp->Tail.Overlay.AuxiliaryBuffer != NULL)
    {
        ExFreePool(Irp->Tail.Overlay.AuxiliaryBuffer);
        Irp->Tail.Overlay.AuxiliaryBuffer = NULL;
    }

    if (Irp->Tail.Overlay.IrpExtension != NULL) IopFreeIrpExtension(Irp);

    if (IopTakeThreadAgnosticIrp(Irp, FileObject))
    {
        /* A request that pended is finished by whichever thread takes it off the port */
        if (Irp->PendingReturned)
        {
            Irp->Tail.CompletionKey = FileObject->CompletionContext->Key;
            Irp->Tail.Overlay.PacketType = IopCompletionPacketIrp;

            /* A port whose last handle is closed hands nothing back; queued there, the request would keep its file, the port and its thread alive */
            if (!IopInsertPortEntry((PKQUEUE)FileObject->CompletionContext->Port,
                                    &Irp->Tail.Overlay.ListEntry))
            {
                IopDropPortIrp(Irp);
            }
            return;
        }

        ObDereferenceObject(Thread);
    }

    if (Irp->Flags & IRP_DEFER_IO_COMPLETION && !Irp->PendingReturned) return;

    KeInitializeApc(&Irp->Tail.Apc,
                    &Thread->Tcb,
                    Irp->ApcEnvironment,
                    IopCompleteRequest,
                    IopAbortIrpKernelApc,
                    NULL,
                    KernelMode,
                    NULL);

    KeInsertQueueApc(&Irp->Tail.Apc,
                     FileObject,
                     NULL,
                     PriorityBoost);
}

#undef IoCompleteRequest
VOID
NTAPI
IoCompleteRequest(
    _In_ PIRP Irp,
    _In_ CCHAR PriorityBoost)
{
    IofCompleteRequest(Irp, PriorityBoost);
}

/* SYNCHRONOUS AND ASYNCHRONOUS HELPERS ***************************************/

NTSTATUS
IopPerformSynchronousRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Deferred,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN SynchIo,
    _In_ IOP_TRANSFER_TYPE TransferType)
{
    NTSTATUS Status;

    IopUpdateOperationCount(TransferType);

    if (Deferred) Irp->Flags |= IRP_DEFER_IO_COMPLETION;

    Status = IoCallDriver(DeviceObject, Irp);

    if (Deferred && Status != STATUS_PENDING) IopCompleteDeferredIrp(Irp, FileObject);

    if (!SynchIo) return Status;

    if (Status == STATUS_PENDING)
    {
        Status = KeWaitForSingleObject(&FileObject->Event,
                                       Executive,
                                       PreviousMode,
                                       BooleanFlagOn(FileObject->Flags,
                                                     FO_ALERTABLE_IO),
                                       NULL);
        if (Status == STATUS_ALERTED || Status == STATUS_USER_APC)
        {
            IopAbortInterruptedIrp(&FileObject->Event, Irp);
        }

        Status = FileObject->FinalStatus;
    }

    if (FileObject->Flags & FO_SYNCHRONOUS_IO) IopUnlockFileObject(FileObject);

    return Status;
}

NTSTATUS
IopFinalizeAsynchronousIo(
    _In_ NTSTATUS SynchStatus,
    _In_ PKEVENT Event,
    _In_ PIRP Irp,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ PIO_STATUS_BLOCK KernelIosb,
    _Out_ PIO_STATUS_BLOCK UserIosb)
{
    NTSTATUS Status = SynchStatus;

    UNREFERENCED_PARAMETER(Irp);

    if (Status == STATUS_PENDING)
    {
        Status = KeWaitForSingleObject(Event,
                                       Executive,
                                       PreviousMode,
                                       FALSE,
                                       NULL);
        if (NT_SUCCESS(Status))
        {
            _SEH2_TRY
            {
                IopWriteIoStatusBlock(UserIosb, KernelIosb, FALSE);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;

            if (NT_SUCCESS(Status)) Status = KernelIosb->Status;
        }
    }

    ExFreePool(Event);

    return Status;
}

/* The request belongs to the calling thread, the only one that takes it off its list */
static
BOOLEAN
IopIrpOnThreadList(
    _In_ PIRP Irp)
{
    PETHREAD Thread = PsGetCurrentThread();
    BOOLEAN Queued;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Thread->IrpListLock, &OldIrql);
    Queued = !IsListEmpty(&Irp->ThreadListEntry);
    KeReleaseSpinLock(&Thread->IrpListLock, OldIrql);

    return Queued;
}

VOID
NTAPI
IopAbortInterruptedIrp(
    IN PKEVENT EventObject,
    IN PIRP Irp)
{
    LARGE_INTEGER Timeout;
    BOOLEAN Cancelled;
    KIRQL OldIrql;

    KeRaiseIrql(APC_LEVEL, &OldIrql);

    /* Completion sets the event before it frees the packet, and cannot run on this thread at APC_LEVEL */
    /* TODO: a thread-agnostic request is not on the thread's list and is left in flight here */
    if (KeReadStateEvent(EventObject) || !IopIrpOnThreadList(Irp))
    {
        KeLowerIrql(OldIrql);
        return;
    }

    Cancelled = IoCancelIrp(Irp);

    KeLowerIrql(OldIrql);

    if (!Cancelled)
    {
        /* A request its driver cannot cancel stays with the synchronous service until it completes */
        KeWaitForSingleObject(EventObject, Executive, KernelMode, FALSE, NULL);
        return;
    }

    Timeout.QuadPart = -100 * 1000 * 10;

    while (KeWaitForSingleObject(EventObject,
                                 Executive,
                                 KernelMode,
                                 FALSE,
                                 &Timeout) == STATUS_TIMEOUT)
    {
        KeRaiseIrql(APC_LEVEL, &OldIrql);
        Cancelled = KeReadStateEvent(EventObject) || !IopIrpOnThreadList(Irp);
        KeLowerIrql(OldIrql);

        if (Cancelled) return;
    }
}

NTSTATUS
NTAPI
IopCleanupFailedIrp(
    IN PFILE_OBJECT FileObject,
    IN PKEVENT EventObject,
    IN PVOID Buffer OPTIONAL)
{
    PAGED_CODE();

    if (Buffer != NULL) ExFreePool(Buffer);
    if (EventObject != NULL) ObDereferenceObject(EventObject);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
        IopUnlockFileObject(FileObject);
    }

    ObDereferenceObject(FileObject);

    return STATUS_INSUFFICIENT_RESOURCES;
}
