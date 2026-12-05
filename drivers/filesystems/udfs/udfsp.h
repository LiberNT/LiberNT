/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Driver structures and internal interfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ntifs.h>
#include <ntdddisk.h>
#include <ntddcdrm.h>
#include <pseh/pseh2.h>
#include "udffmt.h"

#define NDEBUG
#include <debug.h>

#define TAG_UDFS                'sfdU'
#define TAG_UDFS_IO             'ifdU'

#define UDFS_VCB_SIGNATURE      'BCVU'
#define UDFS_FCB_SIGNATURE      'BCFU'
#define UDFS_CCB_SIGNATURE      'BCCU'

#define UDFS_MAX_PARTITIONS     4
#define UDFS_MAX_EXTENTS        65536
#define UDFS_MAX_AED_CHAIN      1024
#define UDFS_MAX_VDS_SECTORS    512
#define UDFS_MAX_DIRECTORY      (64 * 1024 * 1024)
#define UDFS_MAX_NAME           255
#define UDFS_IO_CHUNK           0x40000

#define UDFS_CURSOR_DOT         0
#define UDFS_CURSOR_DOTDOT      1
#define UDFS_CURSOR_FIRST       2

typedef struct _UDFS_EXTENT
{
    ULONGLONG FileOffset;
    ULONG Length;
    ULONG Type;
    ULONG Block;
    USHORT Partition;
} UDFS_EXTENT, *PUDFS_EXTENT;

typedef struct _UDFS_ICB
{
    UDF_LB_ADDR Location;
    UCHAR FileType;
    BOOLEAN Extended;
    USHORT LinkCount;
    ULONG Permissions;
    ULONGLONG InformationLength;
    ULONGLONG BlocksRecorded;
    ULONGLONG UniqueId;
    UDF_TIMESTAMP AccessTime;
    UDF_TIMESTAMP ModificationTime;
    UDF_TIMESTAMP CreationTime;
    UDF_TIMESTAMP AttributeTime;
    BOOLEAN HasCreationTime;
    PUCHAR Embedded;
    ULONG EmbeddedLength;
    PUDFS_EXTENT Extents;
    ULONG ExtentCount;
} UDFS_ICB, *PUDFS_ICB;

typedef struct _UDFS_PARTITION
{
    USHORT Number;
    BOOLEAN Metadata;
    USHORT Physical;
    ULONG Start;
    ULONG Length;
    UDFS_ICB MetadataFile;
} UDFS_PARTITION, *PUDFS_PARTITION;

typedef struct _UDFS_VCB
{
    ULONG Signature;
    PDEVICE_OBJECT VolumeDeviceObject;
    PDEVICE_OBJECT TargetDeviceObject;
    PVPB Vpb;
    ERESOURCE Resource;
    LIST_ENTRY FcbList;
    LIST_ENTRY VcbLinks;
    ULONG OpenHandles;
    ULONG References;
    BOOLEAN Locked;
    BOOLEAN Dismounted;
    PFILE_OBJECT LockFileObject;
    struct _UDFS_FCB *VolumeFcb;
    ULONG SectorSize;
    ULONG BlockSize;
    ULONG Sectors;
    UDFS_PARTITION Partitions[UDFS_MAX_PARTITIONS];
    ULONG PartitionCount;
    UDF_LB_ADDR Root;
    UDF_TIMESTAMP RecordingTime;
    WCHAR Label[MAXIMUM_VOLUME_LABEL_LENGTH / sizeof(WCHAR)];
    USHORT LabelLength;
    ULONG Serial;
    USHORT Revision;
    ULONG DescriptorCrc;
    PNOTIFY_SYNC NotifySync;
    LIST_ENTRY DirNotifyList;
} UDFS_VCB, *PUDFS_VCB;

