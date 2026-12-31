/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the VPB of a disk device across attachment and deletion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ntdddisk.h>

#define NDEBUG
#include <debug.h>

#define TEST_DISK_BYTES (1024 * 1024)
#define TEST_SECTOR_BYTES 512
#define TEST_VPB_TAG ' BPV'

static PDEVICE_OBJECT TestDisk;
static PDEVICE_OBJECT TestVolume;
static LONG TestCloseVpbReferences;
static PVPB TestWatchedVpb;
static PDEVICE_OBJECT TestCloseDevice;
static PDEVICE_OBJECT TestVerifyTarget;
static PDEVICE_OBJECT TestVerifyParameter;
static PVPB TestVerifyVpb;
static ULONG TestVerifyMinor;
static NTSTATUS TestVerifyResult;
static PVPB TestVerifyNextVpb;
static PDEVICE_OBJECT TestChangedFileSystem;
static PDEVICE_OBJECT TestChangedVolume;
static NTSTATUS TestChangedStatus;
static PVPB TestChangedVpb;
static VPB TestChangedVpbCopy;
static LONG TestChangedMounts;
static const UCHAR *TestSector0;

static
NTSTATUS
TestDiskComplete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
TestDiskIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    ULONG OutputLength = IoStackLocation->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    PVOID Data;

    if (IoStackLocation->MajorFunction == IRP_MJ_CLOSE && TestWatchedVpb != NULL)
    {
        TestCloseDevice = DeviceObject;
        InterlockedExchange(&TestCloseVpbReferences, (LONG)TestWatchedVpb->ReferenceCount);
    }
    if (IoStackLocation->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL)
    {
        TestVerifyTarget = DeviceObject;
        TestVerifyMinor = IoStackLocation->MinorFunction;
        TestVerifyParameter = IoStackLocation->Parameters.VerifyVolume.DeviceObject;
        TestVerifyVpb = IoStackLocation->Parameters.VerifyVolume.Vpb;
        if (TestVerifyNextVpb != NULL)
        {
            KIRQL OldIrql;

            IoAcquireVpbSpinLock(&OldIrql);
            TestDisk->Vpb = TestVerifyNextVpb;
            IoReleaseVpbSpinLock(OldIrql);
        }
        return TestDiskComplete(Irp, TestVerifyResult, 0);
    }
    if (IoStackLocation->MajorFunction == IRP_MJ_READ)
    {
        ULONG Length = IoStackLocation->Parameters.Read.Length;

        Data = Irp->MdlAddress ? MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority) : Irp->UserBuffer;
        if (Data == NULL)
            return TestDiskComplete(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        RtlZeroMemory(Data, Length);
        if (TestSector0 != NULL &&
            IoStackLocation->Parameters.Read.ByteOffset.QuadPart >= 0 &&
            IoStackLocation->Parameters.Read.ByteOffset.QuadPart < TEST_SECTOR_BYTES)
        {
            ULONG Offset = (ULONG)IoStackLocation->Parameters.Read.ByteOffset.QuadPart;
            ULONG Copy = min(Length, TEST_SECTOR_BYTES - Offset);
            RtlCopyMemory(Data, TestSector0 + Offset, Copy);
        }
        return TestDiskComplete(Irp, STATUS_SUCCESS, Length);
    }
    if (IoStackLocation->MajorFunction != IRP_MJ_DEVICE_CONTROL &&
        IoStackLocation->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL)
    {
        return TestDiskComplete(Irp, STATUS_SUCCESS, 0);
    }

    switch (IoStackLocation->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_DISK_GET_DRIVE_GEOMETRY:
        {
            PDISK_GEOMETRY Geometry = Buffer;

            if (OutputLength < sizeof(*Geometry))
                return TestDiskComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            RtlZeroMemory(Geometry, sizeof(*Geometry));
            Geometry->Cylinders.QuadPart = TEST_DISK_BYTES / (TEST_SECTOR_BYTES * 32);
            Geometry->MediaType = FixedMedia;
            Geometry->TracksPerCylinder = 1;
            Geometry->SectorsPerTrack = 32;
            Geometry->BytesPerSector = TEST_SECTOR_BYTES;
            return TestDiskComplete(Irp, STATUS_SUCCESS, sizeof(*Geometry));
        }
        case IOCTL_DISK_GET_PARTITION_INFO:
        {
            PPARTITION_INFORMATION Partition = Buffer;

            if (OutputLength < sizeof(*Partition))
                return TestDiskComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            RtlZeroMemory(Partition, sizeof(*Partition));
            Partition->PartitionLength.QuadPart = TEST_DISK_BYTES;
            Partition->PartitionNumber = 1;
            Partition->RecognizedPartition = TRUE;
            return TestDiskComplete(Irp, STATUS_SUCCESS, sizeof(*Partition));
        }
        case IOCTL_DISK_GET_LENGTH_INFO:
        {
            PGET_LENGTH_INFORMATION Length = Buffer;

            if (OutputLength < sizeof(*Length))
                return TestDiskComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            Length->Length.QuadPart = TEST_DISK_BYTES;
            return TestDiskComplete(Irp, STATUS_SUCCESS, sizeof(*Length));
        }
        case IOCTL_DISK_CHECK_VERIFY:
        case IOCTL_STORAGE_CHECK_VERIFY:
        case IOCTL_STORAGE_CHECK_VERIFY2:
            return TestDiskComplete(Irp, STATUS_SUCCESS, 0);
        default:
            return TestDiskComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static PDRIVER_DISPATCH TestSavedDispatch[IRP_MJ_MAXIMUM_FUNCTION + 1];
static PDEVICE_OBJECT TestRaceFileSystem;
static PDEVICE_OBJECT TestRaceDisk;
static PVPB TestRaceVpb;
static KEVENT TestRaceInMount;
static KEVENT TestRaceProceed;
static CSHORT TestRaceVpbType;
static PDEVICE_OBJECT TestRaceVpbRealDevice;
static LONG TestRaceMounts;
static NTSTATUS TestRaceCreateStatus;
static PDEVICE_OBJECT TestFailingFileSystem;
static PDEVICE_OBJECT TestNextFileSystem;
static NTSTATUS TestFailingStatus;
static LONG TestFailingMounts;
static LONG TestNextMounts;

static
NTSTATUS
TestRaceFileSystemIrp(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    LARGE_INTEGER Timeout;
    PVPB Vpb;

    if (IoStackLocation->MajorFunction != IRP_MJ_FILE_SYSTEM_CONTROL ||
        IoStackLocation->MinorFunction != IRP_MN_MOUNT_VOLUME)
    {
        return TestDiskComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    if (IoStackLocation->Parameters.MountVolume.DeviceObject != TestRaceDisk)
        return TestDiskComplete(Irp, STATUS_UNRECOGNIZED_VOLUME, 0);

    Vpb = IoStackLocation->Parameters.MountVolume.Vpb;
    TestRaceVpb = Vpb;
    InterlockedIncrement(&TestRaceMounts);
    KeSetEvent(&TestRaceInMount, IO_NO_INCREMENT, FALSE);
    Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
    KeWaitForSingleObject(&TestRaceProceed, Executive, KernelMode, FALSE, &Timeout);
    TestRaceVpbType = Vpb->Type;
    TestRaceVpbRealDevice = Vpb->RealDevice;
    return TestDiskComplete(Irp, STATUS_UNSUCCESSFUL, 0);
}

static
NTSTATUS
TestFileSystemIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    if (IoStackLocation->MajorFunction != IRP_MJ_FILE_SYSTEM_CONTROL ||
        IoStackLocation->MinorFunction != IRP_MN_MOUNT_VOLUME)
    {
        return TestDiskComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    if (IoStackLocation->Parameters.MountVolume.DeviceObject != TestDisk)
        return TestDiskComplete(Irp, STATUS_UNRECOGNIZED_VOLUME, 0);
    if (DeviceObject == TestNextFileSystem)
    {
        InterlockedIncrement(&TestNextMounts);
        return TestDiskComplete(Irp, STATUS_UNRECOGNIZED_VOLUME, 0);
    }
    InterlockedIncrement(&TestFailingMounts);
    return TestDiskComplete(Irp, TestFailingStatus, 0);
}

static
NTSTATUS
TestChangedFileSystemIrp(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    PVPB Vpb = IoStackLocation->Parameters.MountVolume.Vpb;

    if (IoStackLocation->MajorFunction != IRP_MJ_FILE_SYSTEM_CONTROL ||
        IoStackLocation->MinorFunction != IRP_MN_MOUNT_VOLUME)
    {
        return TestDiskComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    if (IoStackLocation->Parameters.MountVolume.DeviceObject != TestDisk)
        return TestDiskComplete(Irp, STATUS_UNRECOGNIZED_VOLUME, 0);

    InterlockedIncrement(&TestChangedMounts);
    TestChangedVpb = Vpb;
    TestChangedVpbCopy = *Vpb;
    if (NT_SUCCESS(TestChangedStatus))
        Vpb->DeviceObject = TestChangedVolume;
    return TestDiskComplete(Irp, TestChangedStatus, 0);
}

static
NTSTATUS
NTAPI
TestDiskDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (DeviceObject == TestDisk || (TestVolume != NULL && DeviceObject == TestVolume))
        return TestDiskIrp(DeviceObject, Irp, Stack);
    if (TestChangedFileSystem != NULL && DeviceObject == TestChangedFileSystem)
        return TestChangedFileSystemIrp(Irp, Stack);
    if (TestRaceFileSystem != NULL && DeviceObject == TestRaceFileSystem)
        return TestRaceFileSystemIrp(Irp, Stack);
    if (TestFailingFileSystem != NULL && (DeviceObject == TestFailingFileSystem || DeviceObject == TestNextFileSystem))
        return TestFileSystemIrp(DeviceObject, Irp, Stack);
    ASSERT(TestSavedDispatch[Stack->MajorFunction] != NULL);
    return TestSavedDispatch[Stack->MajorFunction](DeviceObject, Irp);
}

static
NTSTATUS
TestOpenVolume(
    _In_ PCWSTR Path,
    _In_ ULONG Disposition,
    _In_ ULONG Options,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    *Handle = NULL;
    return ZwCreateFile(Handle, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus, NULL,
                        FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE, Disposition,
                        Options | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

/* A volume no file system recognizes gets RAW only when the volume itself is opened, never for a file on it */
static
VOID
TestRawMount(VOID)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ,
                                    IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtestRawVolume");
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Disk;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Index;

    Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Disk->Flags |= DO_DIRECT_IO;
    Disk->AlignmentRequirement = FILE_WORD_ALIGNMENT;
    TestDisk = Disk;
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
    {
        TestSavedDispatch[Majors[Index]] = KmtDriverObject->MajorFunction[Majors[Index]];
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestDiskDispatch);
    }
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;

    Status = TestOpenVolume(L"\\Device\\KmtestRawVolume\\file.txt", FILE_OPEN_IF, FILE_NON_DIRECTORY_FILE, &Handle);
    ok_eq_hex(Status, STATUS_UNRECOGNIZED_VOLUME);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    ok_eq_hex(Disk->Vpb->Flags & (VPB_MOUNTED | VPB_RAW_MOUNT), 0);

    Status = TestOpenVolume(L"\\Device\\KmtestRawVolume", FILE_OPEN, 0, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Disk->Vpb->Flags & (VPB_MOUNTED | VPB_RAW_MOUNT), VPB_MOUNTED);
    if (NT_SUCCESS(Status))
    {
        Status = ZwFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Handle);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestSavedDispatch[Majors[Index]]);
    IoDeleteDevice(Disk);
    TestDisk = NULL;
}

static
VOID
TestCorruptNtfsRawMount(VOID)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ,
                                    IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtestCorruptNtfs");
    UCHAR BootSector[TEST_SECTOR_BYTES];
    USHORT BytesPerSector = TEST_SECTOR_BYTES;
    ULONGLONG SectorsInVolume = (TEST_DISK_BYTES / TEST_SECTOR_BYTES) - 1;
    ULONGLONG MftLcn = 4;
    ULONGLONG MftMirrLcn = 2;
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Disk;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(BootSector, sizeof(BootSector));
    BootSector[0] = 0xEB;
    BootSector[1] = 0x52;
    BootSector[2] = 0x90;
    RtlCopyMemory(&BootSector[3], "NTFS    ", 8);
    RtlCopyMemory(&BootSector[0x0B], &BytesPerSector, sizeof(BytesPerSector));
    BootSector[0x0D] = 8;
    BootSector[0x15] = 0xF8;
    RtlCopyMemory(&BootSector[0x28], &SectorsInVolume, sizeof(SectorsInVolume));
    RtlCopyMemory(&BootSector[0x30], &MftLcn, sizeof(MftLcn));
    RtlCopyMemory(&BootSector[0x38], &MftMirrLcn, sizeof(MftMirrLcn));
    BootSector[0x40] = (UCHAR)-10;
    BootSector[0x44] = (UCHAR)-12;
    BootSector[0x1FE] = 0x55;
    BootSector[0x1FF] = 0xAA;

    Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Disk->Flags |= DO_DIRECT_IO;
    Disk->AlignmentRequirement = FILE_WORD_ALIGNMENT;
    TestDisk = Disk;
    TestSector0 = BootSector;
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
    {
        TestSavedDispatch[Majors[Index]] = KmtDriverObject->MajorFunction[Majors[Index]];
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestDiskDispatch);
    }
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;

    Status = TestOpenVolume(L"\\Device\\KmtestCorruptNtfs\\file.txt", FILE_OPEN_IF, FILE_NON_DIRECTORY_FILE, &Handle);
    ok_eq_hex(Status, STATUS_DISK_CORRUPT_ERROR);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    ok_eq_hex(Disk->Vpb->Flags & (VPB_MOUNTED | VPB_RAW_MOUNT), 0);

    Status = TestOpenVolume(L"\\Device\\KmtestCorruptNtfs", FILE_OPEN, 0, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Disk->Vpb->Flags & (VPB_MOUNTED | VPB_RAW_MOUNT), VPB_MOUNTED);
    if (NT_SUCCESS(Status))
    {
        struct
        {
            FILE_FS_ATTRIBUTE_INFORMATION Info;
            WCHAR FsName[8];
        } FsAttr;

        Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, &FsAttr, sizeof(FsAttr), FileFsAttributeInformation);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_ulong(FsAttr.Info.FileSystemNameLength, 3UL * sizeof(WCHAR));
            ok(RtlCompareMemory(FsAttr.Info.FileSystemName, L"RAW", 3 * sizeof(WCHAR)) == 3 * sizeof(WCHAR),
               "Expected RAW file system\n");
        }
        Status = ZwFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = ZwFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = ZwFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Handle);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestSavedDispatch[Majors[Index]]);
    TestSector0 = NULL;
    IoDeleteDevice(Disk);
    TestDisk = NULL;
}

