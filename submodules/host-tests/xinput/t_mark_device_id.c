/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The XInput filter marks the identifier of a Bluetooth gamepad and leaves every other request alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/hid/xinputhid/xinputhid.c"
#include <stdio.h>

static ULONG Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

static DEVICE_OBJECT Bus;
static PDEVICE_OBJECT Filter;
static PCWSTR BusId;
static NTSTATUS BusStatus;
static ULONG Forwarded, Completed, Detached, Deleted, Held, Waited;
static BOOLEAN Removed;

NTSTATUS IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Size, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *Device)
{
    static ULONG_PTR Storage[(sizeof(DEVICE_OBJECT) + sizeof(XIH_EXTENSION)) / sizeof(ULONG_PTR) + 2];

    CHECK(!Name && !Exclusive);
    memset(Storage, 0, sizeof(Storage));
    Filter = (PDEVICE_OBJECT)Storage;
    Filter->DeviceExtension = Filter + 1;
    Filter->DriverObject = Driver;
    Filter->Flags = DO_DEVICE_INITIALIZING;
    Filter->StackSize = 2;
    *Device = Filter;
    return STATUS_SUCCESS;
}

NTSTATUS IoAttachDeviceToDeviceStackSafe(PDEVICE_OBJECT Source, PDEVICE_OBJECT Target, PDEVICE_OBJECT *Attached)
{
    CHECK(Source == Filter && Target == &Bus);
    *Attached = Target;
    return BusStatus;
}

VOID IoDetachDevice(PDEVICE_OBJECT Target) { CHECK(Target == &Bus && !Deleted); ++Detached; }
VOID IoDeleteDevice(PDEVICE_OBJECT Device) { CHECK(Device == Filter); ++Deleted; }
VOID IoInitializeRemoveLockEx(PIO_REMOVE_LOCK Lock, ULONG Tag, ULONG Minutes, ULONG Mark, ULONG Size) { Removed = FALSE; Held = 0; }
NTSTATUS IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    if (Removed)
        return STATUS_DELETE_PENDING;
    ++Held;
    return STATUS_SUCCESS;
}
VOID IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size) { CHECK(Held == 1); --Held; }
VOID IoReleaseRemoveLockAndWaitEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size) { CHECK(Held == 1); --Held; ++Waited; Removed = TRUE; }

static NTSTATUS AnswerAsBus(PIRP Irp)
{
    ++Forwarded;
    if (BusId && NT_SUCCESS(BusStatus))
    {
        SIZE_T Size = (wcslen(BusId) + 1) * sizeof(WCHAR);
        PVOID Copy = ExAllocatePoolWithTag(PagedPool, Size, 'suBT');

        memcpy(Copy, BusId, Size);
        Irp->IoStatus.Information = (ULONG_PTR)Copy;
    }
    Irp->IoStatus.Status = BusStatus;
    return BusStatus;
}

BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT Device, PIRP Irp) { CHECK(Device == &Bus); AnswerAsBus(Irp); return TRUE; }
NTSTATUS IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { CHECK(Device == &Bus); return AnswerAsBus(Irp); }
NTSTATUS PoCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { return IofCallDriver(Device, Irp); }
VOID IofCompleteRequest(PIRP Irp, CCHAR Boost) { ++Completed; }

