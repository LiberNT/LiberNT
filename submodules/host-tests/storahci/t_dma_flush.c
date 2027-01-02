/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The StorAHCI miniport rejects a short non-queued DMA and a missing-disk flush, and issues VERIFY(12)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storahci/storahci.c"
#include <hostrt.h>

static AHCI_ADAPTER Adapter;
static SCSI_REQUEST_BLOCK Srb;
static UCHAR SenseBuffer[32];
static UCHAR Registers[AHCI_PORT_REGISTERS_OFFSET + AHCI_PORT_REGISTERS_SIZE];
static AHCI_COMMAND_HEADER CommandList[32];
static AHCI_COMMAND_TABLE CommandTable;
static UCHAR ReceivedFis[AHCI_RECEIVED_FIS_SIZE];
static STOR_SCATTER_GATHER_LIST *TestSgl;
static ULONG CompleteCount;

VOID
StorPortNotification(SCSI_NOTIFICATION_TYPE NotificationType, PVOID HwDeviceExtension, ...)
{
    if (NotificationType == RequestComplete)
        CompleteCount++;
}

PSTOR_SCATTER_GATHER_LIST
NTAPI
StorPortGetScatterGatherList(PVOID HwDeviceExtension, PSCSI_REQUEST_BLOCK Request)
{
    return TestSgl;
}

ULONG
NTAPI
StorPortReadRegisterUlong(PVOID HwDeviceExtension, PULONG Register)
{
    return *(volatile ULONG *)Register;
}

VOID
NTAPI
StorPortWriteRegisterUlong(PVOID HwDeviceExtension, PULONG Register, ULONG Value)
{
    *(volatile ULONG *)Register = Value;
}

static
VOID
Reset(VOID)
{
    PAHCI_PORT Port;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(CommandList, sizeof(CommandList));
    RtlZeroMemory(&CommandTable, sizeof(CommandTable));
    RtlZeroMemory(ReceivedFis, sizeof(ReceivedFis));
    TestSgl = NULL;
    CompleteCount = 0;
    Adapter.Abar = Registers;
    Adapter.PortsImplemented = 1;
    Adapter.Dma64 = TRUE;
    Port = &Adapter.Ports[0];
    Port->Index = 0;
    Port->Registers = Registers + AHCI_PORT_REGISTERS_OFFSET;
    Port->CommandList = CommandList;
    Port->ReceivedFis = ReceivedFis;
    Port->CommandTable = &CommandTable;
    Port->StartState = AhciStartIdle;
    Port->ActiveKind = AhciCommandIdle;
    Port->DeviceType = AhciDeviceAta;
    Port->SectorSize = 512;
    Port->SectorCount = 0x100000;
    Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb.SenseInfoBuffer = SenseBuffer;
    Srb.SenseInfoBufferLength = sizeof(SenseBuffer);
}

static
ULONG
Ci(VOID)
{
    return *(volatile ULONG *)(Registers + AHCI_PORT_REGISTERS_OFFSET + AHCI_PX_CI);
}

static
PAHCI_FIS_H2D
LastFis(VOID)
{
    return (PAHCI_FIS_H2D)CommandTable.CommandFis;
}

static
VOID
CheckSense(_In_ UCHAR Key, _In_ UCHAR Asc)
{
    HOST_CHECK_MSG(Srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID),
                   "expected an error with sense, got status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK_MSG(SenseBuffer[2] == Key && SenseBuffer[12] == Asc,
                   "expected sense %#x/%#x, got %#x/%#x",
                   (unsigned)Key, (unsigned)Asc, (unsigned)SenseBuffer[2], (unsigned)SenseBuffer[12]);
}

static
VOID
Verify10(_In_ ULONG Lba, _In_ USHORT Blocks)
{
    Srb.Cdb[0] = SCSIOP_VERIFY;
    Srb.Cdb[1] = 0;
    Srb.Cdb[2] = (UCHAR)(Lba >> 24);
    Srb.Cdb[3] = (UCHAR)(Lba >> 16);
    Srb.Cdb[4] = (UCHAR)(Lba >> 8);
    Srb.Cdb[5] = (UCHAR)Lba;
    Srb.Cdb[7] = (UCHAR)(Blocks >> 8);
    Srb.Cdb[8] = (UCHAR)Blocks;
    Srb.Cdb[9] = 0;
    Srb.CdbLength = 10;
    Srb.DataTransferLength = 0;
}

