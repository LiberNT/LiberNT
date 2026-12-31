/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a USB host controller and its root hub answer to the requests of programs and drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "drivers/usb/usbport/dump.c"
#include "drivers/usb/usbport/transport.c"
#include "drivers/usb/usbport/userreq.c"
#include "drivers/usb/usbport/ioctl.c"
#include <stdlib.h>

#define NAME L"USB#ROOT_HUB20#4&1&0#{f18a0e88-c30c-11d0-8815-00a0c906bed8}"
#define KEY L"{36fc9e60-c465-11cf-8056-444553540000}\\0004"
#define NAME_BYTES ((ULONG)sizeof(NAME))
#define KEY_BYTES ((ULONG)sizeof(KEY))
#define HEADER ((ULONG)sizeof(USBUSER_REQUEST_HEADER))
#define UNTOUCHED 0xA5

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static DEVICE_OBJECT Lower, LowerPdo;
static DRIVER_OBJECT LowerDriver;
static ULONG Passed, WaitWakes, Urbs;
static NTSTATUS KeyStatus;

/* The last request */
static struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
} Request;
static PVOID Buffer;
static ULONG_PTR Information;

VOID NTAPI USBPORT_CompletePdoWaitWake(PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    WaitWakes++;
}

NTSTATUS NTAPI USBPORT_HandleSubmitURB(PDEVICE_OBJECT PdoDevice, PIRP Irp, PURB Urb)
{
    HOST_CHECK(PdoDevice == &RootHubPdo && Urb == (PURB)&Urbs);
    Urbs++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Value, PULONG ResultLength)
{
    HOST_CHECK(Device == &LowerPdo && Property == DevicePropertyDriverKeyName);
    if (!NT_SUCCESS(KeyStatus))
        return KeyStatus;
    *ResultLength = KEY_BYTES;
    if (Length < KEY_BYTES)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Value, KEY, KEY_BYTES);
    return STATUS_SUCCESS;
}

/* As the runtime's, in guarded memory */
NTSTATUS NTAPI RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING In, PUNICODE_STRING Out)
{
    HOST_CHECK(Flags == RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE && In->Length <= In->MaximumLength);
    memset(Out, 0, sizeof(*Out));
    if (!In->Length)
        return STATUS_SUCCESS;
    Out->Buffer = ExAllocatePoolWithTag(PagedPool, In->Length + sizeof(WCHAR), USB_PORT_TAG);
    if (!Out->Buffer)
        return STATUS_NO_MEMORY;
    memcpy(Out->Buffer, In->Buffer, In->Length);
    Out->Buffer[In->Length / sizeof(WCHAR)] = 0;
    Out->Length = In->Length;
    Out->MaximumLength = In->Length + sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI LowerControl(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &Lower);
    Passed++;
    Irp->IoStatus.Status = STATUS_NOT_FOUND;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NOT_FOUND;
}

static ULONG NTAPI GetFrameAsleep(PVOID MiniPortExtension)
{
    HOST_CHECK_MSG(FALSE, "the frame number is read from a controller that sleeps");
    return 0xFFFFFFFF;
}

static VOID SetLink(PCWSTR Link)
{
    RootHub.CommonExtension.SymbolicLinkName.Buffer = (PWSTR)Link;
    RootHub.CommonExtension.SymbolicLinkName.Length = Link ? wcslen(Link) * sizeof(WCHAR) : 0;
    RootHub.CommonExtension.SymbolicLinkName.MaximumLength = RootHub.CommonExtension.SymbolicLinkName.Length;
}

static VOID Start(ULONG MiniportFlags, ULONG BusBandwidth)
{
    static USBPORT_RH_DESCRIPTORS Descriptors;

    BlockCount = 0;
    StartController(MiniportFlags, BusBandwidth);
    InitializeListHead(&Extension->DeviceHandleList);
    InitializeListHead(&Extension->Aux.TransportRegistrationList);
    InitializeListHead(&Extension->Aux.TimeSyncTrackingList);
    LowerDriver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = LowerControl;
    LowerDriver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = LowerControl;
    Lower.DriverObject = &LowerDriver;
    Extension->CommonExtension.LowerDevice = &Lower;
    Extension->CommonExtension.LowerPdoDevice = &LowerPdo;
    Extension->CommonExtension.DevicePowerState = PowerDeviceD0;
    RootHub.CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
    RootHub.CommonExtension.DevicePowerState = PowerDeviceD0;
    RootHub.FdoDevice = &Fdo;
    RootHub.RootHubDescriptors = &Descriptors;
    memset(&Descriptors, 0, sizeof(Descriptors));
    Descriptors.Descriptor.bNumberOfPorts = 6;
    SetLink(L"\\??\\" NAME);
    KeyStatus = STATUS_SUCCESS;
    Passed = WaitWakes = Urbs = 0;
}

