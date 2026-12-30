/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stop a volume snapshot when pending NTFS blocks could not be written
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#define _Function_class_(x)
#define _In_
#define _Inout_
#define NTAPI
#define ReadBooleanAcquire(p) (*(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define ASSERT HOST_CHECK
#define IO_NO_INCREMENT 0
typedef int NTSTATUS;

enum { STATUS_INVALID_PARAMETER = -1, STATUS_UNSUCCESSFUL = -2, FlushError = -3, LowerError = -4,
       STATUS_INVALID_DEVICE_REQUEST = -5, STATUS_VOLUME_DISMOUNTED = -6 };
enum { IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES = 1 };
typedef struct { int IsVolumeOpen; } *PFileContextBlock, *PFILE_OBJECT;
typedef struct { void *DeviceExtension; } Device, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT StorageDevice; int DeviceRemoved; } Volume, *PVolumeContextBlock;
typedef struct {
    struct { NTSTATUS Status; unsigned Information; } IoStatus;
    PFILE_OBJECT FileObject;
    struct { struct { unsigned IoControlCode; } DeviceIoControl; } Parameters;
} Request, *PIRP;

static Device Disk;
static PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static int Region, Locked, Flushes, Forwards, Completions, CanForward;
static NTSTATUS FlushStatus, LowerStatus;
#define IoGetCurrentIrpStackLocation(i) (i)
#define NtfsGetFileContext(f) (f)
#define IoSkipCurrentIrpStackLocation(i) abort()
#define IoCallDriver(d, i) (abort(), 0)
static void KeEnterCriticalRegion(void) { ++Region; }
static void KeLeaveCriticalRegion(void) { --Region; }
static void NtfsAcquireMetadata(Volume *V) { ++Locked; }
static void NtfsReleaseMetadata(Volume *V) { --Locked; }
static NTSTATUS NtfsDiskFlushVolumeKm(Device *D)
{
    HOST_CHECK(D == &Disk && Region == 1 && Locked == 1);
    ++Flushes;
    return FlushStatus;
}
static int IoForwardIrpSynchronously(Device *D, PIRP Irp)
{
    ++Forwards;
    if (D != &Disk || Flushes != 1 || !Locked)
        abort();
    Irp->IoStatus.Status = LowerStatus;
    return CanForward;
}
static void IoCompleteRequest(PIRP Irp, int Boost)
{
    HOST_CHECK(!Region && !Locked);
    ++Completions;
}

#include "snapshot.h"

static void Check(int Removed, NTSTATUS Flush, int Forward, NTSTATUS Lower, NTSTATUS Expected)
{
    Volume V = { &Disk, Removed };
    Device D = { &V };
    Request Irp = {0};
    Irp.Parameters.DeviceIoControl.IoControlCode = IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES;
    Irp.IoStatus.Information = (Removed || Flush) ? 123 : 0;
    Flushes = Forwards = Completions = 0;
    FlushStatus = Flush;
    CanForward = Forward;
    LowerStatus = Lower;
    NTSTATUS Status = NtfsFsdDeviceControl(&D, &Irp);
    HOST_CHECK(Status == Expected && Irp.IoStatus.Status == Expected);
    HOST_CHECK(Irp.IoStatus.Information == 0 && Completions == 1);
    HOST_CHECK(Flushes == !Removed && Forwards == (!Removed && Flush == 0));
}

int main(void)
{
    Check(0, FlushError, 1, 0, FlushError);
    Check(0, 0, 1, 0, 0);
    Check(0, 0, 1, LowerError, LowerError);
    Check(0, 0, 0, 0, STATUS_UNSUCCESSFUL);
    Check(1, 0, 1, 0, STATUS_VOLUME_DISMOUNTED);
    return HOST_CHECK_DONE();
}
