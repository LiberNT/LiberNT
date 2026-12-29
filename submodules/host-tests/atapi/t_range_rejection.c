/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The status, sense and byte count of a READ rejected before an ATA command is issued
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_translate.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static ATAPORT_PORT_DATA PortData;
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
SetDevice(_In_ ULONG DeviceFlags, _In_ BOOLEAN Ncq)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&PortData, sizeof(PortData));
    Extension.Device.DeviceFlags = DeviceFlags;
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;
    Extension.Device.SectorSize = 512;
    if (Ncq)
    {
        PortData.PortFlags = PORT_FLAG_NCQ;
        Extension.Device.PortData = &PortData;
    }
}

static UCHAR
Translate(
    _In_ const UCHAR *Cdb,
    _In_ UCHAR CdbLength,
    _In_ ULONG TransferLength,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb,
    _Out_ PIRP Irp)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(Irp, sizeof(*Irp));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    AssertCount = 0;
    memcpy(Srb->Cdb, Cdb, CdbLength);
    Srb->CdbLength = CdbLength;
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->DataTransferLength = TransferLength;
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Srb->OriginalRequest = Irp;
    return AtaReqTranslateRequest(&Extension, Request, Srb);
}

static VOID
MakeRead10(_Out_ UCHAR *Cdb, _In_ ULONG Lba, _In_ USHORT Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = SCSIOP_READ;
    Cdb[2] = (UCHAR)(Lba >> 24);
    Cdb[3] = (UCHAR)(Lba >> 16);
    Cdb[4] = (UCHAR)(Lba >> 8);
    Cdb[5] = (UCHAR)Lba;
    Cdb[7] = (UCHAR)(Blocks >> 8);
    Cdb[8] = (UCHAR)Blocks;
}

static VOID
MakeRead16(_Out_ UCHAR *Cdb, _In_ ULONGLONG Lba, _In_ ULONG Blocks)
{
    RtlZeroMemory(Cdb, 16);
    Cdb[0] = SCSIOP_READ16;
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
CheckRejectedRange(
    _In_ UCHAR Status,
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ PIRP Irp)
{
    PSENSE_DATA Sense = (PSENSE_DATA)SenseBuffer;

    HOST_CHECK_MSG(Status == (SRB_STATUS_INVALID_REQUEST | SRB_STATUS_AUTOSENSE_VALID),
                   "a rejected range returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(AssertCount == 0, "a rejected range raises %lu assertion(s)", (unsigned long)AssertCount);
    HOST_CHECK_MSG(Request->TaskFile.Command == 0,
                   "a rejected range selects command 0x%02x", (unsigned)Request->TaskFile.Command);
    HOST_CHECK_MSG(Request->DataTransferLength == 0,
                   "a rejected range leaves the request length %lu", (unsigned long)Request->DataTransferLength);
    HOST_CHECK_MSG(Srb->DataTransferLength == 0,
                   "a rejected range leaves the SRB length %lu", (unsigned long)Srb->DataTransferLength);
    HOST_CHECK_MSG(Irp->IoStatus.Information == 0,
                   "a rejected range reports %llu byte(s)", (unsigned long long)Irp->IoStatus.Information);
    HOST_CHECK(Srb->ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST);
    HOST_CHECK(Sense->AdditionalSenseCode == SCSI_ADSENSE_ILLEGAL_BLOCK);
    HOST_CHECK(Sense->AdditionalSenseCodeQualifier == 0);
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    IRP Irp;
    UCHAR Cdb[16];
    UCHAR Status;

    /* READ(10) at LBA 0x10000000 on a 28-bit-only disk: rejected before an ATA command */
    SetDevice(DEVICE_LBA_MODE, FALSE);
    MakeRead10(Cdb, 0x10000000, 1);
    Status = Translate(Cdb, 10, 512, &Request, &Srb, &Irp);
    /* AtaReqCompleteRequest() reports Request->DataTransferLength as the bytes transferred */
    Irp.IoStatus.Information = Request.DataTransferLength;
    CheckRejectedRange(Status, &Request, &Srb, &Irp);
    HOST_CHECK(Request.Srb == &Srb && Request.Irp == &Irp);

    /* The same LBA is valid on a 48-bit disk: READ DMA EXT */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48, FALSE);
    MakeRead10(Cdb, 0x10000000, 1);
    Status = Translate(Cdb, 10, 512, &Request, &Srb, &Irp);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.Flags & REQUEST_FLAG_LBA48);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_READ_DMA_EXT,
                   "READ(10) on a 48-bit disk selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.DataTransferLength == 512 && Srb.DataTransferLength == 512);

    /* Last in-range LBA for a one-sector transfer on a 28-bit disk: READ DMA */
    SetDevice(DEVICE_LBA_MODE, FALSE);
    MakeRead10(Cdb, 0x0FFFFFFE, 1);
    Status = Translate(Cdb, 10, 512, &Request, &Srb, &Irp);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK_MSG(Request.TaskFile.Command == IDE_COMMAND_READ_DMA,
                   "READ(10) on a 28-bit disk selects command 0x%02x", (unsigned)Request.TaskFile.Command);
    HOST_CHECK(Request.TaskFile.LowLba == 0xFE && Request.TaskFile.MidLba == 0xFF &&
               Request.TaskFile.HighLba == 0xFF && (Request.TaskFile.DriveSelect & 0x0F) == 0x0F);
    HOST_CHECK(Request.DataTransferLength == 512 && Srb.DataTransferLength == 512);

    /* One sector past the end of a 28-bit disk: rejected */
    SetDevice(DEVICE_LBA_MODE, FALSE);
    MakeRead10(Cdb, 0x0FFFFFFF, 1);
    Status = Translate(Cdb, 10, 512, &Request, &Srb, &Irp);
    Irp.IoStatus.Information = Request.DataTransferLength;
    CheckRejectedRange(Status, &Request, &Srb, &Irp);

    /* READ(16) at 2^48 on a 48-bit disk: rejected */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48, FALSE);
    MakeRead16(Cdb, 0x1000000000000ULL, 1);
    Status = Translate(Cdb, 16, 512, &Request, &Srb, &Irp);
    Irp.IoStatus.Information = Request.DataTransferLength;
    CheckRejectedRange(Status, &Request, &Srb, &Irp);

    /* READ(16) at the last 48-bit LBA: accepted */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48, FALSE);
    MakeRead16(Cdb, 0xFFFFFFFFFFFFULL, 1);
    Status = Translate(Cdb, 16, 512, &Request, &Srb, &Irp);
    HOST_CHECK(Status == SRB_STATUS_PENDING);
    HOST_CHECK(Request.TaskFile.Command == IDE_COMMAND_READ_DMA_EXT);
    HOST_CHECK(Request.TaskFile.MidLbaEx == 0xFF && Request.TaskFile.HighLbaEx == 0xFF);

    /* READ(16) at 2^48 on an NCQ disk: rejected */
    SetDevice(DEVICE_LBA_MODE | DEVICE_LBA48 | DEVICE_NCQ, TRUE);
    MakeRead16(Cdb, 0x1000000000000ULL, 1);
    Status = Translate(Cdb, 16, 512, &Request, &Srb, &Irp);
    Irp.IoStatus.Information = Request.DataTransferLength;
    CheckRejectedRange(Status, &Request, &Srb, &Irp);

    return HOST_CHECK_DONE();
}
