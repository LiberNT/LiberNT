/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streaming reads and writes, and requests sent to other drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <ntintsafe.h>

#define KSP_STREAM_TAG 'tSsK'

/* A fast I/O routine probes its buffers according to the previous mode, so that both modes have to agree */
static
PFAST_IO_DISPATCH
KspFastIo(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    if (ExGetPreviousMode() != RequestorMode)
        return NULL;
    return DeviceObject->DriverObject->FastIoDispatch;
}

#define KSP_HAS_FAST_IO(FastIo, Routine) \
    ((FastIo) != NULL && (FastIo)->SizeOfFastIoDispatch >= RTL_SIZEOF_THROUGH_FIELD(FAST_IO_DISPATCH, Routine) && \
     (FastIo)->Routine != NULL)

static
NTSTATUS
NTAPI
KspCatchIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    ASSERT(Context != NULL);
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
KspCallAndWait(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PKEVENT Event)
{
    if (IoCallDriver(DeviceObject, Irp) == STATUS_PENDING)
        KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL);
    ASSERT(KeReadStateEvent(Event) != 0);
    return Irp->IoStatus.Status;
}

static
NTSTATUS
KspMapBuffer(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ BOOLEAN Write,
    _In_ PVOID Buffer,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->UserBuffer = Buffer;
    if (Length == 0 || (DeviceObject->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO)) == 0)
        return STATUS_SUCCESS;

    if ((DeviceObject->Flags & DO_BUFFERED_IO) == 0)
    {
        if (IoAllocateMdl(Buffer, Length, FALSE, TRUE, Irp) == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        _SEH2_TRY
        {
            MmProbeAndLockPages(Irp->MdlAddress, Irp->RequestorMode, Write ? IoReadAccess : IoWriteAccess);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Irp->MdlAddress);
            Irp->MdlAddress = NULL;
        }
        return Status;
    }

    Irp->AssociatedIrp.SystemBuffer = ExAllocatePoolWithTag(NonPagedPoolNx, Length, KSP_STREAM_TAG);
    if (Irp->AssociatedIrp.SystemBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->Flags |= IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER;
    _SEH2_TRY
    {
        if (Write)
        {
            if (Irp->RequestorMode != KernelMode)
                ProbeForRead(Buffer, Length, sizeof(UCHAR));
            RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Buffer, Length);
        }
        else
        {
            if (Irp->RequestorMode != KernelMode)
                ProbeForWrite(Buffer, Length, sizeof(UCHAR));
            Irp->Flags |= IRP_INPUT_OPERATION;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Irp->AssociatedIrp.SystemBuffer, KSP_STREAM_TAG);
        Irp->AssociatedIrp.SystemBuffer = NULL;
    }
    return Status;
}

/* The I/O manager completes the request: it writes the status block, sets the event and drops both references */
static
PIRP
KspBuildFileIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PFILE_OBJECT FileObject,
    _In_ UCHAR MajorFunction,
    _In_opt_ PKEVENT Event,
    _In_opt_ PVOID PortContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    PIO_STACK_LOCATION IoStack;
    PIRP Irp;

    Irp = IoAllocateIrp(DeviceObject->StackSize, TRUE);
    if (Irp == NULL)
        return NULL;
    Irp->RequestorMode = RequestorMode;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;
    Irp->Overlay.AsynchronousParameters.UserApcContext = PortContext;
    Irp->UserIosb = IoStatusBlock;
    Irp->UserEvent = Event;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MajorFunction = MajorFunction;
    IoStack->FileObject = FileObject;
    return Irp;
}

static
NTSTATUS
KspSendFileIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PFILE_OBJECT FileObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    if (Irp->UserEvent != NULL)
        KeClearEvent(Irp->UserEvent);
    KeClearEvent(&FileObject->Event);
    IoQueueThreadIrp(Irp);
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING && (FileObject->Flags & FO_SYNCHRONOUS_IO) != 0)
    {
        KeWaitForSingleObject(&FileObject->Event, Executive, KernelMode, FALSE, NULL);
        Status = FileObject->FinalStatus;
    }
    return Status;
}