/* A fastfat-style failed mount: the stream file drops its VPB reference before the close, the swapped VPB stays */
static
VOID
TestStreamFileClose(VOID)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ,
                                    IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS };
    PDEVICE_OBJECT Disk, Volume;
    PFILE_OBJECT Stream;
    PVPB Mounted, Spare;
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Index;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &Volume);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Disk);
        return;
    }
    Volume->StackSize = Disk->StackSize + 1;
    TestDisk = Disk;
    TestVolume = Volume;
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
    {
        TestSavedDispatch[Majors[Index]] = KmtDriverObject->MajorFunction[Majors[Index]];
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestDiskDispatch);
    }
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;
    Volume->Flags &= ~DO_DEVICE_INITIALIZING;

    Mounted = Disk->Vpb;
    IoAcquireVpbSpinLock(&OldIrql);
    Mounted->DeviceObject = Volume;
    IoReleaseVpbSpinLock(OldIrql);

    Stream = IoCreateStreamFileObject(NULL, Disk);
    ok(Stream != NULL, "No stream file object\n");
    Spare = ExAllocatePoolWithTag(NonPagedPool, sizeof(VPB), TEST_VPB_TAG);
    ok(Spare != NULL, "No spare VPB\n");
    if (Stream != NULL && Spare != NULL)
    {
        ok_eq_pointer(Stream->DeviceObject, Disk);
        ok_eq_ulong(Mounted->ReferenceCount, 1UL);
        Stream->Vpb = Mounted;
        RtlZeroMemory(Spare, sizeof(VPB));
        Spare->Type = IO_TYPE_VPB;
        Spare->Size = sizeof(VPB);
        Spare->RealDevice = Disk;
        IoAcquireVpbSpinLock(&OldIrql);
        Disk->Vpb = Spare;
        IoReleaseVpbSpinLock(OldIrql);

        TestCloseDevice = NULL;
        TestWatchedVpb = Mounted;
        TestCloseVpbReferences = -1;
        ObDereferenceObject(Stream);
        for (Index = 0; Index < 200 && InterlockedCompareExchange(&TestCloseVpbReferences, -1, -1) == -1; Index++)
        {
            LARGE_INTEGER Interval;

            Interval.QuadPart = -10LL * 1000 * 10;
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        }
        TestWatchedVpb = NULL;
        ok_eq_pointer(TestCloseDevice, Volume);
        ok_eq_long(TestCloseVpbReferences, 0L);
        ok_eq_ulong(Spare->ReferenceCount, 0UL);
        ok_eq_hex(Mounted->Type, IO_TYPE_VPB);
        ok_eq_pointer(Mounted->RealDevice, Disk);
        if (Mounted->Type == IO_TYPE_VPB && Mounted->RealDevice == Disk && Mounted->ReferenceCount == 0)
        {
            Mounted->DeviceObject = NULL;
            ExFreePool(Mounted);
        }
    }
    else
    {
        if (Stream != NULL)
            ObDereferenceObject(Stream);
        if (Spare != NULL)
            ExFreePoolWithTag(Spare, TEST_VPB_TAG);
        IoAcquireVpbSpinLock(&OldIrql);
        Mounted->DeviceObject = NULL;
        IoReleaseVpbSpinLock(OldIrql);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestSavedDispatch[Majors[Index]]);
    IoDeleteDevice(Volume);
    IoDeleteDevice(Disk);
    TestVolume = NULL;
    TestDisk = NULL;
}