typedef struct _UDFS_FCB
{
    FSRTL_ADVANCED_FCB_HEADER Header;
    FAST_MUTEX HeaderMutex;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    ERESOURCE MainResource;
    ERESOURCE PagingIoResource;
    ULONG Signature;
    PUDFS_VCB Vcb;
    LIST_ENTRY VcbLinks;
    LONG References;
    ULONG OpenHandles;
    UDFS_ICB Icb;
    UDF_LB_ADDR Parent;
    ULONG Attributes;
    BOOLEAN Directory;
    BOOLEAN Volume;
    SHARE_ACCESS ShareAccess;
    FILE_LOCK FileLock;
} UDFS_FCB, *PUDFS_FCB;

typedef struct _UDFS_CCB
{
    ULONG Signature;
    UNICODE_STRING FullName;
    UNICODE_STRING SearchPattern;
    BOOLEAN PatternHasWildcards;
    BOOLEAN SearchStarted;
    BOOLEAN ReturnedAny;
    ULONGLONG Cursor;
} UDFS_CCB, *PUDFS_CCB;

typedef struct _UDFS_DIRENT
{
    ULONGLONG Next;
    UDF_LB_ADDR Icb;
    UCHAR Characteristics;
    UNICODE_STRING Name;
    UNICODE_STRING OriginalName;
    WCHAR NameBuffer[UDFS_MAX_NAME + 1];
    WCHAR OriginalBuffer[UDFS_MAX_NAME + 1];
} UDFS_DIRENT, *PUDFS_DIRENT;

typedef struct _UDFS_GLOBAL
{
    PDRIVER_OBJECT DriverObject;
    PDEVICE_OBJECT CdRomDeviceObject;
    PDEVICE_OBJECT DiskDeviceObject;
    ERESOURCE Resource;
    LIST_ENTRY VcbList;
    FAST_IO_DISPATCH FastIoDispatch;
    CACHE_MANAGER_CALLBACKS CacheCallbacks;
} UDFS_GLOBAL;

extern UDFS_GLOBAL UdfsGlobal;

NTSTATUS UdfsReadSectors(_In_ PDEVICE_OBJECT Device, _In_ ULONGLONG Offset, _Out_writes_bytes_(Length) PVOID Buffer, _In_ ULONG Length, _In_ BOOLEAN OverrideVerify);
NTSTATUS UdfsDeviceControl(_In_ PDEVICE_OBJECT Device, _In_ ULONG Code, _Out_writes_bytes_opt_(OutputLength) PVOID Output, _In_ ULONG OutputLength, _In_ BOOLEAN OverrideVerify, _Out_opt_ PULONG_PTR Returned);

BOOLEAN UdfsCheckTag(_In_reads_bytes_(Length) const VOID *Descriptor, _In_ ULONG Length, _In_ USHORT Identifier, _In_ ULONG Location);
USHORT UdfsCrc(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length);
NTSTATUS UdfsDecodeCs0(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _Out_writes_(Capacity) PWCHAR Name, _In_ ULONG Capacity, _Out_ PUSHORT NameLength);
NTSTATUS UdfsDecodeDString(_In_reads_bytes_(FieldLength) const UCHAR *Field, _In_ ULONG FieldLength, _Out_writes_(Capacity) PWCHAR Name, _In_ ULONG Capacity, _Out_ PUSHORT NameLength);
LARGE_INTEGER UdfsTime(_In_ const UDF_TIMESTAMP *Time);

NTSTATUS UdfsReadBlocks(_In_ PUDFS_VCB Vcb, _In_ USHORT Partition, _In_ ULONG Block, _In_ ULONG Count, _Out_writes_bytes_(Count * Vcb->BlockSize) PVOID Buffer);
NTSTATUS UdfsLoadIcb(_In_ PUDFS_VCB Vcb, _In_ const UDF_LB_ADDR *Location, _Out_ PUDFS_ICB Icb);
VOID UdfsFreeIcb(_Inout_ PUDFS_ICB Icb);
NTSTATUS UdfsCheckExtents(_In_ PUDFS_VCB Vcb, _In_ const UDFS_ICB *Icb);
VOID UdfsShortName(_In_ PCUNICODE_STRING Name, _Out_writes_(12) PWCHAR ShortName, _Out_ PCCHAR ShortNameLength);
NTSTATUS UdfsReadIcbData(_In_ PUDFS_VCB Vcb, _In_ const UDFS_ICB *Icb, _In_ ULONGLONG Offset, _Out_writes_bytes_(Length) PUCHAR Buffer, _In_ ULONG Length);

