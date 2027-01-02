/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What a file object is and what the object manager asks of it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
IopSendCloseIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PFILE_OBJECT FileObject,
    _In_ UCHAR MajorFunction,
    _In_ UCHAR MinorFunction)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL) return;

    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_API | IRP_CLOSE_OPERATION;

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = MajorFunction;
    StackPtr->MinorFunction = MinorFunction;
    StackPtr->FileObject = FileObject;
    StackPtr->DeviceObject = DeviceObject;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
    }
}

NTSTATUS
NTAPI
IopAllocateFileObjectExtension(
    IN PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension;

    if (FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION)
    {
        return STATUS_SUCCESS;
    }

    Extension = ExAllocatePoolZero(NonPagedPool,
                                   sizeof(FILE_OBJECT_EXTENSION),
                                   TAG_IO);
    if (Extension == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (InterlockedCompareExchangePointer(&FileObject->FileObjectExtension,
                                          Extension,
                                          NULL) != NULL)
    {
        ExFreePoolWithTag(Extension, TAG_IO);
        return STATUS_SUCCESS;
    }

    InterlockedOr((PLONG)&FileObject->Flags, FO_FILE_OBJECT_HAS_EXTENSION);

    return STATUS_SUCCESS;
}

/* OBJECT MANAGER METHODS *****************************************************/

VOID
IopCloseLocalFileObject(
    _Inout_ PDUMMY_FILE_OBJECT LocalFileObject)
{
    PFILE_OBJECT FileObject = (PFILE_OBJECT)&LocalFileObject->FileObjectBody;

    /* Nothing may keep a reference to an object that lives on its opener's stack */
    ASSERT(((POBJECT_HEADER)LocalFileObject)->PointerCount == 1);

    InterlockedAnd((PLONG)&FileObject->Flags, ~FO_HANDLE_CREATED);
    IopDeleteFile(FileObject);
}

VOID
NTAPI
IopDeleteFile(
    IN PVOID ObjectBody)
{
    PFILE_OBJECT FileObject = ObjectBody;
    PTXN_PARAMETER_BLOCK TxnParameters;
    PDEVICE_OBJECT DeviceObject;
    PVPB Vpb;

    /* A file object the driver never opened names no device; its creator gave everything back */
    if (FileObject->DeviceObject != NULL)
    {
        DeviceObject = IoGetRelatedDeviceObject(FileObject);

        /* A file object that never had a handle never had its cleanup either */
        if (!(FileObject->Flags & FO_HANDLE_CREATED))
        {
            IopSendCloseIrp(DeviceObject, FileObject, IRP_MJ_CLEANUP, 0);
        }

        /* The file system frees a VPB it swapped out once the count it sees in the close reaches zero */
        Vpb = FileObject->Vpb;
        if (Vpb != NULL && !(FileObject->Flags & FO_DIRECT_DEVICE_OPEN))
        {
            KIRQL OldIrql;

            IoAcquireVpbSpinLock(&OldIrql);
            ASSERT(Vpb->ReferenceCount > 0);
            Vpb->ReferenceCount--;
            IoReleaseVpbSpinLock(OldIrql);
        }

        IopSendCloseIrp(DeviceObject, FileObject, IRP_MJ_CLOSE, 0);

        FsRtlPTeardownPerFileObjectContexts(FileObject);
    }

    if (FileObject->FileName.Buffer != NULL)
    {
        ExFreePool(FileObject->FileName.Buffer);
        FileObject->FileName.Buffer = NULL;
        FileObject->FileName.Length = 0;
        FileObject->FileName.MaximumLength = 0;
    }

    TxnParameters = IoGetTransactionParameterBlock(FileObject);
    if (TxnParameters != NULL)
    {
        ObDereferenceObject(TxnParameters->TransactionObject);
        TxnParameters->TransactionObject = NULL;
    }

    if (FileObject->CompletionContext != NULL)
    {
        ObDereferenceObject(FileObject->CompletionContext->Port);
        ExFreePool(FileObject->CompletionContext);
        FileObject->CompletionContext = NULL;
    }

    if (FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION)
    {
        PFILE_OBJECT_EXTENSION Extension = FileObject->FileObjectExtension;

        FileObject->FileObjectExtension = NULL;
        InterlockedAnd((PLONG)&FileObject->Flags, ~FO_FILE_OBJECT_HAS_EXTENSION);

        if (Extension != NULL && Extension->IoStatusBlockRange != NULL)
        {
            PMDL Range = Extension->IoStatusBlockRange;
            PEPROCESS Process = Range->Process;

            MmUnlockPages(Range);
            IoFreeMdl(Range);
            if (Process != NULL) ObDereferenceObject(Process);
        }

        if (Extension != NULL) ExFreePoolWithTag(Extension, TAG_IO);
    }

    if (FileObject->DeviceObject != NULL)
    {
        IopDecrementDeviceObjectRef(FileObject->DeviceObject, FALSE);
    }
}

static
VOID
IopUnlockAllForProcess(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PFILE_OBJECT FileObject,
    _In_ PEPROCESS Process)
{
    PFAST_IO_DISPATCH FastIoDispatch = DeviceObject->DriverObject->FastIoDispatch;
    IO_STATUS_BLOCK IoStatusBlock;

    if (FastIoDispatch != NULL &&
        FastIoDispatch->SizeOfFastIoDispatch > FIELD_OFFSET(FAST_IO_DISPATCH, FastIoUnlockAll) &&
        FastIoDispatch->FastIoUnlockAll != NULL &&
        FastIoDispatch->FastIoUnlockAll(FileObject, Process, &IoStatusBlock, DeviceObject))
    {
        return;
    }

    IopSendCloseIrp(DeviceObject, FileObject, IRP_MJ_LOCK_CONTROL, IRP_MN_UNLOCK_ALL);
}

VOID
NTAPI
IopCloseFile(
    IN PEPROCESS Process OPTIONAL,
    IN PVOID Object,
    IN ULONG_PTR ProcessHandleCount,
    IN ULONG_PTR SystemHandleCount)
{
    PFILE_OBJECT FileObject = Object;
    PDEVICE_OBJECT DeviceObject;

    /* A process's requests on a port-bound file go with its last handle; the file's last handle sends a cleanup instead */
    if (Process != NULL && ProcessHandleCount == 1 && SystemHandleCount > 1 &&
        FileObject->CompletionContext != NULL)
    {
        IopCancelFileIrps(FileObject, NULL, NULL, Process);
    }

    if (FileObject->DeviceObject == NULL) return;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);

    if (DeviceObject == NULL) return;

    if (Process != NULL && ProcessHandleCount == 1 && FileObject->LockOperation)
    {
        IopUnlockAllForProcess(DeviceObject, FileObject, Process);
    }

    if (SystemHandleCount != 1) return;

    IopSendCloseIrp(DeviceObject, FileObject, IRP_MJ_CLEANUP, 0);

    IopDecrementDeviceObjectHandleCount(DeviceObject);
}