/* A file system that fails a mount ends the search: a file open gets its error, a volume open gets RAW */
static
VOID
TestMountErrorRawFallback(
    _In_ NTSTATUS FailingStatus)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ, IRP_MJ_DEVICE_CONTROL,
                                    IRP_MJ_INTERNAL_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS, IRP_MJ_FILE_SYSTEM_CONTROL };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtestMountError");
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        WCHAR Name[8];
    } Attributes;
    PDEVICE_OBJECT Disk, Failing, Next;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Index;

    Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &Failing);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Disk);
        return;
    }
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &Next);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Failing);
        IoDeleteDevice(Disk);
        return;
    }
    Disk->Flags |= DO_DIRECT_IO;
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;
    TestDisk = Disk;
    TestFailingFileSystem = Failing;
    TestNextFileSystem = Next;
    TestFailingStatus = FailingStatus;
    TestFailingMounts = 0;
    TestNextMounts = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
    {
        TestSavedDispatch[Majors[Index]] = KmtDriverObject->MajorFunction[Majors[Index]];
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestDiskDispatch);
    }
    IoRegisterFileSystem(Next);
    IoRegisterFileSystem(Failing);

    Status = TestOpenVolume(L"\\Device\\KmtestMountError\\file.txt", FILE_OPEN, FILE_NON_DIRECTORY_FILE, &Handle);
    ok_eq_hex(Status, FailingStatus);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    ok_eq_long(TestFailingMounts, 1L);
    ok_eq_long(TestNextMounts, 0L);
    ok_eq_hex(Disk->Vpb->Flags & VPB_MOUNTED, 0);

    Status = TestOpenVolume(L"\\Device\\KmtestMountError", FILE_OPEN, 0, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(TestFailingMounts, 2L);
    ok_eq_long(TestNextMounts, 0L);
    ok_eq_hex(Disk->Vpb->Flags & VPB_MOUNTED, VPB_MOUNTED);
    if (NT_SUCCESS(Status))
    {
        Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, &Attributes, sizeof(Attributes), FileFsAttributeInformation);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_ulong(Attributes.Info.FileSystemNameLength, 3UL * sizeof(WCHAR));
            ok(RtlCompareMemory(Attributes.Info.FileSystemName, L"RAW", 3 * sizeof(WCHAR)) == 3 * sizeof(WCHAR),
               "Expected RAW file system\n");
        }
        Status = ZwFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Handle);
    }

    IoUnregisterFileSystem(Failing);
    IoUnregisterFileSystem(Next);
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestSavedDispatch[Majors[Index]]);
    TestFailingFileSystem = NULL;
    TestNextFileSystem = NULL;
    TestDisk = NULL;
    IoDeleteDevice(Next);
    IoDeleteDevice(Failing);
    IoDeleteDevice(Disk);
}

