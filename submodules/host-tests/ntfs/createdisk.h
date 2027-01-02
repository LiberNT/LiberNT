/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A volume with one file, which a test opens through the create dispatch routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/filesystems/ntfs_new/create.c"
#include "drivers/filesystems/ntfs_new/createaccess.c"
#include "drivers/filesystems/ntfs_new/createhandle.c"
#include "drivers/filesystems/ntfs_new/createlookup.c"
#include "drivers/filesystems/ntfs_new/createname.c"
#include "drivers/filesystems/ntfs_new/createnew.c"
#include "drivers/filesystems/ntfs_new/openlink.c"
#include "drivers/filesystems/ntfs_new/overwrite.c"
#include "drivers/filesystems/ntfs_new/queryopen.c"
#include "drivers/filesystems/ntfs_new/streamcontext.c"
#include "drivers/filesystems/ntfs_new/streamopen.c"
#include "drivers/filesystems/ntfs_new/tunnel.c"
#include "drivers/filesystems/ntfs_new/volumeopen.c"
#include "drivers/filesystems/ntfs_new/openindex.c"
#include "drivers/filesystems/ntfs_new/pathname.c"
#include "drivers/filesystems/ntfs_new/fileinfo.c"
#include "drivers/filesystems/ntfs_new/filesizes.c"
#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include "drivers/filesystems/ntfs_new/vol.c"
#include <hostrt.h>

#define FILE_REFERENCE 0x1000000000040ull
#define ROOT_REFERENCE 0x5000000000005ull
#define STREAMS 3

typedef struct
{
    FileRecordHeader Header;
    ULONG Attributes;
    BOOLEAN Backed;
} RECORD;

typedef enum
{
    NoCall,
    ReadCall,
    BackingCall,
    ListCall,
    DeleteCall,
    SizeCall,
    AttributeCall
} DISK_CALL;

/* What is on the disk, and the calls that got there after the oplock check, the last point before the overwrite */
static struct
{
    ULONG Attributes;
    ULONG Size;
    BOOLEAN Backed;
    BOOLEAN Streams[STREAMS];
} Disk;

static const WCHAR StreamNames[STREAMS][2] = { L"s", L"t", L"u" };
static struct
{
    DISK_CALL Call;
    ULONG Number;
    NTSTATUS Status;
} Failure;
/* What other handles do while the open waits for the oplock break, and while the data goes */
static VOID (*AtOplock)(VOID);
static VOID (*AtSize)(VOID);
static BOOLEAN Overwriting, Gate, Mapped;
static ULONG Calls[AttributeCall + 1];
static LONG Records;
static ULONG UsnReason;
static PDEVICE_OBJECT Device;
static PVolumeContextBlock Volume;
static SE_EXPORTS Exports;
PSE_EXPORTS SeExports = &Exports;

static NTSTATUS Call(DISK_CALL Name, PNtfsFileRecord Record)
{
    if (!Overwriting)
        return STATUS_SUCCESS;
    HOST_CHECK(Gate && ExIsResourceAcquiredExclusiveLite(&Volume->MetadataResource));
    Calls[Name]++;
    return Failure.Call == Name && Failure.Number == Calls[Name] ? Failure.Status : STATUS_SUCCESS;
}

static PNtfsFileRecord Load(ULONGLONG Reference)
{
    RECORD *Record = calloc(1, sizeof(*Record));

    Records++;
    Record->Header.MFTRecordNumber = (ULONG)Reference;
    Record->Header.SequenceNumber = (USHORT)(Reference >> 48);
    Record->Header.Flags = FR_IN_USE | (Reference == ROOT_REFERENCE ? FR_IS_DIRECTORY : 0);
    Record->Attributes = Disk.Attributes;
    Record->Backed = Disk.Backed;
    return (PNtfsFileRecord)Record;
}

/* A record has to show the disk before it is written */
static VOID CheckCurrent(PNtfsFileRecord Record)
{
    HOST_CHECK(((RECORD *)Record)->Attributes == Disk.Attributes && ((RECORD *)Record)->Backed == Disk.Backed);
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (Volume && Lock == &Volume->MetadataGate)
    {
        HOST_CHECK(!Gate);
        Gate = TRUE;
    }
}

VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (Volume && Lock == &Volume->MetadataGate)
    {
        HOST_CHECK(Gate);
        Gate = FALSE;
    }
}

VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { HOST_CHECK(!Gate); }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }

NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Lock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Done,
                                POPLOCK_FS_PREPOST_IRP Post)
{
    HOST_CHECK(!Gate && !Overwriting);
    if (AtOplock)
        AtOplock();
    Overwriting = TRUE;
    return STATUS_SUCCESS;
}

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record) { return &((RECORD *)Record)->Header; }

