/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB miniport registers, gets a device for each of its controllers and is unloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/debug.c"
#include <hostrt.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#define MINIPORT_EXTENSION_SIZE 0x1230
#define FIRST_PACKET_LENGTH FIELD_OFFSET(USBPORT_REGISTRATION_PACKET, RH_ChirpRootPort)
#define BLOCKS (LONG)(HostPoolAllocations - HostPoolFrees)

typedef struct _DRIVER
{
    DRIVER_OBJECT Object;
    DRIVER_EXTENSION Extension;
    USBPORT_REGISTRATION_PACKET Packet;
} DRIVER, *PDRIVER;

/* What the system answers */
static ULONG TakenNames;
static NTSTATUS TakenStatus, CreateStatus;
static BOOLEAN FailAttach;
static DEVICE_OBJECT Bus, Pdo;

/* What happened */
static ULONG AskedNames, Created, Deleted, Attached, Unloaded;
static ULONG LastExtensionSize;
static WCHAR LastName[64];
static PDEVICE_OBJECT LastDevice;
static PUSB2_HC_EXTENSION InitializedUsb2;
static ULONG_PTR BugCheck[5];
static jmp_buf BugCheckReturn;

/* The parts of the driver that a miniport or the system gets the address of */
NTSTATUS NTAPI USBPORT_Dispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
ULONG NTAPI USBPORT_InvalidateRootHub(PVOID MiniPortExtension) { return 1; }
VOID NTAPI USBPORT_MiniportCompleteTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID TransferParameters,
                                            USBD_STATUS USBDStatus, ULONG TransferLength) { }
ULONG NTAPI USBPORT_CompleteIsoTransfer(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID TransferParameters, ULONG TransferLength) { return 2; }
PVOID NTAPI USBPORT_GetMappedVirtualAddress(ULONG PhysicalAddress, PVOID MiniPortExtension, PVOID MiniPortEndpoint) { return NULL; }
ULONG NTAPI USBPORT_InvalidateController(PVOID MiniPortExtension, ULONG Type) { return 3; }
ULONG NTAPI USBPORT_NotifyDoubleBuffer(PVOID MiniPortExtension, PVOID TransferParameters, PVOID Buffer, SIZE_T Length) { return 4; }

VOID NTAPI USB2_InitController(PUSB2_HC_EXTENSION HcExtension)
{
    InitializedUsb2 = HcExtension;
}

VOID KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    BugCheck[0] = Code;
    BugCheck[1] = P1;
    longjmp(BugCheckReturn, 1);
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, ULONG DeviceType,
                        ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Device;

    HOST_CHECK(DeviceName->Length < sizeof(LastName) && DeviceName->Length == wcslen(DeviceName->Buffer) * sizeof(WCHAR));
    memcpy(LastName, DeviceName->Buffer, DeviceName->Length + sizeof(WCHAR));
    AskedNames++;
    if (TakenNames)
    {
        TakenNames--;
        return TakenStatus;
    }
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;

    LastExtensionSize = DeviceExtensionSize;
    Device = calloc(1, sizeof(*Device) + DeviceExtensionSize);
    Device->DriverObject = DriverObject;
    Device->DeviceExtension = Device + 1;
    Device->DeviceType = DeviceType;
    Device->Characteristics = DeviceCharacteristics;
    Device->Flags = DO_DEVICE_INITIALIZING | DO_DEVICE_HAS_NAME | (Exclusive ? DO_EXCLUSIVE : 0);
    Created++;
    *DeviceObject = LastDevice = Device;
    return STATUS_SUCCESS;
}

VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == LastDevice);
    LastDevice = NULL;
    Deleted++;
    free(DeviceObject);
}

PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice)
{
    HOST_CHECK(TargetDevice == &Pdo && (SourceDevice->Flags & DO_DEVICE_INITIALIZING));
    if (FailAttach)
        return NULL;
    Attached++;
    return &Bus;
}

static VOID NTAPI UnloadMiniport(PDRIVER_OBJECT DriverObject)
{
    PDEVICE_OBJECT Device;

    Unloaded++;
    HOST_CHECK_MSG(DriverObject->DriverExtension->AddDevice(DriverObject, &Pdo) == STATUS_SUCCESS,
                   "the miniport is gone before its own unload routine has run");
    Device = LastDevice;
    if (Device)
        IoDeleteDevice(Device);
}

static MPSTATUS NTAPI ResetDevice(PVOID MiniPortExtension, USHORT Port) { return 0; }
static VOID NTAPI FlushInterrupts(PVOID MiniPortExtension) { }

