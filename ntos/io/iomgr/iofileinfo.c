/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Asking a file or a volume what it is and telling it what to be
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

UCHAR IopQueryOperationLength[FileMaximumInformation] =
{
    [FileBasicInformation] = sizeof(FILE_BASIC_INFORMATION),
    [FileStandardInformation] = sizeof(FILE_STANDARD_INFORMATION),
    [FileInternalInformation] = sizeof(FILE_INTERNAL_INFORMATION),
    [FileEaInformation] = sizeof(FILE_EA_INFORMATION),
    [FileAccessInformation] = sizeof(FILE_ACCESS_INFORMATION),
    [FileNameInformation] = sizeof(FILE_NAME_INFORMATION),
    [FilePositionInformation] = sizeof(FILE_POSITION_INFORMATION),
    [FileModeInformation] = sizeof(FILE_MODE_INFORMATION),
    [FileAlignmentInformation] = sizeof(FILE_ALIGNMENT_INFORMATION),
    [FileAllInformation] =
        FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation.FileName),
    [FileAlternateNameInformation] = sizeof(FILE_NAME_INFORMATION),
    [FileStreamInformation] = sizeof(FILE_STREAM_INFORMATION),
    [FilePipeInformation] = sizeof(FILE_PIPE_INFORMATION),
    [FilePipeLocalInformation] = sizeof(FILE_PIPE_LOCAL_INFORMATION),
    [FilePipeRemoteInformation] = sizeof(FILE_PIPE_REMOTE_INFORMATION),
    [FileMailslotQueryInformation] = sizeof(FILE_MAILSLOT_QUERY_INFORMATION),
    [FileCompressionInformation] = sizeof(FILE_COMPRESSION_INFORMATION),
    [FileObjectIdInformation] = sizeof(FILE_OBJECTID_INFORMATION),
    [FileQuotaInformation] = sizeof(FILE_QUOTA_INFORMATION),
    [FileReparsePointInformation] = sizeof(FILE_REPARSE_POINT_INFORMATION),
    [FileNetworkOpenInformation] = sizeof(FILE_NETWORK_OPEN_INFORMATION),
    [FileAttributeTagInformation] = sizeof(FILE_ATTRIBUTE_TAG_INFORMATION),
    [FileIoCompletionNotificationInformation] =
        sizeof(FILE_IO_COMPLETION_NOTIFICATION_INFORMATION),
    [FileIoPriorityHintInformation] =
        sizeof(FILE_IO_PRIORITY_HINT_INFORMATION),
    [FileSfioReserveInformation] = sizeof(FILE_SFIO_RESERVE_INFORMATION),
    [FileSfioVolumeInformation] = sizeof(FILE_SFIO_VOLUME_INFORMATION),
    [FileHardLinkInformation] = sizeof(FILE_LINKS_INFORMATION),
    [FileProcessIdsUsingFileInformation] =
        sizeof(FILE_PROCESS_IDS_USING_FILE_INFORMATION),
    [FileNormalizedNameInformation] = sizeof(FILE_NAME_INFORMATION),
    [FileNumaNodeInformation] = sizeof(FILE_NUMA_NODE_INFORMATION),
    [FileRemoteProtocolInformation] = sizeof(FILE_REMOTE_PROTOCOL_INFORMATION),
    [FileIdInformation] = sizeof(FILE_ID_INFORMATION),
    [FileStatInformation] = sizeof(FILE_STAT_INFORMATION),
    [FileStatLxInformation] = sizeof(FILE_STAT_LX_INFORMATION),
    [FileCaseSensitiveInformation] = sizeof(FILE_CASE_SENSITIVE_INFORMATION)
};

UCHAR IopSetOperationLength[FileMaximumInformation] =
{
    [FileBasicInformation] = sizeof(FILE_BASIC_INFORMATION),
    [FileRenameInformation] = sizeof(FILE_RENAME_INFORMATION),
    [FileLinkInformation] = sizeof(FILE_LINK_INFORMATION),
    [FileDispositionInformation] = sizeof(FILE_DISPOSITION_INFORMATION),
    [FilePositionInformation] = sizeof(FILE_POSITION_INFORMATION),
    [FileModeInformation] = sizeof(FILE_MODE_INFORMATION),
    [FileAllocationInformation] = sizeof(FILE_ALLOCATION_INFORMATION),
    [FileEndOfFileInformation] = sizeof(FILE_END_OF_FILE_INFORMATION),
    [FilePipeInformation] = sizeof(FILE_PIPE_INFORMATION),
    [FileMailslotSetInformation] = sizeof(FILE_MAILSLOT_SET_INFORMATION),
    [FileObjectIdInformation] = sizeof(FILE_OBJECTID_INFORMATION),
    [FileCompletionInformation] = sizeof(FILE_COMPLETION_INFORMATION),
    [FileMoveClusterInformation] = sizeof(FILE_MOVE_CLUSTER_INFORMATION),
    [FileQuotaInformation] = sizeof(FILE_QUOTA_INFORMATION),
    [FileTrackingInformation] = sizeof(FILE_TRACKING_INFORMATION),
    [FileValidDataLengthInformation] =
        sizeof(FILE_VALID_DATA_LENGTH_INFORMATION),
    [FileShortNameInformation] = sizeof(FILE_NAME_INFORMATION),
    [FileIoCompletionNotificationInformation] =
        sizeof(FILE_IO_COMPLETION_NOTIFICATION_INFORMATION),
    [FileIoStatusBlockRangeInformation] =
        sizeof(FILE_IOSTATUSBLOCK_RANGE_INFORMATION),
    [FileIoPriorityHintInformation] =
        sizeof(FILE_IO_PRIORITY_HINT_INFORMATION),
    [FileSfioReserveInformation] = sizeof(FILE_SFIO_RESERVE_INFORMATION),
    [FileDispositionInformationEx] = sizeof(FILE_DISPOSITION_INFORMATION_EX),
    [FileRenameInformationEx] = sizeof(FILE_RENAME_INFORMATION),
    [FileLinkInformationEx] = sizeof(FILE_LINK_INFORMATION),
    [FileCaseSensitiveInformation] = sizeof(FILE_CASE_SENSITIVE_INFORMATION)
};

/*
 * A class whose buffer is not read as a sequence of ULONGs: the one-byte
 * disposition, and the priority hint the documentation asks to be eight-byte
 * aligned. Every other class takes a ULONG's alignment.
 */
UCHAR IopSetOperationAlignment[FileMaximumInformation] =
{
    [FileDispositionInformation] = TYPE_ALIGNMENT(FILE_DISPOSITION_INFORMATION),
    [FileIoPriorityHintInformation] = sizeof(ULONGLONG)
};

/* A class whose record holds more than ULONGs: the process list is an array of ULONG_PTRs */
UCHAR IopQueryOperationAlignment[FileMaximumInformation] =
{
    [FileProcessIdsUsingFileInformation] =
        TYPE_ALIGNMENT(FILE_PROCESS_IDS_USING_FILE_INFORMATION)
};

ACCESS_MASK IopQueryOperationAccess[FileMaximumInformation] =
{
    [FileBasicInformation] = FILE_READ_ATTRIBUTES,
    [FileFullEaInformation] = FILE_READ_EA,
    [FileAllInformation] = FILE_READ_ATTRIBUTES,
    [FilePipeInformation] = FILE_READ_ATTRIBUTES,
    [FilePipeLocalInformation] = FILE_READ_ATTRIBUTES,
    [FilePipeRemoteInformation] = FILE_READ_ATTRIBUTES,
    [FileNetworkOpenInformation] = FILE_READ_ATTRIBUTES,
    [FileAttributeTagInformation] = FILE_READ_ATTRIBUTES,
    [FileProcessIdsUsingFileInformation] = FILE_READ_ATTRIBUTES,
    [FileStatInformation] = FILE_READ_ATTRIBUTES,
    [FileStatLxInformation] = FILE_READ_ATTRIBUTES | FILE_READ_EA,
    [FileCaseSensitiveInformation] = FILE_READ_ATTRIBUTES,
    [FileSfioReserveInformation] = FILE_READ_DATA
};

