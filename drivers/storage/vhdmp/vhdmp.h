/*
 * PROJECT:     LiberNT VHD Loopback Controller
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared definitions of the controller and its image formats
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ntifs.h>
#include <ntstrsafe.h>
#include <ntddscsi.h>
#include <ntddstor.h>
#include <ntdddisk.h>
#include <ntddvol.h>
#include <mountmgr.h>
#include <scsi.h>
#include <wdmsec.h>
#include <libernt/drivers/vhdmpio.h>

#define TAG_VHDMP 'pmdV'
#define VHDMP_MB (1024 * 1024)

typedef struct _VHDMP_IMAGE VHDMP_IMAGE, *PVHDMP_IMAGE;

struct _VHDMP_IMAGE
{
    LONG RefCount;
    FAST_MUTEX Lock;
    ULONG DeviceId;
    ULONG Subtype;
    BOOLEAN Writable;
    BOOLEAN NeedsParent;
    BOOLEAN Is4kAligned;
    BOOLEAN LeaveAllocated;
    HANDLE FileHandle;
    PFILE_OBJECT FileObject;
    ULONG64 FileSize;
    ULONG64 VirtualSize;
    ULONG LogicalSectorSize;
    ULONG PhysicalSectorSize;
    ULONG BlockSize;
    GUID Identifier;
    GUID VirtualDiskId;
    GUID ParentIdentifier;
    ULONG ParentTimestamp;
    PVHDMP_IMAGE Parent;
    UNICODE_STRING Path;
    UNICODE_STRING ParentPath;
    ULONG LocatorCount;
    ULONG LocatorKind[VHDMP_MAX_LOCATORS];
    UNICODE_STRING Locator[VHDMP_MAX_LOCATORS];

    UCHAR Footer[512];
    ULONG64 FooterOffset;
    ULONG64 BatOffset;
    ULONG BatEntries;
    PULONG Bat;
    ULONG BitmapSize;

    UCHAR Header[4096];
    ULONG HeaderSlot;
    ULONG64 HeaderSequence;
    ULONG64 LogOffset;
    ULONG LogLength;
    ULONG64 LogSequence;
    BOOLEAN LogActive;
    BOOLEAN FileWriteGuidChanged;
    BOOLEAN DataWriteGuidChanged;
    BOOLEAN HasParent;
    ULONG64 BatRegionOffset;
    ULONG BatRegionLength;
    PULONG64 BatX;
    ULONG BatXEntries;
    ULONG ChunkRatio;
};

#define VHDMP_MAX_TRANSFER (8 * 1024 * 1024)
#define VHDMP_MAX_PORT_PROBE 255
#define VHDMP_MAX_PASS_THROUGH_TIMEOUT (30 * 60 * 60)
#define VHDMP_MAX_LUN 255
#define VHDMP_ATTACH_TIMEOUT_MS 30000
#define VHDMP_REMOVE_TIMEOUT_MS 30000
#define VHDMP_SENSE_LENGTH 18
#define VHDMP_MAX_CHAIN 64
#define VHDMP_MIN_SIZE (3ULL * 1024 * 1024)
#define VHDMP_VHD_MAX_SIZE (2040ULL * 1024 * 1024 * 1024)
#define VHDMP_VHDX_MAX_SIZE (64ULL * 1024 * 1024 * 1024 * 1024)

typedef enum _VHDMP_EXTENSION_TYPE
{
    VhdmpHbaExtension = 1,
    VhdmpDiskExtension,
    VhdmpControlExtension
} VHDMP_EXTENSION_TYPE;

typedef struct _VHDMP_HBA VHDMP_HBA, *PVHDMP_HBA;
typedef struct _VHDMP_HANDLE VHDMP_HANDLE, *PVHDMP_HANDLE;

typedef struct _VHDMP_COMMON
{
    VHDMP_EXTENSION_TYPE Type;
    PDEVICE_OBJECT Self;
} VHDMP_COMMON, *PVHDMP_COMMON;

typedef struct _VHDMP_DISK
{
    VHDMP_COMMON Common;
    PVHDMP_HBA Hba;
    LIST_ENTRY Link;
    ULONG Lun;
    ULONG Flags;
    BOOLEAN IsDisk;
    BOOLEAN ReadOnly;
    BOOLEAN Present;
    BOOLEAN Enumerated;
    BOOLEAN Claimed;
    BOOLEAN NonPnp;
    BOOLEAN SenseValid;
    UCHAR MediaState;
    LONG Released;
    ULONG DeviceNumber;
    PVHDMP_IMAGE Image;
    ULONG DeviceId;
    ULONG Subtype;
    ULONG SectorSize;
    ULONG PhysicalSectorSize;
    ULONG64 SectorCount;
    UNICODE_STRING DosPath;
    UNICODE_STRING HostVolume;
    UNICODE_STRING RelativePath;
    PVHDMP_HANDLE Owner;
    KSPIN_LOCK QueueLock;
    LIST_ENTRY Queue;
    KEVENT QueueEvent;
    BOOLEAN Stopping;
    PKTHREAD Worker;
    KEVENT RemovedEvent;
    UCHAR Sense[VHDMP_SENSE_LENGTH];
    GUID SurfaceId;
    UNICODE_STRING NonPnpLink;
    PSECURITY_DESCRIPTOR VolumeSd;
} VHDMP_DISK, *PVHDMP_DISK;

struct _VHDMP_HBA
{
    VHDMP_COMMON Common;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Control;
    FAST_MUTEX Lock;
    LIST_ENTRY Disks;
    BOOLEAN LunInUse[VHDMP_MAX_LUN + 1];
    ULONG PortNumber;
    UNICODE_STRING PortLink;
    PVOID VolumeNotification;
    BOOLEAN Started;
    PVOID Notification;
    PVOID DiskNotification;
    KEVENT InterfaceArrival;
};

typedef struct _VHDMP_CONTROL
{
    VHDMP_COMMON Common;
    PVHDMP_HBA Hba;
} VHDMP_CONTROL, *PVHDMP_CONTROL;

struct _VHDMP_HANDLE
{
    KEVENT Busy;
    ULONG AccessMask;
    ULONG DeviceId;
    BOOLEAN Opened;
    BOOLEAN Blank;
    HANDLE BlankFile;
    PVHDMP_IMAGE Image;
    UNICODE_STRING DosPath;
    UNICODE_STRING HostVolume;
    UNICODE_STRING RelativePath;
    PVHDMP_DISK Disk;
};

#define VHDMP_MEDIA_PRESENT 0
#define VHDMP_MEDIA_TRAY_OPEN 1
#define VHDMP_MEDIA_TRAY_CLOSED 2

VOID
VhdmpExecuteCdb(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Inout_updates_bytes_opt_(Srb->DataTransferLength) PUCHAR Buffer);

NTSTATUS
VhdmpQueryStorageProperty(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information);

NTSTATUS
VhdmpPassThrough(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information);

NTSTATUS
VhdmpAdapterInquiryData(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information);

NTSTATUS
VhdmpAdapterCapabilities(
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information);

VOID
VhdmpNonPnpTransfer(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PIRP Irp);

NTSTATUS
VhdmpNonPnpDeviceControl(
    _In_ PVHDMP_DISK Disk,
    _Inout_ PIRP Irp);

ULONG
VhdmpInquiry(
    _In_ PVHDMP_DISK Disk,
    _Out_writes_bytes_(36) PUCHAR Data);

NTSTATUS
VhdmpImageOpen(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG DeviceId,
    _In_ BOOLEAN Writable,
    _In_opt_ PCUNICODE_STRING Path,
    _Out_ PVHDMP_IMAGE *Image);

ULONG
VhdmpImageProbeType(
    _In_ PFILE_OBJECT FileObject);

VOID
VhdmpImageReference(
    _In_ PVHDMP_IMAGE Image);

VOID
VhdmpImageRelease(
    _In_ PVHDMP_IMAGE Image);

NTSTATUS
VhdmpImageSetParent(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ PVHDMP_IMAGE Parent,
    _In_ PCUNICODE_STRING ParentPath);

VOID
VhdmpImageQuery(
    _In_ PVHDMP_IMAGE Image,
    _Out_ PVHDMP_QUERY_OUTPUT Query);

BOOLEAN
VhdmpImageChainComplete(
    _In_ PVHDMP_IMAGE Image);

PVHDMP_IMAGE
VhdmpImageUnresolved(
    _In_ PVHDMP_IMAGE Image);

NTSTATUS
VhdmpImageRead(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer);

NTSTATUS
VhdmpImageWrite(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const UCHAR *Buffer);

NTSTATUS
VhdmpImageQueryAllocation(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG64 MaxLength,
    _Out_ PBOOLEAN Allocated,
    _Out_ PULONG64 Run);

NTSTATUS
VhdmpImageFlush(
    _In_ PVHDMP_IMAGE Image);

NTSTATUS
VhdmpImageCreate(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVHDMP_CREATE_INPUT Input,
    _In_opt_ PVHDMP_IMAGE Parent,
    _In_opt_ PCUNICODE_STRING ParentAbsolutePath,
    _In_opt_ PCUNICODE_STRING ParentRelativePath,
    _In_opt_ PCUNICODE_STRING ParentVolumePath);