static
NTSTATUS
IopQueryFileSystemName(
    _In_ PFILE_OBJECT FileObject,
    _Outptr_ PFILE_NAME_INFORMATION *NameInformation)
{
    PFILE_NAME_INFORMATION Buffer;
    ULONG Length = PAGE_SIZE;
    ULONG NameLength, Needed;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_IO_NAME);
        if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        Status = IopQueryDeviceInformation(FileObject,
                                           FileNameInformation,
                                           Length,
                                           Buffer,
                                           NULL,
                                           TRUE);
        if (Status != STATUS_BUFFER_OVERFLOW) break;

        NameLength = Buffer->FileNameLength;
        ExFreePoolWithTag(Buffer, TAG_IO_NAME);

        if (NameLength > MAXUSHORT) return STATUS_NAME_TOO_LONG;
        Needed = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + NameLength;
        if (Needed <= Length) return STATUS_UNSUCCESSFUL;
        Length = Needed;
    }

    if (!NT_SUCCESS(Status) ||
        Buffer->FileNameLength > Length - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName))
    {
        ExFreePoolWithTag(Buffer, TAG_IO_NAME);
        return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
    }

    *NameInformation = Buffer;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopQueryNameInternal(
    IN PVOID ObjectBody,
    IN BOOLEAN HasName,
    IN BOOLEAN QueryDosName,
    OUT POBJECT_NAME_INFORMATION ObjectNameInfo,
    IN ULONG Length,
    OUT PULONG ReturnLength,
    IN KPROCESSOR_MODE PreviousMode)
{
    POBJECT_NAME_INFORMATION DeviceName = NULL;
    PFILE_NAME_INFORMATION FileSystemName = NULL;
    PFILE_OBJECT FileObject = ObjectBody;
    UNICODE_STRING FileName = FileObject->FileName;
    UNICODE_STRING DosName;
    ULONG DeviceLength = 0;
    ULONG TotalLength;
    NTSTATUS Status;
    PWCHAR Cursor;
    BOOLEAN DosNameUsed = FALSE;
    BOOLEAN LockFailed;

    UNREFERENCED_PARAMETER(HasName);
    UNREFERENCED_PARAMETER(PreviousMode);

    RtlInitEmptyUnicodeString(&DosName, NULL, 0);

    if (QueryDosName && FileObject->DeviceObject != NULL)
    {
        Status = IoVolumeDeviceToDosName(FileObject->DeviceObject, &DosName);
        if (NT_SUCCESS(Status))
        {
            DosNameUsed = TRUE;
            DeviceLength = DosName.Length;
        }
    }

    if (!DosNameUsed)
    {
        if (FileObject->DeviceObject == NULL) return STATUS_OBJECT_PATH_INVALID;

        Status = ObQueryNameString(FileObject->DeviceObject,
                                   NULL,
                                   0,
                                   &DeviceLength);
        if (Status != STATUS_INFO_LENGTH_MISMATCH &&
            Status != STATUS_BUFFER_OVERFLOW &&
            Status != STATUS_BUFFER_TOO_SMALL)
        {
            return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
        }

        DeviceName = ExAllocatePoolZero(PagedPool, DeviceLength, TAG_IO_NAME);
        if (DeviceName == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        Status = ObQueryNameString(FileObject->DeviceObject,
                                   DeviceName,
                                   DeviceLength,
                                   &DeviceLength);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(DeviceName, TAG_IO_NAME);
            return Status;
        }

        DeviceLength = DeviceName->Name.Length;
    }

    if (FileObject->RelatedFileObject != NULL ||
        (FileObject->FileName.Length != 0 && FileObject->Vpb != NULL))
    {
        if (FileObject->Flags & FO_SYNCHRONOUS_IO)
            (VOID)IopAcquireFileObjectLock(FileObject, KernelMode, FALSE, &LockFailed);

        Status = IopQueryFileSystemName(FileObject, &FileSystemName);

        if (FileObject->Flags & FO_SYNCHRONOUS_IO) IopUnlockFileObject(FileObject);

        if (NT_SUCCESS(Status) && FileSystemName->FileNameLength == 0)
        {
            ExFreePoolWithTag(FileSystemName, TAG_IO_NAME);
            FileSystemName = NULL;
            Status = STATUS_OBJECT_PATH_INVALID;
        }

        if (NT_SUCCESS(Status) &&
            DeviceLength + FileSystemName->FileNameLength + sizeof(WCHAR) > MAXUSHORT)
        {
            ExFreePoolWithTag(FileSystemName, TAG_IO_NAME);
            FileSystemName = NULL;
            Status = STATUS_NAME_TOO_LONG;
        }

        if (NT_SUCCESS(Status))
        {
            ASSERT(FileSystemName != NULL);
            FileName.Buffer = FileSystemName->FileName;
            FileName.Length = (USHORT)FileSystemName->FileNameLength;
            FileName.MaximumLength = FileName.Length;
        }
        else if (FileObject->RelatedFileObject != NULL)
        {
            if (DeviceName != NULL) ExFreePoolWithTag(DeviceName, TAG_IO_NAME);
            if (DosNameUsed) ExFreePool(DosName.Buffer);
            return Status;
        }
    }

    TotalLength = (ULONG)sizeof(OBJECT_NAME_INFORMATION) + DeviceLength +
                  FileName.Length + sizeof(WCHAR);

    *ReturnLength = TotalLength;

    if (Length < TotalLength)
    {
        if (DeviceName != NULL) ExFreePoolWithTag(DeviceName, TAG_IO_NAME);
        if (DosNameUsed) ExFreePool(DosName.Buffer);
        if (FileSystemName != NULL) ExFreePoolWithTag(FileSystemName, TAG_IO_NAME);

        /* Room for the header but not the name is an overflow, not a wrong length */
        return (Length < sizeof(OBJECT_NAME_INFORMATION)) ? STATUS_INFO_LENGTH_MISMATCH
                                                           : STATUS_BUFFER_OVERFLOW;
    }

    Cursor = (PWCHAR)(ObjectNameInfo + 1);

    ObjectNameInfo->Name.Buffer = Cursor;
    ObjectNameInfo->Name.MaximumLength =
        (USHORT)(DeviceLength + FileName.Length + sizeof(WCHAR));
    ObjectNameInfo->Name.Length =
        (USHORT)(DeviceLength + FileName.Length);

    if (DosNameUsed)
    {
        RtlCopyMemory(Cursor, DosName.Buffer, DeviceLength);
    }
    else
    {
        RtlCopyMemory(Cursor, DeviceName->Name.Buffer, DeviceLength);
    }

    Cursor += DeviceLength / sizeof(WCHAR);

    if (FileName.Length != 0)
    {
        RtlCopyMemory(Cursor,
                      FileName.Buffer,
                      FileName.Length);
        Cursor += FileName.Length / sizeof(WCHAR);
    }

    *Cursor = UNICODE_NULL;

    if (DeviceName != NULL) ExFreePoolWithTag(DeviceName, TAG_IO_NAME);
    if (DosNameUsed) ExFreePool(DosName.Buffer);
    if (FileSystemName != NULL) ExFreePoolWithTag(FileSystemName, TAG_IO_NAME);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopQueryName(
    IN PVOID ObjectBody,
    IN BOOLEAN HasName,
    OUT POBJECT_NAME_INFORMATION ObjectNameInfo,
    IN ULONG Length,
    OUT PULONG ReturnLength,
    IN KPROCESSOR_MODE PreviousMode)
{
    return IopQueryNameInternal(ObjectBody,
                                HasName,
                                FALSE,
                                ObjectNameInfo,
                                Length,
                                ReturnLength,
                                PreviousMode);
}

NTSTATUS
NTAPI
IoQueryFileDosDeviceName(
    _In_ PFILE_OBJECT FileObject,
    _Out_ POBJECT_NAME_INFORMATION *ObjectNameInformation)
{
    POBJECT_NAME_INFORMATION NameInfo;
    ULONG ReturnLength = 0;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopQueryNameInternal(FileObject,
                                  TRUE,
                                  TRUE,
                                  NULL,
                                  0,
                                  &ReturnLength,
                                  KernelMode);
    if (Status != STATUS_INFO_LENGTH_MISMATCH) return Status;

    NameInfo = ExAllocatePoolZero(PagedPool, ReturnLength, TAG_IO_NAME);
    if (NameInfo == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = IopQueryNameInternal(FileObject,
                                  TRUE,
                                  TRUE,
                                  NameInfo,
                                  ReturnLength,
                                  &ReturnLength,
                                  KernelMode);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NameInfo, TAG_IO_NAME);
        return Status;
    }

    *ObjectNameInformation = NameInfo;

    return STATUS_SUCCESS;
}

