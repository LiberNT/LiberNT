/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the kernel NTFS volume flush across volatile storage and failed writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <ntfsenv.h>

struct Device
{
    ULONG Cached, Volatile, Persistent;
    ULONG Writes, Flushes;
    NTSTATUS WriteStatus, FlushStatus;
};
using PDEVICE_OBJECT = Device*;

static NTSTATUS NtfsCacheFlushAll(PDEVICE_OBJECT Disk)
{
    if (!NT_SUCCESS(Disk->WriteStatus))
        return Disk->WriteStatus;
    if (Disk->Cached != Disk->Volatile)
    {
        Disk->Volatile = Disk->Cached;
        Disk->Writes++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Disk)
{
    Disk->Flushes++;
    if (NT_SUCCESS(Disk->FlushStatus))
        Disk->Persistent = Disk->Volatile;
    return Disk->FlushStatus;
}

#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010L)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define PAGED_CODE() ((void)0)
#include "volume_flush.h"

static unsigned Checks, Failures;

static void Check(bool Passed, const char* Expression)
{
    Checks++;
    if (!Passed)
    {
        fprintf(stderr, "Failed: %s\n", Expression);
        Failures++;
    }
}

#define CHECK(Expression) Check((Expression), #Expression)

int main()
{
    Device Disk = {};
    CHECK(NtfsFlushVolumeContext(nullptr) == STATUS_INVALID_PARAMETER);

    Disk.Cached = 1;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_SUCCESS);
    CHECK(Disk.Persistent == 1);
    CHECK(Disk.Writes == 1 && Disk.Flushes == 1);

    Disk.Cached = 2;
    Disk.WriteStatus = STATUS_DISK_FULL;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_DISK_FULL);
    CHECK(Disk.Persistent == 1 && Disk.Volatile == 1);
    CHECK(Disk.Flushes == 1);

    Disk.WriteStatus = STATUS_SUCCESS;
    Disk.FlushStatus = STATUS_MEDIA_WRITE_PROTECTED;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_MEDIA_WRITE_PROTECTED);
    CHECK(Disk.Persistent == 1 && Disk.Volatile == 2);
    CHECK(Disk.Writes == 2 && Disk.Flushes == 2);

    Disk.FlushStatus = STATUS_SUCCESS;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_SUCCESS);
    CHECK(Disk.Persistent == 2);
    CHECK(Disk.Writes == 2 && Disk.Flushes == 3);

    Disk.Cached = 3;
    Disk.FlushStatus = STATUS_INVALID_DEVICE_REQUEST;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_SUCCESS);
    CHECK(Disk.Volatile == 3 && Disk.Flushes == 4);
    Disk.FlushStatus = STATUS_NOT_SUPPORTED;
    CHECK(NtfsFlushVolumeContext(&Disk) == STATUS_SUCCESS);
    CHECK(Disk.Flushes == 5);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
