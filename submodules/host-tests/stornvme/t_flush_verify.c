/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The StorNVMe miniport rejects a flush without a namespace and submits NVMe Verify commands
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/stornvme/scsi.c"
#include <hostrt.h>

static NVME_DEVICE_EXTENSION Device;
static SCSI_REQUEST_BLOCK Srb;
static UCHAR SenseBuffer[32];
static NVME_TRANSPORT FakeTransport;
static ULONG SubmitCount;
static ULONG CompleteCount;
static NVME_COMMAND LastCommand;

VOID
StorPortNotification(SCSI_NOTIFICATION_TYPE NotificationType, PVOID HwDeviceExtension, ...)
{
    if (NotificationType == RequestComplete)
        CompleteCount++;
}

PNVME_QUEUE
NvmeSelectQueue(PNVME_DEVICE_EXTENSION Dev, PSCSI_REQUEST_BLOCK Request)
{
    return &Dev->IoQueues[0];
}

BOOLEAN
NvmeSubmitIoCommand(PNVME_DEVICE_EXTENSION Dev, PNVME_QUEUE Queue, PSCSI_REQUEST_BLOCK Request, PNVME_COMMAND Command)
{
    SubmitCount++;
    LastCommand = *Command;
    return TRUE;
}

static
VOID
Reset(_In_ UCHAR Function)
{
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(&LastCommand, sizeof(LastCommand));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    SubmitCount = 0;
    CompleteCount = 0;
    Device.ControllerStarted = TRUE;
    Device.IoQueueCount = 1;
    Device.NamespaceCount = 1;
    Device.Namespaces[0].Ready = TRUE;
    Device.Namespaces[0].Nsid = 1;
    Device.Namespaces[0].Blocks = 4096;
    Srb.Function = Function;
    Srb.SenseInfoBuffer = SenseBuffer;
    Srb.SenseInfoBufferLength = sizeof(SenseBuffer);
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
}

static
VOID
Verify12(_In_ ULONG Lba, _In_ ULONG Blocks)
{
    Srb.Cdb[0] = SCSIOP_VERIFY12;
    Srb.Cdb[1] = 0;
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
}

static
VOID
CheckIllegal(_In_ UCHAR Asc)
{
    HOST_CHECK_MSG(Srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID),
                   "expected an error with sense, got status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK_MSG(SenseBuffer[0] == 0x70 && SenseBuffer[2] == SCSI_SENSE_ILLEGAL_REQUEST &&
                   SenseBuffer[12] == Asc,
                   "expected illegal request ASC %#x, got key %#x ASC %#x",
                   (unsigned)Asc, (unsigned)SenseBuffer[2], (unsigned)SenseBuffer[12]);
    HOST_CHECK(SubmitCount == 0);
}

