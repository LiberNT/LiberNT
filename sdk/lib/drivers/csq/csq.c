/*
 * PROJECT:     LiberNT cancel-safe IRP queue library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queue IRPs through driver callbacks so that each one is either removed or cancelled, never both
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdef.h>
#undef DECLSPEC_IMPORT
#define DECLSPEC_IMPORT
#include <ntifs.h>

#define CsqOwner(Irp) ((Irp)->Tail.Overlay.DriverContext[3])

C_ASSERT(FIELD_OFFSET(IO_CSQ, Type) == FIELD_OFFSET(IO_CSQ_IRP_CONTEXT, Type));

static
VOID
CsqUnlink(
    _In_ PIO_CSQ Csq,
    _Inout_ PIRP Irp)
{
    PIO_CSQ_IRP_CONTEXT Context;

    Csq->CsqRemoveIrp(Csq, Irp);
    Context = CsqOwner(Irp);
    ASSERT(Context != NULL);
    if (Context->Type == IO_TYPE_CSQ_IRP_CONTEXT)
    {
        ASSERT(Context->Irp == Irp && Context->Csq == Csq);
        Context->Irp = NULL;
    }
    CsqOwner(Irp) = NULL;
}

static DRIVER_CANCEL CsqCancelRoutine;

static
VOID
NTAPI
CsqCancelRoutine(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ _IRQL_uses_cancel_ PIRP Irp)
{
    PIO_CSQ Csq;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(DeviceObject);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    Csq = CsqOwner(Irp);
    if (Csq->Type == IO_TYPE_CSQ_IRP_CONTEXT)
        Csq = ((PIO_CSQ_IRP_CONTEXT)Csq)->Csq;
    ASSERT(Csq->Type == IO_TYPE_CSQ || Csq->Type == IO_TYPE_CSQ_EX);

    Csq->CsqAcquireLock(Csq, &Irql);
    CsqUnlink(Csq, Irp);
    Csq->CsqReleaseLock(Csq, Irql);
    Csq->CsqCompleteCanceledIrp(Csq, Irp);
}

static
VOID
CsqInitialize(
    _Out_ PIO_CSQ Csq,
    _In_ ULONG Type,
    _In_ PIO_CSQ_INSERT_IRP CsqInsertIrp,
    _In_ PIO_CSQ_REMOVE_IRP CsqRemoveIrp,
    _In_ PIO_CSQ_PEEK_NEXT_IRP CsqPeekNextIrp,
    _In_ PIO_CSQ_ACQUIRE_LOCK CsqAcquireLock,
    _In_ PIO_CSQ_RELEASE_LOCK CsqReleaseLock,
    _In_ PIO_CSQ_COMPLETE_CANCELED_IRP CsqCompleteCanceledIrp)
{
    Csq->Type = Type;
    Csq->CsqInsertIrp = CsqInsertIrp;
    Csq->CsqRemoveIrp = CsqRemoveIrp;
    Csq->CsqPeekNextIrp = CsqPeekNextIrp;
    Csq->CsqAcquireLock = CsqAcquireLock;
    Csq->CsqReleaseLock = CsqReleaseLock;
    Csq->CsqCompleteCanceledIrp = CsqCompleteCanceledIrp;
    Csq->ReservePointer = NULL;
}

NTSTATUS
NTAPI
IoCsqInitialize(
    _Out_ PIO_CSQ Csq,
    _In_ PIO_CSQ_INSERT_IRP CsqInsertIrp,
    _In_ PIO_CSQ_REMOVE_IRP CsqRemoveIrp,
    _In_ PIO_CSQ_PEEK_NEXT_IRP CsqPeekNextIrp,
    _In_ PIO_CSQ_ACQUIRE_LOCK CsqAcquireLock,
    _In_ PIO_CSQ_RELEASE_LOCK CsqReleaseLock,
    _In_ PIO_CSQ_COMPLETE_CANCELED_IRP CsqCompleteCanceledIrp)
{
    CsqInitialize(Csq, IO_TYPE_CSQ, CsqInsertIrp, CsqRemoveIrp, CsqPeekNextIrp, CsqAcquireLock, CsqReleaseLock, CsqCompleteCanceledIrp);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCsqInitializeEx(
    _Out_ PIO_CSQ Csq,
    _In_ PIO_CSQ_INSERT_IRP_EX CsqInsertIrp,
    _In_ PIO_CSQ_REMOVE_IRP CsqRemoveIrp,
    _In_ PIO_CSQ_PEEK_NEXT_IRP CsqPeekNextIrp,
    _In_ PIO_CSQ_ACQUIRE_LOCK CsqAcquireLock,
    _In_ PIO_CSQ_RELEASE_LOCK CsqReleaseLock,
    _In_ PIO_CSQ_COMPLETE_CANCELED_IRP CsqCompleteCanceledIrp)
{
    CsqInitialize(Csq, IO_TYPE_CSQ_EX, (PIO_CSQ_INSERT_IRP)CsqInsertIrp, CsqRemoveIrp, CsqPeekNextIrp, CsqAcquireLock, CsqReleaseLock, CsqCompleteCanceledIrp);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCsqInsertIrpEx(
    _Inout_ PIO_CSQ Csq,
    _Inout_ PIRP Irp,
    _Out_opt_ PIO_CSQ_IRP_CONTEXT Context,
    _In_opt_ PVOID InsertContext)
{
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL Irql;

    Csq->CsqAcquireLock(Csq, &Irql);
    CsqOwner(Irp) = Csq;
    if (Context != NULL)
    {
        Context->Type = IO_TYPE_CSQ_IRP_CONTEXT;
        Context->Irp = Irp;
        Context->Csq = Csq;
        CsqOwner(Irp) = Context;
    }

    /* FIXME: an IRP that the driver refuses must not be marked pending, but battc and fltmgr rely on it */
    IoMarkIrpPending(Irp);
    if (Csq->Type == IO_TYPE_CSQ_EX)
        Status = ((PIO_CSQ_INSERT_IRP_EX)Csq->CsqInsertIrp)(Csq, Irp, InsertContext);
    else
        Csq->CsqInsertIrp(Csq, Irp);

    if (NT_SUCCESS(Status))
    {
        IoSetCancelRoutine(Irp, CsqCancelRoutine);
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
        {
            CsqUnlink(Csq, Irp);
            Csq->CsqReleaseLock(Csq, Irql);
            Csq->CsqCompleteCanceledIrp(Csq, Irp);
            return Status;
        }
    }
    Csq->CsqReleaseLock(Csq, Irql);
    return Status;
}

