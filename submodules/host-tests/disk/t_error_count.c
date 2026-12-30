/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The error count of a disk changes only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/disk/disk.c"
#include <hostrt.h>

static DEVICE_OBJECT Fdo;
static FUNCTIONAL_DEVICE_EXTENSION Extension;

static VOID Check(PCSTR Failure, ULONG Expected)
{
    HOST_CHECK_MSG(Extension.ErrorCount == Expected, "%s left the error count at %u, not %u", Failure,
                   (unsigned)Extension.ErrorCount, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole error count, over the change of another processor", Failure);
    HostAtomicWatch(&Extension.ErrorCount);
}

int main(void)
{
    static SCSI_REQUEST_BLOCK Srb;
    NTSTATUS Status = STATUS_DATA_OVERRUN;
    BOOLEAN Retry = FALSE;

    Fdo.DeviceExtension = &Extension;
    Extension.ErrorCount = 2;
    HostAtomicWatch(&Extension.ErrorCount);

    Srb.Cdb[0] = SCSIOP_READ;
    DiskFdoProcessError(&Fdo, &Srb, &Status, &Retry);
    HOST_CHECK(Retry);
    Check("a read overrun", 3);

    Status = STATUS_DEVICE_BUSY;
    Srb.SrbStatus = SRB_STATUS_ERROR;
    Srb.ScsiStatus = SCSISTAT_BUSY;
    HostPoolFailAfter = 0;
    DiskFdoProcessError(&Fdo, &Srb, &Status, &Retry);
    Check("a busy disk", 4);
    return HOST_CHECK_DONE();
}