static
NTSTATUS
IopQueryDeviceSecurityDescriptor(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _Out_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PULONG BufferLength)
{
    NTSTATUS Status;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&IopSecurityResource, TRUE);

    Status = SeQuerySecurityDescriptorInfo(SecurityInformation,
                                           SecurityDescriptor,
                                           BufferLength,
                                           &DeviceObject->SecurityDescriptor);

    ExReleaseResourceLite(&IopSecurityResource);
    KeLeaveCriticalRegion();

    return Status;
}

static
NTSTATUS
IopQueryUnsupportedFileSecurityDescriptor(
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _Out_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PULONG BufferLength)
{
    SECURITY_DESCRIPTOR Descriptor;
    PSECURITY_DESCRIPTOR Pointer = &Descriptor;
    NTSTATUS Status;

    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_SUCCESS(Status)) return Status;

    Status = RtlSetOwnerSecurityDescriptor(&Descriptor, SeWorldSid, FALSE);
    if (!NT_SUCCESS(Status)) return Status;

    Status = RtlSetGroupSecurityDescriptor(&Descriptor, SeWorldSid, FALSE);
    if (!NT_SUCCESS(Status)) return Status;

    Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
    if (!NT_SUCCESS(Status)) return Status;

    return SeQuerySecurityDescriptorInfo(SecurityInformation,
                                         SecurityDescriptor,
                                         BufferLength,
                                         &Pointer);
}

