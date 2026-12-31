/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the input of a request once, and write its output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "usermemory.h"

NTSTATUS
AfdReadInput(PIRP Irp, PIO_STACK_LOCATION IrpSp, ULONG Tag, PVOID *Input)
{
    const ULONG Length = IrpSp->Parameters.DeviceIoControl.InputBufferLength;
    const VOID *Source = IrpSp->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    *Input = ExAllocatePoolWithTag(PagedPool, Length, Tag);
    if (!*Input)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Source, Length, sizeof(UCHAR));
        if (Length)
            RtlCopyMemory(*Input, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Input, Tag);
        *Input = NULL;
    }
    return Status;
}

NTSTATUS
AfdWriteOutput(PIRP Irp, const VOID *Source, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForWrite(Irp->UserBuffer, Length, sizeof(UCHAR));
        RtlCopyMemory(Irp->UserBuffer, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}