VOID NtfsFileRecordDestroy(PNtfsFileRecord Record)
{
    Records--;
    free(Record);
}

NTSTATUS NtfsFileRecordRefresh(PNtfsFileRecord Record, PNtfsFileRecord Source)
{
    *(RECORD *)Record = *(RECORD *)Source;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableGetFileRecordByReference(PNtfsMasterFileTable Mft, ULONGLONG Reference, PNtfsFileRecord *Record)
{
    HOST_CHECK(Reference == FILE_REFERENCE || Reference == ROOT_REFERENCE);
    *Record = Load(Reference);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *Record, PNtfsFileBasicInformation Basic)
{
    RtlZeroMemory(Basic, sizeof(*Basic));
    Basic->FileAttributes = ((RECORD *)Record)->Attributes;
    return Call(ReadCall, Record);
}

NTSTATUS NtfsFileRecordDeleteExternalBacking(PNtfsFileRecord Record)
{
    NTSTATUS Status = Call(BackingCall, Record);

    CheckCurrent(Record);
    if (NT_SUCCESS(Status) && !Disk.Backed)
        return STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    if (NT_SUCCESS(Status))
        Disk.Backed = ((RECORD *)Record)->Backed = FALSE;
    return Status;
}

NTSTATUS NtfsFileRecordQueryDataStreams(NtfsFileRecord *Record, PNtfsDataStreamInformation Streams, PULONG Count)
{
    ULONG Index, Used = 1;
    NTSTATUS Status = Call(ListCall, Record);

    CheckCurrent(Record);
    /* The backing stream is no stream of the user to delete */
    HOST_CHECK(!Disk.Backed);
    if (*Count < STREAMS + 1)
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Streams, *Count * sizeof(*Streams));
    for (Index = 0; Index < STREAMS; Index++)
    {
        if (Disk.Streams[Index])
        {
            Streams[Used].NameLength = 1;
            Streams[Used++].Name[0] = StreamNames[Index][0];
        }
    }
    *Count = Used;
    return Status;
}

NTSTATUS NtfsFileRecordDeleteNamedDataStream(NtfsFileRecord *Record, PWSTR Name)
{
    NTSTATUS Status = Call(DeleteCall, Record);
    ULONG Index = Name[0] - StreamNames[0][0];

    CheckCurrent(Record);
    HOST_CHECK(Index < STREAMS && Disk.Streams[Index]);
    if (NT_SUCCESS(Status))
        Disk.Streams[Index] = FALSE;
    return Status;
}

NTSTATUS NtfsFileRecordSetFileDataSize(NtfsFileRecord *Record, AttributeType Type, PWSTR Name, ULONGLONG NewSize)
{
    NTSTATUS Status = Call(SizeCall, Record);

    CheckCurrent(Record);
    HOST_CHECK(Type == TypeData && !Name && !NewSize && !Disk.Backed);
    if (AtSize)
        AtSize();
    if (NT_SUCCESS(Status))
        Disk.Size = 0;
    return Status;
}

NTSTATUS NtfsFileRecordSetBasicInformation(NtfsFileRecord *Record, const NtfsFileBasicInformation *Basic)
{
    NTSTATUS Status = Call(AttributeCall, Record);

    CheckCurrent(Record);
    HOST_CHECK(Basic->Fields == NTFS_BASIC_INFO_FILE_ATTRIBUTES && !Disk.Size);
    if (NT_SUCCESS(Status))
        Disk.Attributes = ((RECORD *)Record)->Attributes = Basic->FileAttributes;
    return Status;
}

ULONGLONG NtfsFileRecordGetReference(NtfsFileRecord *Record)
{
    PFileRecordHeader Header = NtfsFileRecordGetHeader(Record);

    return (ULONGLONG)Header->SequenceNumber << 48 | Header->MFTRecordNumber;
}

ULONG NtfsFileRecordGetNumber(NtfsFileRecord *Record) { return NtfsFileRecordGetHeader(Record)->MFTRecordNumber; }
BOOLEAN NtfsFileRecordNamesAreOutdated(NtfsFileRecord *Record) { return FALSE; }

PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord *Record, AttributeType Type, PWSTR Name)
{
    static Attribute Data;

    if (Type != TypeData || Name)
        return NULL;
    Data.Resident.DataLength = Disk.Size;
    return &Data;
}