/* A file system registration readies the control device, so that filters may attach to it from the notification */
static
VOID
TestFileSystemRegistration(VOID)
{
    PDEVICE_OBJECT FileSystem;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &FileSystem);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_hex(FileSystem->Flags & DO_DEVICE_INITIALIZING, DO_DEVICE_INITIALIZING);

    IoRegisterFileSystem(FileSystem);
    ok_eq_hex(FileSystem->Flags & DO_DEVICE_INITIALIZING, 0);

    IoUnregisterFileSystem(FileSystem);
    IoDeleteDevice(FileSystem);
}

/* A verify names the file system's volume device, the one a file system finds its volume control block in */
static
VOID
TestVerifyVolume(VOID)
{
    PDEVICE_OBJECT Disk, Volume;
    KIRQL OldIrql;
    NTSTATUS Status;
    PVPB Vpb;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &Volume);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Disk);
        return;
    }
    Volume->StackSize = Disk->StackSize + 1;
    TestDisk = Disk;
    TestVolume = Volume;
    TestSavedDispatch[IRP_MJ_FILE_SYSTEM_CONTROL] = KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL];
    InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL], (PVOID)TestDiskDispatch);
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;
    Volume->Flags &= ~DO_DEVICE_INITIALIZING;

    Vpb = Disk->Vpb;
    IoAcquireVpbSpinLock(&OldIrql);
    Vpb->DeviceObject = Volume;
    Vpb->Flags |= VPB_MOUNTED;
    IoReleaseVpbSpinLock(OldIrql);
    Disk->Flags |= DO_VERIFY_VOLUME;

    TestVerifyTarget = NULL;
    TestVerifyParameter = NULL;
    TestVerifyVpb = NULL;
    TestVerifyMinor = MAXULONG;
    Status = IoVerifyVolume(Disk, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_pointer(TestVerifyTarget, Volume);
    ok_eq_hex(TestVerifyMinor, (ULONG)IRP_MN_VERIFY_VOLUME);
    ok_eq_pointer(TestVerifyParameter, Volume);
    ok_eq_pointer(TestVerifyVpb, Vpb);
    ok_eq_ulong(Vpb->ReferenceCount, 0UL);

    Disk->Flags &= ~DO_VERIFY_VOLUME;
    IoAcquireVpbSpinLock(&OldIrql);
    Vpb->Flags &= ~VPB_MOUNTED;
    Vpb->DeviceObject = NULL;
    IoReleaseVpbSpinLock(OldIrql);
    InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL],
                               (PVOID)TestSavedDispatch[IRP_MJ_FILE_SYSTEM_CONTROL]);
    IoDeleteDevice(Volume);
    IoDeleteDevice(Disk);
    TestVolume = NULL;
    TestDisk = NULL;
}

