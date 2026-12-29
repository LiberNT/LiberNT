/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed disk flush leaves the volume mounted and writable, a disk without flush support is dismounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"
#include <string.h>

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define _Inout_
#define VOID void
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
typedef int NTSTATUS, KIRQL;
typedef struct { unsigned Flags; } Vpb, VPB, *PVPB;
typedef struct { Vpb *Vpb; void *DeviceExtension; } Device, *PDEVICE_OBJECT;
static int Mutex, Spin;
static void ExAcquireFastMutex(int *M) { ++Mutex; }
static void ExReleaseFastMutex(int *M) { --Mutex; }
static void IoAcquireVpbSpinLock(KIRQL *Irql) { ++Spin; *Irql = 0; }
static void IoReleaseVpbSpinLock(KIRQL Irql) { --Spin; }

enum { STATUS_SUCCESS, STATUS_INVALID_PARAMETER = -1, STATUS_VOLUME_DISMOUNTED = -2,
       STATUS_DEVICE_BUSY = -3, WriteError = -4, STATUS_IO_DEVICE_ERROR = -5, STATUS_INSUFFICIENT_RESOURCES = -6,
       STATUS_INVALID_DEVICE_REQUEST = -7 };
enum { IRP_MJ_FLUSH_BUFFERS = 9 };
enum { VPB_DIRECT_WRITES_ALLOWED = 1, FSRTL_VOLUME_DISMOUNT, FSRTL_VOLUME_DISMOUNT_FAILED };
typedef struct { int IsVolumeOpen, DismountedVolume, VolumeUnlocked, CleanupComplete; } File, *PFileContextBlock, *PFILE_OBJECT;
typedef struct { File *FileObject; } Stack, *PIO_STACK_LOCATION;
typedef struct {
    int VolumeStateMutex, Dismounting, Dismounted, DeviceRemoved, FileWrites, PagingWrites;
    Vpb *DismountVpb;
    Device *StorageDevice;
} Volume, *PVolumeContextBlock;
#define NtfsGetFileContext(f) (f)
#define WriteBooleanRelease(p, v) (*(p) = (v))
#define ReadBooleanAcquire(p) (*(p))
#define ASSERT(e) HOST_CHECK(e)
#define ExAllocatePoolZero(Type, Size, Tag) (++Allocated, calloc(1, Size))
#define ExFreePoolWithTag(p, Tag) (--Allocated, free(p))
#define NtfsCompleteDismount(d, v) abort()
#define NtfsReleaseDismountedVolume(d) abort()
#define ExWaitForRundownProtectionRelease(p) (++*(p))
#define ExReInitializeRundownProtection(p) (--*(p))
#define KeEnterCriticalRegion()
#define KeLeaveCriticalRegion()
#define NtfsAcquireMetadata(v)
#define NtfsReleaseMetadata(v)
static int Allocated;
static unsigned Failed, Closed, Flushes;
static int RemoveOnWriteback;
static Device Disk, Control;
static NTSTATUS WriteStatus, DiskStatus;
static void FsRtlNotifyVolumeEvent(File *F, int Event) { Failed += Event == FSRTL_VOLUME_DISMOUNT_FAILED; }
static void NtfsUsnDismountVolume(Volume *V) { ++Closed; }
static NTSTATUS NtfsFlushVolume(Volume *V, int Purge)
{
    if (!Purge || !V->Dismounting || !V->FileWrites || V->PagingWrites)
        abort();
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsDiskFlushVolumeKm(Device *D)
{
    Volume *V = D->DeviceExtension;
    if (D != &Disk || !V->PagingWrites || !V->FileWrites || Mutex || Spin)
        abort();
    if (RemoveOnWriteback)
    {
        V->DeviceRemoved = TRUE;
        V->Dismounted = TRUE;
    }
    return WriteStatus;
}
static NTSTATUS NtfsPerformDiskIo(int Major, Device *D, unsigned long long Offset, unsigned Length, unsigned char *Buffer)
{
    Volume *V = D->DeviceExtension;
    if (D == &Control)
        return DiskStatus;
    if (Major != IRP_MJ_FLUSH_BUFFERS || Offset || Length || Buffer || D != &Disk || !V->PagingWrites || !V->FileWrites || Mutex || Spin)
        abort();
    ++Flushes;
    return DiskStatus;
}

static NTSTATUS
#include "dismount_media.h"
#include "dismount.h"

int main(void)
{
    Vpb V = {0};
    static Volume Vol = {0};
    Device D = { &V, &Vol };
    File F = { .IsVolumeOpen = TRUE };
    Stack S = { &F };
    Vol.StorageDevice = &Disk;
    Disk.DeviceExtension = &Vol;

    WriteStatus = WriteError;
    HOST_CHECK(NtfsDismountVolume(&D, &S) == WriteError);
    HOST_CHECK(!Vol.FileWrites && !Vol.PagingWrites && !Flushes && Failed == 1);
    HOST_CHECK(!Vol.DismountVpb && !Allocated && !Vol.Dismounting && !Vol.Dismounted);
    HOST_CHECK(!F.DismountedVolume && !V.Flags && !Closed);
    WriteStatus = STATUS_SUCCESS;
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(NtfsDismountVolume(&D, &S) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(!Vol.FileWrites && !Vol.PagingWrites && !Vol.Dismounting);
    HOST_CHECK(!Vol.Dismounted && !F.DismountedVolume && !V.Flags);
    HOST_CHECK(!Closed && Failed == 2 && Flushes == 1 && !Vol.DismountVpb && !Allocated);
    DiskStatus = STATUS_SUCCESS;
    HOST_CHECK(NtfsDismountVolume(&D, &S) == STATUS_SUCCESS);
    HOST_CHECK(Vol.Dismounted && F.DismountedVolume && V.Flags == VPB_DIRECT_WRITES_ALLOWED);
    HOST_CHECK(Vol.FileWrites && Vol.PagingWrites && !Vol.Dismounting);
    HOST_CHECK(Closed == 1 && Flushes == 2 && !Mutex && !Spin);
    HOST_CHECK(Vol.DismountVpb && Allocated == 1);
    free(Vol.DismountVpb);

    memset(&Vol, 0, sizeof(Vol));
    Vol.StorageDevice = &Disk;
    F.DismountedVolume = V.Flags = Allocated = 0;
    Closed = Flushes = Failed = 0;
    DiskStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(NtfsDiskFlushMediaKm(&Control) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(NtfsDismountVolume(&D, &S) == STATUS_SUCCESS);
    HOST_CHECK(Vol.Dismounted && F.DismountedVolume && V.Flags == VPB_DIRECT_WRITES_ALLOWED);
    HOST_CHECK(Closed == 1 && Flushes == 1 && !Failed && Vol.DismountVpb && Allocated == 1);
    free(Vol.DismountVpb);

    memset(&Vol, 0, sizeof(Vol));
    Vol.StorageDevice = &Disk;
    F.DismountedVolume = V.Flags = Allocated = 0;
    Closed = Flushes = Failed = 0;
    WriteStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(NtfsDismountVolume(&D, &S) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(!Vol.Dismounted && !Vol.DismountVpb && !Allocated && !Flushes);
    HOST_CHECK(!Vol.FileWrites && !Vol.PagingWrites && !Vol.Dismounting);

    WriteStatus = STATUS_SUCCESS;
    RemoveOnWriteback = TRUE;
    HOST_CHECK(NtfsDismountVolume(&D, &S) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(Vol.DeviceRemoved && Vol.Dismounted && !Vol.Dismounting);
    HOST_CHECK(!Vol.FileWrites && !Vol.PagingWrites && !Vol.DismountVpb && !Allocated);
    HOST_CHECK(!F.DismountedVolume && !V.Flags && !Mutex && !Spin);
    HOST_CHECK(!Flushes && !Closed && Failed == 2);
    return HOST_CHECK_DONE();
}