/* There is only the root and one file, whatever its name */
static NTSTATUS Find(PCWSTR Name, ULONG Length, PULONG Remaining, PNtfsFileRecord *Record)
{
    HOST_CHECK(Length && Name[0] == L'\\');
    *Remaining = 0;
    *Record = Load(Length == 1 ? ROOT_REFERENCE : FILE_REFERENCE);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryCanonical(PNtfsMasterFileTable Mft, PWCHAR Name, ULONG Length,
                                                            BOOLEAN Reparse, PULONG Remaining, PNtfsFileRecord *Record)
{
    return Find(Name, Length, Remaining, Record);
}

NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(PNtfsMasterFileTable Mft, PWCHAR Name, ULONG Length, BOOLEAN Reparse,
                                                     PULONG Remaining, PNtfsFileRecord *Record)
{
    return Find(Name, Length, Remaining, Record);
}

NTSTATUS NtfsMasterFileTableGetFileRecordInDirectoryCanonical(PNtfsMasterFileTable Mft, PNtfsFileRecord Parent, PWCHAR Name,
                                                              ULONG Length, PNtfsFileRecord *Record)
{
    HOST_CHECK(NtfsFileRecordGetReference(Parent) == ROOT_REFERENCE);
    *Record = Load(FILE_REFERENCE);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableGetLinkName(PNtfsMasterFileTable Mft, PNtfsFileRecord Record, ULONGLONG Parent,
                                        PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    HOST_CHECK(Parent == ROOT_REFERENCE);
    *Link = *Name;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableEnumerateLinks(PNtfsMasterFileTable Mft, PNtfsFileRecord Record, PULONG Context,
                                           PULONGLONG Parent, PUNICODE_STRING Name)
{
    *Parent = ROOT_REFERENCE;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeGetADSPreference(PNtfsVolume DiskVolume, PUNICODE_STRING Name, AttributeType *Type, PWSTR *Stream)
{
    *Type = TypeData;
    *Stream = NULL;
    return STATUS_SUCCESS;
}

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume DiskVolume) { return (PNtfsMasterFileTable)DiskVolume; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return FALSE; }
BOOLEAN NtfsVolumeIsWimDataSource(PNtfsVolume DiskVolume, ULONG Record) { return FALSE; }
ULONGLONG NtfsVolumeGetSerialNumber(PNtfsVolume DiskVolume) { return 1; }
NTSTATUS NtfsVolumeGetVolumeLabel(PNtfsVolume DiskVolume, PWCHAR Label, PUSHORT Length) { return STATUS_SUCCESS; }
NTSTATUS NtfsVolumeTrackUse(PNtfsVolume DiskVolume, BOOLEAN Enable) { return STATUS_SUCCESS; }
NTSTATUS NtfsDiskPrepareMountKm(PDEVICE_OBJECT Object, ULONG Bytes) { return STATUS_SUCCESS; }

NTSTATUS NtfsProbePartitionAndOpenVolumeEx(ULONG Bytes, PVOID Context, PNtfsVolume *Opened)
{
    static int Library;

    *Opened = (PNtfsVolume)&Library;
    return STATUS_SUCCESS;
}

NTSTATUS DeviceIoControl(PDEVICE_OBJECT Object, ULONG Code, PVOID In, ULONG InSize, PVOID Out, PULONG OutSize,
                         BOOLEAN Override)
{
    HOST_CHECK(Code == IOCTL_DISK_GET_DRIVE_GEOMETRY);
    ((PDISK_GEOMETRY)Out)->BytesPerSector = 512;
    return STATUS_SUCCESS;
}

PFILE_OBJECT NTAPI IoCreateStreamFileObject(PFILE_OBJECT File, PDEVICE_OBJECT Object) { return NULL; }
VOID NTAPI FsRtlNotifyInitializeSync(PNOTIFY_SYNC *Sync) { }
NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT File, ULONG Event) { return STATUS_SUCCESS; }
VOID NTAPI FsRtlInitializeTunnelCache(PTUNNEL Cache) { }
VOID NTAPI FsRtlInitializeFileLock(PFILE_LOCK Lock, PCOMPLETE_LOCK_IRP_ROUTINE Done, PUNLOCK_ROUTINE Unlock) { }
VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK Lock) { }
NTSTATUS NTAPI ExReinitializeResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }
VOID NTAPI FsRtlInitializeOplock(POPLOCK Lock) { }
VOID NTAPI FsRtlUninitializeOplock(POPLOCK Lock) { }
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return FALSE; }
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Section, MMFLUSH_TYPE Type) { return TRUE; }
BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags) { return TRUE; }

/* A program maps the file behind the first look, which the open takes without locks. The one under them comes before anything of the
   file is gone */
BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Size)
{
    PStreamContextBlock Stream = CONTAINING_RECORD(Section, StreamContextBlock, SectionObjectPointers);

    HOST_CHECK(Stream->FileReference == FILE_REFERENCE && !Size->QuadPart);
    if (!Overwriting || !ExIsResourceAcquiredExclusiveLite(&Stream->MainResource))
        return TRUE;
    HOST_CHECK(!Calls[BackingCall] && !Calls[ListCall] && !Calls[DeleteCall] && !Calls[SizeCall]);
    return !Mapped;
}

