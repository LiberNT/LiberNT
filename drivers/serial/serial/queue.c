/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cancel-safe serial requests and absolute read and write deadlines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.h"

static VOID
SerialAssertLocked(PSERIAL_PORT Port)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(KeTestSpinLock(&Port->Lock) == FALSE);
    UNREFERENCED_PARAMETER(Port);
}

NTSTATUS
SerialComplete(PSERIAL_PORT Port, PIRP Irp, NTSTATUS Status, ULONG_PTR Bytes)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Status != STATUS_PENDING);
    ASSERT(!Irp->CancelRoutine);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Bytes;
    IoReleaseRemoveLock(&Port->Remove, Irp);
    IoCompleteRequest(Irp, IO_SERIAL_INCREMENT);
    return Status;
}

static PIRP
SerialHead(PPORT_REQUESTS Q)
{
    if (IsListEmpty(&Q->List))
        return NULL;
    return CONTAINING_RECORD(Q->List.Flink, IRP, Tail.Overlay.ListEntry);
}

static VOID NTAPI
SerialAcquire(PIO_CSQ Csq, PKIRQL Old)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&Port->Lock, Old);
}

static VOID NTAPI
SerialRelease(PIO_CSQ Csq, KIRQL Old)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);

    SerialAssertLocked(Port);
    KeReleaseSpinLock(&Port->Lock, Old);
}

static VOID NTAPI
SerialInsert(PIO_CSQ Csq, PIRP Irp)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);
    PORT_QUEUE Index = (PORT_QUEUE)PtrToUlong(Irp->Tail.Overlay.DriverContext[0]);
    PFILE_OBJECT File = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    NTSTATUS Status = STATUS_PENDING;

    SerialAssertLocked(Port);
    ASSERT(Index < PortRejected);
    if (!Port->Started || Port->StoppedPower)
        Status = STATUS_DEVICE_NOT_READY;
    else if (!Port->Owner || Port->Closing || (File && Port->Owner != File))
        Status = STATUS_CANCELLED;
    else if (Index == PortWait && (!Port->Engine.Mask || SerialHead(&Port->Requests[PortWait])))
        Status = STATUS_INVALID_PARAMETER;
    else if (Index == PortImmediate && SerialHead(&Port->Requests[PortImmediate]))
        Status = STATUS_INVALID_PARAMETER;
    if (Status != STATUS_PENDING)
    {
        Index = PortRejected;
        Irp->Tail.Overlay.DriverContext[0] = ULongToPtr(Index);
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    InsertTailList(&Port->Requests[Index].List, &Irp->Tail.Overlay.ListEntry);
    KeInsertQueueDpc(&Port->Work, NULL, NULL);
}

static VOID
SerialDetachTransfer(PSERIAL_PORT Port, PORT_QUEUE Index)
{
    PSERIAL_ENGINE E = &Port->Engine;

    SerialAssertLocked(Port);
    if (Index == PortWrite)
    {
        E->Tx = NULL;
        E->Counter = FALSE;
        E->Remaining = 0;
    }
    if (Index == PortImmediate)
        E->Immediate = FALSE;
    Port->Requests[Index].Active = FALSE;
}

static VOID NTAPI
SerialRemove(PIO_CSQ Csq, PIRP Irp)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);
    PORT_QUEUE Index = (PORT_QUEUE)PtrToUlong(Irp->Tail.Overlay.DriverContext[0]);
    PPORT_REQUESTS Q;

    SerialAssertLocked(Port);
    ASSERT(Index < PortQueues);
    Q = &Port->Requests[Index];
    ASSERT(!IsListEmpty(&Q->List));
    if (SerialHead(Q) == Irp && Q->Active)
    {
        KIRQL Old;

        ASSERT(Port->Started);
        ASSERT(Port->Interrupt);
        Old = KeAcquireInterruptSpinLock(Port->Interrupt);
        SerialDetachTransfer(Port, Index);
        if (Port->Engine.Enabled)
            SerialFlow(&Port->Engine);
        KeReleaseInterruptSpinLock(Port->Interrupt, Old);
    }
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    if (Port->Started)
        KeInsertQueueDpc(&Port->Work, NULL, NULL);
}

