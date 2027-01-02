/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check paging retries, user buffers and the state left by empty synchronous writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/read.c"
#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static FileRecordHeader Header;
static Attribute AttributeData;
static UCHAR Page[PAGE_SIZE], Data[PAGE_SIZE];
static ULONG Transfers, Depth, Refreshes, SizeWrites;
static BOOLEAN Gate, DismountOnAcquire, UserRead;
static UCHAR Mapping[PAGE_SIZE];
static KPROCESSOR_MODE LockMode;

VOID NTAPI KeEnterCriticalRegion(VOID) { Depth++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { HOST_CHECK(Depth); Depth--; }
BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return Depth != 0; }
PIRP NTAPI IoGetTopLevelIrp(VOID) { return (PIRP)FSRTL_CACHE_TOP_LEVEL_IRP; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(!Gate);
    if (DismountOnAcquire)
    {
        DismountOnAcquire = FALSE;
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
    }
    Gate = TRUE;
}
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Gate); Gate = FALSE; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Disk) { return FALSE; }
BOOLEAN NtfsPagingFileIo(PVolumeContextBlock V, PFileContextBlock F, PIRP Irp, BOOLEAN Write, PNTSTATUS Status)
{
    return FALSE;
}
PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record) { return &Header; }
NTSTATUS NtfsFileRecordCheckDurableState(PNtfsFileRecord Record) { return STATUS_SUCCESS; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock V, PFileContextBlock F) { return STATUS_SUCCESS; }
PAttribute NtfsFileRecordGetAttribute(PNtfsFileRecord Record, AttributeType Type, PWSTR Name)
{
    return AttributeData.IsNonResident ? &AttributeData : NULL;
}
UINT64 NtfsAttributeGetPhysicalAllocationSize(PAttribute Item) { return Item->NonResident.AllocatedSize; }
NTSTATUS NtfsFileRecordSetWriteSize(PNtfsFileRecord Record, AttributeType Type, PWSTR Name,
                                    ULONGLONG EndOffset, ULONGLONG AllocationFloor)
{
    HOST_CHECK(Gate && ExIsResourceAcquiredExclusiveLite(&Stream.PagingIoResource));
    HOST_CHECK(Record == File.FileRec && Type == TypeData && Name == NULL);
    HOST_CHECK(EndOffset == 8 && AllocationFloor == 0);
    SizeWrites++;
    AttributeData.NonResident.DataSize = EndOffset;
    return STATUS_SUCCESS;
}
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(PNtfsFileRecord Record, UINT32 Mask) { return STATUS_SUCCESS; }
NTSTATUS NtfsRefreshFileSizes(PVolumeContextBlock V, PFileContextBlock F, PFILE_OBJECT Target) { Refreshes++; return STATUS_SUCCESS; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context,
                               POPLOCK_WAIT_COMPLETE_ROUTINE Complete, POPLOCK_FS_PREPOST_IRP PrePost)
{
    return STATUS_SUCCESS;
}
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK Lock, PIRP Irp) { return TRUE; }

BOOLEAN NTAPI FsRtlCheckLockForReadAccess(PFILE_LOCK Lock, PIRP Irp) { return TRUE; }

