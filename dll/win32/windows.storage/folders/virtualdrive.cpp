/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Ejects the drives that surface disc and disk image files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <precomp.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <libernt/drivers/vhdmpio.h>

static BOOL IsFileBackedVirtualDrive(HANDLE hDrive)
{
    STORAGE_PROPERTY_QUERY Query;
    STORAGE_DEVICE_DESCRIPTOR Descriptor;
    DWORD dwReturned = 0;

    ZeroMemory(&Query, sizeof(Query));
    Query.PropertyId = StorageDeviceProperty;
    Query.QueryType = PropertyStandardQuery;
    ZeroMemory(&Descriptor, sizeof(Descriptor));
    if (!DeviceIoControl(hDrive, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query),
                         &Descriptor, sizeof(Descriptor), &dwReturned, NULL))
    {
        return FALSE;
    }
    return dwReturned >= RTL_SIZEOF_THROUGH_FIELD(STORAGE_DEVICE_DESCRIPTOR, BusType) &&
           Descriptor.BusType == BusTypeFileBackedVirtual;
}

static HANDLE OpenVolumeDisk(HANDLE hVolume)
{
    VOLUME_DISK_EXTENTS Extents;
    WCHAR szDisk[32];
    DWORD dwReturned = 0;

    if (!DeviceIoControl(hVolume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &Extents, sizeof(Extents), &dwReturned, NULL) ||
        Extents.NumberOfDiskExtents != 1)
    {
        return INVALID_HANDLE_VALUE;
    }
    StringCchPrintfW(szDisk, _countof(szDisk), L"\\\\.\\PhysicalDrive%lu", Extents.Extents[0].DiskNumber);
    return CreateFileW(szDisk, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

EXTERN_C BOOL IsVirtualDrive(PCWSTR pszPhysical)
{
    HANDLE hDrive, hDisk;
    BOOL bVirtual;

    hDrive = CreateFileW(pszPhysical, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDrive == INVALID_HANDLE_VALUE)
        return FALSE;
    hDisk = OpenVolumeDisk(hDrive);
    bVirtual = IsFileBackedVirtualDrive(hDisk != INVALID_HANDLE_VALUE ? hDisk : hDrive);
    if (hDisk != INVALID_HANDLE_VALUE)
        CloseHandle(hDisk);
    CloseHandle(hDrive);
    return bVirtual;
}

EXTERN_C BOOL DoDetachVirtualDrive(PCWSTR pszPhysical, INT *pnStringID, BOOL *pbVirtual)
{
    VHDMP_DETACH_DEVICE_INPUT Input;
    HANDLE hDrive, hDisk, hTarget, hControl;
    DWORD dwReturned, dwError = NO_ERROR;
    BOOL bResult;

    *pbVirtual = FALSE;
    hDrive = CreateFileW(pszPhysical, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDrive == INVALID_HANDLE_VALUE)
        return FALSE;
    hDisk = OpenVolumeDisk(hDrive);
    hTarget = (hDisk != INVALID_HANDLE_VALUE) ? hDisk : hDrive;
    if (!IsFileBackedVirtualDrive(hTarget))
    {
        if (hDisk != INVALID_HANDLE_VALUE)
            CloseHandle(hDisk);
        CloseHandle(hDrive);
        return FALSE;
    }
    *pbVirtual = TRUE;

    DeviceIoControl(hDrive, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &dwReturned, NULL);
    DeviceIoControl(hDrive, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &dwReturned, NULL);

    hControl = CreateFileW(L"\\\\?\\GLOBALROOT" VHDMP_CONTROL_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hControl == INVALID_HANDLE_VALUE)
    {
        dwError = GetLastError();
        bResult = FALSE;
    }
    else
    {
        Input.DeviceHandle = (ULONG64)(ULONG_PTR)hTarget;
        bResult = DeviceIoControl(hControl, IOCTL_VHDMP_DETACH_DEVICE, &Input, sizeof(Input), NULL, 0, &dwReturned, NULL);
        if (!bResult)
            dwError = GetLastError();
        CloseHandle(hControl);
    }
    if (hDisk != INVALID_HANDLE_VALUE)
        CloseHandle(hDisk);
    CloseHandle(hDrive);

    if (!bResult)
        *pnStringID = IDS_CANTEJECTMEDIA;
    SetLastError(dwError);
    return bResult;
}
