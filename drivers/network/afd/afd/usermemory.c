/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies from and to the memory of a program
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "usermemory.h"

/* The error for an exception that the memory of a program has raised */
NTSTATUS
AfdMemoryError(NTSTATUS Status)
{
    return NT_ERROR(Status) ? Status : STATUS_ACCESS_VIOLATION;
}

static NTSTATUS
AfdCopyIn(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode, ULONG Alignment)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(Source, Length, Alignment);
        if (Length)
            RtlCopyMemory(Target, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = AfdMemoryError(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
AfdReadMemory(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode)
{
    return AfdCopyIn(Target, Source, Length, Mode, sizeof(ULONG));
}

NTSTATUS
AfdReadRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp, PVOID Request, ULONG Length)
{
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < Length)
        return STATUS_INVALID_PARAMETER;
    return AfdReadMemory(Request, IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, Length, Irp->RequestorMode);
}

NTSTATUS
AfdReadInput(PIRP Irp, PIO_STACK_LOCATION IrpSp, ULONG Tag, PVOID *Input)
{
    const ULONG Length = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    NTSTATUS Status;

    *Input = ExAllocatePoolWithTag(PagedPool, Length, Tag);
    if (!*Input)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = AfdCopyIn(*Input, IrpSp->Parameters.DeviceIoControl.Type3InputBuffer, Length, Irp->RequestorMode, sizeof(UCHAR));
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Input, Tag);
        *Input = NULL;
    }
    return Status;
}

NTSTATUS
AfdWriteMemory(PVOID Target, const VOID *Source, ULONG Length, KPROCESSOR_MODE Mode)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForWrite(Target, Length, sizeof(UCHAR));
        RtlCopyMemory(Target, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = AfdMemoryError(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
AfdWriteOutput(PIRP Irp, const VOID *Source, ULONG Length)
{
    return AfdWriteMemory(Irp->UserBuffer, Source, Length, Irp->RequestorMode);
}
