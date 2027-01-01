/*
 * PROJECT:     LiberNT FMIFS
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FAT variant of a format that names no file system
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* FIXME: Windows 11 keeps the volume's file system, and uses NTFS on an unformatted fixed volume */
FORCEINLINE
PWSTR
GetDefaultFatFileSystem(
    _In_ PCWSTR Device)
{
    DISK_GEOMETRY Geometry;
    PARTITION_INFORMATION_EX Partition;
    ULONGLONG Length;
    HANDLE Volume;
    DWORD Bytes;
    BOOL Fat32 = FALSE;

    Volume = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Volume == INVALID_HANDLE_VALUE)
        return L"FAT";

    if (DeviceIoControl(Volume, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Bytes, NULL))
    {
        Length = Geometry.Cylinders.QuadPart * Geometry.TracksPerCylinder * Geometry.SectorsPerTrack *
                 Geometry.BytesPerSector;
        if (Geometry.MediaType == FixedMedia &&
            DeviceIoControl(Volume, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, &Partition, sizeof(Partition), &Bytes,
                            NULL))
        {
            Length = Partition.PartitionLength.QuadPart;
            Fat32 = Partition.PartitionStyle == PARTITION_STYLE_MBR &&
                    (Partition.Mbr.PartitionType == PARTITION_FAT32 ||
                     Partition.Mbr.PartitionType == PARTITION_FAT32_XINT13) &&
                    Length >= FAT32_MIN_VOLUME_SIZE;
        }
        if (Length >= 512ULL * 1024 * 1024)
            Fat32 = TRUE;
    }

    CloseHandle(Volume);
    return Fat32 ? L"FAT32" : L"FAT";
}