/* A buffer of the larger of both lengths, with unreadable memory behind it. Buffer keeps it until the next request */
static PVOID NewBuffer(ULONG Length)
{
    if (Buffer)
        munmap((PVOID)((ULONG_PTR)Buffer & ~(ULONG_PTR)0xFFF), 2 * PAGE_SIZE);
    Buffer = mmap(NULL, 2 * PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(Buffer, UNTOUCHED, PAGE_SIZE);
    mprotect((PUCHAR)Buffer + PAGE_SIZE, PAGE_SIZE, PROT_NONE);
    Buffer = (PUCHAR)Buffer + PAGE_SIZE - max(Length, 1);
    return Buffer;
}

typedef NTSTATUS NTAPI CONTROL(PDEVICE_OBJECT, PIRP);

static NTSTATUS Send(CONTROL *Function, PDEVICE_OBJECT Device, ULONG Code, ULONG InputLength, ULONG OutputLength, KPROCESSOR_MODE Mode,
                     PVOID Argument1, PVOID Argument2)
{
    ULONG Completed = HostCompletedIrps;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoInitializeIrp(&Request.Irp, sizeof(Request), 2);
    IoSetNextIrpStackLocation(&Request.Irp);
    Stack = IoGetCurrentIrpStackLocation(&Request.Irp);
    memset(Stack, 0, sizeof(*Stack));
    Stack->MajorFunction = Function == USBPORT_FdoDeviceControl || Function == USBPORT_PdoDeviceControl ? IRP_MJ_DEVICE_CONTROL
                                                                                                      : IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->DeviceObject = Device;
    if (Argument1 || Argument2)
    {
        Stack->Parameters.Others.Argument1 = Argument1;
        Stack->Parameters.Others.Argument2 = Argument2;
    }
    else
    {
        Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    }
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Request.Irp.RequestorMode = Mode;
    Request.Irp.AssociatedIrp.SystemBuffer = InputLength || OutputLength ? Buffer : NULL;
    Request.Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request.Irp.IoStatus.Information = 0;
    Status = Function(Device, &Request.Irp);
    Information = Request.Irp.IoStatus.Information;
    if (Status == STATUS_PENDING)
        HOST_CHECK_MSG(HostCompletedIrps == Completed, "request 0x%x is pending and completed", (unsigned)Code);
    else
        HOST_CHECK_MSG(HostCompletedIrps == Completed + 1 && Request.Irp.IoStatus.Status == Status,
                       "request 0x%x: %u completions, returned %x, completed with %x", (unsigned)Code,
                       (unsigned)(HostCompletedIrps - Completed), (unsigned)Status, (unsigned)Request.Irp.IoStatus.Status);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    return Status;
}

static NTSTATUS Ask(ULONG Code, ULONG Length)
{
    NewBuffer(Length);
    return Send(USBPORT_FdoDeviceControl, &Fdo, Code, 0, Length, UserMode, NULL, NULL);
}

static PUSBUSER_REQUEST_HEADER Prepare(ULONG UserRequest, ULONG Length)
{
    PUSBUSER_REQUEST_HEADER Header = NewBuffer(Length);

    Header->UsbUserRequest = UserRequest;
    Header->RequestBufferLength = Length;
    return Header;
}

static NTSTATUS AskUser(ULONG Length)
{
    return Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_USER_REQUEST, Length, Length, UserMode, NULL, NULL);
}

static PVOID Get(ULONG UserRequest, ULONG Length, USB_USER_ERROR_CODE Code)
{
    PUSBUSER_REQUEST_HEADER Header = Prepare(UserRequest, Length);
    NTSTATUS Status = AskUser(Length);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Header->UsbUserStatusCode == Code && Header->ActualBufferLength == Length && Information == Length,
                   "request %u: status %x, code %u, %u of %u bytes, %u returned", (unsigned)UserRequest, (unsigned)Status,
                   Header->UsbUserStatusCode, (unsigned)Header->ActualBufferLength, (unsigned)Length, (unsigned)Information);
    return Header;
}

static BOOLEAN IsFilled(PVOID Memory, SIZE_T Length, UCHAR Value)
{
    while (Length--)
        if (((PUCHAR)Memory)[Length] != Value)
            return FALSE;
    return TRUE;
}

static VOID TestDiagnosticMode(VOID)
{
    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_DIAGNOSTIC_MODE_ON, 0, 0, UserMode, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK((Extension->Flags & USBPORT_FLAG_DIAGNOSTIC_MODE) && (Extension->Flags & USBPORT_FLAG_HC_STARTED));
    HOST_CHECK_MSG(WaitWakes == 1, "%u wake requests ended", (unsigned)WaitWakes);
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_DIAGNOSTIC_MODE_OFF, 0, 0, UserMode, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Extension->Flags == USBPORT_FLAG_HC_STARTED && WaitWakes == 1);

    Extension->RootHubPdo = NULL;
    Extension->RootHubPdoExtension = NULL;
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_DIAGNOSTIC_MODE_ON, 0, 0, UserMode, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitWakes == 1, "a wake request of no root hub ended");
}

/* The two control codes that return a name behind its length */
static VOID CheckName(ULONG Code, PCWSTR Expected, ULONG Bytes)
{
    ULONG Full = FIELD_OFFSET(USB_UNICODE_NAME, String) + Bytes, Length;
    PUSB_UNICODE_NAME Name;
    NTSTATUS Status;

    for (Length = 0; Length < sizeof(*Name); Length++)
    {
        Status = Ask(Code, Length);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && !Information, "0x%x with %u bytes: %x, %u returned", (unsigned)Code,
                       (unsigned)Length, (unsigned)Status, (unsigned)Information);
    }
    for (Length = sizeof(*Name); Length < Full + 8; Length++)
    {
        Status = Ask(Code, Length);
        Name = Buffer;
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Name->Length == Full, "0x%x with %u bytes: %x, length %u, not %u", (unsigned)Code,
                       (unsigned)Length, (unsigned)Status, (unsigned)Name->Length, (unsigned)Full);
        if (Length < Full)
            HOST_CHECK_MSG(Information == sizeof(*Name) && !Name->String[0], "0x%x with %u bytes: %u returned, not an empty name",
                           (unsigned)Code, (unsigned)Length, (unsigned)Information);
        else
            HOST_CHECK_MSG(Information == Full && !memcmp(Name->String, Expected, Bytes), "0x%x with %u bytes: %u returned, another name",
                           (unsigned)Code, (unsigned)Length, (unsigned)Information);
    }
    HOST_CHECK_MSG(!PoolBlocks, "%u blocks are left", (unsigned)PoolBlocks);
}

static VOID TestNames(VOID)
{
    static const PCWSTR Links[] = { L"\\??\\" NAME, L"\\\\" NAME, NAME };
    ULONG i;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    /* The value has an end already and gets another one */
    CheckName(IOCTL_GET_HCD_DRIVERKEY_NAME, KEY L"\0", KEY_BYTES + sizeof(WCHAR));
    for (i = 0; i < RTL_NUMBER_OF(Links); i++)
    {
        SetLink(Links[i]);
        CheckName(IOCTL_USB_GET_ROOT_HUB_NAME, NAME, NAME_BYTES);
    }

    KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(Ask(IOCTL_GET_HCD_DRIVERKEY_NAME, 0x200) == STATUS_UNSUCCESSFUL && !Information && !PoolBlocks);
    SetLink(NULL);
    HOST_CHECK(Ask(IOCTL_USB_GET_ROOT_HUB_NAME, 0x200) == STATUS_UNSUCCESSFUL && !Information && !PoolBlocks);
    KeyStatus = STATUS_SUCCESS;
    HostPoolFailAfter = 0;
    HOST_CHECK(Ask(IOCTL_GET_HCD_DRIVERKEY_NAME, 0x200) == STATUS_INSUFFICIENT_RESOURCES && !Information && !PoolBlocks);
    HostPoolFailAfter = -1;
}

