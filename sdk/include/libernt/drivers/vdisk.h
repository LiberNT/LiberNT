/*
 * PROJECT:     LiberNT Virtual Disk Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private interface between virtdisk.dll, vdisk.sys and vdiskmp.sys
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

#define VDISK_DEVICE_NAME L"\\Device\\VDisk"
#define VDISKMP_DRIVER_NAME L"\\Driver\\vdiskmp"

#define VDISK_TYPE_ISO 1

#define VDISK_ATTACH_PERMANENT 0x00000001

#define IOCTL_VDISK_OPEN \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define IOCTL_VDISK_ATTACH \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define IOCTL_VDISK_DETACH \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define IOCTL_VDISK_QUERY \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _VDISK_OPEN
{
    ULONG Type;
    USHORT PathLength;
    WCHAR Path[ANYSIZE_ARRAY];
} VDISK_OPEN, *PVDISK_OPEN;

typedef struct _VDISK_ATTACH
{
    ULONG Flags;
} VDISK_ATTACH, *PVDISK_ATTACH;

typedef struct _VDISK_QUERY
{
    ULONGLONG FileSize;
    ULONG Type;
    BOOLEAN Attached;
    ULONG DeviceNumber;
} VDISK_QUERY, *PVDISK_QUERY;

#define VDISKMP_SIGNATURE 0x4b44564cUL

#define VDISKMP_FUNCTION_QUERY 1
#define VDISKMP_FUNCTION_ATTACH 2
#define VDISKMP_FUNCTION_DETACH 3
#define VDISKMP_FUNCTION_WAIT_EJECT 4

#define VDISKMP_MAX_TARGETS 32

typedef struct _VDISKMP_REQUEST
{
    ULONG Signature;
    ULONG Function;
    ULONG Target;
    ULONG Reserved;
    ULONGLONG Size;
    PVOID FileObject;
} VDISKMP_REQUEST, *PVDISKMP_REQUEST;
