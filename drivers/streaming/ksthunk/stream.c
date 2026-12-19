/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream requests of 32-bit programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksthunk.h"

#define HEADER_GROWTH (sizeof(KSSTREAM_HEADER) - sizeof(KSSTREAM_HEADER32))

/* What follows a header belongs to the driver and is passed on as it is */
static
VOID
ThunkWidenHeaders(
    _Out_writes_bytes_(Length + Count * HEADER_GROWTH) PUCHAR Native,
    _In_reads_bytes_(Length) const UCHAR *Client,
    _In_ ULONG Length,
    _In_ ULONG Count)
{
    const KSSTREAM_HEADER32 *From;
    PKSSTREAM_HEADER To;

    for (; Count != 0; Count--)
    {
        From = (const KSSTREAM_HEADER32 *)Client;
        To = (PKSSTREAM_HEADER)Native;
        ASSERT(From->Size <= Length);
        RtlZeroMemory(To, sizeof(*To));
        To->Size = From->Size + HEADER_GROWTH;
        To->TypeSpecificFlags = From->TypeSpecificFlags;
        To->PresentationTime = From->PresentationTime;
        To->Duration = From->Duration;
        To->FrameExtent = From->FrameExtent;
        To->DataUsed = From->DataUsed;
        To->Data = ULongToPtr(From->Data);
        To->OptionsFlags = From->OptionsFlags;
        RtlCopyMemory(To + 1, From + 1, From->Size - sizeof(*From));
        Client += From->Size;
        Length -= From->Size;
        Native += To->Size;
    }
    ASSERT(Length == 0);
}

/* The narrow headers take less room, so they can replace the wide ones in the same buffer */
static
ULONG
ThunkNarrowHeaders(
    _Inout_updates_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    ULONG Read = 0, Written = 0;
    PKSSTREAM_HEADER32 To;
    KSSTREAM_HEADER From;

    while (Length - Read >= sizeof(From))
    {
        RtlCopyMemory(&From, Buffer + Read, sizeof(From));
        if (From.Size < sizeof(From) || From.Size > Length - Read)
            break;
        To = (PKSSTREAM_HEADER32)(Buffer + Written);
        ASSERT(Written + sizeof(*To) <= Read + sizeof(From));
        To->Size = From.Size - HEADER_GROWTH;
        To->TypeSpecificFlags = From.TypeSpecificFlags;
        To->PresentationTime = From.PresentationTime;
        To->Duration = From.Duration;
        To->FrameExtent = From.FrameExtent;
        To->DataUsed = From.DataUsed;
        To->Data = PtrToUlong(From.Data);
        To->OptionsFlags = From.OptionsFlags;
        RtlMoveMemory(To + 1, Buffer + Read + sizeof(From), From.Size - sizeof(From));
        Read += From.Size;
        Written += From.Size - HEADER_GROWTH;
    }
    return Written;
}

/* The I/O manager copies the headers of a read to the program afterwards */
static
NTSTATUS
NTAPI
ThunkStreamDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PTHUNK_EXTENSION Extension = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!NT_ERROR(Irp->IoStatus.Status) && Irp->IoStatus.Information != 0)
        Irp->IoStatus.Information = ThunkNarrowHeaders(Irp->AssociatedIrp.SystemBuffer, (ULONG)Irp->IoStatus.Information);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
NTSTATUS
ThunkCaptureHeaders(
    _Out_writes_bytes_(Length) PUCHAR Client,
    _In_ PIRP Irp,
    _In_ ULONG Length,
    _In_ BOOLEAN Write,
    _Out_ PULONG Count)
{
    const KSSTREAM_HEADER32 *Header;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Offset;

    *Count = 0;
    _SEH2_TRY
    {
        if (Write)
            ProbeForRead(Irp->UserBuffer, Length, sizeof(UCHAR));
        else
            ProbeForWrite(Irp->UserBuffer, Length, sizeof(UCHAR));
        RtlCopyMemory(Client, Irp->UserBuffer, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    for (Offset = 0; NT_SUCCESS(Status) && Offset < Length; Offset += Header->Size)
    {
        Header = (const KSSTREAM_HEADER32 *)(Client + Offset);
        if (Length - Offset < sizeof(*Header) || Header->Size < sizeof(*Header) || Header->Size > Length - Offset || (Header->Size & FILE_QUAD_ALIGNMENT) != 0)
            return STATUS_INVALID_BUFFER_SIZE;
        (*Count)++;
    }
    return Status;
}

NTSTATUS
ThunkStream(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = IoStack->Parameters.DeviceIoControl.OutputBufferLength, NativeLength, Count;
    BOOLEAN Write = IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_KS_WRITE_STREAM;
    PUCHAR Client, Native = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Irp->AssociatedIrp.SystemBuffer == NULL);
    if (Length == 0 || Length > MAXLONG / 2)
    {
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
        return ThunkComplete(Irp, Length == 0 ? STATUS_SUCCESS : STATUS_INVALID_BUFFER_SIZE);
    }
    Client = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Length, THUNK_TAG);
    Status = STATUS_INSUFFICIENT_RESOURCES;
    if (Client != NULL)
        Status = ThunkCaptureHeaders(Client, Irp, Length, Write, &Count);
    if (NT_SUCCESS(Status))
    {
        NativeLength = Length + Count * HEADER_GROWTH;
        Native = ExAllocatePoolWithQuotaTag(NonPagedPoolNx | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, NativeLength, THUNK_TAG);
        if (Native == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
            ThunkWidenHeaders(Native, Client, Length, Count);
    }
    if (Client != NULL)
        ExFreePoolWithTag(Client, THUNK_TAG);
    if (!NT_SUCCESS(Status))
    {
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
        return ThunkComplete(Irp, Status);
    }

    /* The class driver takes headers that are in the buffer of the system already */
    Irp->AssociatedIrp.SystemBuffer = Native;
    Irp->Flags |= IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER;
    if (!Write)
        Irp->Flags |= IRP_INPUT_OPERATION;
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoGetNextIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength = NativeLength;
    IoSetCompletionRoutine(Irp, ThunkStreamDone, Extension, TRUE, TRUE, TRUE);
    return IoCallDriver(Extension->Lower, Irp);
}