static PIRP NTAPI
SerialPeek(PIO_CSQ Csq, PIRP Previous, PVOID Context)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);
    ULONG I;

    SerialAssertLocked(Port);
    UNREFERENCED_PARAMETER(Context);
    I = Previous ? PtrToUlong(Previous->Tail.Overlay.DriverContext[0]) + 1 : 0;
    for (; I < PortQueues; ++I)
    {
        PIRP Irp = SerialHead(&Port->Requests[I]);

        if (Irp && Irp->IoStatus.Status != STATUS_PENDING)
            return Irp;
    }
    return NULL;
}

static VOID NTAPI
SerialCancelled(PIO_CSQ Csq, PIRP Irp)
{
    PSERIAL_PORT Port = CONTAINING_RECORD(Csq, SERIAL_PORT, Csq);
    KIRQL Old;

    ASSERT(Irp->Cancel);
    KeAcquireSpinLock(&Port->CancelLock, &Old);
    InsertTailList(&Port->Cancelled, &Irp->Tail.Overlay.ListEntry);
    KeInsertQueueDpc(&Port->Work, NULL, NULL);
    KeReleaseSpinLock(&Port->CancelLock, Old);
}

VOID
SerialDrain(PSERIAL_PORT Port)
{
    PIRP Irp;
    KIRQL Old;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    for (;;)
    {
        KeAcquireSpinLock(&Port->CancelLock, &Old);
        if (IsListEmpty(&Port->Cancelled))
        {
            KeReleaseSpinLock(&Port->CancelLock, Old);
            break;
        }
        Irp = CONTAINING_RECORD(RemoveHeadList(&Port->Cancelled), IRP, Tail.Overlay.ListEntry);
        KeReleaseSpinLock(&Port->CancelLock, Old);
        SerialComplete(Port, Irp, STATUS_CANCELLED, 0);
    }
    while ((Irp = IoCsqRemoveNextIrp(&Port->Csq, NULL)) != NULL)
        SerialComplete(Port, Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
}

NTSTATUS
SerialQueue(PSERIAL_PORT Port, PIRP Irp, PORT_QUEUE Queue)
{
    ASSERT(Queue < PortRejected);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Irp->Tail.Overlay.DriverContext[0] = ULongToPtr(Queue);
    IoCsqInsertIrp(&Port->Csq, Irp, NULL);
    return STATUS_PENDING;
}

VOID
SerialAbort(PSERIAL_PORT Port, PORT_QUEUE Index, NTSTATUS Status)
{
    PPORT_REQUESTS Q = &Port->Requests[Index];
    PLIST_ENTRY Link;

    SerialAssertLocked(Port);
    ASSERT(Index < PortRejected);
    ASSERT(!NT_SUCCESS(Status));
    if (Q->Active)
        SerialDetachTransfer(Port, Index);
    for (Link = Q->List.Flink; Link != &Q->List; Link = Link->Flink)
    {
        PIRP Irp = CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry);

        if (Irp->IoStatus.Status == STATUS_PENDING)
        {
            Irp->IoStatus.Status = Status;
            Irp->IoStatus.Information = 0;
        }
    }
}

VOID
SerialChangeMask(PSERIAL_PORT Port, ULONG Mask)
{
    PIRP Wait = SerialHead(&Port->Requests[PortWait]);

    SerialAssertLocked(Port);
    Port->Engine.Mask = Mask;
    Port->Engine.Events &= Mask;
    if (Wait && Wait->IoStatus.Status == STATUS_PENDING)
    {
        *(PULONG)Wait->AssociatedIrp.SystemBuffer = 0;
        Wait->IoStatus.Information = sizeof(ULONG);
        Wait->IoStatus.Status = STATUS_SUCCESS;
    }
}

ULONG
SerialOutstanding(PSERIAL_PORT Port)
{
    PPORT_REQUESTS Q = &Port->Requests[PortWrite];
    PLIST_ENTRY Link;
    ULONGLONG Count = Port->Engine.Immediate;

    SerialAssertLocked(Port);
    for (Link = Q->List.Flink; Link != &Q->List; Link = Link->Flink)
    {
        PIRP Irp = CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry);
        PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

        if (Irp->IoStatus.Status != STATUS_PENDING)
            continue;
        if (Q->Active && Link == Q->List.Flink)
            Count += Port->Engine.Remaining;
        else if (Stack->MajorFunction == IRP_MJ_WRITE)
            Count += Stack->Parameters.Write.Length;
        else if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
            ++Count;
    }
    return (ULONG)min(Count, MAXULONG);
}