/* The name of the interface without the part in front, whatever that is */
static VOID TestSymbolicName(VOID)
{
    static const struct { PCWSTR Link, Name; } Names[] =
    {
        { L"\\??\\" NAME, NAME }, { L"\\\\" NAME, NAME }, { NAME, NAME }, { L"A", L"A" }, { L"\\??\\A", L"A" }, { L"\\??\\", L"" },
        { L"\\", L"" }, { L"\\??", L"" },
    };
    UNICODE_STRING Name;
    NTSTATUS Status;
    PWSTR Link;
    ULONG i, Length;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        /* A counted string, with nothing behind it that can be read */
        Length = wcslen(Names[i].Link) * sizeof(WCHAR);
        Link = memcpy(NewBuffer(Length), Names[i].Link, Length);
        RootHub.CommonExtension.SymbolicLinkName.Buffer = Link;
        RootHub.CommonExtension.SymbolicLinkName.Length = RootHub.CommonExtension.SymbolicLinkName.MaximumLength = Length;
        memset(&Name, UNTOUCHED, sizeof(Name));
        Status = USBPORT_GetSymbolicName(&RootHubPdo, &Name);
        Length = wcslen(Names[i].Name) * sizeof(WCHAR);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Name.Length == Length && (!Length || !memcmp(Name.Buffer, Names[i].Name, Length)),
                       "link %u: status %x, %u bytes, not %u", (unsigned)i, (unsigned)Status, Name.Length, (unsigned)Length);
        if (Name.Buffer)
            HOST_CHECK_MSG(Name.MaximumLength >= Length + sizeof(WCHAR) && !Name.Buffer[Length / sizeof(WCHAR)], "name %u has no end", (unsigned)i);
        RtlFreeUnicodeString(&Name);
        HOST_CHECK(!PoolBlocks);
    }

    SetLink(L"\\??\\" NAME);
    HostPoolFailAfter = 0;
    memset(&Name, UNTOUCHED, sizeof(Name));
    HOST_CHECK(USBPORT_GetSymbolicName(&RootHubPdo, &Name) == STATUS_INSUFFICIENT_RESOURCES && !Name.Buffer && !Name.Length);
    HostPoolFailAfter = -1;
    SetLink(NULL);
    memset(&Name, UNTOUCHED, sizeof(Name));
    HOST_CHECK(USBPORT_GetSymbolicName(&RootHubPdo, &Name) == STATUS_UNSUCCESSFUL && !Name.Buffer && !Name.Length);
}

static VOID TestHeader(VOID)
{
    static const ULONG Unknown[] = { 0, USBUSER_GET_USB2_HW_VERSION, 0x7fffffff, USBUSER_INVALID_REQUEST };
    PUSBUSER_REQUEST_HEADER Header;
    ULONG i, Length;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (Length = 1; Length < HEADER; Length++)
    {
        NewBuffer(Length);
        HOST_CHECK(AskUser(Length) == STATUS_BUFFER_TOO_SMALL && !Information && IsFilled(Buffer, Length, UNTOUCHED));
    }

    Header = Prepare(USBUSER_GET_CONTROLLER_INFO_0, 0x40);
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_USER_REQUEST, 0x40, 0x3f, UserMode, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Information && IsFilled(&Header->UsbUserStatusCode, sizeof(Header->UsbUserStatusCode), UNTOUCHED));
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_USER_REQUEST, 0x3f, 0x40, UserMode, NULL, NULL) == STATUS_INVALID_PARAMETER);

    for (i = 0; i < 2; i++)
    {
        Header = Prepare(USBUSER_GET_CONTROLLER_INFO_0, 0x40);
        Header->RequestBufferLength = i ? 0x41 : 0x3f;
        HOST_CHECK_MSG(AskUser(0x40) == STATUS_SUCCESS && Header->UsbUserStatusCode == UsbUserInvalidHeaderParameter &&
                       Header->ActualBufferLength == HEADER && Information == HEADER,
                       "a wrong length in the header: status %x, code %u, %u bytes", (unsigned)Request.Irp.IoStatus.Status,
                       Header->UsbUserStatusCode, (unsigned)Information);
        HOST_CHECK(IsFilled(Header + 1, 0x40 - HEADER, UNTOUCHED));
    }
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
    {
        Header = Prepare(Unknown[i], 0x40);
        HOST_CHECK_MSG(AskUser(0x40) == STATUS_SUCCESS && Header->UsbUserStatusCode == UsbUserInvalidRequestCode &&
                       Header->ActualBufferLength == HEADER && Information == HEADER,
                       "request 0x%x: status %x, code %u, %u bytes", (unsigned)Unknown[i], (unsigned)Request.Irp.IoStatus.Status,
                       Header->UsbUserStatusCode, (unsigned)Information);
    }
}

static VOID TestLengths(VOID)
{
    static const struct { ULONG Request, Length; } Requests[] =
    {
        { USBUSER_GET_CONTROLLER_INFO_0, 0x28 }, { USBUSER_GET_CONTROLLER_DRIVER_KEY, 0x16 }, { USBUSER_GET_POWER_STATE_MAP, 0x32 },
        { USBUSER_GET_BANDWIDTH_INFORMATION, 0x3c }, { USBUSER_GET_BUS_STATISTICS_0, 0x48 }, { USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, 0x16 },
        { USBUSER_GET_USB_DRIVER_VERSION, 0x20 },
    };
    PUSBUSER_REQUEST_HEADER Header;
    ULONG i, Length;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        for (Length = HEADER; Length < Requests[i].Length; Length++)
        {
            Header = Prepare(Requests[i].Request, Length);
            HOST_CHECK_MSG(AskUser(Length) == STATUS_SUCCESS && Header->UsbUserStatusCode == UsbUserBufferTooSmall &&
                           Header->ActualBufferLength == Requests[i].Length && Information == Length,
                           "request %u with %u bytes: status %x, code %u, needs %u, %u returned", (unsigned)Requests[i].Request, (unsigned)Length,
                           (unsigned)Request.Irp.IoStatus.Status, Header->UsbUserStatusCode, (unsigned)Header->ActualBufferLength,
                           (unsigned)Information);
        }
    }
}