ACCESS_MASK IopSetOperationAccess[FileMaximumInformation] =
{
    [FileBasicInformation] = FILE_WRITE_ATTRIBUTES,
    [FileRenameInformation] = DELETE,
    [FileDispositionInformation] = DELETE,
    [FileFullEaInformation] = FILE_WRITE_EA,
    [FileAllocationInformation] = FILE_WRITE_DATA,
    [FileEndOfFileInformation] = FILE_WRITE_DATA,
    [FilePipeInformation] = FILE_WRITE_ATTRIBUTES,
    [FileMailslotSetInformation] = 0,
    [FileMoveClusterInformation] = FILE_WRITE_DATA,
    [FileTrackingInformation] = FILE_WRITE_DATA,
    [FileValidDataLengthInformation] = FILE_WRITE_DATA,
    [FileShortNameInformation] = DELETE,
    [FileIoStatusBlockRangeInformation] = FILE_READ_ATTRIBUTES,
    [FileDispositionInformationEx] = DELETE,
    [FileRenameInformationEx] = DELETE,
    [FileCaseSensitiveInformation] = FILE_WRITE_ATTRIBUTES
};

C_ASSERT(sizeof(FILE_FS_FULL_SIZE_INFORMATION_EX) == 96);
C_ASSERT(FIELD_OFFSET(FILE_FS_FULL_SIZE_INFORMATION_EX, SectorsPerAllocationUnit) == 88);

UCHAR IopQueryFsOperationLength[FileFsMaximumInformation] =
{
    [FileFsVolumeInformation] = sizeof(FILE_FS_VOLUME_INFORMATION),
    [FileFsSizeInformation] = sizeof(FILE_FS_SIZE_INFORMATION),
    [FileFsDeviceInformation] = sizeof(FILE_FS_DEVICE_INFORMATION),
    [FileFsAttributeInformation] = sizeof(FILE_FS_ATTRIBUTE_INFORMATION),
    [FileFsControlInformation] = sizeof(FILE_FS_CONTROL_INFORMATION),
    [FileFsFullSizeInformation] = sizeof(FILE_FS_FULL_SIZE_INFORMATION),
    [FileFsObjectIdInformation] = sizeof(FILE_FS_OBJECTID_INFORMATION),
    [FileFsDriverPathInformation] = sizeof(FILE_FS_DRIVER_PATH_INFORMATION),
    [FileFsVolumeFlagsInformation] = 0xFF,
    [FileFsSectorSizeInformation] = sizeof(FILE_FS_SECTOR_SIZE_INFORMATION),
    [FileFsFullSizeInformationEx] = sizeof(FILE_FS_FULL_SIZE_INFORMATION_EX)
};

UCHAR IopSetFsOperationLength[FileFsMaximumInformation] =
{
    [FileFsLabelInformation] = sizeof(FILE_FS_LABEL_INFORMATION),
    [FileFsControlInformation] = sizeof(FILE_FS_CONTROL_INFORMATION),
    [FileFsObjectIdInformation] = sizeof(FILE_FS_OBJECTID_INFORMATION),
    [FileFsVolumeFlagsInformation] = 0xFF
};

ULONG IopQueryFsOperationAccess[FileFsMaximumInformation] =
{
    [FileFsControlInformation] = FILE_READ_DATA,
    [FileFsVolumeFlagsInformation] = 0xFFFFFFFF
};

ULONG IopSetFsOperationAccess[FileFsMaximumInformation] =
{
    [FileFsLabelInformation] = FILE_WRITE_DATA,
    [FileFsControlInformation] = FILE_WRITE_DATA,
    [FileFsObjectIdInformation] = FILE_WRITE_DATA,
    [FileFsVolumeFlagsInformation] = 0xFFFFFFFF
};

/* PRIVATE FUNCTIONS **********************************************************/

