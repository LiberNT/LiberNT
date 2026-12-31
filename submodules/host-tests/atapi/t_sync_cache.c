/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The status SYNCHRONIZE CACHE returns when the volatile write cache is on and no flush command is available
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"
#include "flush_cache.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[32];

static UCHAR
SynchronizeCache(_Out_ PATA_DEVICE_REQUEST Request, _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request->Srb = Srb;
    return AtaReqScsiSynchronizeCache(&Extension, Request, Srb);
}

static VOID
SetCache(_In_ BOOLEAN Enabled, _In_ BOOLEAN Flush, _In_ BOOLEAN FlushExt)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.IdentifyDeviceData.CommandSetSupport.WordValid = 1;
    Extension.IdentifyDeviceData.CommandSetSupport.WriteCache = Enabled;
    Extension.IdentifyDeviceData.CommandSetActive.WriteCache = Enabled;
    Extension.IdentifyDeviceData.CommandSetSupport.FlushCache = Flush;
    Extension.IdentifyDeviceData.CommandSetSupport.FlushCacheExt = FlushExt;
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    PSENSE_DATA Sense;
    UCHAR Status;

    /* Cache on, neither flush command available: unsupported command, no ATA command selected */
    SetCache(TRUE, FALSE, FALSE);
    Status = SynchronizeCache(&Request, &Srb);
    Sense = (PSENSE_DATA)SenseBuffer;
    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "SYNCHRONIZE CACHE without a flush command returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Request.TaskFile.Command == 0, "SYNCHRONIZE CACHE without a flush command selects 0x%02x",
                   (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST && Sense->AdditionalSenseCode == SCSI_ADSENSE_ILLEGAL_COMMAND);

    /* Cache off: success on the host, no ATA command */
    SetCache(FALSE, FALSE, FALSE);
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "SYNCHRONIZE CACHE with the cache off returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* Cache off but flush commands available: success without a command */
    SetCache(FALSE, TRUE, TRUE);
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_SUCCESS);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* FLUSH CACHE available */
    SetCache(TRUE, TRUE, FALSE);
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_FLUSH_CACHE);

    /* FLUSH CACHE EXT available with a 48-bit device */
    SetCache(TRUE, FALSE, TRUE);
    Extension.Device.DeviceFlags = DEVICE_LBA48;
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_FLUSH_CACHE_EXT,
                   "the flush command is 0x%02x, not 0xEA", (unsigned)Request.TaskFile.Command);

    /* FLUSH CACHE EXT without 48-bit support and no plain FLUSH CACHE: no usable command */
    SetCache(TRUE, FALSE, TRUE);
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* Both available with a 48-bit device: the EXT command is preferred */
    SetCache(TRUE, TRUE, TRUE);
    Extension.Device.DeviceFlags = DEVICE_LBA48;
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_FLUSH_CACHE_EXT);

    /* Both available without 48-bit support: the plain command */
    SetCache(TRUE, TRUE, TRUE);
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_FLUSH_CACHE);

    /* Identify data without valid command-set words: cache off */
    RtlZeroMemory(&Extension, sizeof(Extension));
    Status = SynchronizeCache(&Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_SUCCESS);
    HOST_CHECK(Request.TaskFile.Command == 0);

    return HOST_CHECK_DONE();
}
