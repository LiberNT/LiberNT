/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     File information queries and the changes a read-only volume refuses
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
VOID
UdfsBasicInformation(
    _In_ PUDFS_FCB Fcb,
    _Out_ PFILE_BASIC_INFORMATION Info)
{
    if (Fcb->Volume)
    {
        RtlZeroMemory(Info, sizeof(*Info));
        Info->FileAttributes = FILE_ATTRIBUTE_NORMAL;
        return;
    }
    Info->CreationTime = UdfsTime(Fcb->Icb.HasCreationTime ? &Fcb->Icb.CreationTime : &Fcb->Icb.ModificationTime);
    Info->LastAccessTime = UdfsTime(&Fcb->Icb.AccessTime);
    Info->LastWriteTime = UdfsTime(&Fcb->Icb.ModificationTime);
    Info->ChangeTime = UdfsTime(&Fcb->Icb.AttributeTime);
    Info->FileAttributes = Fcb->Attributes;
}

static
VOID
UdfsStandardInformation(
    _In_ PUDFS_FCB Fcb,
    _Out_ PFILE_STANDARD_INFORMATION Info)
{
    Info->AllocationSize = Fcb->Header.AllocationSize;
    Info->EndOfFile = Fcb->Header.FileSize;
    Info->NumberOfLinks = Fcb->Volume ? 1 : max(Fcb->Icb.LinkCount, 1);
    Info->DeletePending = FALSE;
    Info->Directory = Fcb->Directory;
}

static
NTSTATUS
UdfsNameInformation(
    _In_ PUDFS_CCB Ccb,
    _Out_writes_bytes_(Length) PFILE_NAME_INFORMATION Info,
    _In_ ULONG Length,
    _Out_ PULONG Used)
{
    ULONG Room = Length - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    ULONG Copied = min(Room, (ULONG)Ccb->FullName.Length);

    Info->FileNameLength = Ccb->FullName.Length;
    RtlCopyMemory(Info->FileName, Ccb->FullName.Buffer, Copied);
    *Used = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Copied;
    return (Copied < Ccb->FullName.Length) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
UdfsQueryInformation(
    _In_ PUDFS_FCB Fcb,
    _In_ PUDFS_CCB Ccb,
    _In_ PFILE_OBJECT FileObject,
    _In_ FILE_INFORMATION_CLASS Class,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    ULONG Used = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *Information = 0;

#define UDFS_NEED(Type) do { if (Length < sizeof(Type)) return STATUS_INFO_LENGTH_MISMATCH; } while (0)

    switch (Class)
    {
        case FileBasicInformation:
            UDFS_NEED(FILE_BASIC_INFORMATION);
            UdfsBasicInformation(Fcb, Buffer);
            Used = sizeof(FILE_BASIC_INFORMATION);
            break;

        case FileStandardInformation:
            UDFS_NEED(FILE_STANDARD_INFORMATION);
            UdfsStandardInformation(Fcb, Buffer);
            Used = sizeof(FILE_STANDARD_INFORMATION);
            break;

        case FileInternalInformation:
            UDFS_NEED(FILE_INTERNAL_INFORMATION);
            ((PFILE_INTERNAL_INFORMATION)Buffer)->IndexNumber.QuadPart = Fcb->Volume ? 0 : (LONGLONG)UdfsFileId(&Fcb->Icb.Location);
            Used = sizeof(FILE_INTERNAL_INFORMATION);
            break;

        case FileEaInformation:
            UDFS_NEED(FILE_EA_INFORMATION);
            ((PFILE_EA_INFORMATION)Buffer)->EaSize = 0;
            Used = sizeof(FILE_EA_INFORMATION);
            break;

        case FilePositionInformation:
            UDFS_NEED(FILE_POSITION_INFORMATION);
            ((PFILE_POSITION_INFORMATION)Buffer)->CurrentByteOffset = FileObject->CurrentByteOffset;
            Used = sizeof(FILE_POSITION_INFORMATION);
            break;

        case FileAlignmentInformation:
            UDFS_NEED(FILE_ALIGNMENT_INFORMATION);
            ((PFILE_ALIGNMENT_INFORMATION)Buffer)->AlignmentRequirement = Fcb->Vcb->VolumeDeviceObject->AlignmentRequirement;
            Used = sizeof(FILE_ALIGNMENT_INFORMATION);
            break;

        case FileNameInformation:
            if (Length < FIELD_OFFSET(FILE_NAME_INFORMATION, FileName)) return STATUS_INFO_LENGTH_MISMATCH;
            Status = UdfsNameInformation(Ccb, Buffer, Length, &Used);
            break;

        case FileAllInformation:
        {
            PFILE_ALL_INFORMATION All = Buffer;
            ULONG NameUsed;

            if (Length < FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation.FileName)) return STATUS_INFO_LENGTH_MISMATCH;
            UdfsBasicInformation(Fcb, &All->BasicInformation);
            UdfsStandardInformation(Fcb, &All->StandardInformation);
            All->InternalInformation.IndexNumber.QuadPart = Fcb->Volume ? 0 : (LONGLONG)UdfsFileId(&Fcb->Icb.Location);
            All->EaInformation.EaSize = 0;
            All->AccessInformation.AccessFlags = 0;
            All->PositionInformation.CurrentByteOffset = FileObject->CurrentByteOffset;
            All->ModeInformation.Mode = 0;
            All->AlignmentInformation.AlignmentRequirement = Fcb->Vcb->VolumeDeviceObject->AlignmentRequirement;
            Status = UdfsNameInformation(Ccb, &All->NameInformation, Length - FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation), &NameUsed);
            Used = FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation) + NameUsed;
            break;
        }

        case FileNetworkOpenInformation:
        {
            PFILE_NETWORK_OPEN_INFORMATION Open = Buffer;
            FILE_BASIC_INFORMATION Basic;

            UDFS_NEED(FILE_NETWORK_OPEN_INFORMATION);
            UdfsBasicInformation(Fcb, &Basic);
            Open->CreationTime = Basic.CreationTime;
            Open->LastAccessTime = Basic.LastAccessTime;
            Open->LastWriteTime = Basic.LastWriteTime;
            Open->ChangeTime = Basic.ChangeTime;
            Open->AllocationSize = Fcb->Header.AllocationSize;
            Open->EndOfFile = Fcb->Header.FileSize;
            Open->FileAttributes = Basic.FileAttributes;
            Used = sizeof(FILE_NETWORK_OPEN_INFORMATION);
            break;
        }

        case FileAttributeTagInformation:
            UDFS_NEED(FILE_ATTRIBUTE_TAG_INFORMATION);
            ((PFILE_ATTRIBUTE_TAG_INFORMATION)Buffer)->FileAttributes = Fcb->Volume ? FILE_ATTRIBUTE_NORMAL : Fcb->Attributes;
            ((PFILE_ATTRIBUTE_TAG_INFORMATION)Buffer)->ReparseTag = 0;
            Used = sizeof(FILE_ATTRIBUTE_TAG_INFORMATION);
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

