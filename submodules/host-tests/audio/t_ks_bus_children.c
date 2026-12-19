/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open of a software device ends, also when its device is removed, stopped or never started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/streaming/ks/busenum.c"
#include <hostrt.h>

#define REFERENCE L"{6f1d2c60-0a59-4e71-b247-1c8d935ea064}&one"
#define UNTOUCHED ((NTSTATUS)0x12345678)
#define KEY ((HANDLE)(ULONG_PTR)0x100)

static const GUID DeviceId = { 0x6f1d2c60, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID InterfaceId = { 0x6f1d2c61, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };

static DRIVER_OBJECT Driver;
static DRIVER_EXTENSION DriverExtension;
static PDEVICE_OBJECT BusDevice, Physical;
static PKSP_BUS TheBus;
static ULONG Enabled, Rescans, Enumerations;
static NTSTATUS EnumerateStatus[4];

/* What the bus asks of the system */

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Device, const GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Link)
{
    Link->Length = 4 * sizeof(WCHAR);
    Link->MaximumLength = 5 * sizeof(WCHAR);
    Link->Buffer = ExAllocatePoolWithTag(PagedPool, Link->MaximumLength, 'tseT');
    RtlCopyMemory(Link->Buffer, L"link", 5 * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Link, BOOLEAN Enable)
{
    /* Whoever is notified of this may open a device */
    HOST_CHECK(TheBus == NULL || TheBus->Mutex.Owner == NULL);
    Enabled = Enable;
    return STATUS_SUCCESS;
}

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT Device, DEVICE_RELATION_TYPE Type) { Rescans++; }
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return TRUE; }
NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { *Key = KEY; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Index, PUNICODE_STRING Class, ULONG Options, PULONG Disposition) { *Key = KEY; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwDeleteKey(HANDLE Key) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlGUIDFromString(PUNICODE_STRING String, GUID *Guid) { *Guid = InterfaceId; return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwEnumerateKey(HANDLE Key, ULONG Index, KEY_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Returned)
{
    PKEY_BASIC_INFORMATION Information = Buffer;

    if (++Enumerations > 100)
        HostFail("the keys are enumerated without an end");
    if (Index >= RTL_NUMBER_OF(EnumerateStatus))
        return STATUS_NO_MORE_ENTRIES;
    Information->NameLength = 3 * sizeof(WCHAR);
    RtlCopyMemory(Information->Name, L"one", Information->NameLength);
    return EnumerateStatus[Index];
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { return Irp->IoStatus.Status; }
NTSTATUS NTAPI KsForwardAndCatchIrp(PDEVICE_OBJECT Device, PIRP Irp, PFILE_OBJECT File, KSSTACK_USE Use) { return STATUS_SUCCESS; }
VOID KspSetInterfaceState(PUNICODE_STRING Link, BOOLEAN Enable) { HOST_CHECK(IoSetDeviceInterfaceState(Link, Enable) == STATUS_SUCCESS); }
NTSTATUS KspCompleteIrp(PIRP Irp, NTSTATUS Status) { Irp->IoStatus.Status = Status; IoCompleteRequest(Irp, IO_NO_INCREMENT); return Status; }
NTSTATUS KspCheckDataLength(PIRP Irp, ULONG Length, ULONG Needed) { return STATUS_SUCCESS; }

VOID NTAPI KsAddIrpToCancelableQueue(PLIST_ENTRY Queue, PKSPIN_LOCK Lock, PIRP Irp, KSLIST_ENTRY_LOCATION Where, PDRIVER_CANCEL Cancel)
{
    InsertTailList(Queue, &Irp->Tail.Overlay.ListEntry);
}

PIRP NTAPI KsRemoveIrpFromCancelableQueue(PLIST_ENTRY Queue, PKSPIN_LOCK Lock, KSLIST_ENTRY_LOCATION Where, KSIRP_REMOVAL_OPERATION Operation)
{
    return IsListEmpty(Queue) ? NULL : CONTAINING_RECORD(RemoveHeadList(Queue), IRP, Tail.Overlay.ListEntry);
}

/* The requests */

static NTSTATUS SendPnp(PDEVICE_OBJECT Device, UCHAR Minor, PULONG_PTR Information)
{
    PIRP Irp = HostAllocateIrp(4);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = Device;
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Status = KsServiceBusEnumPnpRequest(Device, Irp);
    if (Information != NULL)
        *Information = Irp->IoStatus.Information;
    free(Irp);
    return Status;
}

static NTSTATUS ChangeInterface(BOOLEAN Install)
{
    struct { SWENUM_INSTALL_INTERFACE Data; WCHAR Rest[4]; } Request = { { DeviceId, InterfaceId } };
    PIRP Irp = HostAllocateIrp(4);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    RtlCopyMemory(Request.Data.ReferenceString, L"one", sizeof(L"one"));
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = BusDevice;
    Stack->Parameters.DeviceIoControl.InputBufferLength = FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + sizeof(L"one");
    Irp->AssociatedIrp.SystemBuffer = &Request;
    Status = Install ? KsInstallBusEnumInterface(Irp) : KsRemoveBusEnumInterface(Irp);
    free(Irp);
    return Status;
}

typedef struct { PIRP Irp; FILE_OBJECT File; NTSTATUS Returned; } OPEN, *POPEN;

static VOID StartOpen(POPEN Open)
{
    PIO_STACK_LOCATION Stack;
    PWSTR Name = ExAllocatePoolWithTag(PagedPool, sizeof(L"\\" REFERENCE), 'tseT');

    RtlZeroMemory(Open, sizeof(*Open));
    RtlCopyMemory(Name, L"\\" REFERENCE, sizeof(L"\\" REFERENCE));
    RtlInitUnicodeString(&Open->File.FileName, Name);
    Open->Irp = HostAllocateIrp(4);
    IoSetNextIrpStackLocation(Open->Irp);
    Stack = IoGetCurrentIrpStackLocation(Open->Irp);
    Stack->DeviceObject = BusDevice;
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = &Open->File;
    Open->Irp->IoStatus.Status = UNTOUCHED;
    Open->Returned = KsServiceBusEnumCreateRequest(BusDevice, Open->Irp);
}

/* The status the open ended with, or UNTOUCHED while it waits */
static NTSTATUS EndOpen(POPEN Open)
{
    NTSTATUS Status = Open->Irp->IoStatus.Status;

    ExFreePool(Open->File.FileName.Buffer);
    if (Status != UNTOUCHED)
        free(Open->Irp);
    return Status;
}

static ULONG QueryChildren(PDEVICE_OBJECT *Child)
{
    PDEVICE_RELATIONS Relations;
    ULONG_PTR Information;
    ULONG Count;

    HOST_CHECK(SendPnp(BusDevice, IRP_MN_QUERY_DEVICE_RELATIONS, &Information) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Information;
    Count = Relations->Count;
    if (Child != NULL)
        *Child = Count != 0 ? Relations->Objects[0] : NULL;
    ExFreePool(Relations);
    return Count;
}

static VOID StartBus(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(EnumerateStatus); i++)
        EnumerateStatus[i] = STATUS_NO_MORE_ENTRIES;
    Enabled = Rescans = Enumerations = 0;
    TheBus = NULL;
    Driver.DriverExtension = &DriverExtension;
    RtlInitUnicodeString(&DriverExtension.ServiceKeyName, L"test");
    HOST_CHECK(IoCreateDevice(&Driver, 64, NULL, FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &BusDevice) == STATUS_SUCCESS);
    HOST_CHECK(IoCreateDevice(&Driver, 64, NULL, FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &Physical) == STATUS_SUCCESS);
    HOST_CHECK(KsCreateBusEnumObject(L"SW", BusDevice, Physical, Physical, NULL, L"Devices") == STATUS_SUCCESS);
    TheBus = *(PKSP_BUS *)BusDevice->DeviceExtension;
}

static VOID StopBus(VOID)
{
    (VOID)SendPnp(BusDevice, IRP_MN_REMOVE_DEVICE, NULL);
    HOST_CHECK(*(PVOID *)BusDevice->DeviceExtension == NULL);
    HOST_CHECK(Enabled == 0);
    TheBus = NULL;
    IoDeleteDevice(BusDevice);
    IoDeleteDevice(Physical);
}

/* The time is over: the timer of the bus runs out, then its work item */
static VOID PassDeadline(VOID)
{
    HOST_CHECK(HostTimerSet(&TheBus->Timer));
    HostSetInterruptTime(HostGetInterruptTime() + KSP_CHILD_TIMEOUT);
    HostExpireTimer(&TheBus->Timer);
    HostRunDpc(&TheBus->TimerDpc);
    HOST_CHECK(HostRunWorkItems() == 1);
}

/* No driver ever starts the device */
static VOID TestNeverStarted(VOID)
{
    OPEN Open;

    StartBus();
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(ChangeInterface(TRUE) == STATUS_SUCCESS && Enabled == 1);
    StartOpen(&Open);
    HOST_CHECK(Open.Returned == STATUS_PENDING && Open.Irp->IoStatus.Status == UNTOUCHED);
    HOST_CHECK(QueryChildren(NULL) == 1);
    PassDeadline();
    HOST_CHECK(EndOpen(&Open) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Enabled == 0 && QueryChildren(NULL) == 0);
    StartOpen(&Open);
    HOST_CHECK(EndOpen(&Open) == STATUS_OBJECT_NAME_NOT_FOUND);
    StopBus();
}

/* A device that was there before is stopped, and nobody starts it again */
static VOID TestStopped(VOID)
{
    PDEVICE_OBJECT Child;
    OPEN Open;

    StartBus();
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(ChangeInterface(TRUE) == STATUS_SUCCESS);
    StartOpen(&Open);
    HOST_CHECK(QueryChildren(&Child) == 1);
    HOST_CHECK(SendPnp(Child, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    SendPnp(Child, IRP_MN_QUERY_PNP_DEVICE_STATE, NULL);
    HOST_CHECK(EndOpen(&Open) == STATUS_REPARSE);
    StartOpen(&Open);
    HOST_CHECK(EndOpen(&Open) == STATUS_REPARSE);
    HOST_CHECK(SendPnp(Child, IRP_MN_REMOVE_DEVICE, NULL) == STATUS_SUCCESS);

    StartOpen(&Open);
    HOST_CHECK(Open.Returned == STATUS_PENDING && Open.Irp->IoStatus.Status == UNTOUCHED);
    HOST_CHECK(HostTimerSet(&TheBus->Timer));
    if (HostTimerSet(&TheBus->Timer))
        PassDeadline();
    HOST_CHECK(Open.Irp->IoStatus.Status == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Enabled == 0);
    if (Open.Irp->IoStatus.Status == UNTOUCHED)
        return;
    EndOpen(&Open);
    HOST_CHECK(SendPnp(Child, IRP_MN_REMOVE_DEVICE, NULL) == STATUS_SUCCESS);
    StopBus();
}

/* The interface is removed while an open waits, before or after the bus was asked for its devices */
static VOID TestRemoved(BOOLEAN Reported)
{
    PDEVICE_OBJECT Child = NULL;
    OPEN Open;

    StartBus();
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(ChangeInterface(TRUE) == STATUS_SUCCESS);
    StartOpen(&Open);
    HOST_CHECK(Open.Returned == STATUS_PENDING);
    if (Reported)
        HOST_CHECK(QueryChildren(&Child) == 1);
    Rescans = 0;
    HOST_CHECK(ChangeInterface(FALSE) == STATUS_SUCCESS && Rescans == 1);
    HOST_CHECK(Open.Irp->IoStatus.Status == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(IsListEmpty(&TheBus->Children) == !Reported);
    HOST_CHECK(QueryChildren(NULL) == 0);
    if (Open.Irp->IoStatus.Status == UNTOUCHED)
        return;
    EndOpen(&Open);
    if (Child != NULL)
        HOST_CHECK(SendPnp(Child, IRP_MN_REMOVE_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&TheBus->Children));
    StopBus();
}

/* The bus goes while an open waits */
static VOID TestBusRemoved(VOID)
{
    OPEN Open;

    StartBus();
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(ChangeInterface(TRUE) == STATUS_SUCCESS);
    StartOpen(&Open);
    HOST_CHECK(Open.Returned == STATUS_PENDING);
    StopBus();
    HOST_CHECK(EndOpen(&Open) == STATUS_DELETE_PENDING);
}

/* An entry that is too long is passed over, any other failure ends the list */
static VOID TestEnumeration(VOID)
{
    StartBus();
    EnumerateStatus[0] = STATUS_KEY_DELETED;
    EnumerateStatus[1] = STATUS_SUCCESS;
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Enumerations == 1 && Enabled == 0);
    StopBus();

    StartBus();
    EnumerateStatus[0] = STATUS_BUFFER_OVERFLOW;
    HOST_CHECK(SendPnp(BusDevice, IRP_MN_START_DEVICE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Enumerations == 2 && Enabled == 0);
    StopBus();
}

int main(void)
{
    ULONG Allocations = HostPoolAllocations - HostPoolFrees;

    TestNeverStarted();
    TestStopped();
    TestRemoved(FALSE);
    TestRemoved(TRUE);
    TestBusRemoved();
    TestEnumeration();
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocations);
    return HOST_CHECK_DONE();
}
