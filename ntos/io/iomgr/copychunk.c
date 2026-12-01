/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Copying a byte range between two open files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define TAG_COPY_CHUNK 'hCoI'
#define IOP_COPY_CHUNK_BUFFER (64 * 1024)

static
NTSTATUS
IopTransferChunk(
    _In_ PFILE_OBJECT FileObject,
    _In_ UCHAR MajorFunction,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ PLARGE_INTEGER Offset,
    _In_ ULONG Key,
    _Out_ PULONG Transferred)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    *Transferred = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(MajorFunction, DeviceObject, Buffer, Length, Offset, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->FileObject = FileObject;
    if (MajorFunction == IRP_MJ_READ)
        Stack->Parameters.Read.Key = Key;
    else
        Stack->Parameters.Write.Key = Key;
    Irp->Tail.Overlay.OriginalFileObject = FileObject;
    ObReferenceObject(FileObject);

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *Transferred = (ULONG)IoStatus.Information;
    return Status;
}

static
NTSTATUS
IopDuplicateExtents(
    _In_ HANDLE SourceHandle,
    _In_ HANDLE DestHandle,
    _In_opt_ HANDLE Event,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ ULONG Length,
    _In_ PLARGE_INTEGER SourceOffset,
    _In_ PLARGE_INTEGER DestOffset,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    DUPLICATE_EXTENTS_DATA Data;
    PFILE_OBJECT Dest;
    PKEVENT EventObject = NULL;
    ULONG Returned = 0;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(DestHandle, FILE_WRITE_DATA, IoFileObjectType, PreviousMode,
                                       (PVOID *)&Dest, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Event != NULL)
    {
        Status = ObReferenceObjectByHandle(Event, EVENT_MODIFY_STATE, ExEventObjectType, PreviousMode,
                                           (PVOID *)&EventObject, NULL);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Dest);
            return Status;
        }
        KeClearEvent(EventObject);
    }

    Data.FileHandle = SourceHandle;
    Data.SourceFileOffset = *SourceOffset;
    Data.TargetFileOffset = *DestOffset;
    Data.ByteCount.QuadPart = Length;
    Status = FsRtlKernelFsControlFile(Dest, FSCTL_DUPLICATE_EXTENTS_TO_FILE, &Data, sizeof(Data), NULL, 0, &Returned);

    if (!NT_ERROR(Status))
    {
        _SEH2_TRY
        {
            IoStatusBlock->Status = Status;
            IoStatusBlock->Information = Returned;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
        if (EventObject != NULL)
            KeSetEvent(EventObject, IO_NO_INCREMENT, FALSE);
    }
    if (EventObject != NULL)
        ObDereferenceObject(EventObject);
    ObDereferenceObject(Dest);
    return Status;
}

