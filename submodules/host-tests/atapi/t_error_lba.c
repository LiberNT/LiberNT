/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The LBA the ATA port driver reports in error data: CHS task files and the 48-bit ATA status return sense descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[64];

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
    ULONG Cylinder, Head, Sector, Mid, MidEx, Bad, First;
    ULONG64 Lba, Expected;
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

    return HOST_CHECK_DONE();
}
