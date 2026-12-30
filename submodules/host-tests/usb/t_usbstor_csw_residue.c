/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bulk-only CSW that reports untransferred bytes is not reported as a complete transfer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/scsi.c"
#include <hostrt.h>

static BOOLEAN FinishedWithReset;
static ULONG Finished;

BOOLEAN USBSTOR_FinishRequest(PFDO_DEVICE_EXTENSION FDODeviceExtension, PIRP Irp, BOOLEAN ResetDevice)
{
    (void)FDODeviceExtension;
    (void)Irp;
    Finished++;
    FinishedWithReset = ResetDevice;
    return TRUE;
}

BOOLEAN USBSTOR_IsRequestTimedOut(PFDO_DEVICE_EXTENSION FDODeviceExtension, PIRP Irp) { (void)FDODeviceExtension; (void)Irp; return FALSE; }

VOID USBSTOR_QueueResetPipe(PFDO_DEVICE_EXTENSION FDODeviceExtension) { (void)FDODeviceExtension; }

typedef struct
{
    ULONG CbwLength;
    ULONG Residue;
    ULONG SrbFlags;
    BOOLEAN ResetRecovery;
    UCHAR SrbStatus;
    NTSTATUS Status;
    ULONG Information;
} CASE;

static const CASE Cases[] =
{
    { 512, 0, SRB_FLAGS_DATA_IN, FALSE, SRB_STATUS_SUCCESS, STATUS_SUCCESS, 512 },
    { 512, 0, SRB_FLAGS_DATA_OUT, FALSE, SRB_STATUS_SUCCESS, STATUS_SUCCESS, 512 },
    { 512, 128, SRB_FLAGS_DATA_IN, FALSE, SRB_STATUS_DATA_OVERRUN, STATUS_BUFFER_OVERFLOW, 384 },
    { 512, 128, SRB_FLAGS_DATA_OUT, FALSE, SRB_STATUS_ERROR, STATUS_IO_DEVICE_ERROR, 384 },
    { 512, 512, SRB_FLAGS_DATA_IN, FALSE, SRB_STATUS_DATA_OVERRUN, STATUS_BUFFER_OVERFLOW, 0 },
    { 512, 513, SRB_FLAGS_DATA_IN, TRUE, 0, 0, 0 },
    { 0, 1, SRB_FLAGS_NO_DATA_TRANSFER, TRUE, 0, 0, 0 },
};

typedef struct
{
    ULONG Transferred;
    ULONG Residue;
    UCHAR SenseLength;
} SENSE_CASE;

static const SENSE_CASE SenseCases[] =
{
    { 18, 0, 18 },
    { 18, 4, 14 },
    { 14, 4, 14 },
    { 18, 18, 0 },
};

