/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Release the volume lock if a disk flush fails during query-remove
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define _Inout_
#define VOID void
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
typedef int NTSTATUS, KIRQL;
typedef struct { unsigned Flags; } Vpb;
typedef struct { Vpb *Vpb; void *DeviceExtension; } Device, *PDEVICE_OBJECT;
static int Mutex, Spin;
static void ExAcquireFastMutex(int *M) { ++Mutex; }
static void ExReleaseFastMutex(int *M) { --Mutex; }
static void IoAcquireVpbSpinLock(KIRQL *Irql) { ++Spin; *Irql = 0; }
static void IoReleaseVpbSpinLock(KIRQL Irql) { --Spin; }

enum { STATUS_SUCCESS, STATUS_VOLUME_DISMOUNTED = -1, STATUS_ACCESS_DENIED = -2, BlockError = -3, DiskError = -4 };
enum { VPB_LOCKED = 1 };
typedef struct {
    int VolumeStateMutex, Dismounted, Dismounting;
    void *VolumeLockOwner, *StreamFileObject;
    Device *StorageDevice;
} Volume, *PVolumeContextBlock;
static NTSTATUS BlockStatus, DiskStatus;
static unsigned Blocks, Disks;
static Device Disk;
static int NtfsClaimVolumeLock(Volume *V, void *Owner, int Handles)
{
    if (V->VolumeLockOwner)
        return FALSE;
    V->VolumeLockOwner = Owner;
    return TRUE;
}
static void NtfsDropVolumeLock(Volume *V) { V->VolumeLockOwner = NULL; }
static NTSTATUS NtfsFlushVolume(Volume *V, int Purge)
{
    if (!Purge || Mutex || Spin || V->VolumeLockOwner != V->StreamFileObject)
        abort();
    ++Blocks;
    return BlockStatus;
}
static NTSTATUS NtfsDiskFlushMediaKm(Device *D)
{
    if (D != &Disk || !Blocks || Mutex || Spin)
        abort();
    ++Disks;
    return DiskStatus;
}

#include "removal.h"

int main(void)
{
    Vpb V = {0};
    Volume Vol = {0};
    Device D = { &V, &Vol };
    Vol.StorageDevice = &Disk;
    Vol.StreamFileObject = &D;

    BlockStatus = BlockError;
    HOST_CHECK(NtfsLockVolumeForPnp(&D, &Vol) == BlockError);
    HOST_CHECK(!Vol.VolumeLockOwner && !V.Flags && !Disks);
    BlockStatus = STATUS_SUCCESS;
    DiskStatus = DiskError;
    HOST_CHECK(NtfsLockVolumeForPnp(&D, &Vol) == DiskError);
    HOST_CHECK(!Vol.VolumeLockOwner && !V.Flags && Disks == 1);
    NtfsUnlockVolumeForPnp(&D, &Vol);
    DiskStatus = STATUS_SUCCESS;
    HOST_CHECK(NtfsLockVolumeForPnp(&D, &Vol) == STATUS_SUCCESS);
    HOST_CHECK(Vol.VolumeLockOwner == &D && V.Flags == VPB_LOCKED);
    HOST_CHECK(Blocks == 3 && Disks == 2);
    NtfsUnlockVolumeForPnp(&D, &Vol);
    Vol.Dismounted = TRUE;
    HOST_CHECK(NtfsLockVolumeForPnp(&D, &Vol) == STATUS_SUCCESS);
    HOST_CHECK(Blocks == 3 && Disks == 2 && !Mutex && !Spin);
    return HOST_CHECK_DONE();
}