static NTSTATUS Register(PDRIVER Driver, ULONG Version, ULONG Flags, PDRIVER_UNLOAD Unload)
{
    memset(Driver, 0, sizeof(*Driver));
    memset(&Driver->Packet, 0xCC, sizeof(Driver->Packet));
    Driver->Object.DriverExtension = &Driver->Extension;
    Driver->Object.DriverUnload = Unload;
    Driver->Packet.MiniPortFlags = Flags;
    Driver->Packet.MiniPortExtensionSize = MINIPORT_EXTENSION_SIZE;
    Driver->Packet.ResetDevice = ResetDevice;
    Driver->Packet.FlushInterrupts = FlushInterrupts;
    return USBPORT_RegisterUSBPortDriver(&Driver->Object, Version, &Driver->Packet);
}

static VOID Unregister(PDRIVER Driver)
{
    Driver->Object.DriverUnload(&Driver->Object);
}

static PUSBPORT_DEVICE_EXTENSION AddDevice(PDRIVER Driver, NTSTATUS Expected)
{
    NTSTATUS Status = Driver->Object.DriverExtension->AddDevice(&Driver->Object, &Pdo);

    HOST_CHECK_MSG(Status == Expected, "AddDevice returned %08x, not %08x", (unsigned)Status, (unsigned)Expected);
    return NT_SUCCESS(Status) && LastDevice ? LastDevice->DeviceExtension : NULL;
}

static VOID RemoveDevice(VOID)
{
    if (LastDevice)
        IoDeleteDevice(LastDevice);
}

static VOID TestRegistration(ULONG Version)
{
    static DRIVER Driver;
    PUSBPORT_REGISTRATION_PACKET Packet = &Driver.Packet, Kept;
    PUSBPORT_DEVICE_EXTENSION Extension;
    ULONG i;

    HOST_CHECK(Register(&Driver, Version, 0, NULL) == STATUS_SUCCESS);

#define SERVICE(Field, Routine) HOST_CHECK_MSG((PVOID)Packet->Field == (PVOID)Routine, #Field " is %p", Packet->Field)
    SERVICE(UsbPortDbgPrint, USBPORT_DbgPrint);
    SERVICE(UsbPortTestDebugBreak, USBPORT_TestDebugBreak);
    SERVICE(UsbPortAssertFailure, USBPORT_AssertFailure);
    SERVICE(UsbPortGetMiniportRegistryKeyValue, USBPORT_GetMiniportRegistryKeyValue);
    SERVICE(UsbPortInvalidateRootHub, USBPORT_InvalidateRootHub);
    SERVICE(UsbPortInvalidateEndpoint, USBPORT_InvalidateEndpoint);
    SERVICE(UsbPortCompleteTransfer, USBPORT_MiniportCompleteTransfer);
    SERVICE(UsbPortCompleteIsoTransfer, USBPORT_CompleteIsoTransfer);
    SERVICE(UsbPortLogEntry, USBPORT_LogEntry);
    SERVICE(UsbPortGetMappedVirtualAddress, USBPORT_GetMappedVirtualAddress);
    SERVICE(UsbPortRequestAsyncCallback, USBPORT_RequestAsyncCallback);
    SERVICE(UsbPortReadWriteConfigSpace, USBPORT_ReadWriteConfigSpace);
    SERVICE(UsbPortWait, USBPORT_Wait);
    SERVICE(UsbPortInvalidateController, USBPORT_InvalidateController);
    SERVICE(UsbPortBugCheck, USBPORT_BugCheck);
    SERVICE(UsbPortNotifyDoubleBuffer, USBPORT_NotifyDoubleBuffer);
#undef SERVICE

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
    {
        BOOLEAN IsHandled = i == IRP_MJ_CREATE || i == IRP_MJ_CLOSE || i == IRP_MJ_DEVICE_CONTROL || i == IRP_MJ_PNP ||
                            i == IRP_MJ_INTERNAL_DEVICE_CONTROL || i == IRP_MJ_POWER || i == IRP_MJ_SYSTEM_CONTROL;

        HOST_CHECK_MSG(Driver.Object.MajorFunction[i] == (IsHandled ? USBPORT_Dispatch : NULL), "major function %u", (unsigned)i);
    }

    Extension = AddDevice(&Driver, STATUS_SUCCESS);
    Kept = &Extension->MiniPortInterface->Packet;
    HOST_CHECK(Extension->MiniPortInterface->DriverObject == &Driver.Object && Extension->MiniPortInterface->Version == Version);
    HOST_CHECK(!memcmp(Kept, Packet, FIRST_PACKET_LENGTH) && Kept->FlushInterrupts == FlushInterrupts);
    if (Version < USB20_MINIPORT_INTERFACE_VERSION)
        HOST_CHECK_MSG(!Kept->RH_ChirpRootPort && !Kept->ResetDevice && !Kept->RemoveUsbDevice,
                       "version %u: the driver took what follows the shorter packet, ResetDevice is %p", (unsigned)Version, Kept->ResetDevice);
    else
        HOST_CHECK(!memcmp(Kept, Packet, sizeof(*Packet)) && Kept->ResetDevice == ResetDevice);
    RemoveDevice();
    Unregister(&Driver);
}

