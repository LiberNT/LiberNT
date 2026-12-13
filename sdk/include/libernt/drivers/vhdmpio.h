/*
 * PROJECT:     LiberNT VHD Loopback Controller
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Control requests between virtdisk.dll, the shell and vhdmp.sys
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define VHDMP_CONTROL_DEVICE_NAME L"\\Device\\VhdmpControl"

#define VHDMP_IOCTL(Function) CTL_CODE(FILE_DEVICE_VIRTUAL_DISK, 0x800 + (Function), METHOD_BUFFERED, FILE_ANY_ACCESS)

#define IOCTL_VHDMP_OPEN             VHDMP_IOCTL(0)
#define IOCTL_VHDMP_ATTACH           VHDMP_IOCTL(1)
#define IOCTL_VHDMP_DETACH           VHDMP_IOCTL(2)
#define IOCTL_VHDMP_QUERY            VHDMP_IOCTL(3)
#define IOCTL_VHDMP_ENUMERATE        VHDMP_IOCTL(4)
#define IOCTL_VHDMP_DETACH_DEVICE    VHDMP_IOCTL(5)
#define IOCTL_VHDMP_GET_PARENT       VHDMP_IOCTL(6)
#define IOCTL_VHDMP_ADD_PARENT       VHDMP_IOCTL(7)
#define IOCTL_VHDMP_CREATE           VHDMP_IOCTL(8)

#define VHDMP_ACCESS_ATTACH_RO   0x00010000
#define VHDMP_ACCESS_ATTACH_RW   0x00020000
#define VHDMP_ACCESS_DETACH      0x00040000
#define VHDMP_ACCESS_GET_INFO    0x00080000

#define VHDMP_ATTACH_READ_ONLY           0x00000001
#define VHDMP_ATTACH_NO_DRIVE_LETTER     0x00000002
#define VHDMP_ATTACH_PERMANENT_LIFETIME  0x00000004
#define VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR 0x00000010
#define VHDMP_ATTACH_NON_PNP             0x00000040

#define VHDMP_DEVICE_ISO   1
#define VHDMP_DEVICE_VHD   2
#define VHDMP_DEVICE_VHDX  3

#define VHDMP_OPEN_WRITABLE    0x00000001
#define VHDMP_OPEN_BLANK              0x00000004
#define VHDMP_OPEN_NO_PARENTS  0x00000002

#define VHDMP_SUBTYPE_FIXED         2
#define VHDMP_SUBTYPE_DYNAMIC       3
#define VHDMP_SUBTYPE_DIFFERENCING  4

#define VHDMP_LOCATOR_RELATIVE  1
#define VHDMP_LOCATOR_VOLUME    2
#define VHDMP_LOCATOR_ABSOLUTE  3

#define VHDMP_MAX_LOCATORS 4

typedef struct _VHDMP_STRING
{
    ULONG Offset;
    ULONG Length;
} VHDMP_STRING, *PVHDMP_STRING;

typedef struct _VHDMP_OPEN_INPUT
{
    ULONG64 FileHandle;
    ULONG AccessMask;
    ULONG DeviceId;
    ULONG Flags;
    ULONG Reserved;
    VHDMP_STRING DosPath;
    VHDMP_STRING HostVolume;
    VHDMP_STRING RelativePath;
} VHDMP_OPEN_INPUT, *PVHDMP_OPEN_INPUT;

typedef struct _VHDMP_ATTACH_INPUT
{
    ULONG Flags;
    ULONG ProviderSpecificFlags;
    ULONG SecurityDescriptorOffset;
    ULONG SecurityDescriptorLength;
} VHDMP_ATTACH_INPUT, *PVHDMP_ATTACH_INPUT;

typedef struct _VHDMP_QUERY_OUTPUT
{
    ULONG Attached;
    ULONG DeviceNumber;
    ULONG Flags;
    ULONG AccessMask;
    ULONG64 FileSize;
    ULONG DeviceId;
    ULONG Subtype;
    ULONG64 VirtualSize;
    ULONG BlockSize;
    ULONG LogicalSectorSize;
    ULONG PhysicalSectorSize;
    ULONG HasParent;
    ULONG ParentResolved;
    ULONG ParentTimestamp;
    ULONG Is4kAligned;
    ULONG NonPnp;
    ULONG Blank;
    GUID Identifier;
    GUID VirtualDiskId;
    GUID ParentIdentifier;
    GUID SurfaceId;
    VHDMP_STRING ParentPath;
    VHDMP_STRING DosPath;
} VHDMP_QUERY_OUTPUT, *PVHDMP_QUERY_OUTPUT;

typedef struct _VHDMP_LOCATOR
{
    ULONG Kind;
    VHDMP_STRING Path;
} VHDMP_LOCATOR, *PVHDMP_LOCATOR;

typedef struct _VHDMP_GET_PARENT_OUTPUT
{
    ULONG NeedsParent;
    ULONG DeviceId;
    ULONG Size;
    ULONG LocatorCount;
    VHDMP_STRING ChildPath;
    VHDMP_LOCATOR Locators[VHDMP_MAX_LOCATORS];
} VHDMP_GET_PARENT_OUTPUT, *PVHDMP_GET_PARENT_OUTPUT;

typedef struct _VHDMP_ADD_PARENT_INPUT
{
    ULONG64 FileHandle;
    ULONG DeviceId;
    ULONG Reserved;
    VHDMP_STRING DosPath;
} VHDMP_ADD_PARENT_INPUT, *PVHDMP_ADD_PARENT_INPUT;

typedef struct _VHDMP_CREATE_INPUT
{
    ULONG64 FileHandle;
    ULONG64 ParentHandle;
    ULONG DeviceId;
    ULONG Subtype;
    ULONG64 VirtualSize;
    ULONG BlockSize;
    ULONG LogicalSectorSize;
    ULONG PhysicalSectorSize;
    ULONG ParentDeviceId;
    GUID UniqueId;
    VHDMP_STRING ParentAbsolutePath;
    VHDMP_STRING ParentRelativePath;
    VHDMP_STRING ParentVolumePath;
} VHDMP_CREATE_INPUT, *PVHDMP_CREATE_INPUT;

typedef struct _VHDMP_ENUMERATE_ENTRY
{
    ULONG DeviceNumber;
    ULONG Flags;
    ULONG DeviceType;
    ULONG DeviceId;
    ULONG Subtype;
    ULONG NonPnp;
    VHDMP_STRING DosPath;
    VHDMP_STRING HostVolume;
    VHDMP_STRING RelativePath;
} VHDMP_ENUMERATE_ENTRY, *PVHDMP_ENUMERATE_ENTRY;

typedef struct _VHDMP_ENUMERATE_OUTPUT
{
    ULONG Count;
    ULONG Size;
    VHDMP_ENUMERATE_ENTRY Entries[1];
} VHDMP_ENUMERATE_OUTPUT, *PVHDMP_ENUMERATE_OUTPUT;

typedef struct _VHDMP_DETACH_DEVICE_INPUT
{
    ULONG64 DeviceHandle;
} VHDMP_DETACH_DEVICE_INPUT, *PVHDMP_DETACH_DEVICE_INPUT;