VOID NTAPI MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE AccessMode, LOCK_OPERATION Operation)
{
    HOST_CHECK(!UserRead || Operation == IoWriteAccess);
    LockMode = AccessMode;
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType,
                                         PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    Mdl->MappedSystemVa = UserRead ? Mapping : MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

static VOID CheckTransfer(PUCHAR Buffer, ULONG Length)
{
    if (UserRead)
    {
        HOST_CHECK(ExIsResourceAcquiredSharedLite(&Stream.MainResource));
        HOST_CHECK(Buffer == Mapping);
        HOST_CHECK(Length == sizeof(Page));
        Transfers++;
        return;
    }
    HOST_CHECK(Gate);
    HOST_CHECK(ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(Buffer != Page);
    HOST_CHECK(Length == sizeof(Page));
    Transfers++;
}

NTSTATUS NtfsFileRecordCopyData(PNtfsFileRecord Record, AttributeType Type, PWSTR Name,
                                PUCHAR Buffer, PULONG Length, ULONGLONG Offset)
{
    CheckTransfer(Buffer, *Length);
    RtlCopyMemory(Buffer, Data, *Length);
    *Length = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordWriteFileData(PNtfsFileRecord Record, AttributeType Type, PWSTR Name,
                                     PUCHAR Buffer, PULONG Length, PLARGE_INTEGER Offset)
{
    if (*Length == 0)
        return STATUS_SUCCESS;
    CheckTransfer(Buffer, *Length);
    RtlCopyMemory(Data, Buffer, *Length);
    return STATUS_SUCCESS;
}

static VOID EmptyWrite(LONGLONG Offset, ACCESS_MASK Access, BOOLEAN Paging, NTSTATUS Expected)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    PMDL Mdl = NULL;
    NTSTATUS Status;

    Stack->FileObject = &Object;
    Stack->MajorFunction = IRP_MJ_WRITE;
    Stack->Parameters.Write.Length = Paging ? sizeof(Page) : 0;
    Stack->Parameters.Write.ByteOffset.QuadPart = Offset;
    Irp->IoStatus.Information = 99;
    if (Paging)
    {
        Irp->Flags = IRP_PAGING_IO | IRP_NOCACHE;
        Mdl = IoAllocateMdl(Page, sizeof(Page), FALSE, FALSE, Irp);
        MmProbeAndLockPages(Mdl, KernelMode, IoReadAccess);
    }
    File.DesiredAccess = Access;
    File.NotifyFilter = 0;
    Object.CurrentByteOffset.QuadPart = 3;
    Object.Flags = FO_SYNCHRONOUS_IO;
    Refreshes = 0;
    Status = NtfsFsdWrite(&Device, Irp);
    HOST_CHECK(Status == Expected && Irp->IoStatus.Status == Expected);
    HOST_CHECK(Irp->IoStatus.Information == 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(Object.CurrentByteOffset.QuadPart == 3);
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == 8);
    HOST_CHECK(Object.Flags == FO_SYNCHRONOUS_IO);
    HOST_CHECK(!File.NotifyFilter && !File.ArchivePending);
    HOST_CHECK(!Refreshes);
    HOST_CHECK(!Volume.FileWrites.Count && !Volume.PagingWrites.Count);
    HOST_CHECK(!Depth && !Gate);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    if (Mdl)
    {
        HOST_CHECK(Irp->MdlAddress == Mdl && (Mdl->MdlFlags & MDL_PAGES_LOCKED));
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
    IoFreeIrp(Irp);
}

static VOID Transfer(BOOLEAN Write, BOOLEAN Fail)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    PMDL Mdl = IoAllocateMdl(Page, sizeof(Page), FALSE, FALSE, Irp);
    ULONG Allocations = HostPoolAllocations;
    ULONG Frees = HostPoolFrees;
    ULONG Flags = Object.Flags;
    NTSTATUS Status;

    Transfers = 0;
    Stack->FileObject = &Object;
    Stack->MajorFunction = Write ? IRP_MJ_WRITE : IRP_MJ_READ;
    Stack->Parameters.Read.Length = sizeof(Page);
    Irp->Flags = IRP_PAGING_IO | IRP_NOCACHE;
    MmProbeAndLockPages(Mdl, KernelMode, Write ? IoReadAccess : IoWriteAccess);
    Irp->IoStatus.Information = 99;
    HostPoolFailAfter = Fail ? 0 : -1;
    Status = Write ? NtfsFsdWrite(&Device, Irp) : NtfsFsdRead(&Device, Irp);
    HOST_CHECK(HostPoolFailAfter == -1);
    HOST_CHECK(Status == (Fail ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS));
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK(Irp->IoStatus.Information == (Fail ? 0 : sizeof(Page)));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees - Frees);
    HOST_CHECK(Transfers == (Fail ? 0 : 1));
    HOST_CHECK(Object.CurrentByteOffset.QuadPart == 7);
    HOST_CHECK(!Fail || Object.Flags == Flags);
    HOST_CHECK(!Depth && !Gate);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!Volume.PagingWrites.Count);
    HOST_CHECK(!Volume.FileWrites.Count);
    HOST_CHECK(Irp->MdlAddress == Mdl);
    HOST_CHECK(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    MmUnlockPages(Mdl);
    IoFreeMdl(Mdl);
    IoFreeIrp(Irp);
}

static VOID ReadToUserBuffer(AttributeType Type, BOOLEAN Fail)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Transfers = 0;
    LockMode = KernelMode;
    RtlZeroMemory(Page, sizeof(Page));
    RtlZeroMemory(Mapping, sizeof(Mapping));
    RtlFillMemory(Data, sizeof(Data), 0x3c);
    Stack->FileObject = &Object;
    Stack->MajorFunction = IRP_MJ_READ;
    Stack->Parameters.Read.Length = sizeof(Page);
    Irp->RequestorMode = UserMode;
    Irp->UserBuffer = Page;
    File.RequestedType = Type;
    UserRead = TRUE;
    HostPoolFailAfter = Fail ? 0 : -1;
    Status = NtfsFsdRead(&Device, Irp);
    HostPoolFailAfter = -1;
    HOST_CHECK(Status == (Fail ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS));
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK(Irp->IoStatus.Information == (Fail ? 0 : sizeof(Page)));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(Transfers == !Fail);
    HOST_CHECK(Page[0] == 0);
    HOST_CHECK(Mapping[0] == (Fail ? 0 : 0x3c));
    HOST_CHECK(Fail || LockMode == UserMode);
    HOST_CHECK(Fail == !Irp->MdlAddress);
    HOST_CHECK(!Depth && !Gate);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    UserRead = FALSE;
    File.RequestedType = TypeData;
    if (Irp->MdlAddress)
    {
        MmUnlockPages(Irp->MdlAddress);
        IoFreeMdl(Irp->MdlAddress);
        Irp->MdlAddress = NULL;
    }
    IoFreeIrp(Irp);
}

