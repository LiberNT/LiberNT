/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data-overrun recovery reads big-endian SCSI allocation lengths in the right direction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/classpnp/class.c"
#include <hostrt.h>
#include <string.h>

/*
 * The system error log is observed, not written: a short or exact reply to these commands
 * is a success, and even a true overrun of them is not an event worth the system log.
 */
static ULONG SystemLogEntries, SystemLogWrites;

PVOID NTAPI IoAllocateErrorLogEntry(PVOID IoObject, UCHAR EntrySize)
{
    SystemLogEntries++;
    return NULL;
}

VOID NTAPI IoWriteErrorLogEntry(PVOID ElEntry)
{
    SystemLogWrites++;
}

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

static VOID SetupOverrunSrb(PSCSI_REQUEST_BLOCK Srb, UCHAR CdbLength, ULONG DataTransferLength)
{
    RtlZeroMemory(Srb, sizeof(*Srb));
    Srb->Length = sizeof(*Srb);
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->SrbStatus = SRB_STATUS_DATA_OVERRUN;
    Srb->ScsiStatus = SCSISTAT_GOOD;
    Srb->CdbLength = CdbLength;
    Srb->DataTransferLength = DataTransferLength;
    Srb->SenseInfoBuffer = NULL;
    Srb->SenseInfoBufferLength = 0;
}

/* The two command families whose allocation lengths the overrun recovery decodes */
#define FAMILY_MODE_SENSE10 0
#define FAMILY_RECEIVE_TOKEN_INFORMATION 1

static VOID BuildCdb(ULONG Family, PCDB Cdb, ULONG AllocationLength)
{
    if (Family == FAMILY_MODE_SENSE10)
    {
        Cdb->MODE_SENSE10.OperationCode = SCSIOP_MODE_SENSE10;
        Cdb->MODE_SENSE10.AllocationLength[0] = (UCHAR)(AllocationLength >> 8);
        Cdb->MODE_SENSE10.AllocationLength[1] = (UCHAR)AllocationLength;
    }
    else
    {
        Cdb->RECEIVE_TOKEN_INFORMATION.OperationCode = SCSIOP_RECEIVE_ROD_TOKEN_INFORMATION;
        Cdb->RECEIVE_TOKEN_INFORMATION.ServiceAction = SERVICE_ACTION_RECEIVE_TOKEN_INFORMATION;
        Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[0] = (UCHAR)(AllocationLength >> 24);
        Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[1] = (UCHAR)(AllocationLength >> 16);
        Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[2] = (UCHAR)(AllocationLength >> 8);
        Cdb->RECEIVE_TOKEN_INFORMATION.AllocationLength[3] = (UCHAR)AllocationLength;
    }
}

static PCSTR FamilyName(ULONG Family)
{
    return Family == FAMILY_MODE_SENSE10 ? "MODE_SENSE(10)" : "RECEIVE TOKEN INFORMATION";
}

/*
 * One underrun or overrun of a command of the family: the device answered with fewer bytes
 * than the buffer holds (or exactly as many, or one more) and the port reports the overrun.
 * A short or exact reply is a success that nothing is logged for; a longer reply keeps the
 * overrun status and is remembered in the driver's internal error log. No request is retried,
 * no system event is written and the command bytes do not change.
 */
static VOID CheckCase(ULONG Family, ULONG DataTransferLength, ULONG AllocationLength,
                      NTSTATUS ExpectedStatus, ULONG ExpectedInternalLogs, PCSTR Name)
{
    TEST_DEVICE Test;
    SCSI_REQUEST_BLOCK Srb;
    UCHAR OriginalCdb[16];
    NTSTATUS Status = 0;
    ULONG RetryInterval = 0;
    BOOLEAN Retry;
    ULONG InternalLogs;
    ULONG SystemEntriesBefore = SystemLogEntries, SystemWritesBefore = SystemLogWrites;
    PCDB Cdb;

    SetupDevice(&Test);
    SetupOverrunSrb(&Srb, Family == FAMILY_MODE_SENSE10 ? 10 : 16, DataTransferLength);
    Cdb = (PCDB)Srb.Cdb;
    BuildCdb(Family, Cdb, AllocationLength);
    memcpy(OriginalCdb, Srb.Cdb, sizeof(Srb.Cdb));

    Retry = ClassInterpretSenseInfo(&Test.Device, &Srb, IRP_MJ_READ, 0, 0, &Status, &RetryInterval);
    InternalLogs = Test.PrivateData.ErrorLogNextIndex;

    printf("%s %s: transfer=%u allocation=%u status=0x%lx retry=%d internallogs=%u cdbchanged=%d\n",
           FamilyName(Family), Name, DataTransferLength, AllocationLength, (unsigned long)Status,
           (int)Retry, InternalLogs, memcmp(OriginalCdb, Srb.Cdb, sizeof(Srb.Cdb)) != 0);

    HOST_CHECK_MSG(Status == ExpectedStatus, "%s %s: status 0x%lx, expected 0x%lx", FamilyName(Family), Name,
                   (unsigned long)Status, (unsigned long)ExpectedStatus);
    HOST_CHECK_MSG(Retry == FALSE, "%s %s: the request is retried", FamilyName(Family), Name);
    HOST_CHECK_MSG(RetryInterval == 0, "%s %s: the retry interval is %u", FamilyName(Family), Name, RetryInterval);
    HOST_CHECK_MSG(InternalLogs == ExpectedInternalLogs, "%s %s: %u internal error log entries, expected %u",
                   FamilyName(Family), Name, InternalLogs, ExpectedInternalLogs);
    HOST_CHECK_MSG(SystemLogEntries == SystemEntriesBefore && SystemLogWrites == SystemWritesBefore,
                   "%s %s: the system error log was written", FamilyName(Family), Name);
    HOST_CHECK_MSG(memcmp(OriginalCdb, Srb.Cdb, sizeof(Srb.Cdb)) == 0, "%s %s: the command bytes changed",
                   FamilyName(Family), Name);
}

int main(void)
{
    /*
     * The eight cases of the regression: both command families, an empty reply and a reply
     * one byte short, exact and one byte over the allocation length the command carries.
     * The allocation lengths are the ones the sliced probe used: 0x102 in the two bytes of
     * MODE SENSE(10), 0x10203 in the four bytes of RECEIVE TOKEN INFORMATION.
     */
    ULONG Family;

    for (Family = 0; Family < 2; Family++)
    {
        ULONG AllocationLength = Family == FAMILY_MODE_SENSE10 ? 0x102 : 0x10203;

        CheckCase(Family, 0, 0, STATUS_SUCCESS, 0, "empty");
        CheckCase(Family, AllocationLength - 1, AllocationLength, STATUS_SUCCESS, 0, "short");
        CheckCase(Family, AllocationLength, AllocationLength, STATUS_SUCCESS, 0, "exact");
        CheckCase(Family, AllocationLength + 1, AllocationLength, STATUS_DATA_OVERRUN, 1, "over");
    }

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: data-overrun recovery reads big-endian allocation lengths in the right direction");
        return CheckResult;
    }
}