static void TestRequestSense(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(SenseCases); i++)
    {
        static FDO_DEVICE_EXTENSION Extension;
        static SCSI_REQUEST_BLOCK Srb;
        static CBW Cbw;
        static CSW Csw;
        static UCHAR Sense[18];
        PSCSI_REQUEST_BLOCK SenseSrb = &Extension.CurrentIrpContext.SenseSrb;
        BOOLEAN Valid = SenseCases[i].SenseLength != 0;
        PIRP Irp;
        PIO_STACK_LOCATION Stack;

        RtlZeroMemory(&Extension, sizeof(Extension));
        RtlZeroMemory(&Srb, sizeof(Srb));
        RtlZeroMemory(Sense, sizeof(Sense));
        Sense[0] = 0x70;
        Sense[2] = SCSI_SENSE_NOT_READY;
        Sense[7] = sizeof(Sense) - 8;
        Irp = IoAllocateIrp(2, FALSE);
        IoSetNextIrpStackLocation(Irp);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->Parameters.Scsi.Srb = SenseSrb;

        Cbw.DataTransferLength = sizeof(Sense);
        Csw.Signature = CSW_SIGNATURE;
        Csw.Tag = PtrToUlong(Irp);
        Csw.DataResidue = SenseCases[i].Residue;
        Csw.Status = CSW_STATUS_COMMAND_PASSED;
        Srb.SrbStatus = SRB_STATUS_ERROR;
        Srb.SenseInfoBuffer = Sense;
        Srb.SenseInfoBufferLength = sizeof(Sense);
        SenseSrb->SrbFlags = SRB_FLAGS_DATA_IN;
        SenseSrb->DataBuffer = Sense;
        SenseSrb->DataTransferLength = SenseCases[i].Transferred;
        Extension.ActiveSrb = &Srb;
        Extension.CurrentIrpContext.Cbw = &Cbw;
        Extension.CurrentIrpContext.Csw = &Csw;
        Extension.CurrentIrpContext.Irp = Irp;
        Extension.CurrentIrpContext.Urb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(CSW);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Finished = 0;
        FinishedWithReset = FALSE;

        USBSTOR_CSWCompletionRoutine(NULL, Irp, &Extension);

        HOST_CHECK_MSG(Finished == 1, "sense case %u finished %u times", i, Finished);
        HOST_CHECK_MSG(!FinishedWithReset, "sense case %u reset recovery", i);
        HOST_CHECK_MSG(Stack->Parameters.Scsi.Srb == &Srb, "sense case %u SRB not restored", i);
        HOST_CHECK_MSG(!!(Srb.SrbStatus & SRB_STATUS_AUTOSENSE_VALID) == Valid, "sense case %u SrbStatus %x", i,
                       Srb.SrbStatus);
        HOST_CHECK_MSG(Srb.SenseInfoBufferLength == SenseCases[i].SenseLength, "sense case %u sense length %u", i,
                       Srb.SenseInfoBufferLength);
        HOST_CHECK_MSG(SRB_STATUS(Srb.SrbStatus) == SRB_STATUS_ERROR, "sense case %u SrbStatus %x", i, Srb.SrbStatus);
        HOST_CHECK_MSG(Irp->IoStatus.Status == STATUS_IO_DEVICE_ERROR, "sense case %u status %x", i,
                       (ULONG)Irp->IoStatus.Status);
        HOST_CHECK_MSG(Irp->IoStatus.Information == 0, "sense case %u information %u", i,
                       (ULONG)Irp->IoStatus.Information);
        IoFreeIrp(Irp);
    }
}

int main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        static FDO_DEVICE_EXTENSION Extension;
        static SCSI_REQUEST_BLOCK Srb;
        static CBW Cbw;
        static CSW Csw;
        PIRP Irp;
        PIO_STACK_LOCATION Stack;
        NTSTATUS Status;

        RtlZeroMemory(&Extension, sizeof(Extension));
        RtlZeroMemory(&Srb, sizeof(Srb));
        Irp = IoAllocateIrp(2, FALSE);
        IoSetNextIrpStackLocation(Irp);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->Parameters.Scsi.Srb = &Srb;

        Cbw.DataTransferLength = Cases[i].CbwLength;
        Csw.Signature = CSW_SIGNATURE;
        Csw.Tag = PtrToUlong(Irp);
        Csw.DataResidue = Cases[i].Residue;
        Csw.Status = CSW_STATUS_COMMAND_PASSED;
        Srb.SrbFlags = Cases[i].SrbFlags;
        Srb.DataTransferLength = Cases[i].CbwLength;
        Srb.SrbStatus = SRB_STATUS_SUCCESS;
        Extension.ActiveSrb = &Srb;
        Extension.CurrentIrpContext.Cbw = &Cbw;
        Extension.CurrentIrpContext.Csw = &Csw;
        Extension.CurrentIrpContext.Irp = Irp;
        Extension.CurrentIrpContext.Urb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(CSW);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Finished = 0;
        FinishedWithReset = FALSE;

        USBSTOR_CSWCompletionRoutine(NULL, Irp, &Extension);

        HOST_CHECK_MSG(Finished == 1, "case %u finished %u times", i, Finished);
        HOST_CHECK_MSG(FinishedWithReset == Cases[i].ResetRecovery, "case %u reset recovery %d", i, FinishedWithReset);
        if (!Cases[i].ResetRecovery)
        {
            Status = Irp->IoStatus.Status;
            HOST_CHECK_MSG(SRB_STATUS(Srb.SrbStatus) == Cases[i].SrbStatus, "case %u SrbStatus %x", i, Srb.SrbStatus);
            HOST_CHECK_MSG(Status == Cases[i].Status, "case %u status %x", i, (ULONG)Status);
            HOST_CHECK_MSG(Irp->IoStatus.Information == Cases[i].Information, "case %u information %u", i,
                           (ULONG)Irp->IoStatus.Information);
            HOST_CHECK_MSG(Srb.DataTransferLength == Cases[i].Information, "case %u DataTransferLength %u", i,
                           Srb.DataTransferLength);
        }
        IoFreeIrp(Irp);
    }
    TestRequestSense();
    return HOST_CHECK_DONE();
}