static
NTSTATUS
KspReadWriteFile(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKEVENT Event,
    _In_opt_ PVOID PortContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG Key,
    _In_ KPROCESSOR_MODE RequestorMode,
    _In_ BOOLEAN Write)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PFAST_IO_DISPATCH FastIo = KspFastIo(DeviceObject, RequestorMode);
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    BOOLEAN Done = FALSE;
    PIRP Irp;

    PAGED_CODE();

    if (Write && KSP_HAS_FAST_IO(FastIo, FastIoWrite))
    {
        Done = FastIo->FastIoWrite(FileObject, &FileObject->CurrentByteOffset, Length, TRUE, Key, Buffer, IoStatusBlock, DeviceObject);
    }
    else if (!Write && KSP_HAS_FAST_IO(FastIo, FastIoRead))
    {
        Done = FastIo->FastIoRead(FileObject, &FileObject->CurrentByteOffset, Length, TRUE, Key, Buffer, IoStatusBlock, DeviceObject);
    }
    if (Done && (IoStatusBlock->Status == STATUS_SUCCESS || IoStatusBlock->Status == STATUS_BUFFER_OVERFLOW ||
                 IoStatusBlock->Status == STATUS_END_OF_FILE))
    {
        if (Event != NULL)
            KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
        return IoStatusBlock->Status;
    }

    Irp = KspBuildFileIrp(DeviceObject, FileObject, Write ? IRP_MJ_WRITE : IRP_MJ_READ, Event, PortContext, IoStatusBlock, RequestorMode);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->Flags |= Write ? IRP_WRITE_OPERATION : IRP_READ_OPERATION;
    IoStack = IoGetNextIrpStackLocation(Irp);
    if (Write)
    {
        IoStack->Parameters.Write.Length = Length;
        IoStack->Parameters.Write.Key = Key;
        IoStack->Parameters.Write.ByteOffset = FileObject->CurrentByteOffset;
    }
    else
    {
        IoStack->Parameters.Read.Length = Length;
        IoStack->Parameters.Read.Key = Key;
        IoStack->Parameters.Read.ByteOffset = FileObject->CurrentByteOffset;
    }

    Status = KspMapBuffer(DeviceObject, Irp, Write, Buffer, Length);
    if (!NT_SUCCESS(Status))
    {
        IoFreeIrp(Irp);
        return Status;
    }
    /* TODO: the read and write counts of the process are not updated */
    ObReferenceObject(FileObject);
    if (Event != NULL)
        ObReferenceObject(Event);
    return KspSendFileIrp(DeviceObject, FileObject, Irp);
}

NTSTATUS
NTAPI
KsReadFile(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKEVENT Event,
    _In_opt_ PVOID PortContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ ULONG Key,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    return KspReadWriteFile(FileObject, Event, PortContext, IoStatusBlock, Buffer, Length, Key, RequestorMode, FALSE);
}

NTSTATUS
NTAPI
KsWriteFile(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKEVENT Event,
    _In_opt_ PVOID PortContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ ULONG Key,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    return KspReadWriteFile(FileObject, Event, PortContext, IoStatusBlock, Buffer, Length, Key, RequestorMode, TRUE);
}