static VOID
SerialStartRequest(PSERIAL_PORT Port, PORT_QUEUE Index, PIRP Irp, LONGLONG Now)
{
    PPORT_REQUESTS Q = &Port->Requests[Index];
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSERIAL_ENGINE E = &Port->Engine;
    ULONG Length = 1;

    SerialAssertLocked(Port);
    ASSERT(!Q->Active);
    ASSERT(Irp == SerialHead(Q));
    ASSERT(Irp->IoStatus.Information == 0);
    Q->Active = TRUE;
    Q->Gap = 0;
    Q->Counting = FALSE;
    if (Index == PortRead)
        Length = Stack->Parameters.Read.Length;
    else if (Index == PortImmediate)
    {
        E->Urgent = *(PUCHAR)Irp->AssociatedIrp.SystemBuffer;
        E->Immediate = TRUE;
    }
    else if (Index == PortWrite)
    {
        ASSERT(!E->Tx);
        ASSERT(!E->Remaining);
        if (Stack->MajorFunction == IRP_MJ_WRITE)
        {
            E->Tx = Irp->AssociatedIrp.SystemBuffer;
            Length = Stack->Parameters.Write.Length;
        }
        else if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
        {
            PSERIAL_XOFF_COUNTER Counter = Irp->AssociatedIrp.SystemBuffer;

            E->Tx = &Counter->XoffChar;
            E->Counter = TRUE;
        }
        else
        {
            ASSERT(Stack->MajorFunction == IRP_MJ_FLUSH_BUFFERS);
            Length = 0;
        }
        E->Remaining = Length;
    }
    Q->Limits = SerialLimits(&Port->Timeouts, Length, Index != PortRead);
    Q->End = Q->Limits.Total ? SerialDeadline(Now, Q->Limits.Total) : 0;
}

static NTSTATUS
SerialAdvance(PSERIAL_PORT Port, PORT_QUEUE Index, PIRP Irp, LONGLONG Now)
{
    PPORT_REQUESTS Q = &Port->Requests[Index];
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSERIAL_ENGINE E = &Port->Engine;

    SerialAssertLocked(Port);
    if (Index == PortWait)
    {
        if (!E->Events)
            return STATUS_PENDING;
        *(PULONG)Irp->AssociatedIrp.SystemBuffer = E->Events;
        E->Events = 0;
        Irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (!Q->Active)
        SerialStartRequest(Port, Index, Irp, Now);
    if (Index == PortRead)
    {
        PUCHAR Bytes = Irp->AssociatedIrp.SystemBuffer;
        ULONG Length = Stack->Parameters.Read.Length;
        ULONG Done = (ULONG)Irp->IoStatus.Information;
        ULONG Available = min(Length - Done, E->Rx.Count);
        ULONG Batch = min(Available, 256);

        ASSERT(Done <= Length);
        while (Batch && SerialPop(&E->Rx, &Bytes[Done]))
        {
            ++Done;
            --Batch;
        }
        if (Done != Irp->IoStatus.Information && Q->Limits.Interval)
            Q->Gap = SerialDeadline(Now, Q->Limits.Interval);
        Irp->IoStatus.Information = Done;
        if (Available > 256)
            KeInsertQueueDpc(&Port->Work, NULL, NULL);
        else if (Done == Length || Q->Limits.Immediate || (Done && Q->Limits.First))
            return STATUS_SUCCESS;
    }
    else if (Index == PortImmediate)
    {
        if (!E->Immediate)
            return STATUS_SUCCESS;
    }
    else if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        PSERIAL_XOFF_COUNTER Counter = Irp->AssociatedIrp.SystemBuffer;

        if (!E->Remaining)
        {
            PLIST_ENTRY Link;

            ASSERT(E->Counter);
            if (!Q->Counting)
            {
                Q->Counting = TRUE;
                Q->End = Counter->Timeout ? SerialDeadline(E->SentAt, (LONGLONG)Counter->Timeout * 10000) : 0;
            }
            if (E->Received - E->AtTransmit >= (ULONG)Counter->Counter)
                return STATUS_SUCCESS;
            for (Link = Q->List.Flink->Flink; Link != &Q->List; Link = Link->Flink)
            {
                PIRP Next = CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry);

                if (Next->IoStatus.Status == STATUS_PENDING && IoGetCurrentIrpStackLocation(Next)->MajorFunction != IRP_MJ_FLUSH_BUFFERS)
                    return STATUS_SERIAL_MORE_WRITES;
            }
        }
    }
    else if (Stack->MajorFunction == IRP_MJ_FLUSH_BUFFERS)
    {
        if (!E->Transmitting && !E->Immediate)
            return STATUS_SUCCESS;
    }
    else
    {
        ASSERT(Stack->MajorFunction == IRP_MJ_WRITE);
        ASSERT(E->Remaining <= Stack->Parameters.Write.Length);
        Irp->IoStatus.Information = Stack->Parameters.Write.Length - E->Remaining;
        if (!E->Remaining)
            return STATUS_SUCCESS;
    }
    if ((Q->End && Now >= Q->End) || (Q->Gap && Now >= Q->Gap))
        return Q->Counting ? STATUS_SERIAL_COUNTER_TIMEOUT : STATUS_TIMEOUT;
    return STATUS_PENDING;
}