static VOID CheckUserName(ULONG UserRequest, PCWSTR Expected, ULONG Bytes)
{
    /* The name does not have to have room for its end */
    ULONG Full = sizeof(USBUSER_CONTROLLER_UNICODE_NAME) + Bytes, Length;
    PUSBUSER_CONTROLLER_UNICODE_NAME Name;

    for (Length = sizeof(*Name); Length < Full + 6; Length++)
    {
        Name = (PVOID)Prepare(UserRequest, Length);
        AskUser(Length);
        HOST_CHECK_MSG(Request.Irp.IoStatus.Status == STATUS_SUCCESS && Name->Header.ActualBufferLength == Full &&
                       Name->Header.UsbUserStatusCode == (Length < Full ? UsbUserBufferTooSmall : UsbUserSuccess) && Information == min(Length, Full),
                       "name %u with %u bytes: status %x, code %u, needs %u, not %u, %u returned", (unsigned)UserRequest, (unsigned)Length,
                       (unsigned)Request.Irp.IoStatus.Status, Name->Header.UsbUserStatusCode, (unsigned)Name->Header.ActualBufferLength, (unsigned)Full,
                       (unsigned)Information);
        if (Length >= Full)
            HOST_CHECK_MSG(Name->UnicodeName.Length == Bytes + sizeof(WCHAR) && !memcmp(Name->UnicodeName.String, Expected, Bytes) &&
                           IsFilled((PUCHAR)Name + Full - sizeof(WCHAR), Length - Full + sizeof(WCHAR), 0),
                           "name %u with %u bytes: another name, %u long", (unsigned)UserRequest, (unsigned)Length, (unsigned)Name->UnicodeName.Length);
    }
    HOST_CHECK_MSG(!PoolBlocks, "%u blocks are left", (unsigned)PoolBlocks);
}

static VOID TestUserNames(VOID)
{
    PUSBUSER_CONTROLLER_UNICODE_NAME Name;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    CheckUserName(USBUSER_GET_CONTROLLER_DRIVER_KEY, KEY, KEY_BYTES);
    CheckUserName(USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, NAME, NAME_BYTES - sizeof(WCHAR));

    KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Get(USBUSER_GET_CONTROLLER_DRIVER_KEY, sizeof(*Name), UsbUserInvalidParameter);
    SetLink(NULL);
    Get(USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, sizeof(*Name), UsbUserInvalidParameter);
}

/* Before the root hub is there, and after it has gone */
static VOID TestNoRootHub(VOID)
{
    PUSBUSER_CONTROLLER_UNICODE_NAME Name;
    PUSBUSER_CONTROLLER_INFO_0 Info;
    PUSBUSER_BUS_STATISTICS_0_REQUEST Statistics;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Extension->RootHubPdo = NULL;
    Extension->RootHubPdoExtension = NULL;
    Get(USBUSER_GET_POWER_STATE_MAP, sizeof(USBUSER_POWER_INFO_REQUEST), UsbUserDeviceNotStarted);
    Info = Get(USBUSER_GET_CONTROLLER_INFO_0, sizeof(*Info), UsbUserSuccess);
    HOST_CHECK(!Info->Info0.NumberOfRootPorts);
    Statistics = Get(USBUSER_GET_BUS_STATISTICS_0, sizeof(*Statistics), UsbUserSuccess);
    HOST_CHECK(!Statistics->BusStatistics0.RootHubEnabled);

    Name = (PVOID)Prepare(USBUSER_GET_ROOTHUB_SYMBOLIC_NAME, 0x80);
    HOST_CHECK(AskUser(0x80) == STATUS_SUCCESS && Name->Header.UsbUserStatusCode == UsbUserSuccess);
    HOST_CHECK(IsFilled(&Name->UnicodeName, 0x80 - HEADER, 0));
    HOST_CHECK(Ask(IOCTL_USB_GET_ROOT_HUB_NAME, 0x80) == STATUS_SUCCESS && ((PUSB_UNICODE_NAME)Buffer)->Length == 4 && Information == 4);
}

static VOID TestController(VOID)
{
    static const struct { UCHAR Class, SubClass, Interface; USB_CONTROLLER_FLAVOR Flavor; } Kinds[] =
    {
        { PCI_CLASS_SERIAL_BUS_CTLR, PCI_SUBCLASS_SB_USB, 0x00, UHCI_Generic }, { PCI_CLASS_SERIAL_BUS_CTLR, PCI_SUBCLASS_SB_USB, 0x10, OHCI_Generic },
        { PCI_CLASS_SERIAL_BUS_CTLR, PCI_SUBCLASS_SB_USB, 0x20, EHCI_Generic }, { PCI_CLASS_SERIAL_BUS_CTLR, PCI_SUBCLASS_SB_USB, 0x80, USB_HcGeneric },
        { PCI_CLASS_SERIAL_BUS_CTLR, PCI_SUBCLASS_SB_USB + 1, 0x20, USB_HcGeneric }, { 0, PCI_SUBCLASS_SB_USB, 0x20, USB_HcGeneric },
    };
    static const struct { ULONG Flags; USHORT Characteristics; ULONG Features; } Features[] =
    {
        { 0, 0, 0 }, { 0, 1, 1 }, { 0, 2, 0 }, { 0, 3, 0 }, { 0, 0xFC, 0 }, { USBPORT_FLAG_SELECTIVE_SUSPEND, 0, 2 },
        { USBPORT_FLAG_LEGACY_SUPPORT, 0, 4 }, { USBPORT_FLAG_SELECTIVE_SUSPEND | USBPORT_FLAG_LEGACY_SUPPORT, 0xFD, 7 },
    };
    PUSBUSER_CONTROLLER_INFO_0 Info;
    ULONG i;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Extension->VendorID = 0x8086;
    Extension->DeviceID = 0x265C;
    Extension->RevisionID = 0x41;
    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        Extension->BaseClass = Kinds[i].Class;
        Extension->SubClass = Kinds[i].SubClass;
        Extension->ProgIf = Kinds[i].Interface;
        Info = Get(USBUSER_GET_CONTROLLER_INFO_0, sizeof(*Info), UsbUserSuccess);
        HOST_CHECK(Info->Info0.PciVendorId == 0x8086 && Info->Info0.PciDeviceId == 0x265C && Info->Info0.PciRevision == 0x41);
        HOST_CHECK(Info->Info0.NumberOfRootPorts == 6 && Info->Info0.ControllerFlavor == Kinds[i].Flavor);
    }
    for (i = 0; i < RTL_NUMBER_OF(Features); i++)
    {
        Extension->Flags = USBPORT_FLAG_HC_STARTED | Features[i].Flags;
        RootHub.RootHubDescriptors->Descriptor.wHubCharacteristics = Features[i].Characteristics;
        Info = Get(USBUSER_GET_CONTROLLER_INFO_0, sizeof(*Info), UsbUserSuccess);
        HOST_CHECK_MSG(Info->Info0.HcFeatureFlags == Features[i].Features, "features %u: %x, not %x", (unsigned)i,
                       (unsigned)Info->Info0.HcFeatureFlags, (unsigned)Features[i].Features);
    }
}

