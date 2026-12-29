/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The error LBA the ATA port driver reports: the saved task file result for ordinary reads, writes and verifies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>

static ATAPORT_DEVICE_EXTENSION Extension;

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

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    ULONG64 Lba;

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
