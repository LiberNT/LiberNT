/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IOCTL_SCSI_GET_DUMP_POINTERS returns initialized bytes through the reported length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/ioctl.c"
#include <hostrt.h>
#include <string.h>

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
    SCSI_PORT_DEVICE_EXTENSION PortExtension;
} TEST_DEVICE;

static NTSTATUS RunRequest(TEST_DEVICE *Test, PVOID Output, ULONG OutputLength, PULONG CompletedIrps, ULONG_PTR *Information)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Test, sizeof(*Test));
    Test->Device.DeviceExtension = &Test->PortExtension;
    Test->PortExtension.Common.DeviceObject = &Test->Device;
    Test->PortExtension.Common.IsFDO = TRUE;

    memset(Output, 0xa5, sizeof(DUMP_POINTERS));

    Irp = HostAllocateIrp(1);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = &Test->Device;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_SCSI_GET_DUMP_POINTERS;
    Stack->Parameters.DeviceIoControl.InputBufferLength = 0;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Irp->AssociatedIrp.SystemBuffer = Output;

    *CompletedIrps = HostCompletedIrps;
    Status = ScsiPortDeviceControl(&Test->Device, Irp);
    *CompletedIrps = HostCompletedIrps - *CompletedIrps;
    *Information = Irp->IoStatus.Information;
    free(Irp);
    return Status;
}

static BOOLEAN SpareIsZero(const DUMP_POINTERS *DumpPointers)
{
    return DumpPointers->Spare1[0] == 0 && DumpPointers->Spare1[1] == 0;
}

int main(void)
{
    TEST_DEVICE Test;
    DUMP_POINTERS DumpPointers;
    NTSTATUS Status;
    ULONG CompletedIrps;
    ULONG_PTR Information;

    HOST_CHECK_MSG(sizeof(DUMP_POINTERS) == 56, "DUMP_POINTERS size is %u", (unsigned int)sizeof(DUMP_POINTERS));
    HOST_CHECK_MSG(FIELD_OFFSET(DUMP_POINTERS, DeviceObject) == 48,
                   "DeviceObject offset is %u", (unsigned int)FIELD_OFFSET(DUMP_POINTERS, DeviceObject));

    Status = RunRequest(&Test, &DumpPointers, sizeof(DumpPointers), &CompletedIrps, &Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Test.Device.DeviceExtension == &Test.PortExtension, "the test device extension changed");
    HOST_CHECK_MSG(CompletedIrps == 1, "%lu IRPs completed", (unsigned long)CompletedIrps);
    HOST_CHECK_MSG(Information == sizeof(DumpPointers), "Information is %lu", (unsigned long)Information);
    HOST_CHECK_MSG(DumpPointers.DeviceObject == &Test.Device, "DeviceObject is %p", DumpPointers.DeviceObject);

    HOST_CHECK_MSG(DumpPointers.AdapterObject == NULL, "AdapterObject is %p", DumpPointers.AdapterObject);
    HOST_CHECK_MSG(DumpPointers.MappedRegisterBase == NULL, "MappedRegisterBase is %p", DumpPointers.MappedRegisterBase);
    HOST_CHECK_MSG(DumpPointers.DumpData == NULL, "DumpData is %p", DumpPointers.DumpData);
    HOST_CHECK_MSG(DumpPointers.CommonBufferVa == NULL, "CommonBufferVa is %p", DumpPointers.CommonBufferVa);
    HOST_CHECK_MSG(DumpPointers.CommonBufferPa.QuadPart == 0, "CommonBufferPa is 0x%llx", (unsigned long long)DumpPointers.CommonBufferPa.QuadPart);
    HOST_CHECK_MSG(DumpPointers.CommonBufferSize == 0, "CommonBufferSize is 0x%lx", (unsigned long)DumpPointers.CommonBufferSize);
    HOST_CHECK_MSG(DumpPointers.AllocateCommonBuffers == FALSE, "AllocateCommonBuffers is %u", DumpPointers.AllocateCommonBuffers);
    HOST_CHECK_MSG(DumpPointers.UseDiskDump == FALSE, "UseDiskDump is %u", DumpPointers.UseDiskDump);
    HOST_CHECK_MSG(SpareIsZero(&DumpPointers), "Spare1 is %02x %02x", DumpPointers.Spare1[0], DumpPointers.Spare1[1]);

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: IOCTL_SCSI_GET_DUMP_POINTERS initializes every byte it reports");
        return CheckResult;
    }
}