static VOID AddEndpoint(PUSBPORT_ENDPOINT Endpoint, ULONG Type, ULONG Period, ULONG BusTime, ULONG Speed)
{
    memset(Endpoint, 0, sizeof(*Endpoint));
    Endpoint->EndpointProperties.TransferType = Type;
    Endpoint->EndpointProperties.Period = Period;
    Endpoint->EndpointProperties.UsbBandwidth = BusTime;
    Endpoint->EndpointProperties.DeviceSpeed = Speed;
    InsertTailList(&Extension->EndpointList, &Endpoint->EndpointLink);
}

static VOID AddDevice(PUSBPORT_DEVICE_HANDLE Device, ULONG Flags)
{
    memset(Device, 0, sizeof(*Device));
    Device->Flags = Flags;
    InsertTailList(&Extension->DeviceHandleList, &Device->DeviceHandleLink);
}

static VOID TestBandwidth(VOID)
{
    static USBPORT_ENDPOINT Endpoints[12];
    static USBPORT_DEVICE_HANDLE Devices[4];
    PUSBUSER_BANDWIDTH_INFO_REQUEST Bandwidth;
    PUSB_BANDWIDTH_INFO Info;
    PULONG Slots;
    ULONG Usb2, Intervals, Total, i;

    for (Usb2 = 0; Usb2 < 2; Usb2++)
    {
        Start(Usb2 ? USB_MINIPORT_FLAGS_USB2 : 0, Usb2 ? 400000 : TOTAL_USB11_BUS_BANDWIDTH);
        Total = Extension->TotalBusBandwidth;
        Intervals = Usb2 ? 256 : 32;
        for (i = 0; i < RTL_NUMBER_OF(Devices); i++)
            AddDevice(&Devices[i], i == 1 ? DEVICE_HANDLE_FLAG_REMOVED : 0);

        Bandwidth = Get(USBUSER_GET_BANDWIDTH_INFORMATION, sizeof(*Bandwidth), UsbUserSuccess);
        Info = &Bandwidth->BandwidthInformation;
        HOST_CHECK(Info->DeviceCount == 3 && Info->TotalBusBandwidth == Total && Info->Total32secBandwidth == Total * 32);
        HOST_CHECK_MSG(Info->AllocedBulkAndControl == Total / (Usb2 ? 5 : 10) * 32, "%u bits for bulk and control transfers of %u",
                       (unsigned)Info->AllocedBulkAndControl, (unsigned)Total);
        HOST_CHECK(IsFilled(&Info->AllocedIso, sizeof(*Info) - FIELD_OFFSET(USB_BANDWIDTH_INFO, AllocedIso), 0));

        for (i = 0; i < 6; i++)
            AddEndpoint(&Endpoints[i], USBPORT_TRANSFER_TYPE_INTERRUPT, 1 << i, 10 + i, Usb2 ? UsbHighSpeed : UsbFullSpeed);
        AddEndpoint(&Endpoints[6], USBPORT_TRANSFER_TYPE_INTERRUPT, 8, 100, UsbLowSpeed);
        AddEndpoint(&Endpoints[7], USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 1, 1000, UsbFullSpeed);
        AddEndpoint(&Endpoints[8], USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 1, 500, UsbFullSpeed);
        AddEndpoint(&Endpoints[9], USBPORT_TRANSFER_TYPE_BULK, 1, 7777, UsbFullSpeed);
        AddEndpoint(&Endpoints[10], USBPORT_TRANSFER_TYPE_CONTROL, 1, 7777, UsbFullSpeed);
        AddEndpoint(&Endpoints[11], USBPORT_TRANSFER_TYPE_INTERRUPT, 1, 7777, UsbFullSpeed);
        Endpoints[11].Flags = ENDPOINT_FLAG_ROOTHUB_EP0;
        Bandwidth = Get(USBUSER_GET_BANDWIDTH_INFORMATION, sizeof(*Bandwidth), UsbUserSuccess);
        Info = &Bandwidth->BandwidthInformation;
        HOST_CHECK_MSG(Info->AllocedIso == 1500 * Intervals, "%u bits for isochronous transfers", (unsigned)Info->AllocedIso);
        Slots = &Info->AllocedInterrupt_1ms;
        for (i = 0; i < 6; i++)
            HOST_CHECK_MSG(Slots[i] == (10 + i + (i == 3 ? 100 : 0)) * (Intervals >> i), "USB %u, period %u: %u bits", Usb2 ? 2 : 1, 1u << i,
                           (unsigned)Slots[i]);
    }
}