NTSTATUS
NTAPI
IopGetSetSecurityObject(
    IN PVOID ObjectBody,
    IN SECURITY_OPERATION_CODE OperationCode,
    IN PSECURITY_INFORMATION SecurityInformation,
    IN OUT PSECURITY_DESCRIPTOR SecurityDescriptor,
    IN OUT PULONG BufferLength,
    OUT PSECURITY_DESCRIPTOR *OldSecurityDescriptor,
    IN POOL_TYPE PoolType,
    IN OUT PGENERIC_MAPPING GenericMapping,
    IN KPROCESSOR_MODE AccessMode)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    BOOLEAN LocalFileObject;
    KEVENT Event;
    NTSTATUS Status;
    BOOLEAN UnsupportedSecurity = FALSE;
    PIRP Irp;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(OldSecurityDescriptor);
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(AccessMode);

    if (OperationCode == DeleteSecurityDescriptor) return STATUS_SUCCESS;

    LocalFileObject = (((PFILE_OBJECT)ObjectBody)->Type == IO_TYPE_FILE);

    /*
     * A descriptor handed over at creation is the object's from then on: a
     * device keeps it, and a file object has nowhere to keep one because what
     * it may be opened with is its device's.
     */
    if (OperationCode == AssignSecurityDescriptor)
    {
        if (!LocalFileObject)
        {
            PEXTENDED_DEVOBJ_EXTENSION Extension =
                IoGetDevObjExtension((PDEVICE_OBJECT)ObjectBody);

            ExAcquireResourceExclusiveLite(&IopSecurityResource, TRUE);
            InterlockedAnd((PLONG)&Extension->ExtensionFlags, ~DOE_DEFAULT_SD_PRESENT);
            ((PDEVICE_OBJECT)ObjectBody)->SecurityDescriptor =
                SecurityDescriptor;
            ExReleaseResourceLite(&IopSecurityResource);

            return STATUS_SUCCESS;
        }

        SeDeassignSecurity(&SecurityDescriptor);
        return STATUS_SUCCESS;
    }

    if (!LocalFileObject)
    {
        if (OperationCode == QuerySecurityDescriptor)
        {
            return IopQueryDeviceSecurityDescriptor(ObjectBody,
                                                    SecurityInformation,
                                                    SecurityDescriptor,
                                                    BufferLength);
        }

        return IopSetDeviceSecurityDescriptor(ObjectBody,
                                              SecurityInformation,
                                              SecurityDescriptor,
                                              BufferLength,
                                              PoolType,
                                              GenericMapping);
    }

    FileObject = ObjectBody;

    /* An open of the device itself, not of a name inside it, carries the device's security */
    if ((FileObject->FileName.Length == 0 && FileObject->RelatedFileObject == NULL) ||
        (FileObject->Flags & FO_DIRECT_DEVICE_OPEN))
    {
        ASSERT(FileObject->DeviceObject != NULL);

        if (OperationCode == QuerySecurityDescriptor)
        {
            return IopQueryDeviceSecurityDescriptor(FileObject->DeviceObject,
                                                    SecurityInformation,
                                                    SecurityDescriptor,
                                                    BufferLength);
        }

        return IopSetDeviceSecurityDescriptor(FileObject->DeviceObject,
                                              SecurityInformation,
                                              SecurityDescriptor,
                                              BufferLength,
                                              PoolType,
                                              GenericMapping);
    }

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL) return STATUS_INVALID_DEVICE_REQUEST;

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_API;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    ObReferenceObject(FileObject);

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->FileObject = FileObject;
    StackPtr->DeviceObject = DeviceObject;

    if (OperationCode == QuerySecurityDescriptor)
    {
        StackPtr->MajorFunction = IRP_MJ_QUERY_SECURITY;
        StackPtr->Parameters.QuerySecurity.SecurityInformation =
            *SecurityInformation;
        StackPtr->Parameters.QuerySecurity.Length = *BufferLength;
        Irp->UserBuffer = SecurityDescriptor;
    }
    else
    {
        StackPtr->MajorFunction = IRP_MJ_SET_SECURITY;
        StackPtr->Parameters.SetSecurity.SecurityInformation =
            *SecurityInformation;
        StackPtr->Parameters.SetSecurity.SecurityDescriptor =
            SecurityDescriptor;
    }

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    if (Status == STATUS_INVALID_DEVICE_REQUEST)
    {
        UnsupportedSecurity = TRUE;
        if (OperationCode == QuerySecurityDescriptor)
        {
            Status = IopQueryUnsupportedFileSecurityDescriptor(SecurityInformation,
                                                               SecurityDescriptor,
                                                               BufferLength);
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
    }

    if (OperationCode == QuerySecurityDescriptor && !UnsupportedSecurity)
    {
        if (Status == STATUS_BUFFER_OVERFLOW ||
            Status == STATUS_BUFFER_TOO_SMALL)
        {
            *BufferLength = (ULONG)IoStatusBlock.Information;
            /* A file system reports a short buffer as an overflow; a security method reports it as too small */
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else if (NT_SUCCESS(Status))
        {
            *BufferLength = (ULONG)IoStatusBlock.Information;
        }
    }

    return Status;
}

NTSTATUS
IopSetDeviceSecurityDescriptor(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PULONG BufferLength,
    _In_ POOL_TYPE PoolType,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    PEXTENDED_DEVOBJ_EXTENSION Extension;
    PSECURITY_DESCRIPTOR Descriptor;
    PSECURITY_DESCRIPTOR Held;
    NTSTATUS Status;

    PAGED_CODE();

    Extension = IoGetDevObjExtension(DeviceObject);

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&IopSecurityResource, TRUE);

    Held = DeviceObject->SecurityDescriptor;
    Descriptor = Held;

    Status = SeSetSecurityDescriptorInfo(DeviceObject,
                                         SecurityInformation,
                                         SecurityDescriptor,
                                         &Descriptor,
                                         PoolType,
                                         GenericMapping);
    if (NT_SUCCESS(Status))
    {
        DeviceObject->SecurityDescriptor = Descriptor;
        InterlockedAnd((PLONG)&Extension->ExtensionFlags, ~DOE_DEFAULT_SD_PRESENT);
        SeDeassignSecurity(&Held);
    }

    ExReleaseResourceLite(&IopSecurityResource);
    KeLeaveCriticalRegion();

    UNREFERENCED_PARAMETER(BufferLength);

    return Status;
}

