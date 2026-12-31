/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the requests sent to the SAC device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/sacdrv.h"
#include "hostrt.h"
#include "drivers/sac/driver/init.c"
#include "drivers/sac/driver/dispatch.c"

ULONG SACDebug;
PCHAR SerialPortBuffer;
LONG SerialPortConsumerIndex, SerialPortProducerIndex;

static PDEVICE_OBJECT Device;
static HEADLESS_TERM_PORT_TYPE PortType;
static const UCHAR *Received;
static ULONG FreedDevices, FreedDrivers;

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Request, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer, PSIZE_T OutputBufferSize)
{
    if (Request == HeadlessCmdQueryInformation)
    {
        PHEADLESS_RSP_QUERY_INFO Information = OutputBuffer;

        memset(Information, 0, sizeof(*Information));
        Information->PortType = PortType;
        Information->Serial.TerminalAttached = TRUE;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Request == HeadlessCmdGetByte && *OutputBufferSize == sizeof(HEADLESS_RSP_GET_BYTE));
    ((PHEADLESS_RSP_GET_BYTE)OutputBuffer)->Value = *Received;
    if (*Received)
        Received++;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI InitializeGlobalData(PUNICODE_STRING RegistryPath, PDRIVER_OBJECT DriverObject)
{
    return TRUE;
}

BOOLEAN NTAPI InitializeDeviceData(PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;

    Device = DeviceObject;
    KeInitializeEvent(&Extension->Event, SynchronizationEvent, FALSE);
    Extension->PriorityBoost = IO_SERIAL_INCREMENT;
    Extension->Initialized = TRUE;
    return TRUE;
}

VOID NTAPI FreeDeviceData(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == Device);
    FreedDevices++;
}

VOID NTAPI DeleteGlobalData(VOID)
{
    FreedDrivers++;
}

NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == Device);
    return STATUS_SUCCESS;
}

static VOID Send(PDRIVER_OBJECT Driver, UCHAR MajorFunction, NTSTATUS Expected, PCSTR When)
{
    PIRP Irp = HostAllocateIrp(1);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = MajorFunction;
    IoGetCurrentIrpStackLocation(Irp)->DeviceObject = Device;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0x55;
    Status = Driver->MajorFunction[MajorFunction](Device, Irp);
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "%s, request 0x%x was returned with 0x%x and not completed", When,
                   MajorFunction, (unsigned)Status);
    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Status && !Irp->IoStatus.Information,
                   "%s, request 0x%x gave 0x%x, status 0x%x, information 0x%llx, not 0x%x", When, MajorFunction, (unsigned)Status,
                   (unsigned)Irp->IoStatus.Status, (unsigned long long)Irp->IoStatus.Information, (unsigned)Expected);
    free(Irp);
}

static VOID TestRequests(PDRIVER_OBJECT Driver)
{
    PSAC_DEVICE_EXTENSION Extension = Device->DeviceExtension;
    UCHAR Major;

    for (Major = 0; Major <= IRP_MJ_MAXIMUM_FUNCTION; Major++)
    {
        PDRIVER_DISPATCH Expected = Major == IRP_MJ_DEVICE_CONTROL ? DispatchDeviceControl :
                                    Major == IRP_MJ_SHUTDOWN ? DispatchShutdownControl : Dispatch;

        HOST_CHECK_MSG(Driver->MajorFunction[Major] == Expected, "request 0x%x goes to %p, not %p", Major,
                       (void *)Driver->MajorFunction[Major], (void *)Expected);
        Driver->MajorFunction[Major] = Expected;
    }

    for (Major = 0; Major <= IRP_MJ_MAXIMUM_FUNCTION; Major++)
    {
        switch (Major)
        {
            case IRP_MJ_CREATE:
            case IRP_MJ_CLOSE:
            case IRP_MJ_CLEANUP:
            case IRP_MJ_SHUTDOWN:
                Send(Driver, Major, STATUS_SUCCESS, "started");
                break;
            case IRP_MJ_DEVICE_CONTROL:
                Send(Driver, Major, STATUS_INVALID_DEVICE_REQUEST, "started");
                break;
            default:
                Send(Driver, Major, STATUS_NOT_IMPLEMENTED, "started");
                break;
        }
    }

    Extension->Initialized = FALSE;
    Send(Driver, IRP_MJ_CREATE, STATUS_INVALID_DEVICE_STATE, "not started");
    Send(Driver, IRP_MJ_CLOSE, STATUS_INVALID_DEVICE_STATE, "not started");
    Extension->Initialized = TRUE;
}

static VOID TestReceive(VOID)
{
    static CHAR Buffer[SAC_SERIAL_PORT_BUFFER_SIZE];
    PSAC_DEVICE_EXTENSION Extension = Device->DeviceExtension;

    SerialPortBuffer = Buffer;
    SerialPortProducerIndex = SAC_SERIAL_PORT_BUFFER_SIZE - 1;
    HostIrql = DISPATCH_LEVEL;
    Received = (const UCHAR *)"";
    TimerDpcRoutine(NULL, Extension, NULL, NULL);
    HOST_CHECK(!KeReadStateEvent(&Extension->Event) && SerialPortProducerIndex == SAC_SERIAL_PORT_BUFFER_SIZE - 1);
    Received = (const UCHAR *)"abc";
    TimerDpcRoutine(NULL, Extension, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(KeReadStateEvent(&Extension->Event) && SerialPortProducerIndex == 2);
    HOST_CHECK(Buffer[SAC_SERIAL_PORT_BUFFER_SIZE - 1] == 'a' && Buffer[0] == 'b' && Buffer[1] == 'c' && !Buffer[2]);
}

int main(void)
{
    static DRIVER_OBJECT Driver;
    UNICODE_STRING Path = { 0 };

    PortType = HeadlessUndefinedPortType;
    HOST_CHECK(DriverEntry(&Driver, &Path) == STATUS_PLUGPLAY_NO_DEVICE && !Driver.DeviceObject);
    PortType = HeadlessSerialPort;
    HOST_CHECK(DriverEntry(&Driver, &Path) == STATUS_SUCCESS && Driver.DeviceObject == Device);
    TestRequests(&Driver);
    TestReceive();
    Driver.DriverUnload(&Driver);
    HOST_CHECK(!Driver.DeviceObject && FreedDevices == 1 && FreedDrivers == 1);
    return HOST_CHECK_DONE();
}
