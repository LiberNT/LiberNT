/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The reads of a HID device wait through a sleep and get the first report after it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/hid/hidclass/hidclass.c"
#define HidClassFDO_DispatchRequest SendToMinidriver
#include "drivers/hid/hidclass/fdo.c"
#undef HidClassFDO_DispatchRequest
#include <hostrt.h>

static HIDCLASS_DRIVER_EXTENSION DriverExtension;
static HIDCLASS_FDO_EXTENSION Fdo;
static HIDCLASS_PDO_DEVICE_EXTENSION Pdo;
static HIDCLASS_FILEOP_CONTEXT File;
static HIDP_COLLECTION_DESC Collection;
static HIDP_REPORT_IDS Report;
static DEVICE_OBJECT FdoDevice, PdoDevice;
static FILE_OBJECT FileObject;
static PIRP Under, Power;
static int Sent;

/* The minidriver keeps the read and the power request until the test ends them */
static NTSTATUS NTAPI TakeRead(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &FdoDevice && !Under);
    IoMarkIrpPending(Irp);
    Under = Irp;
    Sent++;
    return STATUS_PENDING;
}

NTSTATUS HidClassFDO_DispatchRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &FdoDevice && !Power);
    IoSetNextIrpStackLocation(Irp);
    IoMarkIrpPending(Irp);
    Power = Irp;
    return STATUS_PENDING;
}

PHIDP_COLLECTION_DESC HidClassPDO_GetCollectionDescription(PHIDP_DEVICE_DESC DeviceDescription, ULONG CollectionNumber)
{
    (void)DeviceDescription;
    (void)CollectionNumber;
    return &Collection;
}

BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID Argument1, PVOID Argument2)
{
    HOST_CHECK(Dpc == &Fdo.ReadDpc && !Dpc->DpcData);
    (void)Argument1;
    (void)Argument2;
    Dpc->DpcData = Dpc;
    return TRUE;
}

static VOID RunDpc(VOID)
{
    KIRQL Old = HostIrql;
    if (!Fdo.ReadDpc.DpcData)
        return;
    Fdo.ReadDpc.DpcData = NULL;
    HostIrql = DISPATCH_LEVEL;
    HidClassFDO_ReadDpc(&Fdo.ReadDpc, &FdoDevice, NULL, NULL);
    HostIrql = Old;
}

static VOID EndRead(NTSTATUS Status, UCHAR Value)
{
    PIRP Irp = Under;
    HOST_CHECK_MSG(Irp != NULL, "the device has no read");
    if (!Irp)
        return;
    Under = NULL;
    if (NT_SUCCESS(Status))
        memset(Irp->UserBuffer, Value, 4);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? 4 : 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    RunDpc();
}

static VOID SendPower(SYSTEM_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HOST_CHECK(HidClass_Power(&FdoDevice, Irp) == STATUS_PENDING);
    HOST_CHECK(Power == Irp);
}

static NTSTATUS NTAPI TakePnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &FdoDevice);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static VOID SurpriseRemove(VOID)
{
    PIRP Irp = HostAllocateIrp(3);
    ULONG Before = HostCompletedIrps;

    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_SURPRISE_REMOVAL;
    HOST_CHECK(HidClassFDO_PnP(&FdoDevice, Irp) == STATUS_SUCCESS && HostCompletedIrps > Before);
}

static VOID EndPower(VOID)
{
    PIRP Irp = Power;
    ULONG Before = HostCompletedIrps;
    Power = NULL;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HOST_CHECK_MSG(HostCompletedIrps == Before + 1, "the power request is not completed");
    free(Irp);
    RunDpc();
}

/* One read of a program */
static struct { PIRP Irp; IO_STATUS_BLOCK Status; UCHAR Buffer[4]; } Reader;

