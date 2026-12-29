/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ATA port driver's VERIFY contract and the sector count it sends for a verified range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[32];
static ULONG AssertCount;

VOID
RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    (void)FailedAssertion;
    (void)FileName;
    (void)LineNumber;
    (void)Message;
    AssertCount++;
}

static VOID
SetDevice(_In_ ULONG DeviceFlags)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Device.DeviceFlags = DeviceFlags;
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;
    Extension.Device.SectorSize = 512;
}

static UCHAR
TranslateVerify(
    _In_ const UCHAR *Cdb,
    _In_ UCHAR CdbLength,
    _In_ ULONG TransferLength,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    AssertCount = 0;
    memcpy(Srb->Cdb, Cdb, CdbLength);
    Srb->CdbLength = CdbLength;
    Srb->DataTransferLength = TransferLength;
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request->Srb = Srb;
    Request->DataTransferLength = TransferLength;
    return AtaReqScsiVerify(&Extension, Request, Srb);
}

static VOID
MakeVerify10(_Out_ UCHAR *Cdb, _In_ ULONG Lba, _In_ USHORT Blocks, _In_ UCHAR Flags)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = SCSIOP_VERIFY;
    Cdb[1] = Flags;
    Cdb[2] = (UCHAR)(Lba >> 24);
    Cdb[3] = (UCHAR)(Lba >> 16);
    Cdb[4] = (UCHAR)(Lba >> 8);
    Cdb[5] = (UCHAR)Lba;
    Cdb[7] = (UCHAR)(Blocks >> 8);
    Cdb[8] = (UCHAR)Blocks;
}

