/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The crash path of a USB Attached SCSI disk opens only after a successful reset of a ready disk
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/usb/lntuas/dump.c"
#include <hostrt.h>

#define SECTOR 512
#define MAX_TRANSFER 0x10000
#define GOOD { UAS_STATUS_GOOD, 0, 0, 0 }
#define CHECK(Code, Key, Asc) { UAS_STATUS_CHECK_CONDITION, Code, Key, Asc }

typedef struct
{
    UCHAR Status, ErrorCode, SenseKey, AdditionalSenseCode;
} ANSWER;

/* The answers of the disk to its commands, the last one repeats */
typedef struct
{
    const char *Name;
    UCHAR ResetType, ResetCode;
    ULONG ResetLength;
    ANSWER Answer[3];
    ULONG Answers;
    BOOLEAN Opens;
    ULONG Commands;
} CASE;

static const CASE *Case;
static UCHAR Sent[UAS_COMMAND_IU_SIZE];
static ULONG Resets, Commands, Writes, Written;
static BOOLEAN Reading;

static NTSTATUS NTAPI
UsbPrepare(PVOID Context)
{
    Reading = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
UsbStart(PVOID Context, ULONG Length)
{
    HOST_CHECK(Length == UAS_STATUS_IU_SIZE && !Reading);
    Reading = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
UsbTransfer(PVOID Context, BOOLEAN DirectionIn, PVOID Buffer, ULONG Length)
{
    HOST_CHECK(!DirectionIn && Length <= sizeof(Sent));
    RtlCopyMemory(Sent, Buffer, Length);
    if (Sent[0] == UAS_IU_TASK_MANAGEMENT)
        Resets++;
    else
        Commands++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
UsbPhysical(PVOID Context, PHYSICAL_ADDRESS Buffer, ULONG Length)
{
    Writes++;
    Written = Length;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
UsbFinish(PVOID Context, PVOID Buffer, ULONG Length, PULONG Returned)
{
    const ANSWER *Answer;
    PUCHAR Iu = Buffer;

    HOST_CHECK(Reading && Length == UAS_STATUS_IU_SIZE);
    Reading = FALSE;
    RtlZeroMemory(Iu, Length);
    Iu[2] = Sent[2];
    Iu[3] = Sent[3];
    if (Sent[0] == UAS_IU_TASK_MANAGEMENT)
    {
        Iu[0] = Case->ResetType;
        if (Case->ResetLength >= UAS_RESPONSE_IU_SIZE)
            Iu[7] = Case->ResetCode;
        *Returned = Case->ResetLength;
        return STATUS_SUCCESS;
    }
    Answer = &Case->Answer[min(Commands, Case->Answers) - 1];
    Iu[0] = UAS_IU_SENSE;
    Iu[6] = Answer->Status;
    *Returned = UAS_SENSE_IU_HEADER;
    if (Answer->Status == UAS_STATUS_CHECK_CONDITION)
    {
        Iu[15] = 18;
        *Returned += 18;
        Iu[16] = Answer->ErrorCode;
        if (Answer->ErrorCode >= SCSI_SENSE_ERRORCODE_DESCRIPTOR_CURRENT)
        {
            Iu[17] = Answer->SenseKey;
            Iu[18] = Answer->AdditionalSenseCode;
        }
        else
        {
            Iu[18] = Answer->SenseKey;
            Iu[28] = Answer->AdditionalSenseCode;
        }
    }
    return STATUS_SUCCESS;
}

static const CASE Open[] =
{
    { "reset complete", UAS_IU_RESPONSE, 0x00, 8, { GOOD }, 1, TRUE, 1 },
    { "reset succeeded", UAS_IU_RESPONSE, 0x08, 8, { GOOD }, 1, TRUE, 1 },
    { "reset not supported", UAS_IU_RESPONSE, 0x04, 8, { GOOD }, 1, FALSE, 0 },
    { "reset failed", UAS_IU_RESPONSE, 0x05, 8, { GOOD }, 1, FALSE, 0 },
    { "reset of a wrong unit", UAS_IU_RESPONSE, 0x09, 8, { GOOD }, 1, FALSE, 0 },
    { "short reset response", UAS_IU_RESPONSE, 0x00, 7, { GOOD }, 1, FALSE, 0 },
    { "sense instead of a response", UAS_IU_SENSE, 0x00, 16, { GOOD }, 1, FALSE, 0 },
    { "attention after the reset", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 6, 0x29), GOOD }, 2, TRUE, 2 },
    { "attention that stays", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 6, 0x29) }, 1, FALSE, UAS_DUMP_ATTENTION_RETRIES + 1 },
    { "not ready", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 2, 0x04) }, 1, FALSE, 1 },
    { "not ready, descriptor sense", UAS_IU_RESPONSE, 0, 8, { CHECK(0x72, 2, 0x04) }, 1, FALSE, 1 },
    { "attention, then not ready", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 6, 0x29), CHECK(0x70, 2, 0x3A) }, 2, FALSE, 2 },
    { "hardware error", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 4, 0x44) }, 1, FALSE, 1 },
    { "busy", UAS_IU_RESPONSE, 0, 8, { { 0x08, 0, 0, 0 } }, 1, FALSE, 1 },
    { "recovered error", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 1, 0x5D) }, 1, TRUE, 1 },
    { "recovered error, descriptor sense", UAS_IU_RESPONSE, 0, 8, { CHECK(0x72, 1, 0x5D) }, 1, TRUE, 1 },
    { "deferred recovered error", UAS_IU_RESPONSE, 0, 8, { CHECK(0x71, 1, 0x5D) }, 1, FALSE, 1 },
};