static
VOID
Verify12(_In_ ULONG Lba, _In_ ULONG Blocks, _In_ UCHAR Flags)
{
    Srb.Cdb[0] = SCSIOP_VERIFY12;
    Srb.Cdb[1] = Flags;
    Srb.Cdb[2] = (UCHAR)(Lba >> 24);
    Srb.Cdb[3] = (UCHAR)(Lba >> 16);
    Srb.Cdb[4] = (UCHAR)(Lba >> 8);
    Srb.Cdb[5] = (UCHAR)Lba;
    Srb.Cdb[6] = (UCHAR)(Blocks >> 24);
    Srb.Cdb[7] = (UCHAR)(Blocks >> 16);
    Srb.Cdb[8] = (UCHAR)(Blocks >> 8);
    Srb.Cdb[9] = (UCHAR)Blocks;
    Srb.Cdb[10] = 0;
    Srb.Cdb[11] = 0;
    Srb.CdbLength = 12;
    Srb.DataTransferLength = 0;
}

static
VOID
Verify16(_In_ ULONGLONG Lba, _In_ ULONG Blocks)
{
    ULONG Index;

    Srb.Cdb[0] = SCSIOP_VERIFY16;
    Srb.Cdb[1] = 0;
    for (Index = 0; Index < 8; Index++)
        Srb.Cdb[2 + Index] = (UCHAR)(Lba >> (56 - 8 * Index));
    Srb.Cdb[10] = (UCHAR)(Blocks >> 24);
    Srb.Cdb[11] = (UCHAR)(Blocks >> 16);
    Srb.Cdb[12] = (UCHAR)(Blocks >> 8);
    Srb.Cdb[13] = (UCHAR)Blocks;
    Srb.Cdb[14] = 0;
    Srb.Cdb[15] = 0;
    Srb.CdbLength = 16;
    Srb.DataTransferLength = 0;
}

static
VOID
Read10(_In_ ULONG Lba, _In_ USHORT Blocks)
{
    Srb.Cdb[0] = SCSIOP_READ;
    Srb.Cdb[1] = 0;
    Srb.Cdb[2] = (UCHAR)(Lba >> 24);
    Srb.Cdb[3] = (UCHAR)(Lba >> 16);
    Srb.Cdb[4] = (UCHAR)(Lba >> 8);
    Srb.Cdb[5] = (UCHAR)Lba;
    Srb.Cdb[7] = (UCHAR)(Blocks >> 8);
    Srb.Cdb[8] = (UCHAR)Blocks;
    Srb.Cdb[9] = 0;
    Srb.CdbLength = 10;
}

