/*
 * PROJECT:     Partition manager driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Main header
 * COPYRIGHT:   2020 Victor Perevertkin (victor.perevertkin@reactos.org)
 */

#ifndef _PARTMGR_H_
#define _PARTMGR_H_

#include <ntifs.h>
#include <mountdev.h>
#include <ntddvol.h>
#include <ntdddisk.h>
#include <diskguid.h>
#include <ntintsafe.h>
#include <ndk/psfuncs.h>
#include <ndk/section_attribs.h>
#include <ioevent.h>
#include <stdio.h>
#include <debug/driverdbg.h>
#include <drivers/sanpolicy.h>

#include "debug.h"

#define TAG_PARTMGR 'MtrP'

// from disk.sys
typedef struct _DISK_GEOMETRY_EX_INTERNAL
{
    DISK_GEOMETRY Geometry;
    INT64 DiskSize;
    DISK_PARTITION_INFO Partition;
    DISK_DETECTION_INFO Detection;
} DISK_GEOMETRY_EX_INTERNAL, *PDISK_GEOMETRY_EX_INTERNAL;

// Unique ID data for basic (disk partition-based) volumes.
// It is stored in the MOUNTDEV_UNIQUE_ID::UniqueId member
// as an array of bytes.
#include <drivers/basicvol.h>

typedef struct _PARTMGR_COUNTERS
{
    KSPIN_LOCK Lock;
    NPAGED_LOOKASIDE_LIST Requests;
    LONG ReferenceCount;
    LONG OutstandingRequests;
    ULONGLONG IdleStartTime;
    LONGLONG IdleTime;
    LONGLONG BytesRead;
    LONGLONG BytesWritten;
    LONGLONG ReadTime;
    LONGLONG WriteTime;
    ULONG ReadCount;
    ULONG WriteCount;
} PARTMGR_COUNTERS, *PPARTMGR_COUNTERS;

typedef struct _PARTMGR_USAGE
{
    KEVENT Event;
    LONG Paging;
    LONG Hibernation;
    LONG Dump;
    BOOLEAN Pageable;
    BOOLEAN Started;
} PARTMGR_USAGE, *PPARTMGR_USAGE;

typedef struct _FDO_EXTENSION
{
    BOOLEAN IsFDO;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT LowerDevice;
    IO_REMOVE_LOCK RemoveLock;
    volatile LONG Removed;
    PARTMGR_USAGE Usage;
    PDEVICE_OBJECT PhysicalDiskDO;
    KEVENT SyncEvent;

    BOOLEAN LayoutValid;
    PDRIVE_LAYOUT_INFORMATION_EX LayoutCache;

    SINGLE_LIST_ENTRY PartitionList;
    UINT32 EnumeratedPartitionsTotal;
    BOOLEAN IsSuperFloppy;
    volatile LONG VerifyGeneration;
    volatile ULONGLONG Attributes;
    LIST_ENTRY DiskListEntry;
    BOOLEAN CollisionChecked;

    struct {
        UINT64 DiskSize;
        UINT32 DeviceNumber;
        UINT32 BytesPerSector;
        PARTITION_STYLE PartitionStyle;
        union {
            struct {
                UINT32 Signature;
            } Mbr;
            struct {
                GUID DiskId;
            } Gpt;
        };
    } DiskData;
    UNICODE_STRING DiskInterfaceName;

    PARTMGR_COUNTERS Counters;
} FDO_EXTENSION, *PFDO_EXTENSION;

typedef struct _PARTITION_EXTENSION
{
    BOOLEAN IsFDO;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT LowerDevice;
    IO_REMOVE_LOCK RemoveLock;
    volatile LONG Removed;
    PARTMGR_USAGE Usage;
    PDEVICE_OBJECT Part0Device;

    UINT64 StartingOffset;
    UINT64 PartitionLength;
    SINGLE_LIST_ENTRY ListEntry;
    volatile LONG VerifyGeneration;

    UINT32 VolumeNumber; // Volume number in the "\Device\HarddiskVolumeN" device name
    UINT32 DetectedNumber;
    UINT32 OnDiskNumber; // partition number for issuing Io requests to the kernel
    BOOLEAN IsEnumerated; // reported via IRP_MN_QUERY_DEVICE_RELATIONS
    BOOLEAN SymlinkCreated;
    BOOLEAN Attached; // attached to PartitionList of the FDO
    union
    {
        struct
        {
            GUID PartitionType;
            GUID PartitionId;
            UINT64 Attributes;
            WCHAR Name[36];
        } Gpt;
        struct
        {
            UINT8 PartitionType;
            BOOLEAN BootIndicator;
            BOOLEAN RecognizedPartition;
            UINT32 HiddenSectors;
        } Mbr;
    };
    UNICODE_STRING PartitionInterfaceName;
    UNICODE_STRING VolumeInterfaceName;
    UNICODE_STRING DeviceName;
    PIRP UniqueIdChangeIrp;
    KSPIN_LOCK HoldLock;
    PIRP HoldIrp;
    LIST_ENTRY HeldWrites;
    KTIMER HoldTimer;
    KDPC HoldDpc;
    WORK_QUEUE_ITEM HoldWorkItem;
    PARTMGR_COUNTERS Counters;
} PARTITION_EXTENSION, *PPARTITION_EXTENSION;