VOID
NTAPI
IoCsqInsertIrp(
    _Inout_ PIO_CSQ Csq,
    _Inout_ PIRP Irp,
    _Out_opt_ PIO_CSQ_IRP_CONTEXT Context)
{
    IoCsqInsertIrpEx(Csq, Irp, Context, NULL);
}

PIRP
NTAPI
IoCsqRemoveIrp(
    _Inout_ PIO_CSQ Csq,
    _Inout_ PIO_CSQ_IRP_CONTEXT Context)
{
    PIRP Irp;
    KIRQL Irql;

    Csq->CsqAcquireLock(Csq, &Irql);
    Irp = Context->Irp;
    if (Irp != NULL)
    {
        ASSERT(Context->Csq == Csq);
        if (IoSetCancelRoutine(Irp, NULL) != NULL)
            CsqUnlink(Csq, Irp);
        else
            Irp = NULL;
    }
    Csq->CsqReleaseLock(Csq, Irql);
    return Irp;
}

PIRP
NTAPI
IoCsqRemoveNextIrp(
    _Inout_ PIO_CSQ Csq,
    _In_opt_ PVOID PeekContext)
{
    PIRP Irp = NULL;
    KIRQL Irql;

    Csq->CsqAcquireLock(Csq, &Irql);
    do
    {
        Irp = Csq->CsqPeekNextIrp(Csq, Irp, PeekContext);
    }
    while (Irp != NULL && IoSetCancelRoutine(Irp, NULL) == NULL);

    if (Irp != NULL)
        CsqUnlink(Csq, Irp);
    Csq->CsqReleaseLock(Csq, Irql);
    return Irp;
}