static VOID NTAPI
SerialWork(PKDPC Dpc, PVOID Context, PVOID Arg1, PVOID Arg2)
{
    PSERIAL_PORT Port = Context;
    PSERIAL_ENGINE E = &Port->Engine;
    KIRQL Old;
    LONGLONG Now, Next = 0;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Dpc == &Port->Work);
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    KeAcquireSpinLockAtDpcLevel(&Port->Lock);
    if (Port->Started && !Port->StoppedPower && Port->Owner && !Port->Closing)
    {
        ASSERT(Port->Interrupt);
        Old = KeAcquireInterruptSpinLock(Port->Interrupt);
        ASSERT(E->Enabled);
        Now = KeQueryInterruptTime();
        for (Index = 0; Index < PortRejected; ++Index)
        {
            PPORT_REQUESTS Q = &Port->Requests[Index];
            PIRP Irp = SerialHead(Q);

            if (!Irp || Irp->IoStatus.Status != STATUS_PENDING)
                continue;
            if (E->Errors && (E->Flow.ControlHandShake & SERIAL_ERROR_ABORT) && Index != PortWait)
            {
                SerialAbort(Port, Index, STATUS_CANCELLED);
                continue;
            }
            Irp->IoStatus.Status = SerialAdvance(Port, Index, Irp, Now);
            if (Irp->IoStatus.Status != STATUS_PENDING)
                SerialDetachTransfer(Port, Index);
            else if (Q->Active)
            {
                if (Q->End && (!Next || Q->End < Next))
                    Next = Q->End;
                if (Q->Gap && (!Next || Q->Gap < Next))
                    Next = Q->Gap;
            }
        }
        SerialFlow(E);
        KeReleaseInterruptSpinLock(Port->Interrupt, Old);
    }
    if (Next)
    {
        LARGE_INTEGER Due;

        ASSERT(Next > Now);
        Due.QuadPart = Now - Next;
        KeSetTimer(&Port->Timer, Due, Dpc);
    }
    else
        KeCancelTimer(&Port->Timer);
    KeReleaseSpinLockFromDpcLevel(&Port->Lock);
    SerialDrain(Port);
}

VOID
SerialInitQueue(PSERIAL_PORT Port)
{
    ULONG Index;
    NTSTATUS Status;

    KeInitializeSpinLock(&Port->Lock);
    KeInitializeSpinLock(&Port->CancelLock);
    InitializeListHead(&Port->Cancelled);
    for (Index = 0; Index < PortQueues; ++Index)
        InitializeListHead(&Port->Requests[Index].List);
    KeInitializeDpc(&Port->Work, SerialWork, Port);
    KeInitializeTimer(&Port->Timer);
    Status = IoCsqInitialize(&Port->Csq, SerialInsert, SerialRemove, SerialPeek, SerialAcquire, SerialRelease, SerialCancelled);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
}