int main(void)
{
    PAHCI_PORT Port;
    PAHCI_FIS_H2D Fis;
    ULONG PrdCount;
    struct
    {
        ULONG NumberOfElements;
        ULONG_PTR Reserved;
        STOR_SCATTER_GATHER_ELEMENT List[4];
    } Sgl;

    /* AHCI-01: a short non-queued DMA is an error, not a full transfer */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationData;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = 3584;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    CheckSense(SCSI_SENSE_ABORTED_COMMAND, 0);
    HOST_CHECK(Srb.DataTransferLength == 0);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle);
    HOST_CHECK(Port->ActiveSrb == NULL);
    HOST_CHECK(Ci() == 0);

    /* Without a sense buffer the error is still reported */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.SenseInfoBuffer = NULL;
    Srb.SenseInfoBufferLength = 0;
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationData;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = 3584;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ERROR);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Srb.DataTransferLength == 0);
    HOST_CHECK(Ci() == 0);

    /* A complete transfer still completes with success */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationData;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = 4096;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Srb.DataTransferLength == 4096);

    /* A forced write that transferred every byte starts its flush */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationWriteThenFlush;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = 4096;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 0);
    HOST_CHECK(Ci() == 1);
    Fis = LastFis();
    HOST_CHECK_MSG(Fis->Command == ATA_CMD_FLUSH_CACHE, "the flush phase issues command %#x", (unsigned)Fis->Command);
    HOST_CHECK(Port->ActiveKind == AhciCommandSrb);
    HOST_CHECK(Port->ActiveOperation == AhciOperationData);
    HOST_CHECK(Srb.DataTransferLength == 4096);

    /* A short forced write is rejected and never starts its flush */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationWriteThenFlush;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = 3584;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    CheckSense(SCSI_SENSE_ABORTED_COMMAND, 0);
    HOST_CHECK(Srb.DataTransferLength == 0);
    HOST_CHECK(Ci() == 0);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle);

    /* The flush phase has no PRDs and is not length checked */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 4096;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Srb;
    Port->ActiveOperation = AhciOperationData;
    CommandList[0].Flags = 0;
    CommandList[0].TransferredBytes = 0;
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Srb.DataTransferLength == 4096);

    /* AHCI-02: a flush or shutdown for a missing disk is NO_DEVICE */
    Reset();
    Port = &Adapter.Ports[0];
    Port->DeviceType = AhciDeviceNone;
    Srb.Function = SRB_FUNCTION_FLUSH;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK_MSG(Srb.SrbStatus == SRB_STATUS_NO_DEVICE,
                   "a flush without a disk returns status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->DeviceType = AhciDeviceNone;
    Srb.Function = SRB_FUNCTION_SHUTDOWN;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Ci() == 0);

    /* A present idle ATA disk issues FLUSH CACHE */
    Reset();
    Port = &Adapter.Ports[0];
    Port->DeviceType = AhciDeviceAta;
    Srb.Function = SRB_FUNCTION_FLUSH;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(CompleteCount == 0);
    HOST_CHECK(Ci() == 1);
    HOST_CHECK(LastFis()->Command == ATA_CMD_FLUSH_CACHE);
    HOST_CHECK(Port->ActiveKind == AhciCommandSrb);
    HOST_CHECK(Port->ActiveSrb == &Srb);

    /* A present ATAPI unit keeps its successful no-op */
    Reset();
    Port = &Adapter.Ports[0];
    Port->DeviceType = AhciDeviceAtapi;
    Srb.Function = SRB_FUNCTION_FLUSH;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Ci() == 0);

    /* Invalid path, target, LUN, port state and busy port statuses */
    Reset();
    Srb.Function = SRB_FUNCTION_FLUSH;
    Srb.PathId = 1;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_PATH_ID);
    HOST_CHECK(Ci() == 0);

    Reset();
    Srb.Function = SRB_FUNCTION_FLUSH;
    Srb.TargetId = 1;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT);
    HOST_CHECK(Ci() == 0);

    Reset();
    Srb.Function = SRB_FUNCTION_FLUSH;
    Srb.Lun = 1;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_LUN);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->StartState = AhciStartWaitLink;
    Srb.Function = SRB_FUNCTION_FLUSH;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_BUSY);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->ActiveKind = AhciCommandSrb;
    Srb.Function = SRB_FUNCTION_FLUSH;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_BUSY);
    HOST_CHECK(Ci() == 0);

    /* The PRD table checks descriptor lengths and address bounds */
    Reset();
    Port = &Adapter.Ports[0];
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 4096;
    Sgl.NumberOfElements = 1;
    Sgl.List[0].PhysicalAddress.QuadPart = 0x1000;
    Sgl.List[0].Length = 4096;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == TRUE);
    HOST_CHECK(PrdCount == 1);
    HOST_CHECK(CommandTable.Prdt[0].DataAddress == 0x1000 && CommandTable.Prdt[0].DataAddressUpper == 0);
    HOST_CHECK(CommandTable.Prdt[0].ByteCount == 4095);

    Reset();
    Port = &Adapter.Ports[0];
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 0x4000;
    Sgl.NumberOfElements = 2;
    Sgl.List[0].PhysicalAddress.QuadPart = 0x1000;
    Sgl.List[0].Length = 0x2000;
    Sgl.List[1].PhysicalAddress.QuadPart = 0x3000;
    Sgl.List[1].Length = 0x2000;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == TRUE);
    HOST_CHECK(PrdCount == 2);
    HOST_CHECK(CommandTable.Prdt[1].DataAddress == 0x3000 && CommandTable.Prdt[1].ByteCount == 0x1FFF);

    /* An element longer than the transfer length is rejected */
    Reset();
    Port = &Adapter.Ports[0];
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 512;
    Sgl.NumberOfElements = 1;
    Sgl.List[0].PhysicalAddress.QuadPart = 0x1000;
    Sgl.List[0].Length = 1024;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == FALSE);

    /* Elements shorter than the transfer length are rejected */
    Reset();
    Port = &Adapter.Ports[0];
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 4096;
    Sgl.NumberOfElements = 1;
    Sgl.List[0].PhysicalAddress.QuadPart = 0x1000;
    Sgl.List[0].Length = 512;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == FALSE);

    /* A 32-bit DMA adapter rejects an element that crosses 4 GiB */
    Reset();
    Port = &Adapter.Ports[0];
    Adapter.Dma64 = FALSE;
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 0x400;
    Sgl.NumberOfElements = 1;
    Sgl.List[0].PhysicalAddress.QuadPart = 0xFFFFFE00;
    Sgl.List[0].Length = 0x400;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == FALSE);

    /* A 64-bit adapter accepts the same element */
    Adapter.Dma64 = TRUE;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == TRUE);
    HOST_CHECK(PrdCount == 1);
    HOST_CHECK(CommandTable.Prdt[0].DataAddress == 0xFFFFFE00 && CommandTable.Prdt[0].ByteCount == 0x3FF);

    /* An element that wraps the 64-bit address space is rejected */
    Reset();
    Port = &Adapter.Ports[0];
    TestSgl = (PSTOR_SCATTER_GATHER_LIST)&Sgl;
    Srb.DataTransferLength = 0x200;
    Sgl.NumberOfElements = 1;
    Sgl.List[0].PhysicalAddress.QuadPart = 0xFFFFFFFFFFFFFF00ULL;
    Sgl.List[0].Length = 0x200;
    PrdCount = 0;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == FALSE);

    /* A zero-length transfer needs no scatter-gather list */
    Reset();
    Port = &Adapter.Ports[0];
    Srb.DataTransferLength = 0;
    TestSgl = NULL;
    PrdCount = 7;
    HOST_CHECK(AhciBuildPrdtFromSrb(&Adapter, Port, &Srb, &PrdCount) == TRUE);
    HOST_CHECK(PrdCount == 0);

    /* VERIFY(12) decodes the 12-byte CDB and issues ATA VERIFY */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify12(100, 1, 0);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(CompleteCount == 0);
    HOST_CHECK(Ci() == 1);
    Fis = LastFis();
    HOST_CHECK_MSG(Fis->Command == ATA_CMD_VERIFY_EXT,
                   "VERIFY(12) on a 48-bit disk issues command %#x", (unsigned)Fis->Command);
    HOST_CHECK(Fis->Lba0 == 100 && Fis->Lba1 == 0 && Fis->Lba2 == 0);
    HOST_CHECK(Fis->Count == 1 && Fis->CountExp == 0);
    HOST_CHECK(Fis->Device == ATA_DEVICE_LBA);

    /* On a 28-bit disk VERIFY(12) issues ATA VERIFY with the top LBA nibble in Device */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = FALSE;
    Verify12(0x02345678, 1, 0);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Ci() == 1);
    Fis = LastFis();
    HOST_CHECK_MSG(Fis->Command == ATA_CMD_VERIFY, "VERIFY(12) on a 28-bit disk issues command %#x", (unsigned)Fis->Command);
    HOST_CHECK(Fis->Lba0 == 0x78 && Fis->Lba1 == 0x56 && Fis->Lba2 == 0x34);
    HOST_CHECK(Fis->Device == (ATA_DEVICE_LBA | 0x02));
    HOST_CHECK(Fis->Count == 1);

    /* DPO is allowed */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify12(100, 1, 0x10);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Ci() == 1);
    HOST_CHECK(CompleteCount == 0);

    /* A mismatched CDB length, BYTCHK or a data length is an invalid field */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify12(100, 1, 0);
    Srb.CdbLength = 10;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    CheckSense(SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify12(100, 1, 0x02);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    CheckSense(SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify12(100, 1, 0);
    Srb.DataTransferLength = 512;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    CheckSense(SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB);
    HOST_CHECK(Ci() == 0);

    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify10(100, 1);
    Srb.CdbLength = 12;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    CheckSense(SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB);
    HOST_CHECK(Ci() == 0);

    /* A VERIFY range past the address width is an illegal block */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = FALSE;
    Verify12(0x10000000, 1, 0);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    CheckSense(SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_BLOCK);
    HOST_CHECK(Ci() == 0);

    /* VERIFY(10) and VERIFY(16) still work */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify10(100, 1);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Ci() == 1 && LastFis()->Command == ATA_CMD_VERIFY_EXT);

    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Verify16(0x100000064ULL, 1);
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Ci() == 1);
    Fis = LastFis();
    HOST_CHECK(Fis->Command == ATA_CMD_VERIFY_EXT);
    HOST_CHECK(Fis->Lba0 == 0x64 && Fis->Lba3 == 0x00 && Fis->Lba4 == 0x01 && Fis->Lba5 == 0x00);
    HOST_CHECK(Fis->Count == 1);

    /* A READ(10) length mismatch is still rejected */
    Reset();
    Port = &Adapter.Ports[0];
    Port->Lba48 = TRUE;
    Read10(100, 8);
    Srb.DataTransferLength = 512;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_REQUEST);
    HOST_CHECK(Ci() == 0);

    return HOST_CHECK_DONE();
}
