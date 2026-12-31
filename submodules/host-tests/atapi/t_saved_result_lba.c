/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The error LBA the ATA port driver reports: the saved task file result for ordinary reads, writes and verifies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR SenseBuffer[32];

static VOID
FillLbaTaskFile(_Out_ PATA_TASKFILE TaskFile, _In_ ULONG64 Lba, _In_ BOOLEAN Lba48)
{
    RtlZeroMemory(TaskFile, sizeof(*TaskFile));
    TaskFile->LowLba = (UCHAR)Lba;
    TaskFile->MidLba = (UCHAR)(Lba >> 8);
    TaskFile->HighLba = (UCHAR)(Lba >> 16);
    if (Lba48)
    {
        TaskFile->LowLbaEx = (UCHAR)(Lba >> 24);
        TaskFile->MidLbaEx = (UCHAR)(Lba >> 32);
        TaskFile->HighLbaEx = (UCHAR)(Lba >> 40);
    }
    else
    {
        TaskFile->DriveSelect = (UCHAR)((Lba >> 24) & 0x0F);
    }
}

static ULONG64
Decode(_In_ ULONG Flags, _In_ UCHAR Command, _In_ ULONG64 InputLba, _In_ ULONG64 OutputLba)
{
    ATA_DEVICE_REQUEST Request = { 0 };
    BOOLEAN Lba48 = (Flags & REQUEST_FLAG_LBA48) != 0;

    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Request.Flags = Flags;
    FillLbaTaskFile(&Request.TaskFile, InputLba, Lba48);
    Request.TaskFile.Command = Command;
    FillLbaTaskFile(&Request.Output, OutputLba, Lba48);
    return AtaReqLbaFromTaskFile(&Request);
}

static ULONG
SenseInformation(VOID)
{
    PSENSE_DATA Sense = (PSENSE_DATA)SenseBuffer;

    return ((ULONG)Sense->Information[0] << 24) |
           ((ULONG)Sense->Information[1] << 16) |
           ((ULONG)Sense->Information[2] << 8) |
           ((ULONG)Sense->Information[3] << 0);
}