int main(void)
{
    /* FLUSH and SHUTDOWN for a missing namespace: NO_DEVICE and no command */
    Reset(SRB_FUNCTION_FLUSH);
    Device.VolatileWriteCache = TRUE;
    Device.Namespaces[0].Ready = FALSE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK_MSG(Srb.SrbStatus == SRB_STATUS_NO_DEVICE,
                   "a flush without a namespace returns status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(SubmitCount == 0);
    HOST_CHECK(CompleteCount == 1);

    Reset(SRB_FUNCTION_SHUTDOWN);
    Device.VolatileWriteCache = TRUE;
    Device.Namespaces[0].Ready = FALSE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);
    HOST_CHECK(CompleteCount == 1);

    /* A LUN without a namespace is a missing namespace too */
    Reset(SRB_FUNCTION_FLUSH);
    Device.VolatileWriteCache = TRUE;
    Srb.Lun = 1;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    /* A ready namespace without a volatile cache completes locally */
    Reset(SRB_FUNCTION_FLUSH);
    Device.VolatileWriteCache = FALSE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(SubmitCount == 0);
    HOST_CHECK(CompleteCount == 1);

    Reset(SRB_FUNCTION_SHUTDOWN);
    Device.VolatileWriteCache = FALSE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(SubmitCount == 0);
    HOST_CHECK(CompleteCount == 1);

    /* A ready namespace with a volatile cache submits one FLUSH for its NSID */
    Reset(SRB_FUNCTION_FLUSH);
    Device.VolatileWriteCache = TRUE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(CompleteCount == 0);
    HOST_CHECK(LastCommand.CDW0 == NVME_NVM_FLUSH);
    HOST_CHECK(LastCommand.NSID == 1);

    Reset(SRB_FUNCTION_SHUTDOWN);
    Device.VolatileWriteCache = TRUE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == NVME_NVM_FLUSH && LastCommand.NSID == 1);

    /* A stopped controller or one without I/O queues is no device */
    Reset(SRB_FUNCTION_FLUSH);
    Device.VolatileWriteCache = TRUE;
    Device.ControllerStarted = FALSE;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    Reset(SRB_FUNCTION_SHUTDOWN);
    Device.VolatileWriteCache = TRUE;
    Device.IoQueueCount = 0;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    /* SCSI SYNCHRONIZE CACHE uses the same flush path */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.VolatileWriteCache = TRUE;
    Srb.Cdb[0] = SCSIOP_SYNCHRONIZE_CACHE;
    Srb.CdbLength = 10;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == NVME_NVM_FLUSH && LastCommand.NSID == 1);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.VolatileWriteCache = FALSE;
    Srb.Cdb[0] = SCSIOP_SYNCHRONIZE_CACHE;
    Srb.CdbLength = 10;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(SubmitCount == 0);

    /* VERIFY(10), VERIFY(12) and VERIFY(16) submit one NVM Verify command */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(CompleteCount == 0);
    HOST_CHECK_MSG(LastCommand.CDW0 == 0x0C, "VERIFY(10) submits opcode %#x", (unsigned)LastCommand.CDW0);
    HOST_CHECK(LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW10 == 100 && LastCommand.CDW11 == 0);
    HOST_CHECK(LastCommand.CDW12 == 0x40000000);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify12(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == 0x0C && LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW10 == 100 && LastCommand.CDW11 == 0 && LastCommand.CDW12 == 0x40000000);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify16(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == 0x0C && LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW10 == 100 && LastCommand.CDW11 == 0 && LastCommand.CDW12 == 0x40000000);

    /* Above 4 GiB the upper LBA goes to CDW11 */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Namespaces[0].Blocks = 0x200000000ULL;
    Verify16(0x100000064ULL, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW10 == 0x64 && LastCommand.CDW11 == 1);
    HOST_CHECK(LastCommand.CDW12 == 0x40000000);

    /* The block count is zero-based */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 8);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW12 == (0x40000000 | 7));

    /* Zero blocks complete locally without a command */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 0);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_GOOD);
    HOST_CHECK(SubmitCount == 0);
    HOST_CHECK(CompleteCount == 1);

    /* A range past the end of the namespace is an LBA out of range error */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(4096, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x21);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(4095, 2);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x21);

    /* A controller without the Verify capability rejects a non-empty request */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x20);

    /* DPO is an allowed cache hint */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 1);
    Srb.Cdb[1] = 0x10;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);

    /* BYTCHK, a data buffer, a short CDB and too many blocks are invalid fields */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 1);
    Srb.Cdb[1] = 0x02;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x24);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 1);
    Srb.DataTransferLength = 512;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x24);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify10(100, 1);
    Srb.CdbLength = 12;
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x24);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify16(0, 65537);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x24);

    /* The valid side of the block-count limit is submitted with its zero-based count */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Namespaces[0].Blocks = 0x200000000ULL;
    Verify16(100, 65535);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == 0x0C && LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW10 == 100 && LastCommand.CDW11 == 0);
    HOST_CHECK(LastCommand.CDW12 == (0x40000000 | 65534));

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Namespaces[0].Blocks = 0x200000000ULL;
    Verify16(100, 65536);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == 0x0C && LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW12 == (0x40000000 | 65535));

    /* A one-block VERIFY(12) at the last valid LBA is in range */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Verify12(4095, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(SubmitCount == 1);
    HOST_CHECK(LastCommand.CDW0 == 0x0C && LastCommand.NSID == 1);
    HOST_CHECK(LastCommand.CDW10 == 4095 && LastCommand.CDW11 == 0 && LastCommand.CDW12 == 0x40000000);

    /* Protected namespaces and non-PCI transports do not use the NVM Verify command */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Namespaces[0].ProtectionType = 1;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x20);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Transport = &FakeTransport;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    CheckIllegal(0x20);

    /* A stopped controller or one without I/O queues is no device */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.ControllerStarted = FALSE;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.IoQueueCount = 0;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    /* A missing namespace is rejected before the command is decoded */
    Reset(SRB_FUNCTION_EXECUTE_SCSI);
    Device.Oncs = 0x0080;
    Device.Namespaces[0].Ready = FALSE;
    Verify10(100, 1);
    HOST_CHECK(NvmeHwStartIo(&Device, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK(SubmitCount == 0);

    return HOST_CHECK_DONE();
}
