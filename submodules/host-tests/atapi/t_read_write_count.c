/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ATA sector count the port driver decodes from READ/WRITE CDBs and the byte count it checks against the buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[32];

static UCHAR
TranslateReadWrite(
    _In_ const UCHAR *Cdb,
    _In_ UCHAR CdbLength,
    _In_ ULONG TransferLength,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    memcpy(Srb->Cdb, Cdb, CdbLength);
    Srb->CdbLength = CdbLength;
    Srb->DataTransferLength = TransferLength;
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request->Srb = Srb;
    Request->DataTransferLength = TransferLength;
    return AtaReqScsiReadWrite(&Extension, Request, Srb);
}

static VOID
MakeRead10(_Out_ UCHAR *Cdb, _In_ BOOLEAN Write, _In_ ULONG Lba, _In_ USHORT Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = Write ? SCSIOP_WRITE : SCSIOP_READ;
    Cdb[2] = (UCHAR)(Lba >> 24);
    Cdb[3] = (UCHAR)(Lba >> 16);
    Cdb[4] = (UCHAR)(Lba >> 8);
    Cdb[5] = (UCHAR)Lba;
    Cdb[7] = (UCHAR)(Blocks >> 8);
    Cdb[8] = (UCHAR)Blocks;
}

static VOID
MakeRead12(_Out_ UCHAR *Cdb, _In_ BOOLEAN Write, _In_ ULONG Lba, _In_ ULONG Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = Write ? SCSIOP_WRITE12 : SCSIOP_READ12;
    Cdb[2] = (UCHAR)(Lba >> 24);
    Cdb[3] = (UCHAR)(Lba >> 16);
    Cdb[4] = (UCHAR)(Lba >> 8);
    Cdb[5] = (UCHAR)Lba;
    Cdb[6] = (UCHAR)(Blocks >> 24);
    Cdb[7] = (UCHAR)(Blocks >> 16);
    Cdb[8] = (UCHAR)(Blocks >> 8);
    Cdb[9] = (UCHAR)Blocks;
}

static VOID
MakeRead16(_Out_ UCHAR *Cdb, _In_ BOOLEAN Write, _In_ ULONGLONG Lba, _In_ ULONG Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = Write ? SCSIOP_WRITE16 : SCSIOP_READ16;
    Cdb[2] = (UCHAR)(Lba >> 56);
    Cdb[3] = (UCHAR)(Lba >> 48);
    Cdb[4] = (UCHAR)(Lba >> 40);
    Cdb[5] = (UCHAR)(Lba >> 32);
    Cdb[6] = (UCHAR)(Lba >> 24);
    Cdb[7] = (UCHAR)(Lba >> 16);
    Cdb[8] = (UCHAR)(Lba >> 8);
    Cdb[9] = (UCHAR)Lba;
    Cdb[10] = (UCHAR)(Blocks >> 24);
    Cdb[11] = (UCHAR)(Blocks >> 16);
    Cdb[12] = (UCHAR)(Blocks >> 8);
    Cdb[13] = (UCHAR)Blocks;
}