#undef UDFS_NEED

    *Information = Used;
    return Status;
}

NTSTATUS
NTAPI
UdfsDispatchQueryInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject ? FileObject->FsContext : NULL;
    PUDFS_CCB Ccb = FileObject ? FileObject->FsContext2 : NULL;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL || Ccb == NULL)
        return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Fcb->Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&Fcb->MainResource, TRUE);
    Status = UdfsQueryInformation(Fcb, Ccb, FileObject, Stack->Parameters.QueryFile.FileInformationClass,
                                  Irp->AssociatedIrp.SystemBuffer, Stack->Parameters.QueryFile.Length, &Information);
    ExReleaseResourceLite(&Fcb->MainResource);
    KeLeaveCriticalRegion();

    return UdfsCompleteRequest(Irp, Status, Information);
}

NTSTATUS
NTAPI
UdfsDispatchSetInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject ? FileObject->FsContext : NULL;

    PAGED_CODE();

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Fcb->Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);

    switch (Stack->Parameters.SetFile.FileInformationClass)
    {
        case FilePositionInformation:
        {
            PFILE_POSITION_INFORMATION Position = Irp->AssociatedIrp.SystemBuffer;

            if (Stack->Parameters.SetFile.Length < sizeof(*Position)) return UdfsCompleteRequest(Irp, STATUS_INFO_LENGTH_MISMATCH, 0);
            if (Position->CurrentByteOffset.QuadPart < 0) return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
            FileObject->CurrentByteOffset = Position->CurrentByteOffset;
            return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);
        }
        case FileBasicInformation:
        case FileDispositionInformation:
        case FileDispositionInformationEx:
        case FileRenameInformation:
        case FileRenameInformationEx:
        case FileLinkInformation:
        case FileEndOfFileInformation:
        case FileAllocationInformation:
        case FileValidDataLengthInformation:
            return UdfsCompleteRequest(Irp, STATUS_MEDIA_WRITE_PROTECTED, 0);
        default:
            return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
    }
}