static VOID Read(VOID)
{
    PIO_STACK_LOCATION Stack;
    Reader.Irp = HostAllocateIrp(1);
    Reader.Status.Status = STATUS_PENDING;
    Reader.Irp->UserIosb = &Reader.Status;
    Reader.Irp->AssociatedIrp.SystemBuffer = Reader.Buffer;
    Stack = IoGetCurrentIrpStackLocation(Reader.Irp);
    Stack->MajorFunction = IRP_MJ_READ;
    Stack->FileObject = &FileObject;
    Stack->Parameters.Read.Length = sizeof(Reader.Buffer);
    HOST_CHECK(HidClass_Read(&PdoDevice, Reader.Irp) == STATUS_PENDING);
}

static VOID Start(BOOLEAN Polled)
{
    memset(&Fdo, 0, sizeof(Fdo));
    memset(&Pdo, 0, sizeof(Pdo));
    memset(&File, 0, sizeof(File));
    Under = Power = NULL;
    Sent = 0;
    HostIrql = PASSIVE_LEVEL;
    DriverExtension.DevicesArePolled = Polled;
    DriverExtension.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = TakeRead;
    DriverExtension.MajorFunction[IRP_MJ_PNP] = TakePnp;
    FdoDevice.DeviceExtension = &Fdo;
    FdoDevice.StackSize = 3;
    PdoDevice.DeviceExtension = &Pdo;
    Report.CollectionNumber = 1;
    Report.InputLength = 4;
    Collection.InputLength = 4;
    Fdo.Common.IsFDO = TRUE;
    Fdo.Common.DriverExtension = &DriverExtension;
    Fdo.Common.DeviceDescription.ReportIDs = &Report;
    Fdo.Common.DeviceDescription.ReportIDsLength = 1;
    Pdo.FDODeviceExtension = &Fdo;
    Pdo.FDODeviceObject = &FdoDevice;
    Pdo.CollectionNumber = 1;
    File.DeviceExtension = &Pdo;
    InitializeListHead(&File.PendingReads);
    FileObject.FsContext = &File;
    HidClassFDO_InitializeRead(&FdoDevice);
    HOST_CHECK(HidClassFDO_StartRead(&FdoDevice) == STATUS_SUCCESS);
    InsertTailList(&Fdo.OpenFileList, &File.FdoListEntry);
}

static VOID Waits(const char *What)
{
    HOST_CHECK_MSG(Reader.Status.Status == STATUS_PENDING, "%s: the read ended with %08x", What, (unsigned)Reader.Status.Status);
}

static VOID Gets(UCHAR Value, const char *What)
{
    HOST_CHECK_MSG(Reader.Status.Status == STATUS_SUCCESS && Reader.Buffer[3] == Value, "%s: the read has status %08x", What, (unsigned)Reader.Status.Status);
}