NTSTATUS
NTAPI
KsStreamIo(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKEVENT Event,
    _In_opt_ PVOID PortContext,
    _In_opt_ PIO_COMPLETION_ROUTINE CompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _In_opt_ KSCOMPLETION_INVOCATION CompletionInvocationFlags,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Inout_updates_bytes_(Length) PVOID StreamHeaders,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PFAST_IO_DISPATCH FastIo = KspFastIo(DeviceObject, RequestorMode);
    const ULONG ControlCode = (Flags & KSSTREAM_WRITE) != 0 ? IOCTL_KS_WRITE_STREAM : IOCTL_KS_READ_STREAM;
    PIO_STACK_LOCATION IoStack;
    PIRP Irp;

    PAGED_CODE();

    /* TODO: KSSTREAM_FAILUREEXCEPTION is ignored, a failure is always returned */
    if (CompletionRoutine == NULL && KSP_HAS_FAST_IO(FastIo, FastIoDeviceControl) &&
        FastIo->FastIoDeviceControl(FileObject, TRUE, NULL, 0, StreamHeaders, Length, ControlCode, IoStatusBlock, DeviceObject))
    {
        if (Event != NULL)
            KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
        return IoStatusBlock->Status;
    }

    Irp = KspBuildFileIrp(DeviceObject, FileObject, IRP_MJ_DEVICE_CONTROL, Event, PortContext, IoStatusBlock, RequestorMode);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->UserBuffer = StreamHeaders;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    IoStack->Parameters.DeviceIoControl.IoControlCode = ControlCode;
    if (CompletionRoutine != NULL)
    {
        IoSetCompletionRoutine(Irp, CompletionRoutine, CompletionContext, (CompletionInvocationFlags & KsInvokeOnSuccess) != 0,
                               (CompletionInvocationFlags & KsInvokeOnError) != 0, (CompletionInvocationFlags & KsInvokeOnCancel) != 0);
    }

    ObReferenceObject(FileObject);
    if ((Flags & KSSTREAM_SYNCHRONOUS) != 0)
        Irp->Flags |= IRP_SYNCHRONOUS_API;
    else if (Event != NULL)
        ObReferenceObject(Event);
    return KspSendFileIrp(DeviceObject, FileObject, Irp);
}

NTSTATUS
NTAPI
KsSynchronousIoControlDevice(
    _In_ PFILE_OBJECT FileObject,
    _In_ KPROCESSOR_MODE RequestorMode,
    _In_ ULONG IoControl,
    _In_reads_bytes_(InSize) PVOID InBuffer,
    _In_ ULONG InSize,
    _Out_writes_bytes_to_(OutSize, *BytesReturned) PVOID OutBuffer,
    _In_ ULONG OutSize,
    _Out_ PULONG BytesReturned)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PFAST_IO_DISPATCH FastIo = KspFastIo(DeviceObject, RequestorMode);
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    *BytesReturned = 0;
    if (KSP_HAS_FAST_IO(FastIo, FastIoDeviceControl) &&
        FastIo->FastIoDeviceControl(FileObject, TRUE, InBuffer, InSize, OutBuffer, OutSize, IoControl, &IoStatusBlock, DeviceObject))
    {
        *BytesReturned = (ULONG)IoStatusBlock.Information;
        return IoStatusBlock.Status;
    }

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControl, DeviceObject, InBuffer, InSize, OutBuffer, OutSize, FALSE, &Event, &IoStatusBlock);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->RequestorMode = RequestorMode;
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;

    IoStatusBlock.Information = 0;
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }
    *BytesReturned = (ULONG)IoStatusBlock.Information;
    return Status;
}

static
NTSTATUS
KspFileInformation(
    _In_ PFILE_OBJECT FileObject,
    _Inout_updates_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ UCHAR MajorFunction)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    Irp = IoAllocateIrp(DeviceObject->StackSize, TRUE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp->RequestorMode = KernelMode;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->AssociatedIrp.SystemBuffer = FileInformation;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MajorFunction = MajorFunction;
    IoStack->FileObject = FileObject;
    if (MajorFunction == IRP_MJ_SET_INFORMATION)
    {
        IoStack->Parameters.SetFile.Length = Length;
        IoStack->Parameters.SetFile.FileInformationClass = FileInformationClass;
    }
    else
    {
        IoStack->Parameters.QueryFile.Length = Length;
        IoStack->Parameters.QueryFile.FileInformationClass = FileInformationClass;
    }
    IoSetCompletionRoutine(Irp, KspCatchIrp, &Event, TRUE, TRUE, TRUE);
    Status = KspCallAndWait(DeviceObject, Irp, &Event);
    IoFreeIrp(Irp);
    return Status;
}

