/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An uncached write first flushes the part of the file that it covers, with the gap in front of it, and no more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

#define FILE_BYTES (64 * PAGE_SIZE)
#define VALID_BYTES (48 * PAGE_SIZE)

static PFileContextBlock WrittenFile;
static FileRecordHeader RecordHeader;
static ULONG Flushes, Completions;
static BOOLEAN WholeFile;
static LONGLONG FlushOffset;
static ULONG FlushLength;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN FASTCALL ExfAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExfReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
BOOLEAN FASTCALL ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &RecordHeader; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Volume) { return FALSE; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp) { return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { Completions++; }

/* The failure ends the write before anything reaches the disk */
VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(WrittenFile)));
    Flushes++;
    WholeFile = (BOOLEAN)(FileOffset == NULL);
    FlushOffset = FileOffset ? FileOffset->QuadPart : 0;
    FlushLength = Length;
    IoStatus->Status = STATUS_DISK_FULL;
    IoStatus->Information = 0;
}

static void Write(PDEVICE_OBJECT Device, PFILE_OBJECT Object, ULONG Flags, LONGLONG Offset, ULONG Length)
{
    static UCHAR Data[8 * PAGE_SIZE];
    IRP Irp = { 0 };
    IO_STACK_LOCATION Stack = { 0 };

    HOST_CHECK(Length <= sizeof(Data));
    Stack.FileObject = Object;
    Stack.Parameters.Write.ByteOffset.QuadPart = Offset;
    Stack.Parameters.Write.Length = Length;
    Irp.Flags = Flags;
    Irp.UserBuffer = Data;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Flushes = Completions = 0;
    HOST_CHECK(NtfsFsdWrite(Device, &Irp) == STATUS_DISK_FULL);
    HOST_CHECK(Irp.IoStatus.Status == STATUS_DISK_FULL);
    HOST_CHECK(Irp.IoStatus.Information == 0);
    HOST_CHECK_MSG(Flushes == 1, "a write at %llx flushed %u times", (unsigned long long)Offset, (unsigned)Flushes);
    HOST_CHECK(Completions == 1);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(NtfsGetMainResource(WrittenFile)));
}

static void Covers(LONGLONG Offset, ULONG Length)
{
    HOST_CHECK_MSG(!WholeFile, "a write of %x bytes at %llx flushed the whole file", (unsigned)Length, (unsigned long long)Offset);
    HOST_CHECK_MSG(FlushOffset == Offset && FlushLength == Length, "a write of %x bytes at %llx flushed %x bytes at %llx",
                   (unsigned)Length, (unsigned long long)Offset, (unsigned)FlushLength, (unsigned long long)FlushOffset);
}

int main(void)
{
    static VolumeContextBlock Volume;
    static StreamContextBlock Stream;
    static FileContextBlock File;
    static FILE_OBJECT Object;
    static DEVICE_OBJECT Device;
    static SECTION_OBJECT_POINTERS Sections;
    static int Record, Section, CacheMap, Disk;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Device.DeviceExtension = &Volume;
    Stream.CommonFCBHeader.AllocationSize.QuadPart = FILE_BYTES;
    Stream.CommonFCBHeader.FileSize.QuadPart = FILE_BYTES;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = VALID_BYTES;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.SectionObjectPointer = &Sections;
    WrittenFile = &File;

    for (int Cached = 0; Cached < 2; Cached++)
    {
        Sections.DataSectionObject = Cached ? NULL : &Section;
        Sections.SharedCacheMap = Cached ? &CacheMap : NULL;

        Write(&Device, &Object, IRP_NOCACHE, 0, PAGE_SIZE);
        Covers(0, PAGE_SIZE);
        Write(&Device, &Object, IRP_NOCACHE, 5 * PAGE_SIZE + 512, 1024);
        Covers(5 * PAGE_SIZE + 512, 1024);
        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES - 8 * PAGE_SIZE, 8 * PAGE_SIZE);
        Covers(VALID_BYTES - 8 * PAGE_SIZE, 8 * PAGE_SIZE);

        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES - PAGE_SIZE, 2 * PAGE_SIZE);
        Covers(VALID_BYTES - PAGE_SIZE, 2 * PAGE_SIZE);
        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES, PAGE_SIZE);
        Covers(VALID_BYTES, PAGE_SIZE);

        /* The file system fills the gap between the valid data and a write that starts after it */
        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES + PAGE_SIZE, PAGE_SIZE);
        Covers(VALID_BYTES, 2 * PAGE_SIZE);
        Write(&Device, &Object, IRP_NOCACHE, FILE_BYTES + PAGE_SIZE, PAGE_SIZE);
        Covers(VALID_BYTES, FILE_BYTES - VALID_BYTES + 2 * PAGE_SIZE);
        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES + 0xFFFFE000LL, PAGE_SIZE);
        Covers(VALID_BYTES, 0xFFFFF000);
        Write(&Device, &Object, IRP_NOCACHE, VALID_BYTES + 0xFFFFF000LL, PAGE_SIZE);
        HOST_CHECK(WholeFile);
    }

    return HOST_CHECK_DONE();
}
