/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Flush each mounted volume on shutdown and release all device references
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#define _Function_class_(x)
#define _In_
#define _Inout_
#define NTAPI
#define NT_SUCCESS(s) ((s) >= 0)
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define IO_NO_INCREMENT 0
typedef int NTSTATUS;

#include <stdint.h>
#define VOID void
#define FALSE 0
#define MAXULONG UINT32_MAX
#define ReadBooleanAcquire(p) (*(p))
#define ReadULongAcquire(p) (*(p))
#define FlagOn(v, f) ((v) & (f))
#define ExAllocatePoolWithTag(pool, bytes, tag) Allocate(bytes)
#define ExFreePoolWithTag(p, tag) Free(p)
typedef uint32_t ULONG;
typedef void *PVOID;
enum { STATUS_SUCCESS, STATUS_BUFFER_TOO_SMALL = -1, STATUS_INSUFFICIENT_RESOURCES = -2,
       WriteError = -3, DiskError = -4, STATUS_DEVICE_BUSY = -5, DO_DEVICE_INITIALIZING = 1 };
typedef struct { ULONG Flags; } Vpb;
typedef struct { void *DeviceExtension; ULONG Flags; int Refs; Vpb *Vpb; } Device, *PDEVICE_OBJECT;
typedef struct { int FileWrites, ShutdownFlushes, Dismounted; Device *StorageDevice; } Volume, *PVolumeContextBlock;
typedef struct { struct { NTSTATUS Status; ULONG Information; } IoStatus; } Request, *PIRP;
static Device Control, A, B, Starting, Removed;
static Device *Devices[] = { &Control, &A, &Starting, &Removed, &B };
static Device *NtfsDiskFileSystemDeviceObject = &Control;
static void *NtfsDriverObject;
static int Allocations, FailAllocation, Grow, GlobalFlushes, Completed;
static NTSTATUS WriteStatus, DiskStatus;
static unsigned Order;

static void *Allocate(ULONG Size)
{
    if (FailAllocation)
        return NULL;
    ++Allocations;
    return malloc(Size);
}
static void Free(void *P) { --Allocations; free(P); }
static NTSTATUS IoEnumerateDeviceObjectList(void *Driver, Device **List, ULONG Bytes, ULONG *Count)
{
    *Count = Grow && !Bytes ? 4 : 5;
    if (!List || Bytes < *Count * sizeof(*List))
        return STATUS_BUFFER_TOO_SMALL;
    for (ULONG i = 0; i < sizeof(Devices) / sizeof(Devices[0]); ++i)
    {
        List[i] = Devices[i];
        ++List[i]->Refs;
    }
    return STATUS_SUCCESS;
}
static void ObDereferenceObject(Device *D) { --D->Refs; }
static int ExAcquireRundownProtection(int *R) { if (*R < 0) return 0; ++*R; return 1; }
static void ExReleaseRundownProtection(int *R) { --*R; }
static NTSTATUS NtfsDiskFlushKm(void) { ++GlobalFlushes; return STATUS_SUCCESS; }
static NTSTATUS NtfsFlushVolume(Volume *V, int Purge)
{
    Order = Order * 10 + (V->StorageDevice == &A ? 1 : 3);
    return V->StorageDevice == &A ? WriteStatus : STATUS_SUCCESS;
}
static NTSTATUS NtfsDiskFlushVolumeKm(Device *D)
{
    Order = Order * 10 + (D == &A ? 5 : 6);
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsDiskFlushMediaKm(Device *D)
{
    Volume *V = D->DeviceExtension;
    if (!V->FileWrites || !V->ShutdownFlushes || V->Dismounted)
        abort();
    Order = Order * 10 + (D == &A ? 2 : 4);
    return DiskStatus;
}
static void IoCompleteRequest(PIRP Irp, int Boost) { ++Completed; }

#include "shutdown.h"

typedef int KIRQL;
#define TRUE 1
#define VPB_MOUNTED 1
#define WriteBooleanRelease(p, v) (*(p) = (v))
#define ExAcquireFastMutex(m)
#define ExReleaseFastMutex(m)
#define KeEnterCriticalRegion()
#define KeLeaveCriticalRegion()
#define NtfsAcquireMetadata(v)
#define NtfsReleaseMetadata(v)
#define IoAcquireVpbSpinLock(p) (*(p) = 0)
#define IoReleaseVpbSpinLock(i) ((void)(i))
static int Waited, RemovedAfterWait;
static void ExWaitForRundownProtectionRelease(int *R)
{
    Volume *V = A.DeviceExtension;
    Waited = V->Dismounted && R == &V->ShutdownFlushes && *R == 1;
    *R = -1;
}
static void NtfsUsnDismountVolume(Volume *V) { RemovedAfterWait = Waited; }

#include "shutdown_pnp.h"

static void Check(Device *D, NTSTATUS Expected, unsigned Events)
{
    Request RequestIrp = {{0, 123}};
    Order = Completed = 0;
    NTSTATUS Status = NtfsFsdShutdown(D, &RequestIrp);
    HOST_CHECK(Status == Expected && RequestIrp.IoStatus.Status == Expected);
    HOST_CHECK(Completed == 1 && RequestIrp.IoStatus.Information == 0);
    HOST_CHECK(Order == Events);
    HOST_CHECK(!Allocations && !Control.Refs && !A.Refs && !B.Refs && !Starting.Refs && !Removed.Refs);
}

int main(void)
{
    static Volume First, Second, Gone;
    A.DeviceExtension = &First;
    B.DeviceExtension = &Second;
    First.StorageDevice = &A;
    Second.StorageDevice = &B;
    Starting.Flags = DO_DEVICE_INITIALIZING;
    Removed.DeviceExtension = &Gone;
    Gone.Dismounted = 1;
    Check(&A, STATUS_SUCCESS, 12);
    Grow = 1;
    Check(&Control, STATUS_SUCCESS, 1234);
    DiskStatus = DiskError;
    Check(&Control, DiskError, 1234);
    WriteStatus = WriteError;
    Check(&Control, WriteError, 15234);
    WriteStatus = DiskStatus = STATUS_SUCCESS;
    First.ShutdownFlushes = -1;
    Check(&Control, STATUS_SUCCESS, 34);
    HOST_CHECK(First.ShutdownFlushes == -1 && !Second.ShutdownFlushes && !Gone.ShutdownFlushes);
    First.ShutdownFlushes = 0;
    First.FileWrites = -1;
    Check(&Control, STATUS_DEVICE_BUSY, 34);
    HOST_CHECK(First.FileWrites == -1 && !Second.FileWrites && !Gone.FileWrites);
    FailAllocation = 1;
    GlobalFlushes = 0;
    Check(&Control, STATUS_INSUFFICIENT_RESOURCES, 0);
    HOST_CHECK(GlobalFlushes == 1);
    static Vpb V = { VPB_MOUNTED };
    A.Vpb = &V;
    First.ShutdownFlushes = 1;
    NtfsMarkVolumeRemoved(&A, &First);
    HOST_CHECK(Waited && RemovedAfterWait && !V.Flags);
    return HOST_CHECK_DONE();
}