static VOID TestRefusedRegistration(VOID)
{
    static DRIVER Driver;
    LONG Blocks = BLOCKS;

    HOST_CHECK(Register(&Driver, 0, 0, UnloadMiniport) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Register(&Driver, 99, 0, UnloadMiniport) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Driver.Object.DriverUnload == UnloadMiniport && !Driver.Extension.AddDevice);
    HostPoolFailAfter = 0;
    HOST_CHECK(Register(&Driver, 200, 0, UnloadMiniport) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    HOST_CHECK(Driver.Object.DriverUnload == UnloadMiniport && !Driver.Extension.AddDevice);
    HOST_CHECK(BLOCKS == Blocks);
}

static VOID TestTwoDrivers(VOID)
{
    static DRIVER First, Second, Stranger;
    PUSBPORT_DEVICE_EXTENSION Extension;
    LONG Blocks = BLOCKS;
    ULONG OldCreated;

    HOST_CHECK(Register(&First, 100, 0, UnloadMiniport) == STATUS_SUCCESS);
    HOST_CHECK(Register(&Second, 200, USB_MINIPORT_FLAGS_USB2, NULL) == STATUS_SUCCESS);

    Extension = AddDevice(&First, STATUS_SUCCESS);
    HOST_CHECK(Extension->MiniPortInterface->DriverObject == &First.Object);
    HOST_CHECK(!Extension->Usb2Extension && !InitializedUsb2);
    RemoveDevice();
    Extension = AddDevice(&Second, STATUS_SUCCESS);
    HOST_CHECK(Extension->MiniPortInterface->DriverObject == &Second.Object);
    HOST_CHECK((PUCHAR)Extension->Usb2Extension == (PUCHAR)(Extension + 1) + MINIPORT_EXTENSION_SIZE);
    HOST_CHECK(InitializedUsb2 == Extension->Usb2Extension);
    HOST_CHECK((PUCHAR)(Extension->Usb2Extension + 1) <= (PUCHAR)Extension + LastExtensionSize);
    InitializedUsb2 = NULL;
    RemoveDevice();

    /* A driver that has not registered has nothing to unload and gets no device */
    Stranger.Object.DriverExtension = &Stranger.Extension;
    OldCreated = Created;
    HOST_CHECK(First.Extension.AddDevice(&Stranger.Object, &Pdo) == STATUS_UNSUCCESSFUL && Created == OldCreated);
    BugCheck[0] = 0;
    if (!setjmp(BugCheckReturn))
        First.Object.DriverUnload(&Stranger.Object);
    HOST_CHECK(BugCheck[0] == BUGCODE_USB_DRIVER && BugCheck[1] == 1);

    Unregister(&First);
    HOST_CHECK(Unloaded == 1 && BLOCKS == Blocks + 1);
    OldCreated = Created;
    HOST_CHECK(Second.Extension.AddDevice(&First.Object, &Pdo) == STATUS_UNSUCCESSFUL && Created == OldCreated);
    Extension = AddDevice(&Second, STATUS_SUCCESS);
    HOST_CHECK(Extension->MiniPortInterface->DriverObject == &Second.Object);
    RemoveDevice();
    Unregister(&Second);
    HOST_CHECK(Unloaded == 1 && BLOCKS == Blocks);
    InitializedUsb2 = NULL;
}

static VOID TestNames(PDRIVER Driver)
{
    static const NTSTATUS Failures[] = { STATUS_INSUFFICIENT_RESOURCES, STATUS_ACCESS_DENIED };
    PUSBPORT_DEVICE_EXTENSION Extension;
    WCHAR Expected[64];
    ULONG i, Old;

    for (i = 0; i < 130; i += 1 + i / 2)
    {
        TakenNames = i;
        TakenStatus = STATUS_OBJECT_NAME_COLLISION;
        Extension = AddDevice(Driver, STATUS_SUCCESS);
        _snwprintf(Expected, RTL_NUMBER_OF(Expected), L"\\Device\\USBFDO-%u", i);
        HOST_CHECK_MSG(!wcscmp(LastName, Expected) && Extension->FdoNameNumber == i, "the name after %u taken ones", (unsigned)i);
        RemoveDevice();
    }

    for (i = 0; i < RTL_NUMBER_OF(Failures); i++)
    {
        CreateStatus = Failures[i];
        TakenNames = 1;
        AskedNames = 0;
        Old = Attached;
        AddDevice(Driver, Failures[i]);
        HOST_CHECK(AskedNames == 2 && Attached == Old);
    }
    CreateStatus = STATUS_SUCCESS;
}

static VOID TestDevice(PDRIVER Driver)
{
    PUSBPORT_DEVICE_EXTENSION Extension = AddDevice(Driver, STATUS_SUCCESS);
    PLIST_ENTRY Lists[] = { &Extension->EndpointList, &Extension->DoneTransferList, &Extension->WorkerList,
                            &Extension->EpStateChangeList, &Extension->MapTransferList, &Extension->DeviceHandleList,
                            &Extension->IdleIrpList, &Extension->BadRequestList, &Extension->EndpointClosedList,
                            &Extension->Aux.TransportRegistrationList, &Extension->Aux.TimeSyncTrackingList };
    ULONG i;

    HOST_CHECK(LastDevice->DeviceType == FILE_DEVICE_CONTROLLER && !(LastDevice->Flags & DO_EXCLUSIVE));
    HOST_CHECK_MSG(LastDevice->Characteristics == FILE_DEVICE_SECURE_OPEN, "the device characteristics are %#x: a name behind the "
                   "device name is opened without a look at the security descriptor", (unsigned)LastDevice->Characteristics);
    HOST_CHECK(Extension->CommonExtension.SelfDevice == LastDevice && Extension->CommonExtension.LowerPdoDevice == &Pdo);
    HOST_CHECK(Extension->CommonExtension.LowerDevice == &Bus && !Extension->CommonExtension.IsPDO);
    HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD3 && Extension->BusInterfaceType == PCIBus);
    HOST_CHECK(Extension->MiniPortExt == Extension + 1);
    HOST_CHECK_MSG(!((ULONG_PTR)Extension->MiniPortExt % MEMORY_ALLOCATION_ALIGNMENT), "the miniport extension is at %p", Extension->MiniPortExt);
    HOST_CHECK(KeReadStateSemaphore(&Extension->DeviceSemaphore) == 1 && Extension->DeviceSemaphore.Limit == 1);
    HOST_CHECK(Extension->Aux.NextTimeSyncId == 1);
    for (i = 0; i < RTL_NUMBER_OF(Lists); i++)
        HOST_CHECK_MSG(IsListEmpty(Lists[i]), "list %u", (unsigned)i);
    RemoveDevice();
}