static VOID
MakeRead6(_Out_ UCHAR *Cdb, _In_ BOOLEAN Write, _In_ ULONG Lba, _In_ UCHAR Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = Write ? SCSIOP_WRITE6 : SCSIOP_READ6;
    Cdb[1] = (UCHAR)((Lba >> 16) & 0x1F);
    Cdb[2] = (UCHAR)(Lba >> 8);
    Cdb[3] = (UCHAR)Lba;
    Cdb[4] = Blocks;
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    PSENSE_DATA Sense;
    UCHAR Cdb[16];
    UCHAR Status;

    Extension.Device.SectorSize = 512;
    Extension.Device.DeviceFlags = DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_PIO_ONLY;
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;

    /* READ(10) of two blocks at LBA 100 with only 512 bytes declared: rejected without a command */
    MakeRead10(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 10, 512, &Request, &Srb);
    Sense = (PSENSE_DATA)SenseBuffer;
    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "two READ(10) blocks with 512 bytes returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0,
                   "the rejected request reports %lu and %lu transferred bytes",
                   (unsigned long)Request.DataTransferLength, (unsigned long)Srb.DataTransferLength);
    HOST_CHECK_MSG(Request.TaskFile.Command == 0, "the rejected request issues command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST && Sense->AdditionalSenseCode == SCSI_ADSENSE_INVALID_CDB);

    /* READ(10) of one block with 511 bytes declared */
    MakeRead10(Cdb, FALSE, 100, 1);
    Status = TranslateReadWrite(Cdb, 10, 511, &Request, &Srb);
    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "one READ(10) block with 511 bytes returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0,
                   "the rejected request reports %lu and %lu transferred bytes",
                   (unsigned long)Request.DataTransferLength, (unsigned long)Srb.DataTransferLength);
    HOST_CHECK_MSG(Request.TaskFile.Command == 0, "the rejected request issues command 0x%02x", (unsigned)Request.TaskFile.Command);

    /* WRITE(10) has the same check */
    MakeRead10(Cdb, TRUE, 100, 2);
    Status = TranslateReadWrite(Cdb, 10, 512, &Request, &Srb);
    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "two WRITE(10) blocks with 512 bytes returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* Two blocks with 1,024 bytes still request two sectors */
    MakeRead10(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 10, 1024, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.SectorCount == 2, "two READ(10) blocks request %u sectors", (unsigned)Request.TaskFile.SectorCount);
    HOST_CHECK(Request.TaskFile.LowLba == 100 && Request.TaskFile.MidLba == 0 && Request.TaskFile.HighLba == 0);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ);
    HOST_CHECK(Request.DataTransferLength == 1024);
    HOST_CHECK((Request.Flags & (REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT)) == REQUEST_FLAG_DATA_IN);

    MakeRead10(Cdb, TRUE, 100, 2);
    Status = TranslateReadWrite(Cdb, 10, 1024, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 2);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE);
    HOST_CHECK((Request.Flags & (REQUEST_FLAG_DATA_IN | REQUEST_FLAG_DATA_OUT)) == REQUEST_FLAG_DATA_OUT);

    /* Zero-block READ(10) and WRITE(10) complete on the host without an ATA command */
    MakeRead10(Cdb, FALSE, 100, 0);
    Status = TranslateReadWrite(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "a zero-block READ(10) returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Request.TaskFile.Command == 0, "a zero-block READ(10) issues command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);

    MakeRead10(Cdb, TRUE, 100, 0);
    Status = TranslateReadWrite(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "a zero-block WRITE(10) returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* READ(6) and WRITE(6): a zero block count means 256 blocks */
    MakeRead6(Cdb, FALSE, 100, 0);
    Status = TranslateReadWrite(Cdb, 6, 256 * 512, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.SectorCount == 0, "a zero READ(6) block count requests %u in the 28-bit sector count",
                   (unsigned)Request.TaskFile.SectorCount);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ);
    HOST_CHECK((Request.Flags & REQUEST_FLAG_LBA48) == 0);

    MakeRead6(Cdb, TRUE, 100, 0);
    Status = TranslateReadWrite(Cdb, 6, 256 * 512, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 0);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE);

    MakeRead6(Cdb, FALSE, 100, 1);
    Status = TranslateReadWrite(Cdb, 6, 512, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 1);

    MakeRead6(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 6, 512, &Request, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* READ(12) and READ(16) use their own transfer length fields */
    MakeRead12(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 12, 1024, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 2);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ);

    MakeRead12(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 12, 512, &Request, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK(Request.TaskFile.Command == 0);

    MakeRead16(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 16, 1024, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 2);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ);

    MakeRead16(Cdb, TRUE, 100, 2);
    Status = TranslateReadWrite(Cdb, 16, 1024, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.SectorCount == 2);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_WRITE);

    MakeRead16(Cdb, FALSE, 100, 2);
    Status = TranslateReadWrite(Cdb, 16, 511, &Request, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);
    HOST_CHECK(Request.TaskFile.Command == 0);

    return HOST_CHECK_DONE();
}
