/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ATA command the port driver selects for a non-queued write with the Force Unit Access flag
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static ATAPORT_PORT_DATA PortData;
static UCHAR SenseBuffer[32];

static VOID
SetDevice(_In_ ULONG DeviceFlags, _In_ UCHAR MultiSectorCount)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&PortData, sizeof(PortData));
    Extension.Device.DeviceFlags = DeviceFlags;
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;
    Extension.Device.SectorSize = 512;
    Extension.Device.MultiSectorCount = MultiSectorCount;
}

static VOID
SetNcq(VOID)
{
    PortData.PortFlags = PORT_FLAG_NCQ;
    Extension.Device.PortData = &PortData;
}

static UCHAR
Translate(
    _In_ BOOLEAN Write,
    _In_ UCHAR CdbFlags,
    _In_ ULONG Blocks,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    PCDB Cdb;
    ULONG Length = Blocks * 512;

    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    Cdb = (PCDB)Srb->Cdb;
    Cdb->AsByte[0] = Write ? SCSIOP_WRITE16 : SCSIOP_READ16;
    Cdb->AsByte[1] = CdbFlags;
    Cdb->CDB16.TransferLength[0] = (UCHAR)(Blocks >> 24);
    Cdb->CDB16.TransferLength[1] = (UCHAR)(Blocks >> 16);
    Cdb->CDB16.TransferLength[2] = (UCHAR)(Blocks >> 8);
    Cdb->CDB16.TransferLength[3] = (UCHAR)Blocks;
    Srb->CdbLength = 16;
    Srb->DataTransferLength = Length;
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request->Srb = Srb;
    Request->DataTransferLength = Length;
    return AtaReqScsiReadWrite(&Extension, Request, Srb);
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    PSENSE_DATA Sense;
    UCHAR Status;

    /* FUA write on a non-queued 48-bit disk that advertises FUA: WRITE DMA FUA EXT */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA, 0);
    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_FUA);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_LBA48);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_DMA_FUA_EXT,
                   "a FUA write selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.TaskFile.SectorCount == 17);

    /* Without the FUA bit the same write is WRITE DMA on the 28-bit path */
    Status = Translate(TRUE, 0x00, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_FUA));
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_LBA48));
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_DMA,
                   "a plain write selects command 0x%02x", (unsigned)Request.TaskFile.Command);

    /* A disk that does not advertise FUA keeps the disk.sys workaround: FUA is dropped */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48, 0);
    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_FUA));
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE_DMA);

    /* Reads never carry FUA to the device, even on a FUA-capable disk */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA, 0);
    Status = Translate(FALSE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_FUA));
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ_DMA);

    /* PIO multiple FUA write: WRITE MULTIPLE FUA EXT at 15, 16 and 17 blocks */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA | DEVICE_PIO_ONLY, 16);
    Status = Translate(TRUE, 0x08, 15, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_FUA);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_READ_WRITE_MULTIPLE);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT,
                   "a PIO multiple FUA write selects command 0x%02x at 15 blocks",
                   (unsigned)Request.TaskFile.Command);

    Status = Translate(TRUE, 0x08, 16, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT);

    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_FUA);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_READ_WRITE_MULTIPLE);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT,
                   "a PIO multiple FUA write selects command 0x%02x", (unsigned)Request.TaskFile.Command);

    /* PIO for LBA48 transfers: the FUA write picks PIO multiple before the opcode is chosen */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA | DEVICE_PIO_FOR_LBA48_XFER, 16);
    Status = Translate(TRUE, 0x08, 15, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_PENDING,
                   "a FUA write with PIO for LBA48 returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_FUA);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_LBA48);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_READ_WRITE_MULTIPLE);
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_DMA));
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT,
                   "a FUA write with PIO for LBA48 selects command 0x%02x at 15 blocks",
                   (unsigned)Request.TaskFile.Command);

    Status = Translate(TRUE, 0x08, 16, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT,
                   "a FUA write with PIO for LBA48 selects command 0x%02x at 16 blocks",
                   (unsigned)Request.TaskFile.Command);

    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_WRITE_MULTIPLE_FUA_EXT,
                   "a FUA write with PIO for LBA48 selects command 0x%02x at 17 blocks",
                   (unsigned)Request.TaskFile.Command);

    /* PIO single FUA write has no command: invalid field and no bytes reported */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA | DEVICE_PIO_ONLY, 0);
    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    Sense = (PSENSE_DATA)SenseBuffer;
    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "a PIO single FUA write returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.TaskFile.Command == 0);
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST);
    HOST_CHECK(Sense->AdditionalSenseCode == SCSI_ADSENSE_INVALID_CDB);

    /* NCQ is untouched: FUA goes to the queued command */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_HAS_FUA | DEVICE_NCQ, 0);
    SetNcq();
    Status = Translate(TRUE, 0x08, 17, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_FUA);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE_FPDMA_QUEUED);
    HOST_CHECK(Request.TaskFile.DriveSelect & IDE_DEVICE_FUA_NCQ);

    return HOST_CHECK_DONE();
}