NTSTATUS
NTAPI
NtCopyFileChunk(
    _In_ HANDLE SourceHandle,
    _In_ HANDLE DestHandle,
    _In_opt_ HANDLE Event,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ ULONG Length,
    _In_ PLARGE_INTEGER SourceOffset,
    _In_ PLARGE_INTEGER DestOffset,
    _In_opt_ PULONG SourceKey,
    _In_opt_ PULONG DestKey,
    _In_ ULONG Flags)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    LARGE_INTEGER ReadOffset, WriteOffset;
    ULONG ReadKey = 0, WriteKey = 0, Copied = 0;
    PFILE_OBJECT Source = NULL, Dest = NULL;
    PKEVENT EventObject = NULL;
    PVOID Buffer = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteIoStatusBlock(IoStatusBlock);
            ProbeForRead(SourceOffset, sizeof(*SourceOffset), sizeof(ULONG));
            ProbeForRead(DestOffset, sizeof(*DestOffset), sizeof(ULONG));
            if (SourceKey != NULL) ProbeForRead(SourceKey, sizeof(ULONG), sizeof(ULONG));
            if (DestKey != NULL) ProbeForRead(DestKey, sizeof(ULONG), sizeof(ULONG));
        }
        ReadOffset = *SourceOffset;
        WriteOffset = *DestOffset;
        if (SourceKey != NULL) ReadKey = *SourceKey;
        if (DestKey != NULL) WriteKey = *DestKey;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Flags & ~1UL)
        return STATUS_INVALID_PARAMETER;
    if (ReadOffset.QuadPart < 0 || WriteOffset.QuadPart < 0 ||
        ReadOffset.QuadPart > MAXLONGLONG - Length || WriteOffset.QuadPart > MAXLONGLONG - Length)
        return STATUS_INVALID_PARAMETER;

    if (Flags & 1)
        return IopDuplicateExtents(SourceHandle, DestHandle, Event, IoStatusBlock, Length, &ReadOffset, &WriteOffset,
                                   PreviousMode);

    Status = ObReferenceObjectByHandle(SourceHandle, FILE_READ_DATA, IoFileObjectType, PreviousMode,
                                       (PVOID *)&Source, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(DestHandle, FILE_WRITE_DATA, IoFileObjectType, PreviousMode,
                                       (PVOID *)&Dest, NULL);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Event != NULL)
    {
        Status = ObReferenceObjectByHandle(Event, EVENT_MODIFY_STATE, ExEventObjectType, PreviousMode,
                                           (PVOID *)&EventObject, NULL);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        KeClearEvent(EventObject);
    }

    if (Length != 0)
    {
        Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, min(Length, IOP_COPY_CHUNK_BUFFER), TAG_COPY_CHUNK);
        if (Buffer == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }
    }

    Status = STATUS_SUCCESS;
    while (Copied < Length)
    {
        ULONG Want = min(Length - Copied, IOP_COPY_CHUNK_BUFFER), Read = 0, Written = 0;

        Status = IopTransferChunk(Source, IRP_MJ_READ, Buffer, Want, &ReadOffset, ReadKey, &Read);
        if (Status == STATUS_END_OF_FILE && Copied != 0)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status) || Read == 0)
            break;
        Status = IopTransferChunk(Dest, IRP_MJ_WRITE, Buffer, Read, &WriteOffset, WriteKey, &Written);
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(Written <= Read);
        Copied += Written;
        ReadOffset.QuadPart += Written;
        WriteOffset.QuadPart += Written;
        if (Written < Want)
            break;
    }

    _SEH2_TRY
    {
        IoStatusBlock->Status = Status;
        IoStatusBlock->Information = Copied;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    if (EventObject != NULL)
        KeSetEvent(EventObject, IO_NO_INCREMENT, FALSE);

Cleanup:
    if (Buffer != NULL) ExFreePoolWithTag(Buffer, TAG_COPY_CHUNK);
    if (EventObject != NULL) ObDereferenceObject(EventObject);
    if (Dest != NULL) ObDereferenceObject(Dest);
    if (Source != NULL) ObDereferenceObject(Source);
    return Status;
}

NTSTATUS
NTAPI
ZwMapViewOfSectionEx(
    _In_ HANDLE SectionHandle,
    _In_ HANDLE ProcessHandle,
    _Inout_ PVOID *BaseAddress,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ ULONG AllocationType,
    _In_ ULONG PageProtection,
    _Inout_updates_opt_(ExtendedParameterCount) PMEM_EXTENDED_PARAMETER ExtendedParameters,
    _In_ ULONG ExtendedParameterCount)
{
    PAGED_CODE();

    if (ExtendedParameterCount != 0 || ExtendedParameters != NULL)
    {
        PVOID Section;
        NTSTATUS Status = ObReferenceObjectByHandle(SectionHandle, SECTION_MAP_READ, MmSectionObjectType, KernelMode,
                                                    &Section, NULL);

        if (!NT_SUCCESS(Status))
            return Status;
        ObDereferenceObject(Section);
        /* TODO: extended parameters (address requirements, NUMA node, attribute flags) are not applied to kernel mappings */
        return STATUS_NOT_SUPPORTED;
    }
    return ZwMapViewOfSection(SectionHandle, ProcessHandle, BaseAddress, 0, 0, SectionOffset, ViewSize, ViewUnmap,
                              AllocationType, PageProtection);
}

NTSTATUS
NTAPI
ZwCreateRegistryTransaction(
    _Out_ PHANDLE TransactionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ ULONG CreateOptions)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(ObjectAttributes);
    if (TransactionHandle == NULL || CreateOptions != 0)
        return STATUS_INVALID_PARAMETER;
    *TransactionHandle = NULL;
    /* FIXME: the configuration manager has no lightweight registry transactions */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
ZwCommitRegistryTransaction(
    _In_ HANDLE TransactionHandle,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    if (TransactionHandle == NULL || Flags != 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_INVALID_HANDLE;
}