static
NTSTATUS
IopSetIoStatusBlockRange(
    _In_ PFILE_OBJECT FileObject,
    _In_ PFILE_IOSTATUSBLOCK_RANGE_INFORMATION Range,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PFILE_OBJECT_EXTENSION Extension;
    PEPROCESS Process;
    NTSTATUS Status;
    PMDL Mdl;

    if (!SeSinglePrivilegeCheck(SeLockMemoryPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (Range->Length == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = IopAllocateFileObjectExtension(FileObject);
    if (!NT_SUCCESS(Status)) return Status;

    Extension = FileObject->FileObjectExtension;
    if (Extension->IoStatusBlockRange != NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Mdl = IoAllocateMdl(Range->IoStatusBlockRange, Range->Length, FALSE, FALSE, NULL);
    if (Mdl == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, PreviousMode, IoWriteAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }

    /* The locked pages are charged to the process, which must outlive them */
    Process = Mdl->Process;
    if (Process != NULL) ObReferenceObject(Process);

    if (InterlockedCompareExchangePointer((PVOID *)&Extension->IoStatusBlockRange,
                                          Mdl,
                                          NULL) != NULL)
    {
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
        if (Process != NULL) ObDereferenceObject(Process);
        return STATUS_INVALID_PARAMETER;
    }

    /* TODO: completion does not yet write status blocks inside the locked range directly */
    return STATUS_SUCCESS;
}

typedef struct _IOP_FILE_USER_SEARCH
{
    PFILE_OBJECT FileObject;
    BOOLEAN Found;
} IOP_FILE_USER_SEARCH, *PIOP_FILE_USER_SEARCH;

/*
 * Tells whether a handle names another open of the stream the search is about.
 * The entry arrives locked, so the file object it names stays alive while it is
 * compared.
 */
static
BOOLEAN
IopIsOtherOpenOfFile(
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry,
    _In_ PIOP_FILE_USER_SEARCH Search)
{
    POBJECT_HEADER Header;
    PFILE_OBJECT Other;

    ASSERT(Search != NULL);
    ASSERT(Search->FileObject != NULL);

    Header = ObpGetHandleObject(HandleTableEntry);
    ASSERT(Header != NULL);

    if (ObpGetObjectTypeFromHeader(Header) != IoFileObjectType) return FALSE;

    Other = (PFILE_OBJECT)&Header->Body;
    if (Other == Search->FileObject) return FALSE;
    if (Other->DeviceObject != Search->FileObject->DeviceObject) return FALSE;
    return Other->FsContext == Search->FileObject->FsContext;
}

static
BOOLEAN
NTAPI
IopFindOtherOpenOfFile(
    _In_ PHANDLE_TABLE HandleTable,
    _Inout_ PHANDLE_TABLE_ENTRY HandleTableEntry,
    _In_ HANDLE Handle,
    _In_opt_ PVOID Context)
{
    PIOP_FILE_USER_SEARCH Search = Context;

    UNREFERENCED_PARAMETER(Handle);

    Search->Found = IopIsOtherOpenOfFile(HandleTableEntry, Search);
    ExUnlockHandleTableEntry(HandleTable, HandleTableEntry);
    return Search->Found;
}

/*
 * Lists the processes holding a handle to another open of the stream the file
 * object is open on, in the order the processes were created. The open asked
 * about is not one of them, so a process is listed for the handles that reach
 * the stream some other way.
 */
static
NTSTATUS
IopQueryProcessIdsUsingFile(
    _In_ PFILE_OBJECT FileObject,
    _Out_writes_bytes_(Length) PFILE_PROCESS_IDS_USING_FILE_INFORMATION Information,
    _In_ ULONG Length,
    _Out_ PULONG ReturnedLength)
{
    IOP_FILE_USER_SEARCH Search;
    PHANDLE_TABLE HandleTable;
    PEPROCESS Process;
    PULONG_PTR List = NULL;
    PULONG_PTR Grown;
    ULONG Capacity = 0;
    ULONG Count = 0;
    ULONG Needed;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    ASSERT(Length >= sizeof(FILE_PROCESS_IDS_USING_FILE_INFORMATION));

    Search.FileObject = FileObject;

    for (Process = PsGetNextProcess(NULL); Process != NULL; Process = PsGetNextProcess(Process))
    {
        HandleTable = ObReferenceProcessHandleTable(Process);
        if (HandleTable == NULL) continue;

        Search.Found = FALSE;
        ExEnumHandleTable(HandleTable, IopFindOtherOpenOfFile, &Search, NULL);
        ObDereferenceProcessHandleTable(Process);

        if (!Search.Found) continue;

        if (Count == Capacity)
        {
            Capacity = (Capacity == 0) ? 16 : (Capacity * 2);
            Grown = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(ULONG_PTR), TAG_IO);
            if (Grown == NULL)
            {
                ObDereferenceObject(Process);
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            if (List != NULL)
            {
                RtlCopyMemory(Grown, List, Count * sizeof(ULONG_PTR));
                ExFreePoolWithTag(List, TAG_IO);
            }
            List = Grown;
        }

        ASSERT(Count < Capacity);
        List[Count++] = (ULONG_PTR)Process->UniqueProcessId;
    }

    if (NT_SUCCESS(Status))
    {
        Needed = FIELD_OFFSET(FILE_PROCESS_IDS_USING_FILE_INFORMATION, ProcessIdList) +
                 Count * sizeof(ULONG_PTR);
        *ReturnedLength = Needed;

        if (Length < Needed)
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
        }
        else
        {
            _SEH2_TRY
            {
                Information->NumberOfProcessIdsInList = Count;
                if (Count != 0)
                {
                    RtlCopyMemory(Information->ProcessIdList, List, Count * sizeof(ULONG_PTR));
                }
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }

    if (List != NULL) ExFreePoolWithTag(List, TAG_IO);

    return Status;
}

static
NTSTATUS
IopWriteAnswerUlong(
    _Out_ PULONG Buffer,
    _In_ ULONG Value)
{
    _SEH2_TRY
    {
        *Buffer = Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

static
NTSTATUS
IopAnswerFromFileObject(
    _In_ PFILE_OBJECT FileObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ACCESS_MASK GrantedAccess,
    _Out_ PVOID Buffer,
    _Out_ PULONG ReturnedLength,
    _Out_ PBOOLEAN Answered)
{
    *Answered = TRUE;

    switch (FileInformationClass)
    {
        case FileAccessInformation:
        {
            PFILE_ACCESS_INFORMATION Info = Buffer;

            C_ASSERT(sizeof(*Info) == sizeof(ULONG));
            *ReturnedLength = sizeof(*Info);
            return IopWriteAnswerUlong((PULONG)&Info->AccessFlags, GrantedAccess);
        }

        case FileModeInformation:
        {
            PFILE_MODE_INFORMATION Info = Buffer;
            ULONG Mode = 0;

            if (FileObject->Flags & FO_WRITE_THROUGH)
            {
                Mode |= FILE_WRITE_THROUGH;
            }
            if (FileObject->Flags & FO_SEQUENTIAL_ONLY)
            {
                Mode |= FILE_SEQUENTIAL_ONLY;
            }
            if (FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING)
            {
                Mode |= FILE_NO_INTERMEDIATE_BUFFERING;
            }
            if (FileObject->Flags & FO_SYNCHRONOUS_IO)
            {
                Mode |= (FileObject->Flags & FO_ALERTABLE_IO)
                            ? FILE_SYNCHRONOUS_IO_ALERT
                            : FILE_SYNCHRONOUS_IO_NONALERT;
            }

            C_ASSERT(sizeof(*Info) == sizeof(ULONG));
            *ReturnedLength = sizeof(*Info);
            return IopWriteAnswerUlong(&Info->Mode, Mode);
        }

        case FileAlignmentInformation:
        {
            PFILE_ALIGNMENT_INFORMATION Info = Buffer;

            C_ASSERT(sizeof(*Info) == sizeof(ULONG));
            *ReturnedLength = sizeof(*Info);
            return IopWriteAnswerUlong(&Info->AlignmentRequirement, DeviceObject->AlignmentRequirement);
        }

        case FileNumaNodeInformation:
        {
            PFILE_NUMA_NODE_INFORMATION Info = Buffer;
            PDEVICE_OBJECT Base;
            NTSTATUS Status = STATUS_NO_SUCH_DEVICE;
            USHORT Node = 0;

            /* The node is that of the device the file lives on; a device outside the PnP tree has none */
            Base = IoGetDeviceAttachmentBaseRef(FileObject->DeviceObject);
            if (IopGetDeviceNode(Base) != NULL && NT_SUCCESS(IoGetDeviceNumaNode(Base, &Node)))
                Status = STATUS_SUCCESS;
            ObDereferenceObject(Base);

            if (!NT_SUCCESS(Status)) return Status;

            _SEH2_TRY
            {
                Info->NodeNumber = Node;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                _SEH2_YIELD(return _SEH2_GetExceptionCode());
            }
            _SEH2_END;

            *ReturnedLength = sizeof(*Info);
            return STATUS_SUCCESS;
        }

        case FileIoCompletionNotificationInformation:
        {
            PFILE_IO_COMPLETION_NOTIFICATION_INFORMATION Info = Buffer;
            ULONG Flags = 0;

            if (FileObject->Flags & FO_SKIP_COMPLETION_PORT)
            {
                Flags |= FILE_SKIP_COMPLETION_PORT_ON_SUCCESS;
            }
            if (FileObject->Flags & FO_SKIP_SET_EVENT)
            {
                Flags |= FILE_SKIP_SET_EVENT_ON_HANDLE;
            }
            if (FileObject->Flags & FO_SKIP_SET_FAST_IO)
            {
                Flags |= FILE_SKIP_SET_USER_EVENT_ON_FAST_IO;
            }

            C_ASSERT(sizeof(*Info) == sizeof(ULONG));
            *ReturnedLength = sizeof(*Info);
            return IopWriteAnswerUlong(&Info->Flags, Flags);
        }

        default:
            break;
    }

    *Answered = FALSE;
    *ReturnedLength = 0;

    return STATUS_SUCCESS;
}

NTSTATUS
IopQueryDeviceInformation(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG InformationClass,
    _In_ ULONG Length,
    _Out_opt_ PVOID Information,
    _Out_opt_ PULONG ReturnedLength,
    _In_ BOOLEAN File)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    PDEVICE_OBJECT DeviceObject;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL) return STATUS_NO_SUCH_DEVICE;

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Irp->AssociatedIrp.SystemBuffer = Information;
    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_API | IRP_BUFFERED_IO;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    /* Completion releases the packet's reference on the file */
    ObReferenceObject(FileObject);

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->FileObject = FileObject;
    StackPtr->DeviceObject = DeviceObject;

    if (File)
    {
        StackPtr->MajorFunction = IRP_MJ_QUERY_INFORMATION;
        StackPtr->Parameters.QueryFile.Length = Length;
        StackPtr->Parameters.QueryFile.FileInformationClass =
            (FILE_INFORMATION_CLASS)InformationClass;
    }
    else
    {
        StackPtr->MajorFunction = IRP_MJ_QUERY_VOLUME_INFORMATION;
        StackPtr->Parameters.QueryVolume.Length = Length;
        StackPtr->Parameters.QueryVolume.FsInformationClass =
            (FS_INFORMATION_CLASS)InformationClass;
    }

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    if (ReturnedLength != NULL)
    {
        *ReturnedLength = (ULONG)IoStatusBlock.Information;
    }

    return Status;
}

NTSTATUS
NTAPI
IopGetFileInformation(
    IN PFILE_OBJECT FileObject,
    IN ULONG Length,
    IN FILE_INFORMATION_CLASS FileInfoClass,
    OUT PVOID Buffer,
    OUT PULONG ReturnedLength)
{
    return IopQueryDeviceInformation(FileObject,
                                     FileInfoClass,
                                     Length,
                                     Buffer,
                                     ReturnedLength,
                                     TRUE);
}

NTSTATUS
IopGetBasicInformationFile(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFILE_BASIC_INFORMATION BasicInfo)
{
    ULONG ReturnedLength = 0;

    return IopQueryDeviceInformation(FileObject,
                                     FileBasicInformation,
                                     sizeof(FILE_BASIC_INFORMATION),
                                     BasicInfo,
                                     &ReturnedLength,
                                     TRUE);
}

NTSTATUS
IopQueryAttributesFile(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG FileInformationSize,
    _Out_ PVOID FileInformation,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PIO_DRIVER_CREATE_CONTEXT DriverContext)
{
    DUMMY_FILE_OBJECT LocalFileObject;
    OPEN_PACKET OpenPacket;

    PAGED_CODE();

    RtlZeroMemory(&OpenPacket, sizeof(OpenPacket));

    OpenPacket.Type = IO_TYPE_OPEN_PACKET;
    OpenPacket.Size = sizeof(OPEN_PACKET);
    OpenPacket.CreateOptions = FILE_OPEN_REPARSE_POINT;
    OpenPacket.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE |
                             FILE_SHARE_DELETE;
    OpenPacket.Disposition = FILE_OPEN;
    OpenPacket.QueryOnly = TRUE;
    OpenPacket.FullAttributes =
        (FileInformationClass == FileNetworkOpenInformation);
    OpenPacket.LocalFileObject = &LocalFileObject;
    OpenPacket.FileInformationClass = FileInformationClass;
    OpenPacket.FileInformationLength = FileInformationSize;
    OpenPacket.FileInformation = FileInformation;
    OpenPacket.AccessMode = AccessMode;

    if (DriverContext != NULL)
    {
        OpenPacket.DriverCreateContext = *DriverContext;
        if (DriverContext->DeviceObjectHint != NULL)
            OpenPacket.InternalFlags |= IOP_USE_TOP_LEVEL_DEVICE_HINT;
    }

    if (FileInformationClass == FileBasicInformation)
    {
        OpenPacket.BasicInformation = FileInformation;
    }
    else if (FileInformationClass == FileNetworkOpenInformation)
    {
        OpenPacket.NetworkInformation = FileInformation;
    }

    return IopOpenByNameWithoutHandle(ObjectAttributes, FILE_READ_ATTRIBUTES, &OpenPacket);
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
IoCheckQuerySetFileInformation(
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG Length,
    _In_ BOOLEAN SetOperation)
{
    ULONG Required;

    PAGED_CODE();

    if (FileInformationClass >= FileMaximumInformation)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Required = SetOperation ? IopSetOperationLength[FileInformationClass]
                            : IopQueryOperationLength[FileInformationClass];
    if (Required == 0) return STATUS_INVALID_PARAMETER;

    if (Length < Required) return STATUS_INFO_LENGTH_MISMATCH;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCheckQuerySetVolumeInformation(
    _In_ FS_INFORMATION_CLASS FsInformationClass,
    _In_ ULONG Length,
    _In_ BOOLEAN SetOperation)
{
    ULONG Required;

    PAGED_CODE();

    if (FsInformationClass >= FileFsMaximumInformation)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Required = SetOperation ? IopSetFsOperationLength[FsInformationClass]
                            : IopQueryFsOperationLength[FsInformationClass];
    if (Required == 0 || Required == 0xFF) return STATUS_INVALID_PARAMETER;

    if (Length < Required) return STATUS_INFO_LENGTH_MISMATCH;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCheckFunctionAccess(
    _In_ ACCESS_MASK GrantedAccess,
    _In_ UCHAR MajorFunction,
    _In_ UCHAR MinorFunction,
    _In_ ULONG IoControlCode,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    ACCESS_MASK Required = 0;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Argument2);

    switch (MajorFunction)
    {
        case IRP_MJ_READ:
            Required = FILE_READ_DATA;
            break;

        case IRP_MJ_WRITE:
            Required = FILE_WRITE_DATA | FILE_APPEND_DATA;
            break;

        case IRP_MJ_QUERY_INFORMATION:
            if (Argument1 == NULL) return STATUS_SUCCESS;
            Required = IopQueryOperationAccess[
                *(PFILE_INFORMATION_CLASS)Argument1 < FileMaximumInformation
                    ? *(PFILE_INFORMATION_CLASS)Argument1
                    : 0];
            break;

        case IRP_MJ_SET_INFORMATION:
            if (Argument1 == NULL) return STATUS_SUCCESS;
            Required = IopSetOperationAccess[
                *(PFILE_INFORMATION_CLASS)Argument1 < FileMaximumInformation
                    ? *(PFILE_INFORMATION_CLASS)Argument1
                    : 0];
            break;

        case IRP_MJ_QUERY_VOLUME_INFORMATION:
            if (Argument1 == NULL) return STATUS_SUCCESS;
            Required = IopQueryFsOperationAccess[
                *(PFS_INFORMATION_CLASS)Argument1 < FileFsMaximumInformation
                    ? *(PFS_INFORMATION_CLASS)Argument1
                    : 0];
            break;

        case IRP_MJ_SET_VOLUME_INFORMATION:
            if (Argument1 == NULL) return STATUS_SUCCESS;
            Required = IopSetFsOperationAccess[
                *(PFS_INFORMATION_CLASS)Argument1 < FileFsMaximumInformation
                    ? *(PFS_INFORMATION_CLASS)Argument1
                    : 0];
            break;

        case IRP_MJ_QUERY_EA:
            Required = FILE_READ_EA;
            break;

        case IRP_MJ_SET_EA:
            Required = FILE_WRITE_EA;
            break;

        case IRP_MJ_FLUSH_BUFFERS:
            Required = FILE_WRITE_DATA | FILE_APPEND_DATA;
            break;

        case IRP_MJ_DIRECTORY_CONTROL:
            if (MinorFunction == IRP_MN_QUERY_DIRECTORY ||
                MinorFunction == IRP_MN_NOTIFY_CHANGE_DIRECTORY)
            {
                Required = FILE_LIST_DIRECTORY;
            }
            break;

        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_FILE_SYSTEM_CONTROL:
            Required = (ACCESS_MASK)((IoControlCode >> 14) & 0x3);
            break;

        default:
            return STATUS_SUCCESS;
    }

    if (Required == 0) return STATUS_SUCCESS;

    if ((GrantedAccess & Required) == 0) return STATUS_ACCESS_DENIED;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoQueryFileInformation(
    _In_ PFILE_OBJECT FileObject,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG Length,
    _Out_ PVOID FileInformation,
    _Out_ PULONG ReturnedLength)
{
    return IopQueryDeviceInformation(FileObject,
                                     FileInformationClass,
                                     Length,
                                     FileInformation,
                                     ReturnedLength,
                                     TRUE);
}

NTSTATUS
NTAPI
IoQueryVolumeInformation(
    _In_ PFILE_OBJECT FileObject,
    _In_ FS_INFORMATION_CLASS FsInformationClass,
    _In_ ULONG Length,
    _Out_ PVOID FsInformation,
    _Out_ PULONG ReturnedLength)
{
    return IopQueryDeviceInformation(FileObject,
                                     FsInformationClass,
                                     Length,
                                     FsInformation,
                                     ReturnedLength,
                                     FALSE);
}

NTSTATUS
NTAPI
IoSetInformation(
    _In_ PFILE_OBJECT FileObject,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG Length,
    _In_ PVOID FileInformation)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    PDEVICE_OBJECT DeviceObject;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL) return STATUS_NO_SUCH_DEVICE;

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Irp->AssociatedIrp.SystemBuffer = FileInformation;
    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_API | IRP_BUFFERED_IO;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    /* Completion releases the packet's reference on the file */
    ObReferenceObject(FileObject);

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_SET_INFORMATION;
    StackPtr->FileObject = FileObject;
    StackPtr->DeviceObject = DeviceObject;
    StackPtr->Parameters.SetFile.Length = Length;
    StackPtr->Parameters.SetFile.FileInformationClass = FileInformationClass;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    return Status;
}

NTSTATUS
NTAPI
NtQueryInformationFile(
    _In_ HANDLE FileHandle,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PIO_STATUS_BLOCK UserIosb = IoStatusBlock;
    PIO_STACK_LOCATION StackPtr;
    PDEVICE_OBJECT DeviceObject;
    OBJECT_HANDLE_INFORMATION HandleInfo;
    PFILE_OBJECT FileObject;
    IO_STATUS_BLOCK KernelIosb;
    ULONG ReturnedLength = 0;
    BOOLEAN Answered = FALSE;
    BOOLEAN Locked = FALSE;
    NTSTATUS Status;
    PVOID Buffer;
    PIRP Irp;
    BOOLEAN Deferred;
    FILE_ACCESS_INFORMATION AllAccess;
    FILE_MODE_INFORMATION AllMode;
    FILE_ALIGNMENT_INFORMATION AllAlignment;
    PFILE_ALL_INFORMATION All = FileInformation;

    PAGED_CODE();

    if (FileInformationClass >= FileMaximumInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IopQueryOperationLength[FileInformationClass] == 0)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (Length < IopQueryOperationLength[FileInformationClass])
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            /* A record smaller than a ULONG is aligned no more than its own size */
            ProbeForWrite(FileInformation,
                          Length,
                          (IopQueryOperationAlignment[FileInformationClass] != 0) ?
                              IopQueryOperationAlignment[FileInformationClass] :
                          (IopQueryOperationLength[FileInformationClass] < sizeof(ULONG)) ?
                              IopQueryOperationLength[FileInformationClass] : sizeof(ULONG));
            ProbeForWriteIoStatusBlock(IoStatusBlock);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(
        FileHandle,
        IopQueryOperationAccess[FileInformationClass],
        IoFileObjectType,
        PreviousMode,
        (PVOID *)&FileObject,
        &HandleInfo);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopCaptureUserIoStatusBlock(FileObject, PreviousMode, &UserIosb);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(FileObject);
        return Status;
    }

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    if (FileInformationClass == FilePositionInformation &&
        (FileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status != STATUS_SUCCESS)
        {
            ObDereferenceObject(FileObject);
            return Status;
        }

        _SEH2_TRY
        {
            ((PFILE_POSITION_INFORMATION)FileInformation)->CurrentByteOffset =
                FileObject->CurrentByteOffset;

            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = sizeof(FILE_POSITION_INFORMATION);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);

        return Status;
    }

    if (FileInformationClass == FileProcessIdsUsingFileInformation)
    {
        Status = IopQueryProcessIdsUsingFile(FileObject,
                                             FileInformation,
                                             Length,
                                             &ReturnedLength);

        /* A list too long for the buffer still reports the length it needs */
        if (NT_SUCCESS(Status) || Status == STATUS_INFO_LENGTH_MISMATCH)
        {
            _SEH2_TRY
            {
                if (NT_SUCCESS(Status)) IoStatusBlock->Status = Status;
                IoStatusBlock->Information = ReturnedLength;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        ObDereferenceObject(FileObject);
        return Status;
    }

    Status = IopAnswerFromFileObject(FileObject,
                                     DeviceObject,
                                     FileInformationClass,
                                     HandleInfo.GrantedAccess,
                                     FileInformation,
                                     &ReturnedLength,
                                     &Answered);
    if (Answered)
    {
        if (!NT_ERROR(Status))
        {
            _SEH2_TRY
            {
                IoStatusBlock->Status = Status;
                IoStatusBlock->Information = ReturnedLength;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        ObDereferenceObject(FileObject);
        return Status;
    }

    /* What the I/O manager adds to a full answer is worked out while the file object is still ours */
    if (FileInformationClass == FileAllInformation)
    {
        IopAnswerFromFileObject(FileObject,
                                DeviceObject,
                                FileAccessInformation,
                                HandleInfo.GrantedAccess,
                                &AllAccess,
                                &ReturnedLength,
                                &Answered);
        IopAnswerFromFileObject(FileObject,
                                DeviceObject,
                                FileModeInformation,
                                HandleInfo.GrantedAccess,
                                &AllMode,
                                &ReturnedLength,
                                &Answered);
        IopAnswerFromFileObject(FileObject,
                                DeviceObject,
                                FileAlignmentInformation,
                                HandleInfo.GrantedAccess,
                                &AllAlignment,
                                &ReturnedLength,
                                &Answered);
    }

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status != STATUS_SUCCESS)
        {
            ObDereferenceObject(FileObject);
            return Status;
        }

        Locked = TRUE;
    }

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Buffer = ExAllocatePoolWithQuotaTag(NonPagedPool |
                                            POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                        Length,
                                        TAG_IOBUF);
    if (Buffer == NULL)
    {
        IoFreeIrp(Irp);
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserBuffer = FileInformation;
    Irp->UserIosb = UserIosb;
    Irp->RequestorMode = PreviousMode;
    Irp->Flags = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER |
                 IRP_INPUT_OPERATION | IRP_DEFER_IO_COMPLETION;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_QUERY_INFORMATION;
    StackPtr->FileObject = FileObject;
    StackPtr->Parameters.QueryFile.Length = Length;
    StackPtr->Parameters.QueryFile.FileInformationClass = FileInformationClass;

    UNREFERENCED_PARAMETER(KernelIosb);

    KeClearEvent(&FileObject->Event);
    IopQueueIrpToThread(Irp);

    IopUpdateOperationCount(IopOtherTransfer);

    Deferred = BooleanFlagOn(Irp->Flags, IRP_DEFER_IO_COMPLETION);

    Status = IoCallDriver(DeviceObject, Irp);

    if (Deferred && Status != STATUS_PENDING) IopCompleteDeferredIrp(Irp, FileObject);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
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

        if (Locked) IopUnlockFileObject(FileObject);
    }

    /* FIXME: an answer that arrives after this call has returned does not get the three members added */
    if (FileInformationClass == FileAllInformation &&
        Status != STATUS_PENDING && !NT_ERROR(Status))
    {
        _SEH2_TRY
        {
            All->AccessInformation = AllAccess;
            All->ModeInformation = AllMode;
            All->AlignmentInformation = AllAlignment;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    return Status;
}

static
BOOLEAN
IopIsTargetNameValid(
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PFILE_RENAME_INFORMATION Information = Buffer;

    switch (FileInformationClass)
    {
        case FileRenameInformation:
        case FileLinkInformation:
        case FileMoveClusterInformation:
        case FileRenameInformationEx:
        case FileLinkInformationEx:
            return Information->FileNameLength != 0 &&
                   Information->FileNameLength % sizeof(WCHAR) == 0 &&
                   Information->FileNameLength <= Length - FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName);

        default:
            return TRUE;
    }
}

NTSTATUS
NTAPI
NtSetInformationFile(
    _In_ HANDLE FileHandle,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_reads_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PIO_STACK_LOCATION StackPtr;
    PDEVICE_OBJECT DeviceObject;
    IO_STATUS_BLOCK LocalIosb;
    PFILE_OBJECT FileObject;
    HANDLE TargetHandle = NULL;
    BOOLEAN Locked = FALSE;
    KEVENT LocalEvent;
    NTSTATUS Status;
    PVOID Buffer;
    PIRP Irp;
    BOOLEAN Deferred;

    PAGED_CODE();

    if (FileInformationClass >= FileMaximumInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IopSetOperationLength[FileInformationClass] == 0)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (Length < IopSetOperationLength[FileInformationClass])
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        ULONG Alignment = IopSetOperationAlignment[FileInformationClass];

        if (Alignment == 0) Alignment = sizeof(ULONG);

        _SEH2_TRY
        {
            ProbeForRead(FileInformation, Length, Alignment);
            ProbeForWriteIoStatusBlock(IoStatusBlock);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(
        FileHandle,
        IopSetOperationAccess[FileInformationClass],
        IoFileObjectType,
        PreviousMode,
        (PVOID *)&FileObject,
        NULL);
    if (!NT_SUCCESS(Status)) return Status;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    Buffer = ExAllocatePoolWithQuotaTag(NonPagedPool |
                                            POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                        Length,
                                        TAG_IOBUF);
    if (Buffer == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    _SEH2_TRY
    {
        RtlCopyMemory(Buffer, FileInformation, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_IOBUF);
        ObDereferenceObject(FileObject);
        return Status;
    }

    if (!IopIsTargetNameValid(FileInformationClass, Buffer, Length))
    {
        ExFreePoolWithTag(Buffer, TAG_IOBUF);
        ObDereferenceObject(FileObject);
        return STATUS_INVALID_PARAMETER;
    }

    if (FileInformationClass == FileCompletionInformation)
    {
        PFILE_COMPLETION_INFORMATION Completion = Buffer;
        PIO_COMPLETION_CONTEXT Context;
        PVOID Port;

        if (FileObject->Flags & FO_SYNCHRONOUS_IO)
        {
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return STATUS_INVALID_PARAMETER;
        }

        Status = ObReferenceObjectByHandle(Completion->Port,
                                           IO_COMPLETION_MODIFY_STATE,
                                           IoCompletionType,
                                           PreviousMode,
                                           &Port,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return Status;
        }

        Context = ExAllocatePoolZero(NonPagedPool,
                                     sizeof(IO_COMPLETION_CONTEXT),
                                     TAG_IO);
        if (Context == NULL)
        {
            ObDereferenceObject(Port);
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        Context->Port = Port;
        Context->Key = Completion->Key;

        if (InterlockedCompareExchangePointer(
                (PVOID *)&FileObject->CompletionContext,
                Context,
                NULL) != NULL)
        {
            ExFreePoolWithTag(Context, TAG_IO);
            ObDereferenceObject(Port);
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return STATUS_INVALID_PARAMETER;
        }

        ExFreePoolWithTag(Buffer, TAG_IOBUF);

        if (!(FileObject->Flags & FO_SKIP_SET_EVENT))
        {
            KeSetEvent(&FileObject->Event, 0, FALSE);
        }

        _SEH2_TRY
        {
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        ObDereferenceObject(FileObject);
        return Status;
    }

    if (FileInformationClass == FileIoCompletionNotificationInformation)
    {
        PFILE_IO_COMPLETION_NOTIFICATION_INFORMATION Notification = Buffer;
        LONG Flags = 0;

        if (Notification->Flags & FILE_SKIP_COMPLETION_PORT_ON_SUCCESS)
        {
            Flags |= FO_SKIP_COMPLETION_PORT;
        }
        if (Notification->Flags & FILE_SKIP_SET_EVENT_ON_HANDLE)
        {
            Flags |= FO_SKIP_SET_EVENT;
        }
        if (Notification->Flags & FILE_SKIP_SET_USER_EVENT_ON_FAST_IO)
        {
            Flags |= FO_SKIP_SET_FAST_IO;
        }

        ExFreePoolWithTag(Buffer, TAG_IOBUF);

        if (FileObject->Flags & FO_SYNCHRONOUS_IO)
        {
            ObDereferenceObject(FileObject);
            return STATUS_INVALID_PARAMETER;
        }

        InterlockedOr((PLONG)&FileObject->Flags, Flags);

        if (Flags & FO_SKIP_SET_EVENT) KeClearEvent(&FileObject->Event);

        _SEH2_TRY
        {
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        ObDereferenceObject(FileObject);
        return Status;
    }

    if (FileInformationClass == FileIoPriorityHintInformation)
    {
        PFILE_IO_PRIORITY_HINT_INFORMATION Hint = Buffer;
        PFILE_OBJECT_EXTENSION Extension;

        if (Hint->PriorityHint >= MaxIoPriorityTypes ||
            (PreviousMode != KernelMode && Hint->PriorityHint > IoPriorityNormal))
        {
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return STATUS_INVALID_PARAMETER;
        }

        Status = IopAllocateFileObjectExtension(FileObject);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return Status;
        }

        Extension = FileObject->FileObjectExtension;
        Extension->PriorityHint = Hint->PriorityHint;
        InterlockedOr((PLONG)&Extension->FoExtFlags, IOP_FILE_OBJECT_EXT_PRIORITY_HINT);

        ExFreePoolWithTag(Buffer, TAG_IOBUF);

        _SEH2_TRY
        {
            IoStatusBlock->Status = STATUS_SUCCESS;
            IoStatusBlock->Information = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        ObDereferenceObject(FileObject);
        return Status;
    }

    if (FileInformationClass == FileIoStatusBlockRangeInformation)
    {
        Status = IopSetIoStatusBlockRange(FileObject, Buffer, PreviousMode);
        ExFreePoolWithTag(Buffer, TAG_IOBUF);

        if (NT_SUCCESS(Status))
        {
            _SEH2_TRY
            {
                IoStatusBlock->Status = STATUS_SUCCESS;
                IoStatusBlock->Information = 0;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        ObDereferenceObject(FileObject);
        return Status;
    }

    /* The position of a synchronous file object is kept here, so no driver is asked to set it */
    if (FileInformationClass == FilePositionInformation &&
        (FileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        LARGE_INTEGER Offset = ((PFILE_POSITION_INFORMATION)Buffer)->CurrentByteOffset;

        ExFreePoolWithTag(Buffer, TAG_IOBUF);

        if (Offset.QuadPart < 0 ||
            ((FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING) &&
             DeviceObject->SectorSize != 0 &&
             (Offset.QuadPart % DeviceObject->SectorSize) != 0))
        {
            ObDereferenceObject(FileObject);
            return STATUS_INVALID_PARAMETER;
        }

        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status == STATUS_SUCCESS)
        {
            FileObject->CurrentByteOffset = Offset;
            IopUnlockFileObject(FileObject);

            _SEH2_TRY
            {
                IoStatusBlock->Status = STATUS_SUCCESS;
                IoStatusBlock->Information = 0;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        ObDereferenceObject(FileObject);
        return Status;
    }

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status != STATUS_SUCCESS)
        {
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            ObDereferenceObject(FileObject);
            return Status;
        }

        Locked = TRUE;
    }

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        ExFreePoolWithTag(Buffer, TAG_IOBUF);
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserIosb = IoStatusBlock;
    Irp->RequestorMode = PreviousMode;
    Irp->Flags = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER |
                 IRP_DEFER_IO_COMPLETION;

    /* The service has no event to signal, so on a file opened for asynchronous I/O it waits for the request itself */
    if (!(FileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        KeInitializeEvent(&LocalEvent, NotificationEvent, FALSE);
        Irp->UserIosb = &LocalIosb;
        Irp->UserEvent = &LocalEvent;
        Irp->Flags |= IRP_SYNCHRONOUS_API;
    }
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_SET_INFORMATION;
    StackPtr->FileObject = FileObject;
    StackPtr->Parameters.SetFile.Length = Length;
    StackPtr->Parameters.SetFile.FileInformationClass = FileInformationClass;

    if ((FileInformationClass == FileRenameInformation ||
         FileInformationClass == FileLinkInformation ||
         FileInformationClass == FileMoveClusterInformation ||
         FileInformationClass == FileRenameInformationEx ||
         FileInformationClass == FileLinkInformationEx) &&
        !((PFILE_RENAME_INFORMATION)Buffer)->RootDirectory &&
        (((PFILE_RENAME_INFORMATION)Buffer)->FileNameLength < sizeof(WCHAR) ||
         ((PFILE_RENAME_INFORMATION)Buffer)->FileName[0] != OBJ_NAME_PATH_SEPARATOR))
    {
        if (FileInformationClass == FileRenameInformation ||
            FileInformationClass == FileLinkInformation)
        {
            StackPtr->Parameters.SetFile.ReplaceIfExists =
                ((PFILE_RENAME_INFORMATION)Buffer)->ReplaceIfExists;
        }
    }
    else if (FileInformationClass == FileRenameInformation ||
             FileInformationClass == FileLinkInformation ||
             FileInformationClass == FileMoveClusterInformation ||
             FileInformationClass == FileRenameInformationEx ||
             FileInformationClass == FileLinkInformationEx)
    {
        Irp->Tail.Overlay.CurrentStackLocation = StackPtr;
        Irp->CurrentLocation--;

        Status = IopOpenLinkOrRenameTarget(&TargetHandle,
                                           Irp,
                                           Buffer,
                                           FileObject);

        Irp->CurrentLocation++;
        Irp->Tail.Overlay.CurrentStackLocation = StackPtr + 1;

        if (!NT_SUCCESS(Status))
        {
            IoFreeIrp(Irp);
            ExFreePoolWithTag(Buffer, TAG_IOBUF);
            if (Locked) IopUnlockFileObject(FileObject);
            ObDereferenceObject(FileObject);
            return Status;
        }

        if (FileInformationClass == FileRenameInformation ||
            FileInformationClass == FileLinkInformation)
        {
            StackPtr->Parameters.SetFile.ReplaceIfExists =
                ((PFILE_RENAME_INFORMATION)Buffer)->ReplaceIfExists;
        }
    }

    KeClearEvent(&FileObject->Event);
    IopQueueIrpToThread(Irp);

    IopUpdateOperationCount(IopOtherTransfer);

    Deferred = BooleanFlagOn(Irp->Flags, IRP_DEFER_IO_COMPLETION);

    Status = IoCallDriver(DeviceObject, Irp);

    if (Deferred && Status != STATUS_PENDING) IopCompleteDeferredIrp(Irp, FileObject);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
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

        if (Locked) IopUnlockFileObject(FileObject);
    }
    else if (Status == STATUS_PENDING || !NT_ERROR(Status))
    {
        IopWaitForLocalRequest(&LocalEvent, Irp, PreviousMode);
        if (Status == STATUS_PENDING) Status = LocalIosb.Status;

        if (PreviousMode == KernelMode)
        {
            *IoStatusBlock = LocalIosb;
        }
        else
        {
            _SEH2_TRY
            {
                IopWriteIoStatusBlock(IoStatusBlock, &LocalIosb, FALSE);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }

    if (TargetHandle != NULL) ObCloseHandle(TargetHandle, KernelMode);

    return Status;
}

/*
 * What kind of device a handle reaches is the device object's to say, so the
 * I/O manager answers it without asking the driver behind the handle.
 */
static
NTSTATUS
IopQueryFsDeviceInformation(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_ PVOID FsInformation,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    FILE_FS_DEVICE_INFORMATION Information;
    PDEVICE_OBJECT DeviceObject = FileObject->DeviceObject;
    PVPB Vpb = DeviceObject->Vpb;

    Information.DeviceType = DeviceObject->DeviceType;
    Information.Characteristics = DeviceObject->Characteristics;

    if (Vpb != NULL && (Vpb->Flags & VPB_MOUNTED))
        Information.Characteristics |= FILE_DEVICE_IS_MOUNTED;

    if (PreviousMode == KernelMode)
    {
        *(PFILE_FS_DEVICE_INFORMATION)FsInformation = Information;
        IoStatusBlock->Status = STATUS_SUCCESS;
        IoStatusBlock->Information = sizeof(Information);
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        *(PFILE_FS_DEVICE_INFORMATION)FsInformation = Information;
        IoStatusBlock->Status = STATUS_SUCCESS;
        IoStatusBlock->Information = sizeof(Information);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtQueryVolumeInformationFile(
    _In_ HANDLE FileHandle,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID FsInformation,
    _In_ ULONG Length,
    _In_ FS_INFORMATION_CLASS FsInformationClass)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PIO_STATUS_BLOCK UserIosb = IoStatusBlock;
    PIO_STACK_LOCATION StackPtr;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    BOOLEAN Locked = FALSE;
    NTSTATUS Status;
    PVOID Buffer;
    PIRP Irp;
    BOOLEAN Deferred;

    PAGED_CODE();

    /* FIXME: kernel-mode callers still get the class checks; only user-mode callers should */
    if (FsInformationClass >= FileFsMaximumInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IopQueryFsOperationLength[FsInformationClass] == 0)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (PreviousMode != KernelMode)
    {
        if (Length < IopQueryFsOperationLength[FsInformationClass] &&
            IopQueryFsOperationLength[FsInformationClass] != 0xFF)
        {
            return STATUS_INFO_LENGTH_MISMATCH;
        }

        _SEH2_TRY
        {
            ProbeForWrite(FsInformation, Length, sizeof(ULONG));
            ProbeForWriteIoStatusBlock(IoStatusBlock);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(
        FileHandle,
        IopQueryFsOperationAccess[FsInformationClass],
        IoFileObjectType,
        PreviousMode,
        (PVOID *)&FileObject,
        NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopCaptureUserIoStatusBlock(FileObject, PreviousMode, &UserIosb);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(FileObject);
        return Status;
    }

    /* what is on the other side of a redirector, a file or a pipe, only the redirector knows */
    if (FsInformationClass == FileFsDeviceInformation &&
        FileObject->DeviceObject->DeviceType != FILE_DEVICE_NETWORK_FILE_SYSTEM)
    {
        if (Length < sizeof(FILE_FS_DEVICE_INFORMATION))
            Status = STATUS_INFO_LENGTH_MISMATCH;
        else
            Status = IopQueryFsDeviceInformation(FileObject, IoStatusBlock, FsInformation, PreviousMode);
        ObDereferenceObject(FileObject);
        return Status;
    }

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status != STATUS_SUCCESS)
        {
            ObDereferenceObject(FileObject);
            return Status;
        }

        Locked = TRUE;
    }

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Buffer = ExAllocatePoolWithQuotaTag(NonPagedPool |
                                            POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                        Length,
                                        TAG_IOBUF);
    if (Buffer == NULL)
    {
        IoFreeIrp(Irp);
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserBuffer = FsInformation;
    Irp->UserIosb = UserIosb;
    Irp->RequestorMode = PreviousMode;
    Irp->Flags = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER |
                 IRP_INPUT_OPERATION | IRP_DEFER_IO_COMPLETION;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_QUERY_VOLUME_INFORMATION;
    StackPtr->FileObject = FileObject;
    StackPtr->Parameters.QueryVolume.Length = Length;
    StackPtr->Parameters.QueryVolume.FsInformationClass = FsInformationClass;

    KeClearEvent(&FileObject->Event);
    IopQueueIrpToThread(Irp);

    IopUpdateOperationCount(IopOtherTransfer);

    Deferred = BooleanFlagOn(Irp->Flags, IRP_DEFER_IO_COMPLETION);

    Status = IoCallDriver(DeviceObject, Irp);

    if (Deferred && Status != STATUS_PENDING) IopCompleteDeferredIrp(Irp, FileObject);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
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

        if (Locked) IopUnlockFileObject(FileObject);
    }

    return Status;
}

NTSTATUS
NTAPI
NtSetVolumeInformationFile(
    _In_ HANDLE FileHandle,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_reads_bytes_(Length) PVOID FsInformation,
    _In_ ULONG Length,
    _In_ FS_INFORMATION_CLASS FsInformationClass)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PIO_STATUS_BLOCK UserIosb = IoStatusBlock;
    PIO_STACK_LOCATION StackPtr;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    BOOLEAN Locked = FALSE;
    NTSTATUS Status;
    PVOID Buffer;
    PIRP Irp;
    BOOLEAN Deferred;

    PAGED_CODE();

    if (FsInformationClass >= FileFsMaximumInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IopSetFsOperationLength[FsInformationClass] == 0)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (Length < IopSetFsOperationLength[FsInformationClass] &&
        IopSetFsOperationLength[FsInformationClass] != 0xFF)
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(FsInformation, Length, sizeof(ULONG));
            ProbeForWriteIoStatusBlock(IoStatusBlock);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(
        FileHandle,
        IopSetFsOperationAccess[FsInformationClass],
        IoFileObjectType,
        PreviousMode,
        (PVOID *)&FileObject,
        NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopCaptureUserIoStatusBlock(FileObject, PreviousMode, &UserIosb);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(FileObject);
        return Status;
    }

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
        Status = IopLockFileObject(FileObject, PreviousMode);
        if (Status != STATUS_SUCCESS)
        {
            ObDereferenceObject(FileObject);
            return Status;
        }

        Locked = TRUE;
    }

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Buffer = ExAllocatePoolWithQuotaTag(NonPagedPool |
                                            POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                        Length,
                                        TAG_IOBUF);
    if (Buffer == NULL)
    {
        IoFreeIrp(Irp);
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    _SEH2_TRY
    {
        RtlCopyMemory(Buffer, FsInformation, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_IOBUF);
        IoFreeIrp(Irp);
        if (Locked) IopUnlockFileObject(FileObject);
        ObDereferenceObject(FileObject);
        return Status;
    }

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserIosb = UserIosb;
    Irp->RequestorMode = PreviousMode;
    Irp->Flags = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER |
                 IRP_DEFER_IO_COMPLETION;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_SET_VOLUME_INFORMATION;
    StackPtr->FileObject = FileObject;
    StackPtr->Parameters.SetVolume.Length = Length;
    StackPtr->Parameters.SetVolume.FsInformationClass = FsInformationClass;

    KeClearEvent(&FileObject->Event);
    IopQueueIrpToThread(Irp);

    IopUpdateOperationCount(IopOtherTransfer);

    Deferred = BooleanFlagOn(Irp->Flags, IRP_DEFER_IO_COMPLETION);

    Status = IoCallDriver(DeviceObject, Irp);

    if (Deferred && Status != STATUS_PENDING) IopCompleteDeferredIrp(Irp, FileObject);

    if (FileObject->Flags & FO_SYNCHRONOUS_IO)
    {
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

        if (Locked) IopUnlockFileObject(FileObject);
    }

    return Status;
}

static
NTSTATUS
IopQueryAttributesByName(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG Length,
    _Out_ PVOID FileInformation)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID LocalBuffer;
    NTSTATUS Status;

    PAGED_CODE();

    LocalBuffer = ExAllocatePoolZero(NonPagedPool, Length, TAG_IOBUF);
    if (LocalBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (PreviousMode != KernelMode)
    {
        Status = STATUS_SUCCESS;

        _SEH2_TRY
        {
            ProbeForWrite(FileInformation, Length, sizeof(ULONG));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(LocalBuffer, TAG_IOBUF);
            return Status;
        }
    }

    Status = IopQueryAttributesFile(ObjectAttributes,
                                    FileInformationClass,
                                    Length,
                                    LocalBuffer,
                                    PreviousMode,
                                    NULL);
    if (NT_SUCCESS(Status))
    {
        if (PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                RtlCopyMemory(FileInformation, LocalBuffer, Length);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        else
        {
            RtlCopyMemory(FileInformation, LocalBuffer, Length);
        }
    }

    ExFreePoolWithTag(LocalBuffer, TAG_IOBUF);

    return Status;
}

NTSTATUS
NTAPI
NtQueryAttributesFile(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PFILE_BASIC_INFORMATION FileInformation)
{
    return IopQueryAttributesByName(ObjectAttributes,
                                    FileBasicInformation,
                                    sizeof(FILE_BASIC_INFORMATION),
                                    FileInformation);
}

NTSTATUS
NTAPI
NtQueryFullAttributesFile(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PFILE_NETWORK_OPEN_INFORMATION FileInformation)
{
    return IopQueryAttributesByName(ObjectAttributes,
                                    FileNetworkOpenInformation,
                                    sizeof(FILE_NETWORK_OPEN_INFORMATION),
                                    FileInformation);
}

NTSTATUS
NTAPI
NtQueryInformationByName(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;

    PAGED_CODE();

    if (FileInformationClass >= FileMaximumInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (IopQueryOperationLength[FileInformationClass] == 0)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (Length < IopQueryOperationLength[FileInformationClass])
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteIoStatusBlock(IoStatusBlock);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = IopQueryAttributesByName(ObjectAttributes,
                                      FileInformationClass,
                                      Length,
                                      FileInformation);

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            IoStatusBlock->Status = Status;
            IoStatusBlock->Information = NT_SUCCESS(Status) ? Length : 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        IoStatusBlock->Status = Status;
        IoStatusBlock->Information = NT_SUCCESS(Status) ? Length : 0;
    }

    return Status;
}

NTSTATUS
NTAPI
IoQueryInformationByName(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _In_ ULONG Options,
    _In_opt_ PIO_DRIVER_CREATE_CONTEXT DriverContext)
{
    KPROCESSOR_MODE Mode;
    PVOID Buffer;
    ULONG Required;
    NTSTATUS Status;

    PAGED_CODE();

    if (ObjectAttributes == NULL || IoStatusBlock == NULL || FileInformation == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Options & ~(ULONG)(IO_NO_PARAMETER_CHECKING | IO_IGNORE_SHARE_ACCESS_CHECK | IO_FORCE_ACCESS_CHECK))
        return STATUS_INVALID_PARAMETER;

    Mode = (Options & IO_NO_PARAMETER_CHECKING) ? KernelMode : ExGetPreviousMode();
    switch (FileInformationClass)
    {
        case FileStatInformation:
        case FileStatLxInformation:
        case FileCaseSensitiveInformation:
        case FileStatBasicInformation:
            break;

        case FileCaseSensitiveInformationForceAccessCheck:
            if (Mode != KernelMode)
                return STATUS_INVALID_PARAMETER;
            /* TODO: the access check this class forces is not made */
            FileInformationClass = FileCaseSensitiveInformation;
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

    Required = (FileInformationClass == FileStatBasicInformation) ? sizeof(FILE_STAT_BASIC_INFORMATION)
                                                                   : IopQueryOperationLength[FileInformationClass];
    ASSERT(Required != 0);
    if (Length < Required)
    {
        if (Mode != KernelMode)
            return STATUS_INFO_LENGTH_MISMATCH;
        IoStatusBlock->Status = STATUS_BUFFER_OVERFLOW;
        IoStatusBlock->Information = 0;
        return STATUS_BUFFER_OVERFLOW;
    }

    if (Mode == KernelMode)
    {
        Status = IopQueryAttributesFile(ObjectAttributes, FileInformationClass, Required, FileInformation, KernelMode,
                                        DriverContext);
        IoStatusBlock->Status = Status;
        IoStatusBlock->Information = NT_SUCCESS(Status) ? Required : 0;
        return Status;
    }

    _SEH2_TRY
    {
        ProbeForWriteIoStatusBlock(IoStatusBlock);
        ProbeForWrite(FileInformation, Length, sizeof(ULONG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Buffer = ExAllocatePoolWithTag(PagedPool, Required, TAG_IOBUF);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IopQueryAttributesFile(ObjectAttributes, FileInformationClass, Required, Buffer, Mode, DriverContext);
    _SEH2_TRY
    {
        if (NT_SUCCESS(Status))
            RtlCopyMemory(FileInformation, Buffer, Required);
        IoStatusBlock->Status = Status;
        IoStatusBlock->Information = NT_SUCCESS(Status) ? Required : 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(Buffer, TAG_IOBUF);
    return Status;
}
