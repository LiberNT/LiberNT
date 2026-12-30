/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The block address the ATA port driver decodes from READ(6) and WRITE(6)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR Data[512];

static UCHAR Translate(const UCHAR *Cdb, UCHAR CdbLength, ULONG TransferLength, PATA_TASKFILE TaskFile)
{
    ATA_DEVICE_REQUEST Request = { 0 };
    SCSI_REQUEST_BLOCK Srb = { 0 };
    IRP Irp = { 0 };
    MDL Mdl = { 0 };
    UCHAR Status;

    memcpy(Srb.Cdb, Cdb, sizeof(Srb.Cdb));
    Srb.CdbLength = CdbLength;
    Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb.DataBuffer = Data;
    Srb.DataTransferLength = TransferLength;
    Srb.TimeOutValue = 10;
    Srb.OriginalRequest = &Irp;

    Mdl.StartVa = PAGE_ALIGN(Data);
    Mdl.ByteOffset = BYTE_OFFSET(Data);
    Mdl.ByteCount = TransferLength;
    Mdl.MappedSystemVa = Data;
    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Irp.MdlAddress = &Mdl;

    Request.Srb = &Srb;
    Request.DataBuffer = Srb.DataBuffer;
    Request.DataTransferLength = TransferLength;
    Request.Irp = &Irp;
    Request.Mdl = &Mdl;
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;

    Status = AtaReqExecuteScsi(&Extension, &Request, &Srb);
    *TaskFile = Request.TaskFile;
    return Status;
}

static UCHAR TranslateSixByte(const UCHAR *Cdb, PATA_TASKFILE TaskFile)
{
    return Translate(Cdb, 6, (ULONG)Cdb[4] * Extension.Device.SectorSize, TaskFile);
}

/* Read or write a block with the CDB of SCSI-1 READ(6)/WRITE(6) */
static UCHAR TranslateSixByteLba(BOOLEAN Write, ULONG Lba, UCHAR Lun, UCHAR Blocks, PATA_TASKFILE TaskFile)
{
    UCHAR Cdb[16] = { 0 };

    Cdb[0] = Write ? SCSIOP_WRITE6 : SCSIOP_READ6;
    Cdb[1] = (UCHAR)((Lun << 5) | ((Lba >> 16) & 0x1F));
    Cdb[2] = (UCHAR)(Lba >> 8);
    Cdb[3] = (UCHAR)Lba;
    Cdb[4] = Blocks;
    return TranslateSixByte(Cdb, TaskFile);
}

int main(void)
{
    /* 08 01 00 00 01 00: READ(6) of one block at LBA 65,536 */
    static const UCHAR ReportExample[16] = { 0x08, 0x01, 0x00, 0x00, 0x01, 0x00 };
    static const UCHAR Read10[16] = { SCSIOP_READ, 0x00, 0x0A, 0xBC, 0xDE, 0xF0, 0x00, 0x00, 0x01, 0x00 };
    ATA_TASKFILE TaskFile;
    ULONG Lba, Bad = 0, First = 0;
    UCHAR Status;

    Extension.Device.SectorSize = 512;
    Extension.Device.DeviceFlags = DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_PIO_ONLY;
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;

    Status = TranslateSixByte(ReportExample, &TaskFile);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(TaskFile.Command == IDE_COMMAND_READ);
    HOST_CHECK(TaskFile.SectorCount == 1);
    HOST_CHECK(TaskFile.LowLba == 0x00);
    HOST_CHECK(TaskFile.MidLba == 0x00);
    HOST_CHECK_MSG(TaskFile.HighLba == 0x01, "READ(6) at LBA 65536 reaches cylinder 0x%02x, not 0x01", (unsigned)TaskFile.HighLba);
    HOST_CHECK(TaskFile.DriveSelect == (IDE_DRIVE_SELECT | IDE_LBA_MODE));

    /* The same address for WRITE(6) */
    Status = TranslateSixByteLba(TRUE, 0x10000, 0, 1, &TaskFile);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(TaskFile.Command == IDE_COMMAND_WRITE);
    HOST_CHECK_MSG(TaskFile.HighLba == 0x01, "WRITE(6) at LBA 65536 reaches cylinder 0x%02x, not 0x01", (unsigned)TaskFile.HighLba);

    /* Byte 1 holds the LUN in bits 5:7, which are not part of the address (SCSI-1) */
    Status = TranslateSixByteLba(FALSE, 0x10000, 7, 1, &TaskFile);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(TaskFile.HighLba == 0x01, "READ(6) at LBA 65536 with LUN 7 reaches cylinder 0x%02x, not 0x01", (unsigned)TaskFile.HighLba);

    /* The largest address a 21-bit field can hold */
    Status = TranslateSixByteLba(FALSE, 0x1FFFFF, 0, 1, &TaskFile);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(TaskFile.LowLba == 0xFF && TaskFile.MidLba == 0xFF && TaskFile.HighLba == 0x1F);
    HOST_CHECK(TaskFile.DriveSelect == (IDE_DRIVE_SELECT | IDE_LBA_MODE));

    /* Every 21-bit address, with the LUN bits changing along */
    for (Lba = 0; Lba <= 0x1FFFFF; Lba++)
    {
        Status = TranslateSixByteLba(FALSE, Lba, (UCHAR)(Lba & 7), 1, &TaskFile);
        if (Status != SRB_STATUS_PENDING ||
            TaskFile.Command != IDE_COMMAND_READ ||
            TaskFile.SectorCount != 1 ||
            TaskFile.LowLba != (UCHAR)Lba ||
            TaskFile.MidLba != (UCHAR)(Lba >> 8) ||
            TaskFile.HighLba != (UCHAR)(Lba >> 16) ||
            TaskFile.DriveSelect != (IDE_DRIVE_SELECT | IDE_LBA_MODE))
        {
            if (Bad == 0)
                First = Lba;
            Bad++;
        }
    }
    HOST_CHECK_MSG(Bad == 0, "%lu of 2097152 READ(6) block addresses are wrong, first 0x%lx", (unsigned long)Bad, (unsigned long)First);

    /* READ(10) is not affected: byte 1 is flags, and the address is bytes 2:5 */
    Status = Translate(Read10, 10, 512, &TaskFile);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(TaskFile.Command == IDE_COMMAND_READ);
    HOST_CHECK(TaskFile.SectorCount == 1);
    HOST_CHECK(TaskFile.LowLba == 0xF0 && TaskFile.MidLba == 0xDE && TaskFile.HighLba == 0xBC);
    HOST_CHECK(TaskFile.DriveSelect == (IDE_DRIVE_SELECT | IDE_LBA_MODE | 0x0A));

    return HOST_CHECK_DONE();
}