static UCHAR
SetReadErrorSense(
    _In_ ULONG Flags,
    _In_ ULONG64 InputLba,
    _In_ ULONG64 OutputLba,
    _Out_ PSCSI_REQUEST_BLOCK Srb)
{
    ATA_DEVICE_REQUEST Request = { 0 };
    BOOLEAN Lba48 = (Flags & REQUEST_FLAG_LBA48) != 0;

    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = sizeof(SenseBuffer);
    Request.Srb = Srb;
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Request.Flags = Flags;
    Request.SrbStatus = SRB_STATUS_ERROR;
    FillLbaTaskFile(&Request.TaskFile, InputLba, Lba48);
    Request.TaskFile.Command = IDE_COMMAND_READ;
    FillLbaTaskFile(&Request.Output, OutputLba, Lba48);
    Request.Output.Error = IDE_ERROR_DATA_ERROR;
    return AtaReqSetFixedAtaSenseData(&Request);
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    ULONG64 Lba;
    UCHAR Status;

    Extension.Device.DeviceFlags = DEVICE_LBA_MODE | DEVICE_LBA48;

    /* An ordinary LBA read with a saved result reports the saved failing sector, not the command start */
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_READ, 100, 107);
    HOST_CHECK_MSG(Lba == 107, "a saved READ result reports LBA %llu, not 107", (unsigned long long)Lba);

    /* Without a saved result the input task file is decoded */
    Lba = Decode(REQUEST_FLAG_READ_WRITE, IDE_COMMAND_READ, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a READ without a saved result reports LBA %llu, not 100", (unsigned long long)Lba);

    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_WRITE, 100, 107);
    HOST_CHECK_MSG(Lba == 107, "a saved WRITE result reports LBA %llu, not 107", (unsigned long long)Lba);

    /* VERIFY carries no READ_WRITE flag; the input command still makes its saved result usable */
    Lba = Decode(REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_VERIFY, 100, 107);
    HOST_CHECK_MSG(Lba == 107, "a saved VERIFY result reports LBA %llu, not 107", (unsigned long long)Lba);
    Lba = Decode(REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_VERIFY_EXT, 100, 107);
    HOST_CHECK_MSG(Lba == 107, "a saved VERIFY EXT result reports LBA %llu, not 107", (unsigned long long)Lba);
    Lba = Decode(0, IDE_COMMAND_VERIFY, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a VERIFY without a saved result reports LBA %llu, not 100", (unsigned long long)Lba);

    /* Other commands and the queued, packet and pass-through paths keep the input task file */
    Lba = Decode(REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_FLUSH_CACHE, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a saved FLUSH CACHE result reports LBA %llu, not 100", (unsigned long long)Lba);
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_NCQ, IDE_COMMAND_READ, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a queued READ reports LBA %llu, not 100", (unsigned long long)Lba);
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_PACKET_COMMAND, IDE_COMMAND_READ, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a packet READ reports LBA %llu, not 100", (unsigned long long)Lba);
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_PASSTHROUGH, IDE_COMMAND_READ, 100, 107);
    HOST_CHECK_MSG(Lba == 100, "a pass-through READ reports LBA %llu, not 100", (unsigned long long)Lba);

    /* 28-bit LBA: the saved result includes the top four bits in DriveSelect */
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, IDE_COMMAND_READ, 0x01000064, 0x0A00006B);
    HOST_CHECK_MSG(Lba == 0x0A00006BULL, "a saved 28-bit READ result reports 0x%llx, not 0x0A00006B", (unsigned long long)Lba);

    /* 48-bit LBA: the saved result uses the extended registers */
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_LBA48, IDE_COMMAND_READ_EXT,
                 0x100000064ULL, 0x10000006BULL);
    HOST_CHECK_MSG(Lba == 0x10000006BULL, "a saved 48-bit READ result reports 0x%llx, not 0x10000006B", (unsigned long long)Lba);
    Lba = Decode(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_LBA48, IDE_COMMAND_READ_EXT, 0x100000064ULL, 0x10000006BULL);
    HOST_CHECK_MSG(Lba == 0x100000064ULL, "a 48-bit READ without a saved result reports 0x%llx", (unsigned long long)Lba);

    /* A read error with input LBA 100 and saved result 107 reports the saved sector in fixed sense */
    Extension.Device.DeviceFlags = DEVICE_LBA_MODE | DEVICE_LBA48;
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, 100, 107, &Srb);
    HOST_CHECK_MSG(Status == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID),
                   "a read error returns status %#x", (unsigned)Status);
    HOST_CHECK_MSG(((PSENSE_DATA)SenseBuffer)->SenseKey == SCSI_SENSE_MEDIUM_ERROR,
                   "the read error sense key is %#x", (unsigned)((PSENSE_DATA)SenseBuffer)->SenseKey);
    HOST_CHECK_MSG(SenseInformation() == 107, "the saved result reports sense Information %lu, not 107",
                   (unsigned long)SenseInformation());

    /* Without the saved flag the starting LBA is reported */
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE, 100, 107, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK_MSG(SenseInformation() == 100, "the fallback reports sense Information %lu, not 100",
                   (unsigned long)SenseInformation());

    /* The 24-bit boundary through the sense caller */
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, 0x00FFFFFF, 0x01000000, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK_MSG(SenseInformation() == 0x01000000UL, "the saved 24-bit boundary reports sense Information %#lx",
                   (unsigned long)SenseInformation());
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE, 0x01000000, 0x0FFFFFFF, &Srb);
    HOST_CHECK_MSG(SenseInformation() == 0x01000000UL, "the fallback at the 24-bit boundary reports sense Information %#lx",
                   (unsigned long)SenseInformation());

    /* The last 28-bit LBA and the first LBA above it */
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE, 0x00FFFFFE, 0x0FFFFFFF, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK_MSG(SenseInformation() == 0x0FFFFFFFUL, "the saved 28-bit boundary reports sense Information %#lx",
                   (unsigned long)SenseInformation());
    Status = SetReadErrorSense(REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE | REQUEST_FLAG_LBA48,
                               0x0FFFFFFE, 0x10000000, &Srb);
    HOST_CHECK(Status == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK_MSG(SenseInformation() == 0x10000000UL, "the saved 48-bit boundary reports sense Information %#lx",
                   (unsigned long)SenseInformation());

    /* A CHS device never uses the saved result: cylinder 1, head 2, sector 1 is LBA 1134 */
    Extension.Device.DeviceFlags = 0;
    Extension.Device.Heads = 16;
    Extension.Device.SectorsPerTrack = 63;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Request.Flags = REQUEST_FLAG_READ_WRITE | REQUEST_FLAG_HAS_TASK_FILE;
    Request.TaskFile.LowLba = 0x01;
    Request.TaskFile.MidLba = 0x01;
    Request.TaskFile.HighLba = 0x00;
    Request.TaskFile.DriveSelect = 0xA2;
    Request.Output.LowLba = 0x02;
    Request.Output.MidLba = 0x01;
    Request.Output.HighLba = 0x00;
    Request.Output.DriveSelect = 0xA2;
    Lba = AtaReqLbaFromTaskFile(&Request);
    HOST_CHECK_MSG(Lba == 1134, "a CHS READ with a saved result reports LBA %llu, not 1134", (unsigned long long)Lba);

    return HOST_CHECK_DONE();
}