static VOID TestPower(VOID)
{
    /* The controller wakes the system from S3; it is in D2 while the system is in S1, off in S4 and has no state for S2 */
    static const struct { ULONG System, Controller, RootHub; BOOLEAN CanWakeup, IsPowered; } States[] =
    {
        { WdmUsbPowerSystemWorking, WdmUsbPowerDeviceD0, WdmUsbPowerDeviceD0, FALSE, FALSE },
        { WdmUsbPowerSystemSleeping1, WdmUsbPowerDeviceD2, WdmUsbPowerDeviceD1, TRUE, TRUE },
        { WdmUsbPowerSystemSleeping2, WdmUsbPowerDeviceUnspecified, WdmUsbPowerDeviceD2, FALSE, FALSE },
        { WdmUsbPowerSystemSleeping3, WdmUsbPowerDeviceD3, WdmUsbPowerDeviceD2, TRUE, TRUE },
        { WdmUsbPowerSystemHibernate, WdmUsbPowerDeviceD3, WdmUsbPowerDeviceD3, FALSE, FALSE },
    };
    static const ULONG Others[] = { 0, WdmUsbPowerSystemUnspecified, WdmUsbPowerSystemShutdown, WdmUsbPowerDeviceD0, 0xFFFFFFFF };
    PUSBUSER_POWER_INFO_REQUEST Power;
    PUSB_POWER_INFO Info;
    ULONG i;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Extension->Capabilities.DeviceWake = PowerDeviceD2;
    Extension->Capabilities.SystemWake = PowerSystemSleeping3;
    RootHub.Capabilities.DeviceWake = PowerDeviceD1;
    RootHub.Capabilities.SystemWake = PowerSystemSleeping1;
    for (i = 0; i < RTL_NUMBER_OF(States); i++)
    {
        Extension->Capabilities.DeviceState[PowerSystemWorking + i] = States[i].Controller - WdmUsbPowerDeviceUnspecified;
        RootHub.Capabilities.DeviceState[PowerSystemWorking + i] = States[i].RootHub - WdmUsbPowerDeviceUnspecified;
    }

    for (i = 0; i < RTL_NUMBER_OF(States); i++)
    {
        Power = (PVOID)Prepare(USBUSER_GET_POWER_STATE_MAP, sizeof(*Power));
        Info = &Power->PowerInformation;
        Info->SystemState = States[i].System;
        HOST_CHECK(AskUser(sizeof(*Power)) == STATUS_SUCCESS && Power->Header.UsbUserStatusCode == UsbUserSuccess && Information == sizeof(*Power));
        HOST_CHECK_MSG(Info->SystemState == States[i].System && Info->HcDevicePowerState == States[i].Controller &&
                       Info->RhDevicePowerState == States[i].RootHub && Info->CanWakeup == States[i].CanWakeup && Info->IsPowered == States[i].IsPowered,
                       "system state %u: %u, controller %u, root hub %u, wakes %u, powered %u", (unsigned)States[i].System, Info->SystemState,
                       Info->HcDevicePowerState, Info->RhDevicePowerState, Info->CanWakeup, Info->IsPowered);
        HOST_CHECK(Info->HcDeviceWake == WdmUsbPowerDeviceD2 && Info->HcSystemWake == WdmUsbPowerSystemSleeping3);
        HOST_CHECK(Info->RhDeviceWake == WdmUsbPowerDeviceD1 && Info->RhSystemWake == WdmUsbPowerSystemSleeping1);
        HOST_CHECK_MSG(Info->LastSystemSleepState == WdmUsbPowerSystemUnspecified, "the last sleep state is %u", Info->LastSystemSleepState);
    }

    /* The controller keeps some power in S4, but does not wake the system from there */
    Extension->Capabilities.DeviceState[PowerSystemHibernate] = PowerDeviceD2;
    Power = (PVOID)Prepare(USBUSER_GET_POWER_STATE_MAP, sizeof(*Power));
    Power->PowerInformation.SystemState = WdmUsbPowerSystemHibernate;
    HOST_CHECK(AskUser(sizeof(*Power)) == STATUS_SUCCESS && !Power->PowerInformation.CanWakeup && Power->PowerInformation.IsPowered);

    for (i = 0; i < RTL_NUMBER_OF(Others); i++)
    {
        Power = (PVOID)Prepare(USBUSER_GET_POWER_STATE_MAP, sizeof(*Power));
        Info = &Power->PowerInformation;
        Info->SystemState = Others[i];
        Info->HcDevicePowerState = Info->RhDevicePowerState = 4711;
        HOST_CHECK(AskUser(sizeof(*Power)) == STATUS_SUCCESS && Power->Header.UsbUserStatusCode == UsbUserSuccess);
        HOST_CHECK_MSG((ULONG)Info->SystemState == Others[i] && Info->HcDevicePowerState == 4711 && Info->RhDevicePowerState == 4711 &&
                       !Info->CanWakeup && !Info->IsPowered, "system state %u: %u, %u", (unsigned)Others[i], Info->HcDevicePowerState,
                       Info->RhDevicePowerState);
    }

    RootHub.CommonExtension.PnpStateFlags = 0;
    Get(USBUSER_GET_POWER_STATE_MAP, sizeof(*Power), UsbUserDeviceNotStarted);
}

static VOID TestDriverVersion(VOID)
{
    PUSBUSER_GET_DRIVER_VERSION Version;
    ULONG Usb2;

    for (Usb2 = 0; Usb2 < 2; Usb2++)
    {
        Start(Usb2 ? USB_MINIPORT_FLAGS_USB2 : 0, TOTAL_USB11_BUS_BANDWIDTH);
        Version = Get(USBUSER_GET_USB_DRIVER_VERSION, sizeof(*Version), UsbUserSuccess);
        HOST_CHECK_MSG(Version->Parameters.DriverTrackingCode == 3, "tracking code %u", (unsigned)Version->Parameters.DriverTrackingCode);
        HOST_CHECK(Version->Parameters.USBDI_Version == 0x600 && Version->Parameters.USBUSER_Version == 4);
        HOST_CHECK(Version->Parameters.USB_Version == (Usb2 ? 0x200 : 0x110) && !Version->Parameters.CheckedMiniportDriver);
    }
}

static VOID TestStatistics(VOID)
{
    static USBPORT_DEVICE_HANDLE Devices[2];
    PUSBUSER_BUS_STATISTICS_0_REQUEST Statistics;
    LARGE_INTEGER Now;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    AddDevice(&Devices[0], 0);
    AddDevice(&Devices[1], DEVICE_HANDLE_FLAG_REMOVED);
    Frame = 1234567;
    KeQuerySystemTime(&Now);
    Statistics = Get(USBUSER_GET_BUS_STATISTICS_0, sizeof(*Statistics), UsbUserSuccess);
    HOST_CHECK(Statistics->BusStatistics0.DeviceCount == 1 && Statistics->BusStatistics0.CurrentUsbFrame == 1234567);
    HOST_CHECK(Statistics->BusStatistics0.CurrentSystemTime.QuadPart >= Now.QuadPart);
    HOST_CHECK(Statistics->BusStatistics0.RootHubEnabled && Statistics->BusStatistics0.RootHubDevicePowerState == PowerDeviceD0);

    RootHub.CommonExtension.DevicePowerState = PowerDeviceD2;
    Statistics = Get(USBUSER_GET_BUS_STATISTICS_0, sizeof(*Statistics), UsbUserSuccess);
    HOST_CHECK_MSG(Statistics->BusStatistics0.RootHubDevicePowerState == PowerDeviceD2, "a root hub in D2 is in state %u",
                   Statistics->BusStatistics0.RootHubDevicePowerState);
    RootHub.CommonExtension.PnpStateFlags = 0;
    Statistics = Get(USBUSER_GET_BUS_STATISTICS_0, sizeof(*Statistics), UsbUserSuccess);
    HOST_CHECK_MSG(!Statistics->BusStatistics0.RootHubEnabled, "a root hub that is not started is enabled");

    /* The registers of a controller that sleeps are not there */
    Extension->Flags |= USBPORT_FLAG_HC_SUSPEND;
    Extension->Flags &= ~USBPORT_FLAG_HC_STARTED;
    Extension->MiniPortFlags |= USBPORT_MPFLAG_SUSPENDED;
    Interface.Packet.Get32BitFrameNumber = GetFrameAsleep;
    Statistics = Get(USBUSER_GET_BUS_STATISTICS_0, sizeof(*Statistics), UsbUserSuccess);
    HOST_CHECK(!Statistics->BusStatistics0.CurrentUsbFrame);
}