static VOID
MakeVerify12(_Out_ UCHAR *Cdb, _In_ ULONG Lba, _In_ ULONG Blocks, _In_ UCHAR Flags)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = SCSIOP_VERIFY12;
    Cdb[1] = Flags;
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
MakeVerify16(_Out_ UCHAR *Cdb, _In_ ULONGLONG Lba, _In_ ULONG Blocks, _In_ UCHAR Flags)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = SCSIOP_VERIFY16;
    Cdb[1] = Flags;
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
CheckInvalidField(_In_ UCHAR Status, _In_ PATA_DEVICE_REQUEST Request, _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PSENSE_DATA Sense = (PSENSE_DATA)SenseBuffer;

    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "an invalid VERIFY returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(AssertCount == 0, "an invalid VERIFY raises %lu assertion(s)", (unsigned long)AssertCount);
    HOST_CHECK_MSG(Request->TaskFile.Command == 0,
                   "an invalid VERIFY selects command 0x%02x", (unsigned)Request->TaskFile.Command);
    HOST_CHECK(Request->DataTransferLength == 0);
    HOST_CHECK(Srb->DataTransferLength == 0);
    HOST_CHECK(Srb->ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST);
    HOST_CHECK(Sense->AdditionalSenseCode == SCSI_ADSENSE_INVALID_CDB);
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    UCHAR Cdb[16];
    UCHAR Status;

    /* A zero-block VERIFY(10) completes on the host without an ATA command */
    SetDevice(DEVICE_LBA_MODE);
    MakeVerify10(Cdb, 100, 0, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "a zero-block VERIFY(10) returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Request.TaskFile.Command == 0,
                   "a zero-block VERIFY(10) selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.DataTransferLength == 0 && Srb.DataTransferLength == 0);

    /* 256 blocks: the 28-bit count register holds zero, which the device reads as 256 sectors */
    MakeVerify10(Cdb, 100, 256, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_VERIFY,
                   "VERIFY(10) selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.TaskFile.SectorCount == 0);
    HOST_CHECK(Request.TaskFile.LowLba == 100 && Request.TaskFile.MidLba == 0 && Request.TaskFile.HighLba == 0);
    HOST_CHECK(!(Request.Flags & REQUEST_FLAG_LBA48));

    /* One block is encoded directly */
    MakeVerify10(Cdb, 100, 1, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 1);
    HOST_CHECK(Request.TaskFile.LowLba == 100);

    /* A zero-block VERIFY(12) also completes without an ATA command */
    MakeVerify12(Cdb, 100, 0, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "a zero-block VERIFY(12) returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* VERIFY(12) with blocks */
    MakeVerify12(Cdb, 0x123456, 2, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 2);
    HOST_CHECK(Request.TaskFile.LowLba == 0x56 && Request.TaskFile.MidLba == 0x34 && Request.TaskFile.HighLba == 0x12);

    /* A zero-block VERIFY(16) also completes without an ATA command */
    MakeVerify16(Cdb, 100, 0, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    HOST_CHECK_MSG(Status == SRB_STATUS_SUCCESS, "a zero-block VERIFY(16) returns status %#x", (unsigned)Status);
    HOST_CHECK(Request.TaskFile.Command == 0);

    /* VERIFY(16) above the 28-bit range on a 48-bit device uses VERIFY EXT */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48);
    MakeVerify16(Cdb, 0x100000000ULL, 1, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_VERIFY_EXT,
                   "VERIFY(16) at 4 GiB selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_LBA48);
    HOST_CHECK(Request.TaskFile.SectorCount == 1 && Request.TaskFile.SectorCountEx == 0);
    HOST_CHECK(Request.TaskFile.LowLba == 0 && Request.TaskFile.MidLbaEx == 1);

    /* 256 blocks at 4 GiB on a 48-bit device: VERIFY EXT with the count bytes 0 and 1 */
    MakeVerify16(Cdb, 0x100000000ULL, 256, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY_EXT);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_LBA48);
    HOST_CHECK_MSG(Request.TaskFile.SectorCount == 0 && Request.TaskFile.SectorCountEx == 1,
                   "256 blocks at 4 GiB encode count bytes %u and %u, not 0 and 1",
                   (unsigned)Request.TaskFile.SectorCount, (unsigned)Request.TaskFile.SectorCountEx);

    /* 255, 256 and 257 blocks through all three CDBs: 256 is the zero-encoded count, 257 is rejected */
    SetDevice(DEVICE_LBA_MODE);
    MakeVerify10(Cdb, 100, 255, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 255);
    HOST_CHECK(AssertCount == 0);

    MakeVerify12(Cdb, 100, 255, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 255);
    HOST_CHECK(AssertCount == 0);

    MakeVerify16(Cdb, 100, 255, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 255);
    HOST_CHECK(AssertCount == 0);

    MakeVerify12(Cdb, 100, 256, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 0);

    MakeVerify16(Cdb, 100, 256, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);
    HOST_CHECK(Request.TaskFile.SectorCount == 0);

    MakeVerify10(Cdb, 100, 257, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify12(Cdb, 100, 257, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify16(Cdb, 100, 257, 0);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    /* The CDB length must match the opcode */
    SetDevice(DEVICE_LBA_MODE);
    MakeVerify10(Cdb, 100, 1, 0);
    Status = TranslateVerify(Cdb, 6, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify12(Cdb, 100, 1, 0);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify16(Cdb, 100, 1, 0);
    Status = TranslateVerify(Cdb, 12, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    /* Byte comparison, block verify, relative addressing and protection fields are unsupported */
    MakeVerify10(Cdb, 100, 1, 0x02);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify10(Cdb, 100, 1, 0x04);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify10(Cdb, 100, 1, 0x01);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    MakeVerify16(Cdb, 100, 1, 0x80);
    Status = TranslateVerify(Cdb, 16, 0, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    /* Disable Page Out is allowed */
    MakeVerify10(Cdb, 100, 1, 0x10);
    Status = TranslateVerify(Cdb, 10, 0, &Request, &Srb);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_VERIFY);

    /* VERIFY carries no data; a non-zero transfer length is an invalid field */
    MakeVerify10(Cdb, 100, 1, 0);
    Status = TranslateVerify(Cdb, 10, 512, &Request, &Srb);
    CheckInvalidField(Status, &Request, &Srb);

    return HOST_CHECK_DONE();
}