static const CASE WriteRecovered = { "write with a recovered error", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 1, 0x18) }, 1, TRUE, 1 };
static const CASE WriteNotReady = { "write to a disk that is not ready", UAS_IU_RESPONSE, 0, 8, { CHECK(0x70, 2, 0x04) }, 1, FALSE, 1 };

static PUAS_DUMP
Start(const CASE *Next)
{
    static UAS_ADAPTER Adapter;
    static UAS_DUMP Dump;

    RtlZeroMemory(&Dump, sizeof(Dump));
    Adapter.Streams = TRUE;
    Dump.Adapter = &Adapter;
    Dump.BytesPerSector = SECTOR;
    Dump.MaximumTransferLength = MAX_TRANSFER;
    Dump.Tag = 16;
    Dump.Usb.Prepare = UsbPrepare;
    Dump.Usb.Transfer = UsbTransfer;
    Dump.Usb.TransferPhysical = UsbPhysical;
    Dump.Usb.StartStatusRead = UsbStart;
    Dump.Usb.FinishStatusRead = UsbFinish;
    Case = Next;
    Resets = Commands = Writes = Written = 0;
    Reading = FALSE;
    return &Dump;
}

int
main(void)
{
    PHYSICAL_ADDRESS Buffer;
    NTSTATUS Status;
    ULONG i;

    Buffer.QuadPart = PAGE_SIZE;
    for (i = 0; i < RTL_NUMBER_OF(Open); i++)
    {
        Status = UasDumpPrepare(Start(&Open[i]));
        HOST_CHECK_MSG(NT_SUCCESS(Status) == Case->Opens, "%s: status %#x", Case->Name, (ULONG)Status);
        HOST_CHECK_MSG(Resets == 1 && Commands == Case->Commands, "%s: %u resets, %u commands, expected %u", Case->Name, Resets, Commands, Case->Commands);
        HOST_CHECK_MSG(Writes == 0, "%s: %u writes", Case->Name, Writes);
    }
    Status = UasDumpWrite(Start(&WriteRecovered), SECTOR, Buffer, SECTOR);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: status %#x", Case->Name, (ULONG)Status);
    HOST_CHECK_MSG(Writes == 1 && Commands == 1 && Resets == 0, "%s: %u writes, %u commands, %u resets", Case->Name, Writes, Commands, Resets);
    HOST_CHECK_MSG(Written == SECTOR, "%s: %u bytes sent", Case->Name, Written);
    Status = UasDumpWrite(Start(&WriteNotReady), SECTOR, Buffer, SECTOR);
    HOST_CHECK_MSG(Status == STATUS_IO_DEVICE_ERROR, "%s: status %#x", Case->Name, (ULONG)Status);
    Status = UasDumpWrite(Start(&WriteRecovered), SECTOR, Buffer, MAX_TRANSFER);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a %u-byte write: status %#x", MAX_TRANSFER, (ULONG)Status);
    HOST_CHECK_MSG(Commands == 1 && Writes == 1 && Written == MAX_TRANSFER, "a %u-byte write took %u commands and %u transfers, the last of %u bytes", MAX_TRANSFER, Commands, Writes, Written);
    Status = UasDumpWrite(Start(&WriteRecovered), SECTOR, Buffer, MAX_TRANSFER + SECTOR);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && Commands == 0, "a write above the transfer size: status %#x, %u commands", (ULONG)Status, Commands);
    return HOST_CHECK_DONE();
}