NTSTATUS
NTAPI
IopSetDeviceSecurityDescriptors(
    IN PDEVICE_OBJECT UpperDeviceObject,
    IN PDEVICE_OBJECT PhysicalDeviceObject,
    IN PSECURITY_INFORMATION SecurityInformation,
    IN PSECURITY_DESCRIPTOR SecurityDescriptor,
    IN POOL_TYPE PoolType,
    IN PGENERIC_MAPPING GenericMapping)
{
    PDEVICE_OBJECT Current = UpperDeviceObject;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG BufferLength = 0;

    PAGED_CODE();

    while (Current != NULL)
    {
        Status = IopSetDeviceSecurityDescriptor(Current,
                                                SecurityInformation,
                                                SecurityDescriptor,
                                                &BufferLength,
                                                PoolType,
                                                GenericMapping);
        if (!NT_SUCCESS(Status)) return Status;

        if (Current == PhysicalDeviceObject) break;

        Current = IoGetDevObjExtension(Current)->AttachedTo;
    }

    return Status;
}

/* STREAM FILE OBJECTS ********************************************************/

static
PFILE_OBJECT
IopCreateStreamFileObject(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Lite,
    _Out_opt_ PHANDLE FileObjectHandle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PFILE_OBJECT CreatedFileObject;
    PDEVICE_OBJECT Target;
    NTSTATUS Status;
    HANDLE Handle;
    KIRQL OldIrql;

    PAGED_CODE();

    if (FileObject != NULL)
    {
        Target = FileObject->DeviceObject;
    }
    else
    {
        Target = DeviceObject;
    }

    if (Target == NULL) return NULL;

    InitializeObjectAttributes(&ObjectAttributes,
                               NULL,
                               OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ObCreateObject(KernelMode,
                            IoFileObjectType,
                            &ObjectAttributes,
                            KernelMode,
                            NULL,
                            sizeof(FILE_OBJECT),
                            0,
                            0,
                            (PVOID *)&CreatedFileObject);
    if (!NT_SUCCESS(Status)) return NULL;

    RtlZeroMemory(CreatedFileObject, sizeof(FILE_OBJECT));

    CreatedFileObject->Type = IO_TYPE_FILE;
    CreatedFileObject->Size = sizeof(FILE_OBJECT);
    CreatedFileObject->DeviceObject = Target;
    CreatedFileObject->Flags = FO_STREAM_FILE;

    /* A stream file counts on its device even during a removal, and deleting it gives the count back on any path */
    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    Target->ReferenceCount++;
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    if (FileObject != NULL)
    {
        CreatedFileObject->Vpb = FileObject->Vpb;
        CreatedFileObject->RelatedFileObject = FileObject;
    }
    else if (Target->Vpb != NULL)
    {
        CreatedFileObject->Vpb = Target->Vpb;
    }

    KeInitializeEvent(&CreatedFileObject->Lock, SynchronizationEvent, FALSE);
    KeInitializeEvent(&CreatedFileObject->Event, NotificationEvent, FALSE);
    KeInitializeSpinLock(&CreatedFileObject->IrpListLock);
    InitializeListHead(&CreatedFileObject->IrpList);

    if (CreatedFileObject->Vpb != NULL)
    {
        InterlockedIncrement((PLONG)&CreatedFileObject->Vpb->ReferenceCount);
    }

    if (!Lite)
    {
        Status = ObInsertObject(CreatedFileObject,
                                NULL,
                                FILE_READ_DATA,
                                1,
                                (PVOID *)&CreatedFileObject,
                                (FileObjectHandle != NULL) ? &Handle : NULL);
        if (!NT_SUCCESS(Status)) return NULL;

        if (FileObjectHandle != NULL) *FileObjectHandle = Handle;
    }

    InterlockedOr((PLONG)&CreatedFileObject->Flags, FO_HANDLE_CREATED);

    return CreatedFileObject;
}

PFILE_OBJECT
NTAPI
IoCreateStreamFileObject(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    return IopCreateStreamFileObject(FileObject, DeviceObject, FALSE, NULL);
}

PFILE_OBJECT
NTAPI
IoCreateStreamFileObjectEx(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _Out_opt_ PHANDLE FileObjectHandle)
{
    return IopCreateStreamFileObject(FileObject,
                                     DeviceObject,
                                     FALSE,
                                     FileObjectHandle);
}

PFILE_OBJECT
NTAPI
IoCreateStreamFileObjectLite(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    return IopCreateStreamFileObject(FileObject, DeviceObject, TRUE, NULL);
}

/* FILE OBJECT ATTRIBUTES *****************************************************/

NTSTATUS
NTAPI
IoSetFileOrigin(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Remote)
{
    BOOLEAN AlreadyRemote = (FileObject->Flags & FO_REMOTE_ORIGIN) != 0;

    /* Asking for the state it is already in is the caller losing track of it */
    if ((Remote != FALSE) == (AlreadyRemote != FALSE))
    {
        return STATUS_INVALID_PARAMETER_MIX;
    }

    if (Remote)
    {
        InterlockedOr((PLONG)&FileObject->Flags, FO_REMOTE_ORIGIN);
    }
    else
    {
        InterlockedAnd((PLONG)&FileObject->Flags, ~FO_REMOTE_ORIGIN);
    }

    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
IoIsFileOriginRemote(
    _In_ PFILE_OBJECT FileObject)
{
    return (FileObject->Flags & FO_REMOTE_ORIGIN) != 0;
}

PGENERIC_MAPPING
NTAPI
IoGetFileObjectGenericMapping(VOID)
{
    return &IopFileMapping;
}

BOOLEAN
NTAPI
IoIsOperationSynchronous(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject;

    if (Irp->Flags & IRP_PAGING_IO)
    {
        return (Irp->Flags & IRP_SYNCHRONOUS_PAGING_IO) != 0;
    }

    if (Irp->Flags & IRP_SYNCHRONOUS_API) return TRUE;

    FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    if (FileObject == NULL) return FALSE;

    return (FileObject->Flags & FO_SYNCHRONOUS_IO) != 0;
}

NTSTATUS
NTAPI
IoCheckDesiredAccess(
    _Inout_ PACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK GrantedAccess)
{
    PAGED_CODE();

    RtlMapGenericMask(DesiredAccess, &IopFileMapping);

    if ((*DesiredAccess & ~GrantedAccess) != 0) return STATUS_ACCESS_DENIED;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoComputeDesiredAccessFileObject(
    IN PFILE_OBJECT FileObject,
    IN PACCESS_MASK DesiredAccess)
{
    *DesiredAccess = 0;

    if (FileObject->ReadAccess) *DesiredAccess |= FILE_READ_DATA;
    if (FileObject->WriteAccess) *DesiredAccess |= FILE_WRITE_DATA;
    if (FileObject->DeleteAccess) *DesiredAccess |= DELETE;

    if (*DesiredAccess == 0) return STATUS_INVALID_PARAMETER;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoReplaceFileObjectName(
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(FileNameLength) PWSTR NewFileName,
    _In_ USHORT FileNameLength)
{
    UNICODE_STRING NewName;
    PWSTR Buffer;

    PAGED_CODE();

    if (FileNameLength <= FileObject->FileName.MaximumLength)
    {
        RtlCopyMemory(FileObject->FileName.Buffer, NewFileName, FileNameLength);
        FileObject->FileName.Length = FileNameLength;
        return STATUS_SUCCESS;
    }

    Buffer = ExAllocatePoolUninitialized(PagedPool,
                                         FileNameLength,
                                         TAG_IO_NAME);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, NewFileName, FileNameLength);

    NewName.Buffer = Buffer;
    NewName.Length = FileNameLength;
    NewName.MaximumLength = FileNameLength;

    if (FileObject->FileName.Buffer != NULL)
    {
        ExFreePool(FileObject->FileName.Buffer);
    }

    FileObject->FileName = NewName;

    return STATUS_SUCCESS;
}

PVOID
NTAPI
IoGetFileObjectFilterContext(
    IN PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension;

    if (!(FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION)) return NULL;

    Extension = FileObject->FileObjectExtension;
    if (Extension == NULL) return NULL;

    return Extension->FilterContext;
}

NTSTATUS
NTAPI
IoChangeFileObjectFilterContext(
    IN PFILE_OBJECT FileObject,
    IN PVOID FilterContext,
    IN BOOLEAN Define)
{
    PFILE_OBJECT_EXTENSION Extension;

    if (!(FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Extension = FileObject->FileObjectExtension;
    if (Extension == NULL) return STATUS_INVALID_PARAMETER;

    if (Define)
    {
        if (InterlockedCompareExchangePointer(&Extension->FilterContext,
                                              FilterContext,
                                              NULL) != NULL)
        {
            return STATUS_ALREADY_COMMITTED;
        }

        return STATUS_SUCCESS;
    }

    if (InterlockedCompareExchangePointer(&Extension->FilterContext,
                                          NULL,
                                          FilterContext) != FilterContext)
    {
        return STATUS_NOT_FOUND;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopAcquireFileObjectLock(
    _In_ PFILE_OBJECT FileObject,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ BOOLEAN Alertable,
    _Out_ PBOOLEAN LockFailed)
{
    NTSTATUS Status;

    PAGED_CODE();

    ObReferenceObject(FileObject);
    InterlockedIncrement((PLONG)&FileObject->Waiters);

    while (TRUE)
    {
        if (InterlockedExchange((PLONG)&FileObject->Busy, TRUE) == FALSE)
        {
            InterlockedDecrement((PLONG)&FileObject->Waiters);
            *LockFailed = FALSE;
            return STATUS_SUCCESS;
        }

        Status = KeWaitForSingleObject(&FileObject->Lock,
                                       Executive,
                                       AccessMode,
                                       Alertable,
                                       NULL);
        if (Status == STATUS_SUCCESS) continue;

        InterlockedDecrement((PLONG)&FileObject->Waiters);
        ObDereferenceObject(FileObject);

        *LockFailed = TRUE;
        return Status;
    }
}

BOOLEAN
NTAPI
IoFastQueryNetworkAttributes(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG OpenOptions,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _Out_ PFILE_NETWORK_OPEN_INFORMATION Buffer)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopQueryAttributesFile(ObjectAttributes,
                                    FileNetworkOpenInformation,
                                    sizeof(FILE_NETWORK_OPEN_INFORMATION),
                                    Buffer,
                                    KernelMode,
                                    NULL);

    IoStatus->Status = Status;
    IoStatus->Information = NT_SUCCESS(Status)
                                ? sizeof(FILE_NETWORK_OPEN_INFORMATION)
                                : 0;

    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(OpenOptions);

    return NT_SUCCESS(Status);
}

BOOLEAN
NTAPI
IoIsValidNameGraftingBuffer(
    _In_ PIRP Irp,
    _In_ PREPARSE_DATA_BUFFER ReparseBuffer)
{
    USHORT SubstituteNameOffset;
    USHORT SubstituteNameLength;
    USHORT PrintNameOffset;
    USHORT PrintNameLength;
    USHORT PathBufferLength;

    UNREFERENCED_PARAMETER(Irp);

    if (ReparseBuffer == NULL) return FALSE;
    if (ReparseBuffer->ReparseTag != IO_REPARSE_TAG_MOUNT_POINT &&
        ReparseBuffer->ReparseTag != IO_REPARSE_TAG_SYMLINK)
    {
        return FALSE;
    }

    if (ReparseBuffer->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT)
    {
        SubstituteNameOffset =
            ReparseBuffer->MountPointReparseBuffer.SubstituteNameOffset;
        SubstituteNameLength =
            ReparseBuffer->MountPointReparseBuffer.SubstituteNameLength;
        PrintNameOffset = ReparseBuffer->MountPointReparseBuffer.PrintNameOffset;
        PrintNameLength = ReparseBuffer->MountPointReparseBuffer.PrintNameLength;
        PathBufferLength = (USHORT)(ReparseBuffer->ReparseDataLength -
                                    REPARSE_DATA_BUFFER_HEADER_SIZE);
    }
    else
    {
        SubstituteNameOffset =
            ReparseBuffer->SymbolicLinkReparseBuffer.SubstituteNameOffset;
        SubstituteNameLength =
            ReparseBuffer->SymbolicLinkReparseBuffer.SubstituteNameLength;
        PrintNameOffset =
            ReparseBuffer->SymbolicLinkReparseBuffer.PrintNameOffset;
        PrintNameLength =
            ReparseBuffer->SymbolicLinkReparseBuffer.PrintNameLength;
        PathBufferLength = (USHORT)(ReparseBuffer->ReparseDataLength -
                                    REPARSE_DATA_BUFFER_HEADER_SIZE);
    }

    if ((SubstituteNameLength % sizeof(WCHAR)) != 0) return FALSE;
    if ((PrintNameLength % sizeof(WCHAR)) != 0) return FALSE;
    if (SubstituteNameOffset > PathBufferLength) return FALSE;
    if (SubstituteNameLength > PathBufferLength - SubstituteNameOffset)
    {
        return FALSE;
    }
    if (PrintNameOffset > PathBufferLength) return FALSE;
    if (PrintNameLength > PathBufferLength - PrintNameOffset) return FALSE;

    return TRUE;
}

static
PFILE_OBJECT_EXTENSION
IopFileObjectExtension(
    _In_ PFILE_OBJECT FileObject)
{
    if (!(FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION))
        return NULL;
    return FileObject->FileObjectExtension;
}

NTSTATUS
NTAPI
IoSetFileObjectIgnoreSharing(
    _In_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension;
    NTSTATUS Status;

    if (FileObject == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = IopAllocateFileObjectExtension(FileObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = IopFileObjectExtension(FileObject);
    ASSERT(Extension != NULL);
    InterlockedOr((PLONG)&Extension->FoExtFlags, IOP_FILE_OBJECT_EXT_IGNORE_SHARING);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
IoIsFileObjectIgnoringSharing(
    _In_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension = IopFileObjectExtension(FileObject);

    return Extension != NULL && (Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_IGNORE_SHARING) != 0;
}

NTSTATUS
NTAPI
IoSetShadowFileInformation(
    _In_ PFILE_OBJECT FileObject,
    _In_ PFILE_OBJECT BackingFileObject,
    _In_ PVOID BackingFltInstance)
{
    PFILE_OBJECT_EXTENSION Extension;
    NTSTATUS Status;

    ASSERT(FileObject != NULL);
    Status = IopAllocateFileObjectExtension(FileObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = IopFileObjectExtension(FileObject);
    ASSERT(Extension != NULL);
    Extension->ShadowFile.BackingFileObject = BackingFileObject;
    Extension->ShadowFile.BackingFltInstance = BackingFltInstance;
    InterlockedOr((PLONG)&Extension->FoExtFlags, IOP_FILE_OBJECT_EXT_SHADOW_FILE);
    return STATUS_SUCCESS;
}

PIO_FOEXT_SHADOW_FILE
NTAPI
IoGetShadowFileInformation(
    _In_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension = IopFileObjectExtension(FileObject);

    if (Extension == NULL || !(Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_SHADOW_FILE))
        return NULL;
    return &Extension->ShadowFile;
}

POPLOCK_KEY_ECP_CONTEXT
NTAPI
IoGetOplockKeyContext(
    _In_ PFILE_OBJECT FileObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    /* TODO: the oplock key extra create parameter is not kept with the file object */
    return NULL;
}

POPLOCK_KEY_CONTEXT
NTAPI
IoGetOplockKeyContextEx(
    _In_ PFILE_OBJECT FileObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    return NULL;
}

PEPROCESS
NTAPI
IoGetInitiatorProcess(
    _In_ PFILE_OBJECT FileObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    /* TODO: creates issued on behalf of another process do not record that process */
    return NULL;
}

BOOLEAN
NTAPI
IoCheckFileObjectOpenedAsCopySource(
    _In_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension = IopFileObjectExtension(FileObject);

    return Extension != NULL && (Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_COPY_SOURCE) != 0;
}

BOOLEAN
NTAPI
IoCheckFileObjectOpenedAsCopyDestination(
    _In_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT_EXTENSION Extension = IopFileObjectExtension(FileObject);

    return Extension != NULL && (Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_COPY_DEST) != 0;
}

NTSTATUS
NTAPI
IoIncrementKeepAliveCount(
    _Inout_ PFILE_OBJECT FileObject,
    _Inout_ PEPROCESS Process)
{
    if (FileObject == NULL || Process == NULL)
        return STATUS_INVALID_PARAMETER;
    /* TODO: suspended packaged processes are not kept running while the count is held */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoDecrementKeepAliveCount(
    _Inout_ PFILE_OBJECT FileObject,
    _Inout_ PEPROCESS Process)
{
    if (FileObject == NULL || Process == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCreateStreamFileObjectEx2(
    _In_ PIO_CREATE_STREAM_FILE_OPTIONS CreateOptions,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _Out_ PFILE_OBJECT *StreamFileObject,
    _Out_opt_ PHANDLE FileHandle)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PFILE_OBJECT Stream = NULL;
    PDEVICE_OBJECT Target;

    PAGED_CODE();

    if (StreamFileObject == NULL)
        return STATUS_INVALID_PARAMETER;
    *StreamFileObject = NULL;
    if (CreateOptions == NULL || CreateOptions->Size < sizeof(IO_CREATE_STREAM_FILE_OPTIONS) ||
        (CreateOptions->Flags & ~(IO_CREATE_STREAM_FILE_RAISE_ON_ERROR | IO_CREATE_STREAM_FILE_LITE)) ||
        ((CreateOptions->Flags & IO_CREATE_STREAM_FILE_LITE) && FileHandle != NULL))
        return STATUS_INVALID_PARAMETER;

    Target = CreateOptions->TargetDeviceObject != NULL ? CreateOptions->TargetDeviceObject : DeviceObject;

    if (CreateOptions->Flags & IO_CREATE_STREAM_FILE_RAISE_ON_ERROR)
    {
        Stream = (CreateOptions->Flags & IO_CREATE_STREAM_FILE_LITE) ?
                 IoCreateStreamFileObjectLite(FileObject, Target) :
                 IoCreateStreamFileObjectEx(FileObject, Target, FileHandle);
    }
    else
    {
        _SEH2_TRY
        {
            Stream = (CreateOptions->Flags & IO_CREATE_STREAM_FILE_LITE) ?
                     IoCreateStreamFileObjectLite(FileObject, Target) :
                     IoCreateStreamFileObjectEx(FileObject, Target, FileHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    if (NT_SUCCESS(Status))
        *StreamFileObject = Stream;
    return Status;
}