#define PARTMGR_HOLD_TIMEOUT_SECONDS 20

C_ASSERT(FIELD_OFFSET(FDO_EXTENSION, LowerDevice) == FIELD_OFFSET(PARTITION_EXTENSION, LowerDevice));
C_ASSERT(FIELD_OFFSET(FDO_EXTENSION, RemoveLock) == FIELD_OFFSET(PARTITION_EXTENSION, RemoveLock));
C_ASSERT(FIELD_OFFSET(FDO_EXTENSION, Removed) == FIELD_OFFSET(PARTITION_EXTENSION, Removed));
C_ASSERT(FIELD_OFFSET(FDO_EXTENSION, Usage) == FIELD_OFFSET(PARTITION_EXTENSION, Usage));

VOID
PartMgrInitializeUsage(
    _Inout_ PDEVICE_OBJECT Device);

VOID
PartMgrSetStarted(
    _Inout_ PPARTMGR_USAGE Usage,
    _In_ BOOLEAN Started);

BOOLEAN
PartMgrInUse(
    _Inout_ PPARTMGR_USAGE Usage);

NTSTATUS
PartMgrNotifyUsage(
    _In_ PDEVICE_OBJECT Device,
    _Inout_ PIRP Irp);

FORCEINLINE
NTSTATUS
PartMgrFailIrp(_In_ PIRP Irp, _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
PartitionCreateDevice(
    _In_ PDEVICE_OBJECT FDObject,
    _In_ PPARTITION_INFORMATION_EX PartitionEntry,
    _In_ UINT32 OnDiskNumber,
    _In_ PARTITION_STYLE PartitionStyle,
    _Out_ PDEVICE_OBJECT *PDO);

CODE_SEG("PAGE")
VOID
PartitionDeleteSymlink(
    _In_ PPARTITION_EXTENSION PartExt);

CODE_SEG("PAGE")
NTSTATUS
PartitionHandleRemove(
    _In_ PPARTITION_EXTENSION PartExt,
    _In_ BOOLEAN FinalRemove);

CODE_SEG("PAGE")
NTSTATUS
PartitionHandlePnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

VOID
PartitionInitializeHold(
    _In_ PPARTITION_EXTENSION PartExt);

BOOLEAN
PartitionQueueHeldWrite(
    _In_ PPARTITION_EXTENSION PartExt,
    _In_ PIRP Irp);

NTSTATUS
NTAPI
PartMgrReadWrite(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

NTSTATUS
PartitionHandleDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

VOID
PartitionNotifyUniqueIdChange(
    _In_ PPARTITION_EXTENSION PartExt);

VOID
PartitionCancelUniqueIdChangeNotify(
    _In_ PPARTITION_EXTENSION PartExt);

NTSTATUS
NTAPI
ForwardIrpAndForget(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp);

NTSTATUS
IssueSyncIoControlRequest(
    _In_ UINT32 IoControlCode,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _In_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ BOOLEAN InternalDeviceIoControl);

FORCEINLINE
BOOLEAN
VerifyIrpOutBufferSize(
    _In_ PIRP Irp,
    _In_ SIZE_T Size)
{
    PIO_STACK_LOCATION ioStack = IoGetCurrentIrpStackLocation(Irp);
    if (ioStack->Parameters.DeviceIoControl.OutputBufferLength < Size)
    {
        Irp->IoStatus.Information = Size;
        return FALSE;
    }
    return TRUE;
}

FORCEINLINE
BOOLEAN
VerifyIrpInBufferSize(
    _In_ PIRP Irp,
    _In_ SIZE_T Size)
{
    PIO_STACK_LOCATION ioStack = IoGetCurrentIrpStackLocation(Irp);
    if (ioStack->Parameters.DeviceIoControl.InputBufferLength < Size)
    {
        Irp->IoStatus.Information = Size;
        return FALSE;
    }
    return TRUE;
}

FORCEINLINE
VOID
PartMgrAcquireLayoutLock(
    _In_ PFDO_EXTENSION FDOExtension)
{
    PAGED_CODE();

    KeWaitForSingleObject(&FDOExtension->SyncEvent, Executive, KernelMode, FALSE, NULL);
}

FORCEINLINE
VOID
PartMgrReleaseLayoutLock(
    _In_ PFDO_EXTENSION FDOExtension)
{
    PAGED_CODE();

    KeSetEvent(&FDOExtension->SyncEvent, IO_NO_INCREMENT, FALSE);
}

VOID
CountersInitialize(
    _Out_ PPARTMGR_COUNTERS Counters);

VOID
CountersDelete(
    _Inout_ PPARTMGR_COUNTERS Counters);

NTSTATUS
CountersQuery(
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp,
    _In_ ULONG DeviceNumber,
    _In_reads_(8) PCWSTR ManagerName);

NTSTATUS
CountersDisable(
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp);

NTSTATUS
CountersForwardRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp);

#endif // _PARTMGR_H_