NTSTATUS
NTAPI
KsQueryInformationFile(
    _In_ PFILE_OBJECT FileObject,
    _Out_writes_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PFAST_IO_DISPATCH FastIo = DeviceObject->DriverObject->FastIoDispatch;
    IO_STATUS_BLOCK IoStatusBlock;

    PAGED_CODE();

    if (FileInformationClass == FileBasicInformation && Length >= sizeof(FILE_BASIC_INFORMATION) &&
        KSP_HAS_FAST_IO(FastIo, FastIoQueryBasicInfo) &&
        FastIo->FastIoQueryBasicInfo(FileObject, TRUE, FileInformation, &IoStatusBlock, DeviceObject))
    {
        return IoStatusBlock.Status;
    }
    if (FileInformationClass == FileStandardInformation && Length >= sizeof(FILE_STANDARD_INFORMATION) &&
        KSP_HAS_FAST_IO(FastIo, FastIoQueryStandardInfo) &&
        FastIo->FastIoQueryStandardInfo(FileObject, TRUE, FileInformation, &IoStatusBlock, DeviceObject))
    {
        return IoStatusBlock.Status;
    }
    return KspFileInformation(FileObject, FileInformation, Length, FileInformationClass, IRP_MJ_QUERY_INFORMATION);
}

NTSTATUS
NTAPI
KsSetInformationFile(
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass)
{
    PAGED_CODE();

    return KspFileInformation(FileObject, FileInformation, Length, FileInformationClass, IRP_MJ_SET_INFORMATION);
}

NTSTATUS
NTAPI
KsForwardIrp(
    _In_ PIRP Irp,
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN ReuseStackLocation)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);

    if (ReuseStackLocation)
    {
        IoGetCurrentIrpStackLocation(Irp)->FileObject = FileObject;
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(DeviceObject, Irp);
    }

    if (Irp->CurrentLocation <= 1)
        return KspCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    return IoCallDriver(DeviceObject, Irp);
}

NTSTATUS
NTAPI
KsForwardAndCatchIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PFILE_OBJECT FileObject,
    _In_ KSSTACK_USE StackUse)
{
    PIO_STACK_LOCATION Current = IoGetCurrentIrpStackLocation(Irp);
    IO_STACK_LOCATION Saved = { 0 };
    NTSTATUS Status;
    KEVENT Event;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    if (StackUse == KsStackReuseCurrentLocation)
    {
        Saved = *Current;
        IoSkipCurrentIrpStackLocation(Irp);
    }
    else
    {
        if (Irp->CurrentLocation <= 1)
            return STATUS_INVALID_DEVICE_REQUEST;
        if (StackUse == KsStackCopyToNewLocation)
            IoCopyCurrentIrpStackLocationToNext(Irp);
    }
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    IoSetCompletionRoutine(Irp, KspCatchIrp, &Event, TRUE, TRUE, TRUE);
    Status = KspCallAndWait(DeviceObject, Irp, &Event);

    if (StackUse == KsStackReuseCurrentLocation)
    {
        IoSetNextIrpStackLocation(Irp);
        *Current = Saved;
    }
    ASSERT(IoGetCurrentIrpStackLocation(Irp) == Current);
    return Status;
}