static NTSTATUS
Send(PDRIVER_OBJECT Driver, UCHAR Major, UCHAR Minor, BUS_QUERY_ID_TYPE Type, PWCHAR *Id)
{
    PIRP Irp = IoAllocateIrp(3, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->MinorFunction = Minor;
    Stack->Parameters.QueryId.IdType = Type;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Forwarded = Completed = 0;
    Status = Driver->MajorFunction[Major](Filter, Irp);
    CHECK(Irp->IoStatus.Status == Status);
    CHECK(Held == 0);
    *Id = (PWCHAR)Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    return Status;
}

static VOID
ExpectId(PDRIVER_OBJECT Driver, ULONG Line, BUS_QUERY_ID_TYPE Type, PCWSTR Id, NTSTATUS Answer, PCWSTR Expected)
{
    ULONG Before = Failures;
    PWCHAR Result;

    BusId = Id;
    BusStatus = Answer;
    CHECK(Send(Driver, IRP_MJ_PNP, IRP_MN_QUERY_ID, Type, &Result) == Answer);
    CHECK(Forwarded == 1);
    CHECK(Completed == (Type == BusQueryDeviceID));
    CHECK(Expected ? Result && !wcscmp(Result, Expected) : !Result);
    if (Result)
        ExFreePool(Result);
    if (Failures != Before)
        printf("  from line %u\n", Line);
}
#define EXPECT(...) ExpectId(&Driver, __LINE__, __VA_ARGS__)

int
main(void)
{
    static const WCHAR Classic[] = L"BTHENUM\\{00001124-0000-1000-8000-00805f9b34fb}_VID&0002045e_PID&02e0";
    static const WCHAR LowEnergy[] = L"BTHLEDevice\\{00001812-0000-1000-8000-00805f9b34fb}_Dev_VID&02045e_PID&0b13";
    DRIVER_EXTENSION Extension = {0};
    DRIVER_OBJECT Driver = {0};
    UNICODE_STRING Path = {0};
    PWCHAR Id;

    Driver.DriverExtension = &Extension;
    Bus.DeviceType = FILE_DEVICE_BLUETOOTH;
    Bus.Flags = DO_DIRECT_IO | DO_POWER_PAGABLE | DO_BUS_ENUMERATED_DEVICE;
    CHECK(DriverEntry(&Driver, &Path) == STATUS_SUCCESS);
    CHECK(Extension.AddDevice && Driver.DriverUnload);

    BusStatus = STATUS_NO_SUCH_DEVICE;
    CHECK(Extension.AddDevice(&Driver, &Bus) == STATUS_NO_SUCH_DEVICE);
    CHECK(Deleted == 1 && !Detached);
    Deleted = 0;
    BusStatus = STATUS_SUCCESS;
    CHECK(Extension.AddDevice(&Driver, &Bus) == STATUS_SUCCESS);
    CHECK(Filter->Flags == (DO_DIRECT_IO | DO_POWER_PAGABLE));
    CHECK(Filter->DeviceType == FILE_DEVICE_BLUETOOTH);

    EXPECT(BusQueryDeviceID, Classic, STATUS_SUCCESS, L"BTHENUM\\{00001124-0000-1000-8000-00805f9b34fb}_VID&0002045e_PID&02e0&IG_00");
    EXPECT(BusQueryDeviceID, LowEnergy, STATUS_SUCCESS, L"BTHLEDevice\\{00001812-0000-1000-8000-00805f9b34fb}_Dev_VID&02045e_PID&0b13&IG_00");
    EXPECT(BusQueryDeviceID, L"BTHENUM\\Device&IG_01", STATUS_SUCCESS, L"BTHENUM\\Device&IG_01");
    EXPECT(BusQueryDeviceID, NULL, STATUS_SUCCESS, NULL);
    EXPECT(BusQueryDeviceID, Classic, STATUS_NO_SUCH_DEVICE, NULL);
    EXPECT(BusQueryHardwareIDs, Classic, STATUS_SUCCESS, Classic);
    EXPECT(BusQueryCompatibleIDs, Classic, STATUS_SUCCESS, Classic);
    EXPECT(BusQueryInstanceID, L"8&1&0&0000", STATUS_SUCCESS, L"8&1&0&0000");

    BusId = NULL;
    BusStatus = STATUS_SUCCESS;
    CHECK(Send(&Driver, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0, 0, &Id) == STATUS_SUCCESS && Forwarded == 1 && !Completed);
    CHECK(Send(&Driver, IRP_MJ_POWER, IRP_MN_SET_POWER, 0, &Id) == STATUS_SUCCESS && Forwarded == 1 && !Completed);
    CHECK(Send(&Driver, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, &Id) == STATUS_SUCCESS && Forwarded == 1 && !Completed);
    CHECK(!Waited && !Detached && !Deleted);
    CHECK(Send(&Driver, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE, 0, &Id) == STATUS_SUCCESS && Forwarded == 1 && !Completed);
    CHECK(Waited == 1 && Detached == 1 && Deleted == 1);
    CHECK(Send(&Driver, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0, 0, &Id) == STATUS_DELETE_PENDING && !Forwarded && Completed == 1);
    CHECK(Send(&Driver, IRP_MJ_POWER, IRP_MN_SET_POWER, 0, &Id) == STATUS_DELETE_PENDING && !Forwarded && Completed == 1);
    CHECK(Send(&Driver, IRP_MJ_PNP, IRP_MN_START_DEVICE, 0, &Id) == STATUS_DELETE_PENDING && !Forwarded && Completed == 1);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
