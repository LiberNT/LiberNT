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
       WriteError = -3, DiskError = -4, STATUS_DEVICE_BUSY = -5, STATUS_VOLUME_DISMOUNTED = -6 };
#define DO_DEVICE_INITIALIZING 0x00000080u
typedef struct { ULONG Flags; } Vpb;
typedef struct { void *DeviceExtension; ULONG Flags; int Refs; Vpb *Vpb; } Device, *PDEVICE_OBJECT;
typedef struct { int FileWrites, ShutdownFlushes, Dismounted, DeviceRemoved; Device *StorageDevice; } Volume, *PVolumeContextBlock;
typedef struct { struct { NTSTATUS Status; ULONG Information; } IoStatus; } Request, *PIRP;
static Device Control, A, B, Starting, Removed;
static Device *Devices[] = { &Control, &A, &Starting, &Removed, &B };
static Device *NtfsDiskFileSystemDeviceObject = &Control;
static void *NtfsDriverObject;
static int Allocations, FailAllocation, Grow, GrowingCalls, Enumerations, GlobalFlushes, Completed;
static NTSTATUS WriteStatus, DiskStatus;
static int RemoveDuring, EmptyList, EnumerationError;
static int CriticalDepth, MutexHeld, SpinHeld;
enum { DuringFlush = 1, DuringRetry, DuringMedia };
static unsigned Order;