static
NTSTATUS
KspCheckHeaders(
    _In_reads_bytes_(Length) const VOID *Headers,
    _In_ ULONG Length,
    _In_ ULONG HeaderSize,
    _In_ ULONG ProbeFlags)
{
    const KSSTREAM_HEADER *Header;
    ULONG Offset;

    for (Offset = 0; Offset < Length; Offset += Header->Size)
    {
        Header = (const KSSTREAM_HEADER *)((const UCHAR *)Headers + Offset);
        if (Length - Offset < sizeof(*Header) || Header->Size < sizeof(*Header) || Header->Size > Length - Offset ||
            (Header->Size & FILE_QUAD_ALIGNMENT) != 0)
        {
            return STATUS_INVALID_BUFFER_SIZE;
        }
        if (HeaderSize == 0)
            continue;

        if ((Header->OptionsFlags & KSSTREAM_HEADER_OPTIONSF_TYPECHANGED) != 0)
        {
            if ((ProbeFlags & KSPROBE_ALLOWFORMATCHANGE) == 0 || (ProbeFlags & KSPROBE_STREAMWRITE) == 0)
                return STATUS_INVALID_PARAMETER;
            if (Header->Size != Length)
                return STATUS_INVALID_BUFFER_SIZE;
        }
        else if (Header->Size != HeaderSize)
        {
            return STATUS_INVALID_BUFFER_SIZE;
        }
        if (Header->DataUsed > Header->FrameExtent || ((ProbeFlags & KSPROBE_STREAMWRITE) == 0 && Header->DataUsed != 0))
            return STATUS_INVALID_BUFFER_SIZE;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspCaptureHeaders(
    _In_ PIRP Irp,
    _In_ ULONG Length,
    _In_ ULONG HeaderSize,
    _In_ ULONG ProbeFlags)
{
    const BOOLEAN Write = (ProbeFlags & KSPROBE_STREAMWRITE) != 0;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Headers;

    /* Another driver shares its headers, so that it sees every change at once */
    if (Irp->RequestorMode == KernelMode)
    {
        Irp->AssociatedIrp.SystemBuffer = Irp->UserBuffer;
        return STATUS_SUCCESS;
    }
    Headers = ExAllocatePoolWithQuotaTag(NonPagedPoolNx | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Length, KSP_STREAM_TAG);
    if (Headers == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Write)
            ProbeForRead(Irp->UserBuffer, Length, sizeof(UCHAR));
        else
            ProbeForWrite(Irp->UserBuffer, Length, sizeof(UCHAR));
        RtlCopyMemory(Headers, Irp->UserBuffer, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
        Status = KspCheckHeaders(Headers, Length, HeaderSize, ProbeFlags);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Headers, KSP_STREAM_TAG);
        return Status;
    }

    Irp->AssociatedIrp.SystemBuffer = Headers;
    Irp->Flags |= IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER;
    if (!Write)
        Irp->Flags |= IRP_INPUT_OPERATION;
    return STATUS_SUCCESS;
}

static
VOID
KspFreeMdls(
    _In_ PIRP Irp)
{
    PMDL Mdl, Next;

    for (Mdl = Irp->MdlAddress; Mdl != NULL; Mdl = Next)
    {
        Next = Mdl->Next;
        if ((Mdl->MdlFlags & MDL_PAGES_LOCKED) != 0)
            MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
    Irp->MdlAddress = NULL;
}

/* Every header with a frame has a description of the whole frame, also when less of it is used */
static
NTSTATUS
KspAllocateMdls(
    _In_ PIRP Irp,
    _In_ ULONG Length)
{
    const KSSTREAM_HEADER *Header;
    ULONG Offset;

    ASSERT(Irp->MdlAddress == NULL);
    for (Offset = 0; Offset < Length; Offset += Header->Size)
    {
        Header = (const KSSTREAM_HEADER *)((const UCHAR *)Irp->AssociatedIrp.SystemBuffer + Offset);
        if (Header->FrameExtent == 0)
            continue;
        if (IoAllocateMdl(Header->Data, Header->FrameExtent, Irp->MdlAddress != NULL, TRUE, Irp) == NULL)
        {
            KspFreeMdls(Irp);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspLockMdls(
    _In_ PIRP Irp,
    _In_ ULONG ProbeFlags)
{
    LOCK_OPERATION Operation = IoWriteAccess;
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    if ((ProbeFlags & KSPROBE_MODIFY) != 0)
        Operation = IoModifyAccess;
    else if ((ProbeFlags & KSPROBE_STREAMWRITE) != 0)
        Operation = IoReadAccess;

    for (Mdl = Irp->MdlAddress; Mdl != NULL && NT_SUCCESS(Status); Mdl = Mdl->Next)
    {
        if ((Mdl->MdlFlags & MDL_PAGES_LOCKED) != 0)
            continue;
        _SEH2_TRY
        {
            MmProbeAndLockPages(Mdl, Irp->RequestorMode, Operation);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    for (Mdl = Irp->MdlAddress; (ProbeFlags & KSPROBE_SYSTEMADDRESS) != 0 && Mdl != NULL && NT_SUCCESS(Status); Mdl = Mdl->Next)
    {
        if (MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute) == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(Status))
        KspFreeMdls(Irp);
    return Status;
}

NTSTATUS
NTAPI
KsProbeStreamIrp(
    _Inout_ PIRP Irp,
    _In_ ULONG ProbeFlags,
    _In_ ULONG HeaderSize)
{
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(HeaderSize == 0 || HeaderSize >= sizeof(KSSTREAM_HEADER));

    if (Irp->AssociatedIrp.SystemBuffer == NULL)
    {
        if (Length == 0)
            return STATUS_SUCCESS;
        Status = KspCaptureHeaders(Irp, Length, HeaderSize, ProbeFlags);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if ((ProbeFlags & KSPROBE_ALLOCATEMDL) == 0)
        return STATUS_SUCCESS;
    if (Irp->MdlAddress == NULL)
    {
        /* Headers that a driver above has put there are still those of the client */
        Status = KspCheckHeaders(Irp->AssociatedIrp.SystemBuffer, Length, Irp->RequestorMode != KernelMode ? HeaderSize : 0, ProbeFlags);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = KspAllocateMdls(Irp, Length);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if ((ProbeFlags & KSPROBE_PROBEANDLOCK) == 0)
        return STATUS_SUCCESS;
    return KspLockMdls(Irp, ProbeFlags);
}

NTSTATUS
NTAPI
KsAllocateExtraData(
    _Inout_ PIRP Irp,
    _In_ ULONG ExtraSize,
    _Out_ PVOID *ExtraBuffer)
{
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    const KSSTREAM_HEADER *Header = Irp->AssociatedIrp.SystemBuffer;
    ULONG Count, Stride, Size, i;
    PUCHAR Buffer;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(Header != NULL);
    ASSERT((ExtraSize & FILE_QUAD_ALIGNMENT) == 0);
    ASSERT(Header->Size >= sizeof(*Header));

    *ExtraBuffer = NULL;
    Count = Length / Header->Size;
    if (!NT_SUCCESS(RtlULongAdd(Header->Size, ExtraSize, &Stride)) || !NT_SUCCESS(RtlULongMult(Stride, Count, &Size)))
        return STATUS_INVALID_PARAMETER;
    Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, Size, KSP_STREAM_TAG);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Buffer, Size);
    for (i = 0; i < Count; i++)
        RtlCopyMemory(Buffer + (SIZE_T)i * Stride, (const UCHAR *)Header + (SIZE_T)i * Header->Size, Header->Size);
    *ExtraBuffer = Buffer;
    return STATUS_SUCCESS;
}

/* TODO: no buffer is kept locked between requests, so that the driver locks every buffer itself */
NTSTATUS
WINAPI
KsAcquireCachedMdl(
    _In_ PIRP Irp,
    _In_ REFGUID Guid,
    _In_ PFNKSCANCELPINNEDMDL CancelRoutine,
    _In_ PVOID CancelContext,
    _Outptr_result_maybenull_ PMDL *MdlAddr,
    _Outptr_result_maybenull_ PVOID *ReleaseContext)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Guid);
    UNREFERENCED_PARAMETER(CancelRoutine);
    UNREFERENCED_PARAMETER(CancelContext);

    *MdlAddr = NULL;
    *ReleaseContext = NULL;
    return STATUS_NOT_FOUND;
}

NTSTATUS
WINAPI
KsReleaseCachedMdl(
    _In_ REFGUID Guid,
    _In_ PMDL MdlAddr,
    _In_ HANDLE ReleaseContext)
{
    UNREFERENCED_PARAMETER(Guid);
    UNREFERENCED_PARAMETER(MdlAddr);
    UNREFERENCED_PARAMETER(ReleaseContext);

    return STATUS_NOT_FOUND;
}