static VOID TestFlags(PDRIVER Driver)
{
    static const ULONG Kept = DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_INRUSH;
    static const ULONG Lower[] = { 0, DO_BUFFERED_IO, DO_DIRECT_IO, DO_POWER_INRUSH, DO_BUS_ENUMERATED_DEVICE,
                                   DO_DEVICE_INITIALIZING, DO_VERIFY_VOLUME, 0xFFFFFFFF };
    ULONG i, Flags;

    for (i = 0; i < RTL_NUMBER_OF(Lower); i++)
    {
        Bus.Flags = Lower[i];
        AddDevice(Driver, STATUS_SUCCESS);
        Flags = LastDevice->Flags;
        HOST_CHECK_MSG(!(Flags & DO_DEVICE_INITIALIZING), "the device stays closed for requests");
        HOST_CHECK_MSG(!!(Flags & DO_POWER_PAGABLE), "power requests can come at DISPATCH_LEVEL, where the driver cannot wait");
        HOST_CHECK_MSG((Flags & ~(DO_POWER_PAGABLE | DO_DEVICE_HAS_NAME)) == (Lower[i] & Kept),
                       "a device over one with the flags %#x has the flags %#x", (unsigned)Lower[i], (unsigned)Flags);
        RemoveDevice();
    }
    Bus.Flags = 0;
}

static VOID TestFailedAttach(PDRIVER Driver)
{
    ULONG Old = Deleted;

    FailAttach = TRUE;
    AddDevice(Driver, STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Deleted == Old + 1 && !LastDevice, "a controller without a device below it stays");
    FailAttach = FALSE;
    RemoveDevice();
}

int main(void)
{
    static DRIVER Driver;

    HOST_CHECK(USBPORT_GetHciMn() == USBPORT_HCI_MN && DriverEntry(&Driver.Object, NULL) == STATUS_SUCCESS);
    TestRefusedRegistration();
    TestRegistration(100);
    TestRegistration(199);
    TestRegistration(200);
    TestRegistration(310);
    TestTwoDrivers();

    HOST_CHECK(Register(&Driver, 200, 0, NULL) == STATUS_SUCCESS);
    TestNames(&Driver);
    TestDevice(&Driver);
    TestFlags(&Driver);
    TestFailedAttach(&Driver);
    Unregister(&Driver);
    HOST_CHECK(Created == Deleted);
    return HOST_CHECK_DONE();
}