static void *Allocate(ULONG Size)
{
    if (FailAllocation)
        return NULL;
    void *Buffer = malloc(Size);
    if (Buffer)
        ++Allocations;
    return Buffer;
}
static void Free(void *P) { --Allocations; free(P); }
static NTSTATUS IoEnumerateDeviceObjectList(void *Driver, Device **List, ULONG Bytes, ULONG *Count)
{
    ULONG Capacity = List ? Bytes / sizeof(*List) : 0;
    ++Enumerations;
    if (EnumerationError && List)
        return EnumerationError;
    if (EmptyList)
        *Count = 0;
    else if (GrowingCalls)
    {
        --GrowingCalls;
        *Count = Capacity + 1;
    }
    else
        *Count = Grow && !Bytes ? 4 : 5;
    if (!List)
        return *Count ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
    for (ULONG i = 0; i < Capacity && i < *Count; ++i)
    {
        List[i] = i < 5 ? Devices[i] : &Starting;
        ++List[i]->Refs;
    }
    return *Count > Capacity ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
}
static void ObDereferenceObject(Device *D) { ASSERT(D->Refs > 0); --D->Refs; }
static int ExAcquireRundownProtection(int *R) { if (*R < 0) return 0; ++*R; return 1; }
static void ExReleaseRundownProtection(int *R) { --*R; }
static NTSTATUS NtfsDiskFlushKm(void) { ++GlobalFlushes; return STATUS_SUCCESS; }
static NTSTATUS NtfsFlushVolume(Volume *V, int Purge)
{
    Order = Order * 10 + (V->StorageDevice == &A ? 1 : 3);
    if (V->StorageDevice == &A && RemoveDuring == DuringFlush)
        V->DeviceRemoved = V->Dismounted = 1;
    return V->StorageDevice == &A ? WriteStatus : STATUS_SUCCESS;
}
static NTSTATUS NtfsSettleVolume(Volume *V)
{
    if (V->DeviceRemoved)
        return STATUS_VOLUME_DISMOUNTED;
    Order = Order * 10 + (V->StorageDevice == &A ? 7 : 8);
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsDiskFlushVolumeKm(Device *D)
{
    Volume *V = D->DeviceExtension;
    if (D == &A && RemoveDuring == DuringRetry)
        V->DeviceRemoved = V->Dismounted = 1;
    Order = Order * 10 + (D == &A ? 5 : 6);
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsDiskFlushMediaKm(Device *D)
{
    Volume *V = D->DeviceExtension;
    ASSERT(V->FileWrites && V->ShutdownFlushes);
    if (D == &A && RemoveDuring == DuringMedia)
        V->DeviceRemoved = V->Dismounted = 1;
    Order = Order * 10 + (D == &A ? 2 : 4);
    return DiskStatus;
}
static void IoCompleteRequest(PIRP Irp, int Boost) { ++Completed; }

#define KeEnterCriticalRegion() (++CriticalDepth)
#define KeLeaveCriticalRegion() (--CriticalDepth)
#include "shutdown.h"

typedef int KIRQL;
#define TRUE 1
#define VPB_MOUNTED 0x0001u
#define VPB_PERSISTENT 0x0004u
#define VPB_DIRECT_WRITES_ALLOWED 0x0020u
#define WriteBooleanRelease(p, v) (*(p) = (v))
#define ExAcquireFastMutex(m) do { ASSERT(!MutexHeld); MutexHeld = 1; } while (0)
#define ExReleaseFastMutex(m) do { ASSERT(MutexHeld && !SpinHeld); MutexHeld = 0; } while (0)
#define NtfsAcquireMetadata(v)
#define NtfsReleaseMetadata(v)
#define IoAcquireVpbSpinLock(p) do { ASSERT(!SpinHeld); SpinHeld = 1; *(p) = 0; } while (0)
#define IoReleaseVpbSpinLock(i) do { ASSERT(SpinHeld); SpinHeld = 0; (void)(i); } while (0)
static int Waited, RemovedAfterWait;
static void ExWaitForRundownProtectionRelease(int *R)
{
    Volume *V = A.DeviceExtension;
    HOST_CHECK(!MutexHeld && !SpinHeld);
    HOST_CHECK(V->DeviceRemoved && V->Dismounted);
    HOST_CHECK(!(A.Vpb->Flags & (VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED)));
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
    HOST_CHECK_MSG(Order == Events, "expected order %u, got %u", Events, Order);
    HOST_CHECK(CriticalDepth == 0);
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
    Check(&A, STATUS_SUCCESS, 172);
    EmptyList = 1;
    Check(&Control, STATUS_SUCCESS, 0);
    HOST_CHECK(!GlobalFlushes);
    EmptyList = 0;
    EnumerationError = DiskError;
    Check(&Control, DiskError, 0);
    HOST_CHECK(GlobalFlushes == 1);
    EnumerationError = GlobalFlushes = 0;
    Grow = 1;
    Check(&Control, STATUS_SUCCESS, 172384);
    DiskStatus = DiskError;
    Check(&Control, DiskError, 172384);
    WriteStatus = WriteError;
    Check(&Control, WriteError, 152384);
    WriteStatus = DiskStatus = STATUS_SUCCESS;
    First.ShutdownFlushes = -1;
    Check(&Control, STATUS_SUCCESS, 384);
    HOST_CHECK(First.ShutdownFlushes == -1 && !Second.ShutdownFlushes && !Gone.ShutdownFlushes);
    First.ShutdownFlushes = 0;
    First.FileWrites = -1;
    Check(&Control, STATUS_DEVICE_BUSY, 384);
    HOST_CHECK(First.FileWrites == -1 && !Second.FileWrites && !Gone.FileWrites);
    FailAllocation = 1;
    GlobalFlushes = 0;
    Check(&Control, STATUS_INSUFFICIENT_RESOURCES, 0);
    HOST_CHECK(GlobalFlushes == 1);
    FailAllocation = GlobalFlushes = Enumerations = 0;
    First.FileWrites = 0;
    GrowingCalls = 7;
    Check(&Control, STATUS_SUCCESS, 172384);
    HOST_CHECK(Enumerations == 8 && !GlobalFlushes);
    Enumerations = 0;
    GrowingCalls = 9;
    Check(&Control, STATUS_BUFFER_TOO_SMALL, 0);
    HOST_CHECK(Enumerations == 8 && GlobalFlushes == 1);
    GrowingCalls = 0;
    Grow = 0;
    WriteStatus = STATUS_VOLUME_DISMOUNTED;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 1384);
    HOST_CHECK(!First.FileWrites && !First.ShutdownFlushes);
    WriteStatus = STATUS_SUCCESS;
    RemoveDuring = DuringFlush;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 1384);
    HOST_CHECK(!First.FileWrites && !First.ShutdownFlushes);
    First.DeviceRemoved = First.Dismounted = 0;
    WriteStatus = WriteError;
    Check(&Control, WriteError, 1384);
    First.DeviceRemoved = First.Dismounted = 0;
    RemoveDuring = DuringRetry;
    Check(&Control, WriteError, 15384);
    First.DeviceRemoved = First.Dismounted = 0;
    WriteStatus = STATUS_SUCCESS;
    RemoveDuring = DuringMedia;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 172384);
    HOST_CHECK(!First.FileWrites && !First.ShutdownFlushes);
    First.DeviceRemoved = First.Dismounted = 0;
    DiskStatus = DiskError;
    Check(&Control, DiskError, 172384);
    DiskStatus = STATUS_SUCCESS;
    RemoveDuring = 0;
    Check(&Control, STATUS_SUCCESS, 384);
    First.DeviceRemoved = First.Dismounted = 0;
    static Vpb V = { VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED | VPB_PERSISTENT };
    A.Vpb = &V;
    First.ShutdownFlushes = 1;
    NtfsMarkVolumeRemoved(&A, &First);
    HOST_CHECK(Waited && RemovedAfterWait);
    HOST_CHECK(First.DeviceRemoved && First.Dismounted);
    HOST_CHECK(V.Flags == VPB_PERSISTENT);
    return HOST_CHECK_DONE();
}
