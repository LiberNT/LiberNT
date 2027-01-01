/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the kernel NTFS volume flush across volatile storage and failed writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"

static TEST_DISK Disk, Other;

static VOID Check(NTSTATUS Expected, UCHAR Volatile, UCHAR Persistent, ULONG Writes, ULONG Flushes)
{
    NTSTATUS Status = NtfsFlushVolumeContext(&Disk.Device);

    HOST_CHECK_MSG(Status == Expected, "0x%08x, expected 0x%08x", Status, Expected);
    HOST_CHECK_MSG(Disk.Volatile[3] == Volatile && Disk.Persistent[3] == Persistent, "disk holds %u, media %u",
                   Disk.Volatile[3], Disk.Persistent[3]);
    HOST_CHECK_MSG(Disk.Writes == Writes && Disk.Flushes == Flushes, "%u writes, %u flushes", Disk.Writes,
                   Disk.Flushes);
}

int main(void)
{
    HOST_CHECK(NtfsFlushVolumeContext(NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(NtfsDiskFlushVolumeKm(NULL) == STATUS_INVALID_PARAMETER);
    MountDisk(&Disk);
    MountDisk(&Other);

    HOST_CHECK(WriteBlock(&Other, 3, 9) == STATUS_SUCCESS);
    HOST_CHECK(WriteBlock(&Disk, 3, 1) == STATUS_SUCCESS && Disk.Writes == 0 && ReadBlock(&Disk, 3) == 1);
    Check(STATUS_SUCCESS, 1, 1, 1, 1);

    /* The media is not told to flush while a block is still missing on the disk */
    HOST_CHECK(WriteBlock(&Disk, 3, 2) == STATUS_SUCCESS);
    Disk.WriteStatus = STATUS_DISK_FULL;
    Check(STATUS_DISK_FULL, 1, 1, 2, 1);

    Disk.WriteStatus = STATUS_SUCCESS;
    Disk.FlushStatus = STATUS_MEDIA_WRITE_PROTECTED;
    Check(STATUS_MEDIA_WRITE_PROTECTED, 2, 1, 3, 2);
    Disk.FlushStatus = STATUS_SUCCESS;
    Check(STATUS_SUCCESS, 2, 2, 3, 3);

    /* A disk without the request says so, the caller decides what that means */
    Disk.FlushStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(NtfsDiskFlushMediaKm(&Disk.Device) == STATUS_INVALID_DEVICE_REQUEST && Disk.Flushes == 4);

    HOST_CHECK(WriteBlock(&Disk, 3, 4) == STATUS_SUCCESS);
    HOST_CHECK(NtfsDiskFlushVolumeKm(&Disk.Device) == STATUS_SUCCESS);
    HOST_CHECK(Disk.Volatile[3] == 4 && Disk.Persistent[3] == 2 && Disk.Flushes == 4);

    /* A volume flush takes a disk without the request as one with no write cache to empty */
    Disk.FlushStatus = STATUS_NOT_SUPPORTED;
    Check(STATUS_SUCCESS, 4, 2, 4, 5);
    Disk.FlushStatus = STATUS_INVALID_DEVICE_REQUEST;
    Check(STATUS_SUCCESS, 4, 2, 4, 6);
    HOST_CHECK(Other.Writes == 0 && Other.Flushes == 0 && ReadBlock(&Other, 3) == 9);
    HOST_CHECK(NtfsDiskFlushKm() == STATUS_SUCCESS && Other.Volatile[3] == 9);
    NtfsDiskReleaseKm(&Disk.Device);
    NtfsDiskReleaseKm(&Other.Device);
    HOST_CHECK(Disk.Device.ReferenceCount == 0 && Other.Device.ReferenceCount == 0);
    return HOST_CHECK_DONE();
}
