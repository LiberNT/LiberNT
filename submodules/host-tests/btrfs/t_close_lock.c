/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deleting or shrinking a file holds the volume resource while an unused image of the file is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#include "drivers/filesystems/btrfs/fileinfo.c"
#include <hostrt.h>

BOOLEAN BtrfsIsFsDevice(PDEVICE_OBJECT DeviceObject)
{
    return FALSE;
}

NTSTATUS BtrfsCompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    return Status;
}

static BTRFS_VCB Vcb;
static FILE_INFORMATION_CLASS Request;
static ULONG Closes;

/* Closing the last reference of an unused image sends IRP_MJ_CLOSE, which takes the volume resource exclusively */
static VOID CloseImage(VOID)
{
    Closes++;
    HOST_CHECK_MSG(ExIsResourceAcquiredExclusiveLite(&Vcb.Resource), "class %u closes the image without the volume resource",
                   (unsigned)Request);
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    CloseImage();
    return TRUE;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize)
{
    CloseImage();
    return FALSE;
}

static VOID Run(FILE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, NTSTATUS Expected)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static WCHAR Name[] = L"\\a.dll";
    static BTRFS_FCB Fcb;
    static BTRFS_CCB Ccb;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Ccb, sizeof(Ccb));
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Fcb.MainResource);
    Vcb.Writable = TRUE;
    Fcb.Signature = BTRFS_FCB_SIGNATURE;
    Ccb.Signature = BTRFS_CCB_SIGNATURE;
    Ccb.ParentInode = 256;
    RtlInitUnicodeString(&Ccb.FullName, Name);
    Fcb.Vcb = &Vcb;
    Fcb.Header.FileSize.QuadPart = 0x3000;
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = Class;
    Stack->Parameters.SetFile.Length = Length;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Request = Class;
    Closes = 0;

    Status = BtrfsDispatchSetInformation(&Device, Irp);
    HOST_CHECK_MSG(Status == Expected && Fcb.DeletePending == NT_SUCCESS(Expected) && Closes == 1, "class %u returned 0x%08X", (unsigned)Class,
                   (unsigned)Status);
    HOST_CHECK_MSG(!Vcb.Resource.ActiveCount && !Fcb.MainResource.ActiveCount, "class %u leaves a resource held",
                   (unsigned)Class);
}

int main(void)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile = { .EndOfFile.QuadPart = 0x1000 };
    FILE_ALLOCATION_INFORMATION Allocation = { .AllocationSize.QuadPart = 0x1000 };
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    FILE_DISPOSITION_INFORMATION_EX DispositionEx = { FILE_DISPOSITION_DELETE };

    Run(FileDispositionInformation, &Disposition, sizeof(Disposition), STATUS_SUCCESS);
    Run(FileDispositionInformationEx, &DispositionEx, sizeof(DispositionEx), STATUS_SUCCESS);
    Run(FileEndOfFileInformation, &EndOfFile, sizeof(EndOfFile), STATUS_USER_MAPPED_FILE);
    Run(FileAllocationInformation, &Allocation, sizeof(Allocation), STATUS_USER_MAPPED_FILE);
    return HOST_CHECK_DONE();
}
