/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data-overrun recovery reads big-endian SCSI allocation lengths in the right direction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/classpnp/class.c"
#include <hostrt.h>
#include <string.h>

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
    FUNCTIONAL_DEVICE_EXTENSION FdoExtension;
    CLASS_PRIVATE_FDO_DATA PrivateData;
    CLASS_DEV_INFO DevInfo;
    CLASS_DRIVER_EXTENSION DriverExtension;
} TEST_DEVICE;

static VOID SetupDevice(TEST_DEVICE *Test)
{
    RtlZeroMemory(Test, sizeof(*Test));
    Test->Device.DeviceExtension = &Test->FdoExtension;
    Test->FdoExtension.PrivateFdoData = &Test->PrivateData;
    Test->FdoExtension.CommonExtension.IsFdo = TRUE;
    Test->FdoExtension.CommonExtension.DevInfo = &Test->DevInfo;
    Test->FdoExtension.CommonExtension.DriverExtension = &Test->DriverExtension;
    Test->FdoExtension.DiskGeometry.BytesPerSector = 512;
}

static VOID SetupOverrunSrb(PSCSI_REQUEST_BLOCK Srb)
{
    RtlZeroMemory(Srb, sizeof(*Srb));
    Srb->Length = sizeof(*Srb);
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->SrbStatus = SRB_STATUS_DATA_OVERRUN;
    Srb->ScsiStatus = 0;
    Srb->CdbLength = 10;
    Srb->DataTransferLength = 32;
    Srb->SenseInfoBuffer = NULL;
    Srb->SenseInfoBufferLength = 0;
}

static NTSTATUS Run(PSCSI_REQUEST_BLOCK Srb, BOOLEAN *Retry)
{
    TEST_DEVICE Test;
    NTSTATUS Status = 0;
    ULONG RetryInterval = 0;

    SetupDevice(&Test);
    *Retry = ClassInterpretSenseInfo(&Test.Device, Srb, IRP_MJ_READ, 0, 0, &Status, &RetryInterval);
    return Status;
}

int main(void)
{
    SCSI_REQUEST_BLOCK Srb;
    NTSTATUS Status;
    BOOLEAN Retry;
    PCDB Cdb;

    /* MODE SENSE(10), allocation length 0x0100 in wire order at bytes 7..8. */
    SetupOverrunSrb(&Srb);
    Srb.DataTransferLength = 0xff;
    Cdb = (PCDB)Srb.Cdb;
    Cdb->MODE_SENSE10.OperationCode = SCSIOP_MODE_SENSE10;
    Cdb->MODE_SENSE10.AllocationLength[0] = 0x01;
    Cdb->MODE_SENSE10.AllocationLength[1] = 0x00;
    Status = Run(&Srb, &Retry);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "MODE_SENSE10 underrun status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Retry == FALSE, "MODE_SENSE10 retry was %d", (int)Retry);
    HOST_CHECK_MSG(Cdb->MODE_SENSE10.AllocationLength[0] == 0x01 && Cdb->MODE_SENSE10.AllocationLength[1] == 0x00,
                   "MODE_SENSE10 CDB bytes changed to %02x %02x",
                   (unsigned int)Cdb->MODE_SENSE10.AllocationLength[0], (unsigned int)Cdb->MODE_SENSE10.AllocationLength[1]);

    /* RECEIVE ROD TOKEN INFORMATION / RECEIVE TOKEN INFORMATION, allocation length 0x00000100. */
    SetupOverrunSrb(&Srb);
    Srb.DataTransferLength = 0xff;
    Cdb = (PCDB)Srb.Cdb;
    Cdb->RECEIVE_TOKEN_INFORMATION.OperationCode = SCSIOP_RECEIVE_ROD_TOKEN_INFORMATION;
    Cdb->RECEIVE_TOKEN_INFORMATION.ServiceAction = SERVICE_ACTION_RECEIVE_TOKEN_INFORMATION;
    Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[0] = 0x00;
    Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[1] = 0x00;
    Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[2] = 0x01;
    Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[3] = 0x00;
    Status = Run(&Srb, &Retry);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "RECEIVE TOKEN INFORMATION underrun status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Retry == FALSE, "RECEIVE TOKEN INFORMATION retry was %d", (int)Retry);
    HOST_CHECK_MSG(Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[3] == 0x00 && Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[2] == 0x01,
                   "RECEIVE TOKEN INFORMATION allocation bytes changed to %02x %02x %02x %02x",
                   (unsigned int)Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[0], (unsigned int)Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[1],
                   (unsigned int)Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[2], (unsigned int)Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[3]);

    /* Equal transfer length and allocation length is also a successful short-transfer case. */
    SetupOverrunSrb(&Srb);
    Srb.DataTransferLength = 0x100;
    Cdb = (PCDB)Srb.Cdb;
    Cdb->MODE_SENSE10.OperationCode = SCSIOP_MODE_SENSE10;
    Cdb->MODE_SENSE10.AllocationLength[0] = 0x01;
    Cdb->MODE_SENSE10.AllocationLength[1] = 0x00;
    Status = Run(&Srb, &Retry);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "equal MODE_SENSE10 length status 0x%lx", (unsigned long)Status);

    /* One byte beyond the allocation length remains an error: recovery must not become unconditional. */
    SetupOverrunSrb(&Srb);
    Srb.DataTransferLength = 0x101;
    Cdb = (PCDB)Srb.Cdb;
    Cdb->MODE_SENSE10.OperationCode = SCSIOP_MODE_SENSE10;
    Cdb->MODE_SENSE10.AllocationLength[0] = 0x01;
    Cdb->MODE_SENSE10.AllocationLength[1] = 0x00;
    Status = Run(&Srb, &Retry);
    HOST_CHECK_MSG(Status == STATUS_DATA_OVERRUN, "overlength MODE_SENSE10 status 0x%lx", (unsigned long)Status);

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: data-overrun recovery reads big-endian allocation lengths in the right direction");
        return CheckResult;
    }
}