static VOID CheckSizeOnCleanup(BOOLEAN Dismounted, BOOLEAN DuringAcquire)
{
    NTSTATUS Status;
    LONG Generation = Volume.DirGeneration;
    BOOLEAN Removed = Dismounted || DuringAcquire;

    AttributeData.IsNonResident = TRUE;
    AttributeData.NonResident.DataSize = 4;
    AttributeData.NonResident.AllocatedSize = PAGE_SIZE;
    Stream.SizePending = Stream.TrimOnClose = TRUE;
    Volume.Dismounted = Dismounted;
    Volume.Dismounting = !Removed;
    DismountOnAcquire = DuringAcquire;
    SizeWrites = 0;
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Stream.MainResource, TRUE);
    Status = NtfsPersistPendingSize(&Volume, &File, TRUE);
    ExReleaseResourceLite(&Stream.MainResource);
    KeLeaveCriticalRegion();
    HOST_CHECK(Status == (Removed ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS));
    HOST_CHECK(SizeWrites == !Removed && Volume.DirGeneration == Generation + !Removed);
    HOST_CHECK(AttributeData.NonResident.DataSize == (Removed ? 4 : 8));
    HOST_CHECK(Stream.SizePending == Removed && Stream.TrimOnClose == Removed);
    HOST_CHECK(!Depth && !Gate && !DismountOnAcquire);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
}

int main(void)
{
    static int Disk, Record;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    ExInitializeRundownProtection(&Volume.PagingWrites);
    ExInitializeRundownProtection(&Volume.FileWrites);
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Volume.StorageDevice = &Device;
    Volume.BytesPerSector = 512;
    Device.DeviceExtension = &Volume;
    Stream.CommonFCBHeader.FileSize.QuadPart = sizeof(Page);
    File.FileRec = (PNtfsFileRecord)&Record;
    File.StreamCB = &Stream;
    File.RequestedType = TypeData;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.Flags = FO_SYNCHRONOUS_IO;
    Object.CurrentByteOffset.QuadPart = 7;
    RtlFillMemory(Data, sizeof(Data), 0x5a);
    Transfer(FALSE, TRUE);
    HOST_CHECK(Page[0] == 0);
    Transfer(FALSE, FALSE);
    HOST_CHECK(RtlCompareMemory(Page, Data, sizeof(Page)) == sizeof(Page));
    RtlFillMemory(Page, sizeof(Page), 0xa5);
    Transfer(TRUE, TRUE);
    HOST_CHECK(Data[0] == 0x5a);
    Transfer(TRUE, FALSE);
    HOST_CHECK(RtlCompareMemory(Page, Data, sizeof(Page)) == sizeof(Page));
    Stream.CommonFCBHeader.FileSize.QuadPart = 8;
    EmptyWrite(1, FILE_WRITE_DATA, FALSE, STATUS_SUCCESS);
    EmptyWrite(6, FILE_WRITE_DATA, FALSE, STATUS_SUCCESS);
    EmptyWrite(12, FILE_WRITE_DATA, FALSE, STATUS_SUCCESS);
    EmptyWrite(-1, FILE_WRITE_DATA, FALSE, STATUS_SUCCESS);
    EmptyWrite(1, FILE_APPEND_DATA, FALSE, STATUS_SUCCESS);
    EmptyWrite(1, FILE_READ_DATA, FALSE, STATUS_ACCESS_DENIED);
    EmptyWrite(8, FILE_WRITE_DATA, TRUE, STATUS_SUCCESS);
    EmptyWrite(12, FILE_WRITE_DATA, TRUE, STATUS_SUCCESS);
    ReadToUserBuffer(TypeBitmap, FALSE);
    ReadToUserBuffer(TypeIndexAllocation, FALSE);
    ReadToUserBuffer(TypeBitmap, TRUE);
    CheckSizeOnCleanup(FALSE, FALSE);
    CheckSizeOnCleanup(TRUE, FALSE);
    CheckSizeOnCleanup(FALSE, TRUE);
    return HOST_CHECK_DONE();
}