static
VOID
TestVerifyChangedVolume(
    _In_ USHORT Flags,
    _In_ ULONG References,
    _In_ NTSTATUS VerifyResult,
    _In_ NTSTATUS MountStatus,
    _In_ BOOLEAN Swapped)
{
    PDEVICE_OBJECT Devices[4];
    PDEVICE_OBJECT Disk, Volume;
    BOOLEAN Mounted = (Flags & VPB_MOUNTED) != 0;
    BOOLEAN OldKept = Mounted || References != 0;
    BOOLEAN Mounts = !Mounted || VerifyResult == STATUS_WRONG_VOLUME;
    BOOLEAN NewMounted = Mounts && NT_SUCCESS(MountStatus);
    PVPB OldVpb, Spare;
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Index;

    Spare = ExAllocatePoolWithTag(NonPagedPool, sizeof(VPB), TEST_VPB_TAG);
    ok(Spare != NULL, "No spare VPB\n");
    if (Spare == NULL)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Devices); Index++)
    {
        Status = IoCreateDevice(KmtDriverObject, 0, NULL, Index == 0 ? FILE_DEVICE_DISK : FILE_DEVICE_DISK_FILE_SYSTEM,
                                0, FALSE, &Devices[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            while (Index-- != 0)
                IoDeleteDevice(Devices[Index]);
            ExFreePoolWithTag(Spare, TEST_VPB_TAG);
            return;
        }
        if (Index != 0)
            Devices[Index]->StackSize = Devices[0]->StackSize + 1;
        Devices[Index]->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    Disk = Devices[0];
    Volume = Devices[1];
    RtlZeroMemory(Spare, sizeof(VPB));
    Spare->Type = IO_TYPE_VPB;
    Spare->Size = sizeof(VPB);
    Spare->RealDevice = Disk;

    TestDisk = Disk;
    TestVolume = Volume;
    TestChangedVolume = Devices[2];
    TestChangedFileSystem = Devices[3];
    TestSavedDispatch[IRP_MJ_FILE_SYSTEM_CONTROL] = KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL];
    InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL],
                               (PVOID)TestDiskDispatch);
    IoRegisterFileSystem(TestChangedFileSystem);

    OldVpb = Disk->Vpb;
    IoAcquireVpbSpinLock(&OldIrql);
    OldVpb->ReferenceCount = References;
    OldVpb->Flags |= Flags;
    OldVpb->DeviceObject = Mounted ? Volume : NULL;
    IoReleaseVpbSpinLock(OldIrql);

    TestVerifyResult = VerifyResult;
    TestVerifyNextVpb = Swapped ? Spare : NULL;
    TestVerifyVpb = NULL;
    TestChangedStatus = MountStatus;
    TestChangedMounts = 0;
    TestChangedVpb = NULL;
    RtlZeroMemory(&TestChangedVpbCopy, sizeof(TestChangedVpbCopy));
    Status = IoVerifyVolume(Disk, FALSE);
    ok_eq_hex(Status, Mounted ? VerifyResult : STATUS_SUCCESS);
    ok_eq_pointer(TestVerifyVpb, Mounted ? OldVpb : NULL);
    ok_eq_long(TestChangedMounts, Mounts ? 1L : 0L);
    if (OldKept)
    {
        ok_eq_ulong(OldVpb->ReferenceCount, References);
        ok_eq_hex(OldVpb->Flags, Flags);
        ok_eq_pointer(OldVpb->DeviceObject, Mounted ? Volume : NULL);
    }
    ok_eq_bool(Disk->Vpb == OldVpb, !Mounts);
    if (TestChangedMounts != 0)
    {
        ok_eq_pointer(TestChangedVpb, Disk->Vpb);
        ok(TestChangedVpb != Spare, "The VPB of the file system was used\n");
        ok_eq_hex(TestChangedVpbCopy.Type, IO_TYPE_VPB);
        ok_eq_hex(TestChangedVpbCopy.Size, sizeof(VPB));
        ok_eq_hex(TestChangedVpbCopy.Flags, 0);
        ok_eq_ulong(TestChangedVpbCopy.ReferenceCount, 0UL);
        ok_eq_pointer(TestChangedVpbCopy.RealDevice, Disk);
        ok_eq_pointer(TestChangedVpbCopy.DeviceObject, NULL);
        ok_eq_hex(Disk->Vpb->Flags & VPB_MOUNTED, NewMounted ? VPB_MOUNTED : 0);
        ok_eq_pointer(Disk->Vpb->DeviceObject, NewMounted ? TestChangedVolume : NULL);
        ok_eq_ulong(Disk->Vpb->ReferenceCount, 0UL);
    }

    IoUnregisterFileSystem(TestChangedFileSystem);
    if (TestChangedMounts != 0 && NT_SUCCESS(MountStatus))
        ObDereferenceObject(Disk);
    IoAcquireVpbSpinLock(&OldIrql);
    Disk->Vpb->Flags &= ~VPB_MOUNTED;
    Disk->Vpb->DeviceObject = NULL;
    Disk->Vpb->ReferenceCount = 0;
    IoReleaseVpbSpinLock(OldIrql);
    if (Disk->Vpb != OldVpb && OldKept)
        ExFreePool(OldVpb);
    if (Disk->Vpb != Spare)
        ExFreePoolWithTag(Spare, TEST_VPB_TAG);
    InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL],
                               (PVOID)TestSavedDispatch[IRP_MJ_FILE_SYSTEM_CONTROL]);
    TestVerifyResult = STATUS_SUCCESS;
    TestVerifyNextVpb = NULL;
    TestChangedFileSystem = NULL;
    TestChangedVolume = NULL;
    TestVolume = NULL;
    for (Index = RTL_NUMBER_OF(Devices); Index-- != 0;)
        IoDeleteDevice(Devices[Index]);
    TestDisk = NULL;
}

