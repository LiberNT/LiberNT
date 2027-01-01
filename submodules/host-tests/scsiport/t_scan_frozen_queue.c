/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A scan that finds the queue of a unit frozen releases it under the lock that other requests use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/scsiport.h"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>

static SCSI_PORT_DEVICE_EXTENSION Adapter;
static SCSI_PORT_LUN_EXTENSION Unit;
static PORT_CONFIGURATION_INFORMATION Config = { .MaximumNumberOfTargets = 1, .MaximumNumberOfLogicalUnits = 1 };
static SCSI_BUS_INFO Bus = { .BusIdentifier = 7 };
static DEVICE_OBJECT AdapterObject, UnitObject;
static ULONG Turn, Races, Inquiries, Releases;

/* A spin lock that the thread sanitizer knows */
static pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;
KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock) { pthread_mutex_lock(&Lock); return PASSIVE_LEVEL; }
VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql) { pthread_mutex_unlock(&Lock); }

void __tsan_on_report(void *Report) { Races++; }

/* Hands the turn to the other processor without ordering the memory of the two */
static VOID WaitForTurn(ULONG Expected)
{
    while (__atomic_load_n(&Turn, __ATOMIC_RELAXED) != Expected)
        sched_yield();
}

static VOID SetTurn(ULONG Next) { __atomic_store_n(&Turn, Next, __ATOMIC_RELAXED); }

/* The disk driver on another processor releases the queue after a request of its own has failed */
static void *DiskDriver(void *Context)
{
    PIRP Irp = HostAllocateIrp(2);
    SCSI_REQUEST_BLOCK Srb = { .Length = sizeof(Srb), .Function = SRB_FUNCTION_RELEASE_QUEUE };

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb = &Srb;
    WaitForTurn(1);
    if (NT_SUCCESS(ScsiPortDispatchScsi(&UnitObject, Irp)))
        Releases++;
    SetTurn(2);
    return NULL;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                         ULONG OutputBufferLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    return HostAllocateIrp(2);
}

/* The inquiry comes back with a frozen queue */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = IoGetNextIrpStackLocation(Irp)->Parameters.Scsi.Srb;
    KIRQL Irql;

    Inquiries++;
    KeAcquireSpinLock(&Adapter.SpinLock, &Irql);
    Unit.Flags |= LUNEX_FROZEN_QUEUE;
    KeReleaseSpinLock(&Adapter.SpinLock, Irql);
    Srb->SrbStatus = SRB_STATUS_DATA_OVERRUN | SRB_STATUS_QUEUE_FROZEN;
    SetTurn(1);
    WaitForTurn(2);
    return STATUS_IO_DEVICE_ERROR;
}

int main(void)
{
    pthread_t Thread;
    int Error;

    AdapterObject.DeviceExtension = &Adapter;
    Adapter.Common.DeviceObject = &AdapterObject;
    Adapter.Common.IsFDO = TRUE;
    Adapter.PortConfig = &Config;
    Adapter.Buses = &Bus;
    Adapter.NumberOfBuses = 1;
    Adapter.MaxLunCount = 1;
    InitializeListHead(&Bus.LunsListHead);
    InsertTailList(&Bus.LunsListHead, &Unit.LunEntry);
    UnitObject.DeviceExtension = &Unit;
    Unit.Common.DeviceObject = &UnitObject;
    Unit.Common.LowerDevice = &AdapterObject;
    Unit.MaxQueueCount = 1;
    KeInitializeDeviceQueue(&Unit.DeviceQueue);
    InitializeListHead(&Unit.SrbInfo.Requests);

    Error = pthread_create(&Thread, NULL, DiskDriver, NULL);
    HOST_CHECK_MSG(!Error, "the thread of the disk driver did not start, error %d", Error);
    if (Error)
        return HOST_CHECK_DONE();
    FdoScanAdapter(&Adapter);
    HOST_CHECK(Inquiries == 1 && !(Unit.Flags & LUNEX_FROZEN_QUEUE));
    pthread_join(Thread, NULL);
    HOST_CHECK(Releases == 1);
    HOST_CHECK_MSG(!Races, "%u changes of the flags of the unit without its lock", Races);
    return HOST_CHECK_DONE();
}
