/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The LBA the ATA port driver reports in error data: CHS task files and the 48-bit ATA status return sense descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include "drivers/storage/ide/atapi/reqcomplete.c"
#include <hostrt.h>

#define ATA_STATUS_SENSE_LENGTH \
    (FIELD_OFFSET(DESCRIPTOR_SENSE_DATA, DescriptorBuffer) + sizeof(SCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN))

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[64];
static UCHAR AtaSense[ATA_STATUS_SENSE_LENGTH + 8];

static VOID
FillStatusTaskFile(_In_ PATA_DEVICE_REQUEST Request, _In_ UCHAR MidLba, _In_ UCHAR MidLbaEx)
{
    Request->Output.LowLba = 0x11;
    Request->Output.MidLba = MidLba;
    Request->Output.HighLba = 0x56;
    Request->Output.LowLbaEx = 0x77;
    Request->Output.MidLbaEx = MidLbaEx;
    Request->Output.HighLbaEx = 0xBC;
    Request->Output.SectorCount = 0x01;
    Request->Output.SectorCountEx = 0x22;
    Request->Output.Error = 0x04;
    Request->Output.Status = 0x41;
    Request->Output.DriveSelect = 0xE0;
}

static ATA_COMPLETION_ACTION
CompletePassThrough(
    _In_ UCHAR SenseLength,
    _In_ UCHAR MidLba,
    _In_ UCHAR MidLbaEx,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    PCDB Cdb;

    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    Srb->SenseInfoBuffer = AtaSense;
    Srb->SenseInfoBufferLength = SenseLength;
    Cdb = (PCDB)Srb->Cdb;
    Cdb->AsByte[0] = SCSIOP_ATA_PASSTHROUGH16;
    Cdb->ATA_PASSTHROUGH16.CkCond = 1;
    Request->Srb = Srb;
    Request->Flags = REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_LBA48;
    Request->SrbStatus = SRB_STATUS_SUCCESS;
    FillStatusTaskFile(Request, MidLba, MidLbaEx);
    RtlZeroMemory(AtaSense, sizeof(AtaSense));
    return AtaReqCompleteAtaPassThrough(Request);
}

static ULONG64
DecodeTaskFileLba(_In_ PATA_TASKFILE TaskFile, _In_ ULONG Flags)
{
    ATA_DEVICE_REQUEST Request = { 0 };

    Request.TaskFile = *TaskFile;
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Request.Flags = Flags;
    return AtaReqLbaFromTaskFile(&Request);
}

static PSCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN
BuildStatusSense(
    _In_ UCHAR MidLba,
    _In_ UCHAR MidLbaEx,
    _In_ ULONG Flags,
    _Out_ PATA_DEVICE_REQUEST Request,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request->Srb = Srb;
    Request->Flags = Flags;
    FillStatusTaskFile(Request, MidLba, MidLbaEx);

    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    AtaReqSetAtaStatusSenseData(Request, SCSI_SENSE_MEDIUM_ERROR, 0x11, 0x00);
    return (PSCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN)&((PDESCRIPTOR_SENSE_DATA)SenseBuffer)->DescriptorBuffer[0];
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    ATA_TASKFILE TaskFile;
    PSCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN Descriptor;
    PDESCRIPTOR_SENSE_DATA DescriptorSense;
    PSENSE_DATA Sense;
    ULONG Cylinder, Head, Sector, Mid, MidEx, Bad, First;
    ULONG64 Lba, Expected;
    ATA_COMPLETION_ACTION Action;
    UCHAR Status;

    /* Cylinder 1, head 2, sector 5: LowLba 05, MidLba 01, HighLba 00, DriveSelect A2 */
    Extension.Device.Heads = 16;
    Extension.Device.SectorsPerTrack = 63;
    RtlZeroMemory(&TaskFile, sizeof(TaskFile));
    TaskFile.LowLba = 0x05;
    TaskFile.MidLba = 0x01;
    TaskFile.HighLba = 0x00;
    TaskFile.DriveSelect = 0xA2;
    Lba = DecodeTaskFileLba(&TaskFile, 0);
    HOST_CHECK_MSG(Lba == (((1 * 16) + 2) * 63) + 5 - 1,
                   "cylinder 1, head 2, sector 5 decodes to LBA %llu, not 1138", (unsigned long long)Lba);

    /* Cylinder 1, head 2, sector 1 is 1134 in both versions */
    TaskFile.LowLba = 0x01;
    Lba = DecodeTaskFileLba(&TaskFile, 0);
    HOST_CHECK_MSG(Lba == 1134, "cylinder 1, head 2, sector 1 decodes to LBA %llu, not 1134", (unsigned long long)Lba);

    /* Cylinder 0x123, head 5, sector 60 */
    TaskFile.LowLba = 60;
    TaskFile.MidLba = 0x23;
    TaskFile.HighLba = 0x01;
    TaskFile.DriveSelect = 0xA5;
    Lba = DecodeTaskFileLba(&TaskFile, 0);
    HOST_CHECK_MSG(Lba == (((0x123 * 16) + 5) * 63) + 60 - 1,
                   "cylinder 0x123, head 5, sector 60 decodes to LBA %llu", (unsigned long long)Lba);

    /* Every CHS address of a 16 head, 63 sector geometry up to cylinder 255 */
    Bad = 0;
    First = 0;
    for (Cylinder = 0; Cylinder <= 255; Cylinder++)
    {
        for (Head = 0; Head < 16; Head++)
        {
            for (Sector = 1; Sector <= 63; Sector++)
            {
                RtlZeroMemory(&TaskFile, sizeof(TaskFile));
                TaskFile.LowLba = (UCHAR)Sector;
                TaskFile.MidLba = (UCHAR)Cylinder;
                TaskFile.HighLba = (UCHAR)(Cylinder >> 8);
                TaskFile.DriveSelect = (UCHAR)(0xA0 | Head);
                Expected = (((ULONG64)Cylinder * 16 + Head) * 63) + Sector - 1;
                Lba = DecodeTaskFileLba(&TaskFile, 0);
                if (Lba != Expected)
                {
                    if (Bad == 0)
                        First = Cylinder << 16 | Head << 8 | Sector;
                    Bad++;
                }
            }
        }
    }
    HOST_CHECK_MSG(Bad == 0, "%lu of 258048 CHS task files decode to the wrong LBA, first cylinder/head/sector 0x%06lx",
                   (unsigned long)Bad, (unsigned long)First);

    /* LBA mode keeps decoding the task file the same way */
    Extension.Device.DeviceFlags = DEVICE_LBA_MODE | DEVICE_LBA48;
    RtlZeroMemory(&TaskFile, sizeof(TaskFile));
    TaskFile.LowLba = 0x34;
    TaskFile.MidLba = 0x12;
    TaskFile.HighLba = 0x56;
    TaskFile.LowLbaEx = 0x78;
    TaskFile.MidLbaEx = 0x9A;
    TaskFile.HighLbaEx = 0xBC;
    TaskFile.DriveSelect = 0x4D;
    Lba = DecodeTaskFileLba(&TaskFile, REQUEST_FLAG_LBA48);
    HOST_CHECK_MSG(Lba == 0xBC9A78561234ULL, "the 48-bit LBA task file decodes to 0x%llx", (unsigned long long)Lba);
    Lba = DecodeTaskFileLba(&TaskFile, 0);
    HOST_CHECK_MSG(Lba == 0x0D561234ULL, "the 28-bit LBA task file decodes to 0x%llx", (unsigned long long)Lba);
    Extension.Device.DeviceFlags = 0;

    /* Round trip: build the CHS task file of LBA 1138, fail the read and find the LBA in the sense information */
    Extension.Device.DeviceSelect = IDE_DRIVE_SELECT;
    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    Srb.SenseInfoBuffer = SenseBuffer;
    Srb.SenseInfoBufferLength = sizeof(SenseBuffer);
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Request.Srb = &Srb;
    HOST_CHECK(AtaReqBuildLbaTaskFile(&Extension, &Request, 1138, 1));
    HOST_CHECK_MSG(Request.TaskFile.LowLba == 0x05 && Request.TaskFile.MidLba == 0x01 &&
                   Request.TaskFile.HighLba == 0x00 && (Request.TaskFile.DriveSelect & 0x0F) == 2,
                   "the task file of LBA 1138 is LowLba 0x%02x, MidLba 0x%02x, HighLba 0x%02x, head 0x%x",
                   Request.TaskFile.LowLba, Request.TaskFile.MidLba, Request.TaskFile.HighLba,
                   Request.TaskFile.DriveSelect & 0x0F);
    Request.Output = Request.TaskFile;
    Request.Output.Error = IDE_ERROR_DATA_ERROR;
    Request.Output.Status = IDE_STATUS_ERROR;
    Request.SrbStatus = SRB_STATUS_ERROR;
    Status = AtaReqSetFixedAtaSenseData(&Request);
    Sense = (PSENSE_DATA)SenseBuffer;
    HOST_CHECK((Status & SRB_STATUS_AUTOSENSE_VALID) != 0);
    HOST_CHECK(Sense->SenseKey == SCSI_SENSE_MEDIUM_ERROR && Sense->AdditionalSenseCode == SCSI_ADSENSE_UNRECOVERED_ERROR);
    HOST_CHECK_MSG(Sense->Information[0] == 0x00 && Sense->Information[1] == 0x00 &&
                   Sense->Information[2] == 0x04 && Sense->Information[3] == 0x72,
                   "the sense information is %02x %02x %02x %02x, not 00 00 04 72",
                   Sense->Information[0], Sense->Information[1], Sense->Information[2], Sense->Information[3]);

    /* 48-bit ATA status return descriptor: the upper middle byte comes from the extended task file */
    Descriptor = BuildStatusSense(0x34, 0x9A, REQUEST_FLAG_LBA48, &Request, &Srb);
    HOST_CHECK(Descriptor->Header.DescriptorType == SCSI_SENSE_DESCRIPTOR_TYPE_ATA_STATUS_RETURN);
    HOST_CHECK(Descriptor->Header.AdditionalLength == 0x0C);
    HOST_CHECK(Descriptor->Extend == 1);
    HOST_CHECK(Descriptor->Error == 0x04 && Descriptor->Status == 0x41 && Descriptor->Device == 0xE0);
    HOST_CHECK(Descriptor->SectorCount7_0 == 0x01 && Descriptor->SectorCount15_8 == 0x22);
    HOST_CHECK(Descriptor->LbaLow7_0 == 0x11 && Descriptor->LbaLow15_8 == 0x77);
    HOST_CHECK(Descriptor->LbaHigh7_0 == 0x56 && Descriptor->LbaHigh15_8 == 0xBC);
    HOST_CHECK(Descriptor->LbaMid7_0 == 0x34);
    HOST_CHECK_MSG(Descriptor->LbaMid15_8 == 0x9A, "the 48-bit middle byte is 0x%02x, not 0x9A", (unsigned)Descriptor->LbaMid15_8);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    Status = Request.SrbStatus;
    HOST_CHECK((Status & SRB_STATUS_AUTOSENSE_VALID) != 0);

    /* A 28-bit command has no extended status */
    Descriptor = BuildStatusSense(0x34, 0x9A, 0, &Request, &Srb);
    HOST_CHECK(Descriptor->Extend == 0);
    HOST_CHECK(Descriptor->LbaMid7_0 == 0x34);
    HOST_CHECK(Descriptor->LbaMid15_8 == 0);

    /* Every pair of middle bytes, extended and low */
    Bad = 0;
    First = 0;
    for (Mid = 0; Mid <= 0xFF; Mid++)
    {
        for (MidEx = 0; MidEx <= 0xFF; MidEx++)
        {
            Descriptor = BuildStatusSense((UCHAR)Mid, (UCHAR)MidEx, REQUEST_FLAG_LBA48, &Request, &Srb);
            if (Descriptor->LbaMid7_0 != (UCHAR)Mid || Descriptor->LbaMid15_8 != (UCHAR)MidEx)
            {
                if (Bad == 0)
                    First = Mid << 8 | MidEx;
                Bad++;
            }
        }
    }
    HOST_CHECK_MSG(Bad == 0, "%lu of 65536 extended middle byte pairs are wrong, first low/extended 0x%04lx",
                   (unsigned long)Bad, (unsigned long)First);

    /* The pass-through completion fills the ATA status return descriptor when the sense buffer is exactly large enough */
    Action = CompletePassThrough(ATA_STATUS_SENSE_LENGTH, 0x34, 0x9A, &Request, &Srb);
    DescriptorSense = (PDESCRIPTOR_SENSE_DATA)AtaSense;
    Descriptor = (PSCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN)&DescriptorSense->DescriptorBuffer[0];
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK((Request.SrbStatus & SRB_STATUS_AUTOSENSE_VALID) != 0);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(DescriptorSense->SenseKey == SCSI_SENSE_RECOVERED_ERROR &&
               DescriptorSense->AdditionalSenseCode == SCSI_ADSENSE_NO_SENSE &&
               DescriptorSense->AdditionalSenseCodeQualifier == SCSI_SENSEQ_ATA_PASS_THROUGH_INFORMATION_AVAILABLE);
    HOST_CHECK(Descriptor->Extend == 1 && Descriptor->LbaMid7_0 == 0x34);
    HOST_CHECK_MSG(Descriptor->LbaMid15_8 == 0x9A, "the pass-through descriptor middle byte is 0x%02x, not 0x9A",
                   (unsigned)Descriptor->LbaMid15_8);

    /* One byte more still fills it */
    Action = CompletePassThrough(ATA_STATUS_SENSE_LENGTH + 1, 0x34, 0x9A, &Request, &Srb);
    Descriptor = (PSCSI_SENSE_DESCRIPTOR_ATA_STATUS_RETURN)&((PDESCRIPTOR_SENSE_DATA)AtaSense)->DescriptorBuffer[0];
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK((Request.SrbStatus & SRB_STATUS_AUTOSENSE_VALID) != 0);
    HOST_CHECK(Descriptor->LbaMid15_8 == 0x9A);

    /* One byte short: no descriptor is written and no autosense is flagged */
    Action = CompletePassThrough(ATA_STATUS_SENSE_LENGTH - 1, 0x34, 0x9A, &Request, &Srb);
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK((Request.SrbStatus & SRB_STATUS_AUTOSENSE_VALID) == 0);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(AtaSense[0] == 0 && AtaSense[1] == 0);

    return HOST_CHECK_DONE();
}