static
VOID
NTAPI
TestRaceOpenThread(
    _In_ PVOID Context)
{
    HANDLE Handle;

    UNREFERENCED_PARAMETER(Context);

    TestRaceCreateStatus = TestOpenVolume(L"\\Device\\KmtestMountRace\\file.txt", FILE_OPEN, FILE_NON_DIRECTORY_FILE, &Handle);
    if (NT_SUCCESS(TestRaceCreateStatus))
        ZwClose(Handle);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* A storage device deleted while a file system mounts it keeps its VPB until the mount returns */
static
VOID
TestMountDeleteRace(VOID)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLEANUP, IRP_MJ_CLOSE, IRP_MJ_READ, IRP_MJ_DEVICE_CONTROL,
                                    IRP_MJ_INTERNAL_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS, IRP_MJ_FILE_SYSTEM_CONTROL };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtestMountRace");
    PDEVICE_OBJECT Disk, FileSystem;
    LARGE_INTEGER Timeout;
    BOOLEAN Deleted = FALSE;
    HANDLE Thread, Handle;
    NTSTATUS Status;
    ULONG Index;
    PVPB Vpb;

    Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &FileSystem);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Disk);
        return;
    }
    Disk->Flags |= DO_DIRECT_IO;
    Disk->Flags &= ~DO_DEVICE_INITIALIZING;
    Vpb = Disk->Vpb;
    ok(Vpb != NULL, "A disk device has no VPB\n");

    TestDisk = Disk;
    TestRaceDisk = Disk;
    TestRaceFileSystem = FileSystem;
    TestRaceVpb = NULL;
    TestRaceVpbType = 0;
    TestRaceVpbRealDevice = NULL;
    TestRaceMounts = 0;
    TestRaceCreateStatus = STATUS_PENDING;
    KeInitializeEvent(&TestRaceInMount, NotificationEvent, FALSE);
    KeInitializeEvent(&TestRaceProceed, NotificationEvent, FALSE);
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
    {
        TestSavedDispatch[Majors[Index]] = KmtDriverObject->MajorFunction[Majors[Index]];
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestDiskDispatch);
    }
    IoRegisterFileSystem(FileSystem);

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, TestRaceOpenThread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
        Status = KeWaitForSingleObject(&TestRaceInMount, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status == STATUS_SUCCESS)
        {
            ok_eq_pointer(TestRaceVpb, Vpb);
            IoDeleteDevice(Disk);
            Deleted = TRUE;
            ok_eq_pointer(Disk->Vpb, Vpb);
            ok_eq_hex(Vpb->Type, IO_TYPE_VPB);
            ok_eq_pointer(Vpb->RealDevice, Disk);
        }
        KeSetEvent(&TestRaceProceed, IO_NO_INCREMENT, FALSE);
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);

        ok_eq_long(TestRaceMounts, 1L);
        ok_eq_hex(TestRaceVpbType, IO_TYPE_VPB);
        ok_eq_pointer(TestRaceVpbRealDevice, Disk);
        ok_eq_hex(TestRaceCreateStatus, STATUS_UNSUCCESSFUL);
    }

    Status = TestOpenVolume(L"\\Device\\KmtestMountRace", FILE_OPEN, 0, &Handle);
    ok_eq_hex(Status, Deleted ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);

    IoUnregisterFileSystem(FileSystem);
    for (Index = 0; Index < RTL_NUMBER_OF(Majors); Index++)
        InterlockedExchangePointer((PVOID *)&KmtDriverObject->MajorFunction[Majors[Index]], (PVOID)TestSavedDispatch[Majors[Index]]);
    TestRaceFileSystem = NULL;
    TestRaceDisk = NULL;
    TestDisk = NULL;
    IoDeleteDevice(FileSystem);
    if (!Deleted)
        IoDeleteDevice(Disk);
}