int main(void)
{
    int Round;

    /* The bus cancels the read for the sleep, as the USB port driver does; several sleeps in a row */
    Start(FALSE);
    Read();
    for (Round = 1; Round <= 3; Round++)
    {
        SendPower(PowerSystemSleeping3);
        EndPower();
        EndRead(STATUS_CANCELLED, 0);
        Waits("asleep");
        HOST_CHECK_MSG(!Under && Sent == Round * 2 - 1, "a read is sent to a sleeping device");
        SendPower(PowerSystemWorking);
        HOST_CHECK_MSG(!Under, "a read is sent before the bus is back");
        EndPower();
        EndRead(STATUS_SUCCESS, (UCHAR)Round);
        Gets((UCHAR)Round, "after the sleep");
        Read();
    }

    /* The cancelled read comes back only after the system works again */
    Start(FALSE);
    Read();
    SendPower(PowerSystemSleeping3);
    EndPower();
    SendPower(PowerSystemWorking);
    EndPower();
    HOST_CHECK(Sent == 1);
    EndRead(STATUS_CANCELLED, 0);
    Waits("cancelled late");
    EndRead(STATUS_SUCCESS, 7);
    Gets(7, "cancelled late");

    /* The bus sets the device up again before the system works, or just after, and its old read ends as if it were gone */
    for (Round = 0; Round < 2; Round++)
    {
        Start(FALSE);
        Read();
        SendPower(PowerSystemSleeping3);
        EndPower();
        if (Round == 0)
            EndRead(STATUS_DEVICE_NOT_CONNECTED, 0);
        SendPower(PowerSystemWorking);
        EndPower();
        if (Round == 1)
            EndRead(STATUS_DEVICE_NOT_CONNECTED, 0);
        Waits("set up again");
        EndRead(STATUS_SUCCESS, 6);
        Gets(6, "set up again");
    }

    /* A read the bus kept goes on */
    Start(FALSE);
    Read();
    SendPower(PowerSystemSleeping3);
    EndPower();
    SendPower(PowerSystemWorking);
    EndPower();
    HOST_CHECK(Sent == 1);
    EndRead(STATUS_SUCCESS, 8);
    Gets(8, "kept through the sleep");

    /* A program that reads during the sleep waits as well */
    Start(FALSE);
    SendPower(PowerSystemSleeping3);
    EndPower();
    Read();
    HOST_CHECK_MSG(!Under, "a read is sent to a sleeping device");
    SendPower(PowerSystemWorking);
    EndPower();
    EndRead(STATUS_SUCCESS, 9);
    Gets(9, "read during the sleep");

    /* A device that is gone after the sleep ends the read */
    Start(FALSE);
    Read();
    SendPower(PowerSystemSleeping3);
    EndPower();
    EndRead(STATUS_CANCELLED, 0);
    SendPower(PowerSystemWorking);
    EndPower();
    EndRead(STATUS_DEVICE_NOT_CONNECTED, 0);
    HOST_CHECK(Reader.Status.Status == STATUS_DEVICE_NOT_CONNECTED && !Under);

    /* Without a sleep a cancelled read is still final */
    Start(FALSE);
    Read();
    EndRead(STATUS_CANCELLED, 0);
    HOST_CHECK(Reader.Status.Status == STATUS_CANCELLED && !Under);

    /* A device that is removed while it sleeps is not read again */
    Start(FALSE);
    Read();
    SendPower(PowerSystemSleeping3);
    EndPower();
    EndRead(STATUS_CANCELLED, 0);
    HidClassFDO_StopRead(&FdoDevice, TRUE);
    HOST_CHECK(Reader.Status.Status == STATUS_DEVICE_NOT_CONNECTED);
    SendPower(PowerSystemWorking);
    EndPower();
    HOST_CHECK(!Under && Sent == 1);

    /* Nor is one that is unplugged before, during or after the wake; Round 3 has no sleep */
    for (Round = 0; Round <= 3; Round++)
    {
        Start(FALSE);
        Read();
        if (Round < 3)
        {
            SendPower(PowerSystemSleeping3);
            EndPower();
            EndRead(STATUS_CANCELLED, 0);
        }
        if (Round == 0)
            SurpriseRemove();
        if (Round < 3)
            SendPower(PowerSystemWorking);
        if (Round == 1)
            SurpriseRemove();
        if (Round < 3)
            EndPower();
        if (Round >= 2)
        {
            SurpriseRemove();
            EndRead(STATUS_CANCELLED, 0);
        }
        HOST_CHECK_MSG(!Under && Sent == (Round == 2 ? 2 : 1), "round %d: %d reads for a device that is gone", Round, Sent);
        HOST_CHECK_MSG(Reader.Status.Status == STATUS_DEVICE_NOT_CONNECTED, "round %d: the read has status %08x", Round,
                       (unsigned)Reader.Status.Status);
        if (Under)
            EndRead(STATUS_DEVICE_NOT_CONNECTED, 0);
        HidClassFDO_StopRead(&FdoDevice, TRUE);
        HOST_CHECK(!Fdo.ReadIrp && !Fdo.ReadBuffer);
    }

    /* A polled device is polled again */
    Start(TRUE);
    Read();
    Fdo.ReadDpc.DpcData = &Fdo.ReadDpc;
    RunDpc();
    SendPower(PowerSystemSleeping3);
    EndPower();
    EndRead(STATUS_CANCELLED, 0);
    Waits("polled, asleep");
    SendPower(PowerSystemWorking);
    EndPower();
    EndRead(STATUS_SUCCESS, 10);
    Gets(10, "polled, after the sleep");
    return HOST_CHECK_DONE();
}