NTSTATUS UdfsReadDirectory(_In_ PUDFS_VCB Vcb, _In_ const UDFS_ICB *Icb, _Out_ PUCHAR *Data, _Out_ PULONG Length);
NTSTATUS UdfsNextDirent(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _In_ ULONGLONG Offset, _Out_ PUDFS_DIRENT Entry);
NTSTATUS UdfsLookup(_In_ PUDFS_VCB Vcb, _In_ PUDFS_FCB Directory, _In_ PCUNICODE_STRING Name, _Out_ PUDFS_DIRENT Entry);
ULONG UdfsAttributes(_In_ const UDFS_ICB *Icb, _In_ UCHAR Characteristics);
ULONGLONG UdfsFileId(_In_ const UDF_LB_ADDR *Location);

NTSTATUS UdfsGetFcb(_In_ PUDFS_VCB Vcb, _In_ const UDF_LB_ADDR *Location, _In_ const UDF_LB_ADDR *Parent, _In_ UCHAR Characteristics, _Out_ PUDFS_FCB *Fcb);
PUDFS_FCB UdfsCreateVolumeFcb(_In_ PUDFS_VCB Vcb);
VOID UdfsReferenceFcb(_In_ PUDFS_FCB Fcb);
VOID UdfsDereferenceFcb(_In_ PUDFS_FCB Fcb);

VOID UdfsReferenceVcb(_In_ PUDFS_VCB Vcb);
VOID UdfsDereferenceVcb(_In_ PUDFS_VCB Vcb);
NTSTATUS UdfsMountVolume(_In_ PDEVICE_OBJECT FsDevice, _In_ PDEVICE_OBJECT TargetDevice, _In_ PVPB Vpb);
NTSTATUS UdfsVerifyVolume(_In_ PIRP Irp);
NTSTATUS UdfsDismountVolume(_In_ PUDFS_VCB Vcb);

VOID UdfsInitializeFastIo(_Out_ PFAST_IO_DISPATCH Dispatch, _Out_ PCACHE_MANAGER_CALLBACKS Callbacks);

DRIVER_DISPATCH UdfsDispatchCreate;
DRIVER_DISPATCH UdfsDispatchCleanup;
DRIVER_DISPATCH UdfsDispatchClose;
DRIVER_DISPATCH UdfsDispatchRead;
DRIVER_DISPATCH UdfsDispatchWrite;
DRIVER_DISPATCH UdfsDispatchQueryInformation;
DRIVER_DISPATCH UdfsDispatchSetInformation;
DRIVER_DISPATCH UdfsDispatchQueryVolumeInformation;
DRIVER_DISPATCH UdfsDispatchSetVolumeInformation;
DRIVER_DISPATCH UdfsDispatchDirectoryControl;
DRIVER_DISPATCH UdfsDispatchFileSystemControl;
DRIVER_DISPATCH UdfsDispatchDeviceControl;
DRIVER_DISPATCH UdfsDispatchLockControl;
DRIVER_DISPATCH UdfsDispatchFlushBuffers;
DRIVER_DISPATCH UdfsDispatchShutdown;
DRIVER_DISPATCH UdfsDispatchUnsupported;

NTSTATUS UdfsCompleteRequest(_In_ PIRP Irp, _In_ NTSTATUS Status, _In_ ULONG_PTR Information);
BOOLEAN UdfsIsFsDevice(_In_ PDEVICE_OBJECT DeviceObject);
PUDFS_VCB UdfsDeviceVcb(_In_ PDEVICE_OBJECT DeviceObject);
