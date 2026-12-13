/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared helpers of the CD and DVD image tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ntddstor.h>
#include <virtdisk.h>
#include <stdio.h>
#include <string.h>

#define ISO_SECTOR 2048
#define ISO_SECTORS 24

extern const char IsoFileText[];

extern DWORD (WINAPI *pOpenVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, OPEN_VIRTUAL_DISK_FLAG, POPEN_VIRTUAL_DISK_PARAMETERS, PHANDLE);
extern DWORD (WINAPI *pAttachVirtualDisk)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG, PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
extern DWORD (WINAPI *pDetachVirtualDisk)(HANDLE, DETACH_VIRTUAL_DISK_FLAG, ULONG);
extern DWORD (WINAPI *pGetVirtualDiskPhysicalPath)(HANDLE, PULONG, PWSTR);
extern DWORD (WINAPI *pGetVirtualDiskInformation)(HANDLE, PULONG, PGET_VIRTUAL_DISK_INFO, PULONG);
extern DWORD (WINAPI *pGetStorageDependencyInformation)(HANDLE, GET_STORAGE_DEPENDENCY_FLAG, ULONG, PSTORAGE_DEPENDENCY_INFO, PULONG);
extern DWORD (WINAPI *pGetAllAttachedVirtualDiskPhysicalPaths)(PULONG, PWSTR);

BOOL LoadVirtDisk(void);
void BuildIso(UCHAR *Image, ULONG Sectors);
BOOL WriteImage(PCWSTR Path, const UCHAR *Data, ULONG Size);
DWORD OpenIsoEx(PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, POPEN_VIRTUAL_DISK_PARAMETERS Parameters, PHANDLE Handle);
DWORD OpenIso(PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, PHANDLE Handle);
BOOL DeviceExists(PCWSTR Device);
BOOL WaitDevice(PCWSTR Device, BOOL Present);
BOOL GetDeviceNumber(PCWSTR Device, STORAGE_DEVICE_NUMBER *Number);
WCHAR FindDriveLetter(ULONG DeviceNumber);
BOOL MakeVhdVolume(ULONG DeviceId, PCWSTR Path);
WCHAR FindVhdVolumeLetter(ULONG DiskNumber);
