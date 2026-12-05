/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the SCSI address and identity an AHCI port reports for its disk
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ntddstor.h>
#include <ntddscsi.h>

static ULONG SataPaths;

static BOOL
VerifySectors(HANDLE Disk, BOOL Extended, ULONGLONG Lba, ULONG Count, UCHAR *ScsiStatus)
{
    struct { SCSI_PASS_THROUGH Request; UCHAR Sense[32]; } packet = {0};
    BYTE *cdb = packet.Request.Cdb;
    DWORD returned;
    ULONG offset = Extended ? 10 : 6;

    packet.Request.Length = sizeof(packet.Request);
    packet.Request.CdbLength = Extended ? 16 : 10;
    packet.Request.DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;
    packet.Request.TimeOutValue = 10;
    packet.Request.SenseInfoLength = sizeof(packet.Sense);
    packet.Request.SenseInfoOffset = sizeof(packet.Request);
    cdb[0] = Extended ? 0x8f : 0x2f;
    for (ULONG i = offset; i > 2; --i)
    {
        cdb[i - 1] = (BYTE)Lba;
        Lba >>= 8;
    }
    if (Extended)
    {
        cdb[10] = (BYTE)(Count >> 24);
        cdb[11] = (BYTE)(Count >> 16);
    }
    cdb[Extended ? 12 : 7] = (BYTE)(Count >> 8);
    cdb[Extended ? 13 : 8] = (BYTE)Count;
    if (!DeviceIoControl(Disk, IOCTL_SCSI_PASS_THROUGH, &packet, sizeof(packet),
                         &packet, sizeof(packet), &returned, NULL))
        return FALSE;
    *ScsiStatus = packet.Request.ScsiStatus;
    return TRUE;
}

static VOID
TestVerify(PCWSTR Path)
{
    HANDLE disk = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, 0, NULL);
    GET_LENGTH_INFORMATION length;
    DISK_GEOMETRY geometry;
    DWORD returned;
    UCHAR status;
    ULONGLONG sectors;

    if (disk == INVALID_HANDLE_VALUE)
    {
        skip("Cannot open %ls for SCSI pass-through: %lu\n", Path, GetLastError());
        return;
    }
    if (DeviceIoControl(disk, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &length, sizeof(length), &returned, NULL) &&
        DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &geometry, sizeof(geometry), &returned, NULL) &&
        geometry.BytesPerSector && length.Length.QuadPart > 0)
    {
        sectors = length.Length.QuadPart / geometry.BytesPerSector;
        for (int extended = 0; extended <= 1; ++extended)
        {
            if (!extended && sectors > MAXDWORD)
                continue;
            if (!VerifySectors(disk, extended, 0, 1, &status) || status)
            {
                skip("VERIFY(%u) unavailable on %ls\n", extended ? 16 : 10, Path);
                continue;
            }
            ok(VerifySectors(disk, extended, sectors - 1, 1, &status) && !status,
               "Last sector failed verification on %ls\n", Path);
            if (extended)
                ok(!VerifySectors(disk, extended, 0, 0x10001, &status) || status,
                   "Verified more sectors than one command addresses on %ls\n", Path);
        }
    }
    else
        skip("Disk geometry unavailable for %ls\n", Path);
    CloseHandle(disk);
}

static VOID
TestDisk(ULONG Number)
{
    WCHAR Path[64];
    HANDLE hDisk;
    SCSI_ADDRESS Address;
    STORAGE_PROPERTY_QUERY Query;
    BYTE Buffer[1024];
    PSTORAGE_DEVICE_DESCRIPTOR Device = (PSTORAGE_DEVICE_DESCRIPTOR)Buffer;
    DWORD Returned;

    StringCchPrintfW(Path, _countof(Path), L"\\\\.\\PhysicalDrive%lu", Number);
    hDisk = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDisk == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(&Query, sizeof(Query));
    Query.PropertyId = StorageDeviceProperty;
    Query.QueryType = PropertyStandardQuery;
    ZeroMemory(Buffer, sizeof(Buffer));
    if (!DeviceIoControl(hDisk, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), Buffer, sizeof(Buffer), &Returned, NULL))
        Device->BusType = BusTypeUnknown;
    else
    {
        trace("%ls vendor '%s' product '%s' revision '%s' bus type %u\n", Path,
              Device->VendorIdOffset ? (PCSTR)Buffer + Device->VendorIdOffset : "",
              Device->ProductIdOffset ? (PCSTR)Buffer + Device->ProductIdOffset : "",
              Device->ProductRevisionOffset ? (PCSTR)Buffer + Device->ProductRevisionOffset : "",
              Device->BusType);
    }

    if (DeviceIoControl(hDisk, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &Address, sizeof(Address), &Returned, NULL))
    {
        trace("%ls port %u path %u target %u lun %u\n", Path, Address.PortNumber, Address.PathId,
              Address.TargetId, Address.Lun);
        if (Device->BusType == BusTypeSata)
        {
            TestVerify(Path);
            ok(Address.TargetId == 0, "%ls target %u\n", Path, Address.TargetId);
            ok(Address.Lun == 0, "%ls lun %u\n", Path, Address.Lun);
            ok(Address.PathId < 32, "%ls path %u\n", Path, Address.PathId);
            if (Address.PathId < 32)
            {
                ok(!(SataPaths & (1u << Address.PathId)), "%ls shares path %u with another disk\n", Path, Address.PathId);
                SataPaths |= 1u << Address.PathId;
            }
        }
    }
    else
    {
        trace("%ls IOCTL_SCSI_GET_ADDRESS failed (%lu)\n", Path, GetLastError());
    }

    CloseHandle(hDisk);
}

START_TEST(SataDiskAddress)
{
    for (ULONG i = 0; i < 8; i++)
        TestDisk(i);
    if (SataPaths == 0)
        skip("No SATA disk\n");
}