static
VOID
TestSwappedVpb(VOID)
{
    PDEVICE_OBJECT Disk;
    PVPB Old, Swap;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Old = Disk->Vpb;
    ok(Old != NULL, "A disk device has no VPB\n");
    Swap = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), 'pwSV');
    ok(Swap != NULL, "No memory for the swap VPB\n");
    if (Old == NULL || Swap == NULL)
    {
        if (Swap != NULL)
            ExFreePoolWithTag(Swap, 'pwSV');
        IoDeleteDevice(Disk);
        return;
    }

    Swap->Type = IO_TYPE_VPB;
    Swap->Size = sizeof(VPB);
    Swap->RealDevice = Disk;
    Disk->Vpb = Swap;
    ExFreePoolWithTag(Old, TEST_VPB_TAG);

    IoDeleteDevice(Disk);
    ok(TRUE, "Deleting a disk whose file system swapped its VPB stopped the system\n");
}

START_TEST(IoVpb)
{
    PDEVICE_OBJECT Lower, Disk, AttachedTo;
    NTSTATUS Status;
    PVPB Vpb;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Lower);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_pointer(Lower->Vpb, NULL);

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK, 0, FALSE, &Disk);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Lower);
        return;
    }

    Vpb = Disk->Vpb;
    ok(Vpb != NULL, "A disk device has no VPB\n");
    if (Vpb != NULL)
    {
        ok_eq_pointer(Vpb->RealDevice, Disk);
        ok_eq_ulong(Vpb->ReferenceCount, 0UL);
        ok_eq_hex(Vpb->Flags & VPB_MOUNTED, 0);
    }

    AttachedTo = IoAttachDeviceToDeviceStack(Disk, Lower);
    ok_eq_pointer(AttachedTo, NULL);
    if (AttachedTo != NULL)
        IoDetachDevice(Lower);
    Lower->Flags &= ~DO_DEVICE_INITIALIZING;

    AttachedTo = IoAttachDeviceToDeviceStack(Disk, Lower);
    ok_eq_pointer(AttachedTo, Lower);
    ok_eq_pointer(Disk->Vpb, Vpb);
    if (Disk->Vpb != NULL)
        ok_eq_pointer(Disk->Vpb->RealDevice, Disk);
    ok_eq_pointer(Lower->Vpb, NULL);
    ok_eq_int(Disk->StackSize, Lower->StackSize + 1);

    if (AttachedTo != NULL)
        IoDetachDevice(Lower);

    IoDeleteDevice(Disk);
    IoDeleteDevice(Lower);

    TestRawMount();
    TestCorruptNtfsRawMount();
    TestMountErrorRawFallback(STATUS_DISK_CORRUPT_ERROR);
    TestMountErrorRawFallback(STATUS_NO_MEDIA_IN_DEVICE);
    TestFileSystemRegistration();
    TestStreamFileClose();
    TestVerifyVolume();
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_WRONG_VOLUME, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_NO_MEDIA_IN_DEVICE, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_IO_DEVICE_ERROR, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_SUCCESS, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_WRONG_VOLUME, STATUS_DISK_CORRUPT_ERROR, TRUE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_WRONG_VOLUME, STATUS_SUCCESS, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 2, STATUS_WRONG_VOLUME, STATUS_SUCCESS, TRUE);
    TestVerifyChangedVolume(VPB_MOUNTED, 0, STATUS_WRONG_VOLUME, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED, 0, STATUS_WRONG_VOLUME, STATUS_SUCCESS, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED | VPB_REMOVE_PENDING, 2, STATUS_WRONG_VOLUME, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED | VPB_REMOVE_PENDING, 2, STATUS_WRONG_VOLUME, STATUS_SUCCESS, FALSE);
    TestVerifyChangedVolume(VPB_MOUNTED | VPB_REMOVE_PENDING, 2, STATUS_WRONG_VOLUME, STATUS_SUCCESS, TRUE);
    TestVerifyChangedVolume(0, 2, STATUS_SUCCESS, STATUS_SUCCESS, FALSE);
    TestVerifyChangedVolume(0, 2, STATUS_SUCCESS, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestVerifyChangedVolume(0, 0, STATUS_SUCCESS, STATUS_SUCCESS, FALSE);
    TestVerifyChangedVolume(0, 0, STATUS_SUCCESS, STATUS_DISK_CORRUPT_ERROR, FALSE);
    TestMountDeleteRace();
    TestSwappedVpb();
}