VOID NTAPI IoRemoveShareAccess(PFILE_OBJECT File, PSHARE_ACCESS Share) { Share->OpenCount--; }

NTSTATUS NTAPI IoCheckShareAccess(ACCESS_MASK Access, ULONG Desired, PFILE_OBJECT File, PSHARE_ACCESS Share, BOOLEAN Update)
{
    if (Update)
        Share->OpenCount++;
    return STATUS_SUCCESS;
}

VOID NtfsUsnInitializeVolume(PVolumeContextBlock VolCB) { VolCB->UsnJournal = (PVOID)&Disk; }

VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock File, ULONG Reason, PNTFS_USN_LINK Link)
{
    HOST_CHECK(!UsnReason);
    UsnReason = Reason;
}

VOID NtfsTxfInitializeVolume(PVolumeContextBlock VolCB) { }
BOOLEAN NtfsTxfVolumeSupported(PVolumeContextBlock VolCB) { return FALSE; }
NTSTATUS NtfsTxfPrepareCreate(PDEVICE_OBJECT Object, PIRP Irp, PNTFS_TXF_OPEN Open) { return STATUS_SUCCESS; }
NTSTATUS NtfsTxfCheckOpen(PVolumeContextBlock VolCB, PFileContextBlock File, PIO_STACK_LOCATION Stack, PNTFS_TXF_OPEN Open) { return STATUS_SUCCESS; }
NTSTATUS NtfsTxfCheckOutsideOpen(PVolumeContextBlock VolCB, PFileContextBlock File, PIO_STACK_LOCATION Stack) { return STATUS_SUCCESS; }
VOID NtfsTxfReleaseOpen(PVolumeContextBlock VolCB, PNTFS_TXF_OPEN Open, BOOLEAN Opened) { }
VOID NtfsTxfReleaseFileContext(PVolumeContextBlock VolCB, PFileContextBlock File) { }
BOOLEAN NtfsShouldStampLastAccess(PFileContextBlock File) { return FALSE; }

static VOID Mount(VOID)
{
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Storage;
    PVPB Vpb = calloc(1, sizeof(*Vpb));

    Volume = NULL;
    NtfsDriverObject = &Driver;
    Vpb->RealDevice = &Storage;
    KeEnterCriticalRegion();
    HOST_CHECK(NtfsMountVolume(&Storage, Vpb, NULL) == STATUS_SUCCESS);
    KeLeaveCriticalRegion();
    Device = Vpb->DeviceObject;
    Volume = Device->DeviceExtension;
}

/* An open handle to a stream of the file, or to the file itself */
static PStreamContextBlock OpenStream(PCWSTR Name)
{
    PNtfsFileRecord Record = Load(FILE_REFERENCE);
    PStreamContextBlock Stream = NtfsReferenceStreamContext(Volume, Record, TypeData, (PWSTR)Name);

    NtfsFileRecordDestroy(Record);
    return Stream;
}

static NTSTATUS Open(UCHAR Disposition, ULONG Attributes, PFILE_OBJECT File)
{
    static WCHAR Name[] = L"\\file";
    IO_SECURITY_CONTEXT Security = { .DesiredAccess = FILE_WRITE_DATA | SYNCHRONIZE };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlInitUnicodeString(&File->FileName, Name);
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->DeviceObject = Device;
    Stack->FileObject = File;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.Options = (ULONG)Disposition << 24 | FILE_NON_DIRECTORY_FILE;
    Stack->Parameters.Create.FileAttributes = (USHORT)Attributes;
    Stack->Parameters.Create.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    RtlZeroMemory(Calls, sizeof(Calls));
    UsnReason = 0;
    Overwriting = FALSE;
    Status = NtfsFsdCreate(Device, Irp);
    Overwriting = FALSE;
    HOST_CHECK(HostCompletedIrps == Completed + 1 && Irp->IoStatus.Status == Status);
    if (NT_SUCCESS(Status))
        HOST_CHECK(Irp->IoStatus.Information == (Disposition == FILE_SUPERSEDE ? FILE_SUPERSEDED :
                                                 Disposition == FILE_OPEN ? FILE_OPENED : FILE_OVERWRITTEN));
    HOST_CHECK(!Gate && !ExIsResourceAcquiredSharedLite(&Volume->MetadataResource) && !KeAreApcsDisabled());
    HOST_CHECK((File->FsContext2 != NULL) == NT_SUCCESS(Status) && Volume->OpenHandleCount == NT_SUCCESS(Status));
    /* What is left are the records the driver keeps for the next open */
    HOST_CHECK(Records == (LONG)Volume->RecordCacheCount + (Volume->CachedLookupParent != NULL));
    free(Irp);
    return Status;
}