/* What is for the driver below the controller, and what nobody answers */
static VOID TestOthers(VOID)
{
    static const ULONG Codes[] = { IOCTL_USB_GET_NODE_CONNECTION_INFORMATION, 0x32C004, 0 };
    PDEVICE_OBJECT Pdos[2] = { NULL, NULL };
    ULONG i, Count = 5;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
    {
        HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[i], 0, 0, UserMode, NULL, NULL) == STATUS_INVALID_DEVICE_REQUEST && Passed == i);
        HOST_CHECK_MSG(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[i], 0, 0, KernelMode, NULL, NULL) == STATUS_NOT_FOUND && Passed == i + 1,
                       "a driver's request 0x%x does not reach the lower driver: %x", (unsigned)Codes[i], (unsigned)Request.Irp.IoStatus.Status);
        HOST_CHECK(Send(USBPORT_PdoDeviceControl, &RootHubPdo, Codes[i], 0, 0, UserMode, NULL, NULL) == STATUS_INVALID_DEVICE_REQUEST);
        HOST_CHECK(Send(USBPORT_FdoInternalDeviceControl, &Fdo, Codes[i], 0, 0, KernelMode, NULL, NULL) == STATUS_INVALID_DEVICE_REQUEST);
        HOST_CHECK(Send(USBPORT_PdoInternalDeviceControl, &RootHubPdo, Codes[i], 0, 0, KernelMode, NULL, NULL) == STATUS_INVALID_DEVICE_REQUEST);
    }
    HOST_CHECK(Send(USBPORT_FdoInternalDeviceControl, &Fdo, IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO, 0, 0, KernelMode, &Pdos[0], &Pdos[1]) ==
               STATUS_INVALID_DEVICE_REQUEST && !Pdos[0]);
    HOST_CHECK(Send(USBPORT_FdoInternalDeviceControl, &Fdo, IOCTL_INTERNAL_USB_GET_HUB_COUNT, 0, 0, KernelMode, &Count, NULL) ==
               STATUS_INVALID_DEVICE_REQUEST && Count == 5);
}

static NTSTATUS AskRootHub(ULONG Code, PVOID Argument1, PVOID Argument2)
{
    return Send(USBPORT_PdoInternalDeviceControl, &RootHubPdo, Code, 0, 0, KernelMode, Argument1, Argument2);
}

static VOID TestRootHub(VOID)
{
    PDEVICE_OBJECT Pdos[2] = { NULL, NULL };
    PUSB_DEVICE_HANDLE Handle = NULL;
    USB_TOPOLOGY_ADDRESS Address;
    ULONG Count = 5, Port = 0;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_SUBMIT_URB, &Urbs, NULL) == STATUS_SUCCESS && Urbs == 1);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO, &Pdos[0], &Pdos[1]) == STATUS_SUCCESS);
    HOST_CHECK(Pdos[0] == &RootHubPdo && Pdos[1] == &RootHubPdo);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_HUB_COUNT, &Count, NULL) == STATUS_SUCCESS && Count == 6);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_HUB_COUNT, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_DEVICE_HANDLE, &Handle, NULL) == STATUS_SUCCESS && (PVOID)Handle == &RootHub.DeviceHandle);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_DEVICE_HANDLE, NULL, NULL) == STATUS_INVALID_PARAMETER);

    /* Nothing between the system and the root hub can be disabled or disconnected */
    Status = AskRootHub(IOCTL_INTERNAL_USB_GET_PORT_STATUS, &Port, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Port == (USBD_PORT_ENABLED | USBD_PORT_CONNECTED), "port status: %x, 0x%x", (unsigned)Status,
                   (unsigned)Port);
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_PORT_STATUS, NULL, NULL) == STATUS_INVALID_PARAMETER);

    Extension->BusNumber = 3;
    Extension->PciDeviceNumber = 29;
    Extension->PciFunctionNumber = 7;
    memset(&Address, UNTOUCHED, sizeof(Address));
    Status = AskRootHub(IOCTL_INTERNAL_USB_GET_TOPOLOGY_ADDRESS, &Address, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address.PciBusNumber == 3 && Address.PciDeviceNumber == 29 && Address.PciFunctionNumber == 7,
                   "topology address: %x, %u:%u.%u", (unsigned)Status, (unsigned)Address.PciBusNumber, (unsigned)Address.PciDeviceNumber,
                   (unsigned)Address.PciFunctionNumber);
    HOST_CHECK(IsFilled(&Address.Reserved, sizeof(Address) - FIELD_OFFSET(USB_TOPOLOGY_ADDRESS, Reserved), 0));
    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_GET_TOPOLOGY_ADDRESS, NULL, NULL) == STATUS_INVALID_PARAMETER);

    HOST_CHECK(AskRootHub(IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION, NULL, NULL) != STATUS_PENDING);
}

static VOID TestHubName(VOID)
{
    ULONG Full = sizeof(USB_HUB_NAME) + NAME_BYTES - sizeof(WCHAR), Length;
    PUSB_HUB_NAME Name;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (Length = 0; Length < Full + 6; Length++)
    {
        Name = NewBuffer(Length);
        Status = Send(USBPORT_PdoInternalDeviceControl, &RootHubPdo, IOCTL_INTERNAL_USB_GET_HUB_NAME, 0, Length, KernelMode, NULL, NULL);
        if (Length < sizeof(*Name))
        {
            HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && !Information, "hub name with %u bytes: %x", (unsigned)Length, (unsigned)Status);
            continue;
        }
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Name->ActualLength == Full && Information == (Length < Full ? sizeof(*Name) : Full),
                       "hub name with %u bytes: %x, %u returned", (unsigned)Length, (unsigned)Status, (unsigned)Information);
        if (Status == STATUS_SUCCESS)
            HOST_CHECK(Length < Full ? !Name->HubName[0] : !memcmp(Name->HubName, NAME, NAME_BYTES));
    }
    SetLink(NULL);
    NewBuffer(0x100);
    HOST_CHECK(Send(USBPORT_PdoInternalDeviceControl, &RootHubPdo, IOCTL_INTERNAL_USB_GET_HUB_NAME, 0, 0x100, KernelMode, NULL, NULL) ==
               STATUS_UNSUCCESSFUL && !Information && !PoolBlocks);
}

