/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Reading file data and the volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
PVOID
UdfsRequestBuffer(
    _In_ PIRP Irp)
{
    if (Irp->MdlAddress != NULL) return MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
    return Irp->UserBuffer;
}

static
NTSTATUS
UdfsReadVolume(
    _In_ PUDFS_VCB Vcb,
    _In_ PIRP Irp,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    ULONGLONG VolumeSize = (ULONGLONG)Vcb->Sectors * Vcb->SectorSize;
    PUCHAR Buffer = UdfsRequestBuffer(Irp), Bounce;
    NTSTATUS Status = STATUS_SUCCESS;

    *Information = 0;
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    if ((Offset % Vcb->SectorSize) != 0 || (Length % Vcb->SectorSize) != 0) return STATUS_INVALID_PARAMETER;
    if (Offset >= VolumeSize) return STATUS_END_OF_FILE;
    Length = (ULONG)min((ULONGLONG)Length, VolumeSize - Offset);

    Bounce = ExAllocatePoolWithTag(PagedPool, UDFS_IO_CHUNK, TAG_UDFS_IO);
    if (Bounce == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    while (*Information < Length)
    {
        ULONG Part = min(Length - (ULONG)*Information, UDFS_IO_CHUNK);

        Status = UdfsReadSectors(Vcb->TargetDeviceObject, Offset + *Information, Bounce, Part, FALSE);
        if (!NT_SUCCESS(Status)) break;
        RtlCopyMemory(Buffer + *Information, Bounce, Part);
        *Information += Part;
    }

    ExFreePoolWithTag(Bounce, TAG_UDFS_IO);
    return Status;
}

NTSTATUS
NTAPI
UdfsDispatchRead(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject ? FileObject->FsContext : NULL;
    BOOLEAN Paging = BooleanFlagOn(Irp->Flags, IRP_PAGING_IO);
    BOOLEAN NoCache = BooleanFlagOn(Irp->Flags, IRP_NOCACHE);
    LARGE_INTEGER ByteOffset = Stack->Parameters.Read.ByteOffset;
    ULONG Length = Stack->Parameters.Read.Length;
    ULONG_PTR Information = 0;
    PERESOURCE Resource;
    ULONGLONG FileSize;
    NTSTATUS Status;

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    ASSERT(Fcb->Signature == UDFS_FCB_SIGNATURE);

    if (Stack->MinorFunction & IRP_MN_COMPLETE)
    {
        CcMdlReadComplete(FileObject, Irp->MdlAddress);
        Irp->MdlAddress = NULL;
        return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);
    }

    if (Fcb->Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);
    if (Fcb->Directory) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (ByteOffset.LowPart == FILE_USE_FILE_POINTER_POSITION && ByteOffset.HighPart == -1)
        ByteOffset = FileObject->CurrentByteOffset;
    if (ByteOffset.QuadPart < 0) return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
    if (Length == 0) return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);

    if (Fcb->Volume)
    {
        Status = UdfsReadVolume(Fcb->Vcb, Irp, (ULONGLONG)ByteOffset.QuadPart, Length, &Information);
        if (NT_SUCCESS(Status) && BooleanFlagOn(FileObject->Flags, FO_SYNCHRONOUS_IO))
            FileObject->CurrentByteOffset.QuadPart = ByteOffset.QuadPart + Information;
        return UdfsCompleteRequest(Irp, Status, Information);
    }

    Resource = Paging ? &Fcb->PagingIoResource : &Fcb->MainResource;
    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(Resource, TRUE);

    FileSize = (ULONGLONG)Fcb->Header.FileSize.QuadPart;
    if (!Paging && (ULONGLONG)ByteOffset.QuadPart >= FileSize)
    {
        Status = STATUS_END_OF_FILE;
    }
    else if (NoCache || Paging)
    {
        PUCHAR Buffer = UdfsRequestBuffer(Irp);
        ULONG Wanted = Length;

        if (!Paging)
        {
            if ((ByteOffset.QuadPart % Fcb->Vcb->SectorSize) != 0 || (Length % Fcb->Vcb->SectorSize) != 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto Done;
            }
            Wanted = (ULONG)min((ULONGLONG)Length, FileSize - (ULONGLONG)ByteOffset.QuadPart);
        }

        if (Buffer == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            Status = UdfsReadIcbData(Fcb->Vcb, &Fcb->Icb, (ULONGLONG)ByteOffset.QuadPart, Buffer, Paging ? Length : Wanted);
            Information = Paging ? Length : Wanted;
        }
    }
    else
    {
        ULONG Wanted = (ULONG)min((ULONGLONG)Length, FileSize - (ULONGLONG)ByteOffset.QuadPart);

        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            if (FileObject->PrivateCacheMap == NULL)
                CcInitializeCacheMap(FileObject, (PCC_FILE_SIZES)&Fcb->Header.AllocationSize, FALSE, &UdfsGlobal.CacheCallbacks, Fcb);

            if (Stack->MinorFunction & IRP_MN_MDL)
            {
                CcMdlRead(FileObject, &ByteOffset, Wanted, &Irp->MdlAddress, &Irp->IoStatus);
                Status = Irp->IoStatus.Status;
                Information = Irp->IoStatus.Information;
            }
            else
            {
                PVOID Buffer = UdfsRequestBuffer(Irp);

                if (Buffer == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                }
                else
                {
                    CcCopyRead(FileObject, &ByteOffset, Wanted, TRUE, Buffer, &Irp->IoStatus);
                    Status = Irp->IoStatus.Status;
                    Information = Irp->IoStatus.Information;
                }
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Information = 0;
        }
        _SEH2_END;
    }

Done:
    ExReleaseResourceLite(Resource);
    KeLeaveCriticalRegion();

    if (NT_SUCCESS(Status) && !Paging && BooleanFlagOn(FileObject->Flags, FO_SYNCHRONOUS_IO))
        FileObject->CurrentByteOffset.QuadPart = ByteOffset.QuadPart + Information;

    return UdfsCompleteRequest(Irp, Status, NT_SUCCESS(Status) ? Information : 0);
}