static VOID TestTransport(VOID)
{
    static const ULONG Codes[] = { IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS, IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE,
                                   IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE,
                                   IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE, IOCTL_USB_GET_DEVICE_CHARACTERISTICS };
    PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_REGISTRATION Registration;
    PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION Notification;
    PUSB_FRAME_NUMBER_AND_QPC_FOR_TIME_SYNC_INFORMATION Time;
    USB_CHANGE_REGISTRATION_HANDLE Handle;
    HANDLE Tracking;
    ULONG i, Completed;

    Start(USB_MINIPORT_FLAGS_USB2, 400000);
    for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
    {
        NewBuffer(0x100);
        HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[i], 0x100, 0x100, UserMode, NULL, NULL) == STATUS_INVALID_DEVICE_REQUEST);
        HOST_CHECK(!Information && !Passed && !PoolBlocks && IsFilled(Buffer, 0x100, UNTOUCHED));
        HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[i], 1, 1, KernelMode, NULL, NULL) == STATUS_BUFFER_TOO_SMALL && !Information);
    }

    NewBuffer(sizeof(USB_TRANSPORT_CHARACTERISTICS));
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[0], 0, sizeof(USB_TRANSPORT_CHARACTERISTICS), KernelMode, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(((PUSB_TRANSPORT_CHARACTERISTICS)Buffer)->MaxPotentialBandwidth == 480000000 && Information == sizeof(USB_TRANSPORT_CHARACTERISTICS));
    NewBuffer(sizeof(USB_DEVICE_CHARACTERISTICS));
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[4], 0, sizeof(USB_DEVICE_CHARACTERISTICS), KernelMode, NULL, NULL) == STATUS_SUCCESS);

    Registration = NewBuffer(sizeof(*Registration));
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[1], sizeof(*Registration), sizeof(*Registration), KernelMode, NULL, NULL) == STATUS_SUCCESS);
    Handle = Registration->Handle;
    Notification = NewBuffer(sizeof(*Notification));
    Notification->Handle = Handle;
    Completed = HostCompletedIrps;
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[2], sizeof(*Notification), sizeof(*Notification), KernelMode, NULL, NULL) == STATUS_PENDING);
    HOST_CHECK(HostCompletedIrps == Completed && (IoGetCurrentIrpStackLocation(&Request.Irp)->Control & SL_PENDING_RETURNED));
    USBPORT_SignalTransportChange(Extension, 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && Request.Irp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Request.Irp.IoStatus.Information == sizeof(*Notification) && Notification->UsbTransportCharacteristics.MaxPotentialBandwidth == 480000000);
    ((PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION)NewBuffer(sizeof(USB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION)))->Handle = Handle;
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, Codes[3], sizeof(USB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION), 0, KernelMode, NULL, NULL) ==
               STATUS_SUCCESS && !PoolBlocks);

    NewBuffer(sizeof(USB_START_TRACKING_FOR_TIME_SYNC_INFORMATION));
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_START_TRACKING_FOR_TIME_SYNC, sizeof(USB_START_TRACKING_FOR_TIME_SYNC_INFORMATION),
                    sizeof(USB_START_TRACKING_FOR_TIME_SYNC_INFORMATION), UserMode, NULL, NULL) == STATUS_SUCCESS);
    Tracking = ((PUSB_START_TRACKING_FOR_TIME_SYNC_INFORMATION)Buffer)->TimeTrackingHandle;
    Time = NewBuffer(sizeof(*Time));
    Time->TimeTrackingHandle = Tracking;
    Frame = 0x12345;
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_GET_FRAME_NUMBER_AND_QPC_FOR_TIME_SYNC, sizeof(*Time), sizeof(*Time), UserMode, NULL,
                    NULL) == STATUS_SUCCESS && Information == sizeof(*Time) && Time->CurrentUSBFrameNumber == 0x12345);
    ((PUSB_STOP_TRACKING_FOR_TIME_SYNC_INFORMATION)NewBuffer(sizeof(USB_STOP_TRACKING_FOR_TIME_SYNC_INFORMATION)))->TimeTrackingHandle = Tracking;
    HOST_CHECK(Send(USBPORT_FdoDeviceControl, &Fdo, IOCTL_USB_STOP_TRACKING_FOR_TIME_SYNC, sizeof(USB_STOP_TRACKING_FOR_TIME_SYNC_INFORMATION), 0,
                    UserMode, NULL, NULL) == STATUS_SUCCESS && !PoolBlocks);
}

/* The root hub can be disabled at any time, and its descriptors are freed under the lock of the root hub */
static PUSBPORT_RH_DESCRIPTORS SharedDescriptors;

static VOID ShowDescriptors(PKSPIN_LOCK Lock)
{
    if (Lock == &Controller.Extension.RootHubSpinLock)
        mprotect(SharedDescriptors, PAGE_SIZE, PROT_READ | PROT_WRITE);
}

static VOID HideDescriptors(PKSPIN_LOCK Lock)
{
    if (Lock == &Controller.Extension.RootHubSpinLock)
        mprotect(SharedDescriptors, PAGE_SIZE, PROT_NONE);
}

static VOID TestHubLock(VOID)
{
    PUSBUSER_CONTROLLER_INFO_0 Info;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    SharedDescriptors = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    *SharedDescriptors = *RootHub.RootHubDescriptors;
    RootHub.RootHubDescriptors = SharedDescriptors;
    mprotect(SharedDescriptors, PAGE_SIZE, PROT_NONE);
    AcquireHook = ShowDescriptors;
    ReleaseHook = HideDescriptors;
    Info = Get(USBUSER_GET_CONTROLLER_INFO_0, sizeof(*Info), UsbUserSuccess);
    HOST_CHECK(Info->Info0.NumberOfRootPorts == 6);
    AcquireHook = ReleaseHook = NULL;
    munmap(SharedDescriptors, PAGE_SIZE);
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestDiagnosticMode, TestNames, TestSymbolicName, TestHeader, TestLengths, TestUserNames, TestNoRootHub,
                                           TestController, TestBandwidth, TestPower, TestDriverVersion, TestStatistics, TestOthers, TestRootHub,
                                           TestHubName, TestTransport, TestHubLock };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    return HOST_CHECK_DONE();
}
