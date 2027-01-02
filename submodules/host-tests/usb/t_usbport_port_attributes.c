/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a hub driver is told about the ports of the root hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "usbport_interface.h"
#include <acpiioct.h>

#define PORTS 6
#define HUB_PATH "\\_SB.PCI0.EHC1.HUBN"

static USB_EXTHUB_INFORMATION_0 Information;
static USB_BUS_INTERFACE_HUB_V5 Hub;
static USBPORT_HUB_DESCRIPTORS Descriptors;
static DEVICE_OBJECT Acpi, ControllerPdo, CompanionFdo, CompanionPdo, CompanionHub;
static USBPORT_ROOT_HUB CompanionHubExtension;
static struct
{
    USBPORT_CONTROLLER Extension;
    UCHAR Miniport[256];
} Companion;

/* The firmware */
typedef struct _FIRMWARE_OBJECT
{
    PCSTR Name;
    LONG Address;      /* -1: no _ADR */
    LONG Connector[3]; /* connectable, type, capabilities; -1: no _UPC */
    LONG Visible;      /* -1: no _PLD */
} FIRMWARE_OBJECT;

static const FIRMWARE_OBJECT Objects[] =
{
    { "\\_SB.PCI0.EHC1", 0x1d0000, { -1 }, -1 },
    { "\\_SB.PCI0.EHC1._STA", -1, { -1 }, -1 },
    { "\\_SB.PCI0.EHC1.PORT", 7, { 0, 0xff }, 0 },
    { HUB_PATH, 0, { 0, 0xff }, 0 },
    { HUB_PATH ".PR01", 1, { 1, 0x00 }, 1 },
    { HUB_PATH ".PR01._UPC", -1, { -1 }, -1 },
    { HUB_PATH ".PR01.CAM0", 2, { 0, 0xff }, 0 },
    { HUB_PATH ".PR01.HUB2.PR15", 5, { 0, 0xff }, 0 },
    { HUB_PATH ".PR02", 2, { 1, 0x09, 0x2f }, 1 },
    { HUB_PATH ".PR03", 3, { 0, 0x01 }, 1 },
    { HUB_PATH ".PR04", 4, { 1, 0xff }, 0 },
    { HUB_PATH ".PR05", 5, { -1 }, 0 },
    { HUB_PATH ".PR99", PORTS + 1, { 0, 0xff }, 0 },
};
static const ULONG FirmwareAttributes[PORTS] =
{
    0,
    USB_PORTATTR_TYPEC_CONNECTOR | USB_PORTATTR_TYPEC_PCIE_TUNNELING | USB_PORTATTR_TYPEC_DP_ALT_MODE |
        USB_PORTATTR_TYPEC_TBT3_CAPABLE | 3u << USB_PORTATTR_TYPEC_RETIMER_SHIFT,
    USB_PORTATTR_NO_CONNECTOR | USB_PORTATTR_MINI_CONNECTOR,
    USB_PORTATTR_OEM_CONNECTOR | USB_PORTATTR_NO_CONNECTOR,
    0,
    0,
};
static BOOLEAN HasFirmware, IsPending, IsAnswerCut;
static ULONG FillerCount, ListCalls;

static struct
{
    IRP Irp;
    PVOID Input, Output;
    ULONG Code, InputLength, OutputLength;
    PKEVENT Event;
    PIO_STATUS_BLOCK IoStatus;
} Request;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PKEVENT Event,
                                         PIO_STATUS_BLOCK IoStatusBlock)
{
    CHECK_PASSIVE("IoBuildDeviceIoControlRequest");
    HOST_CHECK(DeviceObject == &Acpi && !InternalDeviceIoControl);
    Request.Code = IoControlCode;
    Request.Input = InputBuffer;
    Request.InputLength = InputBufferLength;
    Request.Output = OutputBuffer;
    Request.OutputLength = OutputBufferLength;
    Request.Event = Event;
    Request.IoStatus = IoStatusBlock;
    return &Request.Irp;
}

static VOID AddName(PULONG Length, PULONG Count, PCSTR Name)
{
    ULONG Size = FIELD_OFFSET(ACPI_ENUM_CHILD, Name) + (ULONG)strlen(Name) + 1;
    PACPI_ENUM_CHILD Child = (PACPI_ENUM_CHILD)((PUCHAR)Request.Output + *Length);

    if (*Length + Size <= Request.OutputLength)
    {
        Child->Flags = 0;
        Child->NameLength = (ULONG)strlen(Name) + 1;
        memcpy(Child->Name, Name, strlen(Name) + 1);
    }
    *Length += Size;
    ++*Count;
}

static NTSTATUS ListObjects(VOID)
{
    PACPI_ENUM_CHILDREN_INPUT_BUFFER Input = Request.Input;
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER Output = Request.Output;
    ULONG Length = FIELD_OFFSET(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER, Children), Count = 0, i;
    CHAR Filler[64];

    ListCalls++;
    HOST_CHECK(Request.InputLength >= sizeof(*Input) && Input->Signature == ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE);
    HOST_CHECK(Input->Flags == ENUM_CHILDREN_MULTILEVEL && !Input->NameLength && Request.OutputLength >= sizeof(*Output));
    for (i = 0; i < RTL_NUMBER_OF(Objects); i++)
        AddName(&Length, &Count, Objects[i].Name);
    for (i = 0; i < FillerCount; i++)
    {
        snprintf(Filler, sizeof(Filler), HUB_PATH ".PR01.X%03X", (unsigned)i);
        AddName(&Length, &Count, Filler);
    }
    Output->Signature = ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE;
    Output->NumberOfChildren = Length > Request.OutputLength ? Length : Count;
    return Length > Request.OutputLength ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

/* A package comes as its elements, a number has 8 bytes */
static NTSTATUS EvaluateMethod(VOID)
{
    PACPI_EVAL_INPUT_BUFFER_EX Input = Request.Input;
    PACPI_EVAL_OUTPUT_BUFFER Output = Request.Output;
    PACPI_METHOD_ARGUMENT Argument = Output->Argument;
    const FIRMWARE_OBJECT *Object = NULL;
    ULONG64 Values[4] = { 0 };
    UCHAR Location[20] = { 2 };
    ULONG Count = 0, i;
    PCSTR Method;

    HOST_CHECK(Request.InputLength == sizeof(*Input) && Input->Signature == ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX);
    Method = strrchr(Input->MethodName, '.');
    for (i = 0; i < RTL_NUMBER_OF(Objects); i++)
        if (strlen(Objects[i].Name) == (size_t)(Method - Input->MethodName) && !strncmp(Objects[i].Name, Input->MethodName, strlen(Objects[i].Name)))
            Object = &Objects[i];
    if (!Object)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (!strcmp(Method, "._ADR") && Object->Address >= 0)
    {
        Values[0] = Object->Address;
        Count = 1;
    }
    else if (!strcmp(Method, "._UPC") && Object->Connector[0] >= 0)
    {
        for (i = 0; i < 3; i++)
            Values[i] = Object->Connector[i];
        Count = 4;
    }
    else if (strcmp(Method, "._PLD") || Object->Visible < 0)
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    for (i = 0; i < Count; i++, Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument))
    {
        Argument->Type = ACPI_METHOD_ARGUMENT_INTEGER;
        Argument->DataLength = sizeof(Values[i]);
        memcpy(Argument->Data, &Values[i], sizeof(Values[i]));
    }
    if (!Count)
    {
        Location[8] = (UCHAR)Object->Visible;
        Argument->Type = ACPI_METHOD_ARGUMENT_BUFFER;
        Argument->DataLength = sizeof(Location);
        memcpy(Argument->Data, Location, sizeof(Location));
        Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
        Count = 1;
    }
    Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Output->Count = Count;
    Output->Length = (ULONG)((PUCHAR)Argument - (PUCHAR)Output);
    HOST_CHECK(Output->Length <= Request.OutputLength);
    if (IsAnswerCut)
    {
        /* what is behind the end is not part of the answer */
        Output->Length = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + 6;
    }
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    HOST_CHECK(DeviceObject == &Acpi && Irp == &Request.Irp);
    if (HasFirmware && Request.Code == IOCTL_ACPI_ENUM_CHILDREN)
        Status = ListObjects();
    else if (HasFirmware && Request.Code == IOCTL_ACPI_EVAL_METHOD_EX)
        Status = EvaluateMethod();
    /* An error that is not pended is only the return value, the I/O manager leaves the status block and the event alone */
    if (!NT_ERROR(Status) || IsPending)
    {
        Request.IoStatus->Status = Status;
        Request.Event->Header.SignalState = 1;
    }
    return IsPending ? STATUS_PENDING : Status;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == Request.Event && IsPending && !Timeout);
    return STATUS_SUCCESS;
}

/* The registry. A device object that is not the lowest one of its device has no key. */
typedef struct _REGISTRY_VALUE
{
    PDEVICE_OBJECT Device;
    WCHAR Name[20];
    ULONG Type;
    ULONG Length;
    UCHAR Data[64];
} REGISTRY_VALUE;

static REGISTRY_VALUE Registry[16];
static ULONG RegistryCount, OpenKeys;

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE DevInstRegKey)
{
    CHECK_PASSIVE("IoOpenDeviceRegistryKey");
    HOST_CHECK(DevInstKeyType == PLUGPLAY_REGKEY_DEVICE);
    if (DeviceObject != &ControllerPdo && DeviceObject != &RootHubPdo)
        return STATUS_INVALID_DEVICE_REQUEST;
    OpenKeys++;
    *DevInstRegKey = DeviceObject;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG DataSize)
{
    REGISTRY_VALUE *Value = &Registry[RegistryCount++];

    HOST_CHECK(RegistryCount <= RTL_NUMBER_OF(Registry) && DataSize <= sizeof(Value->Data));
    memset(Value, 0, sizeof(*Value));
    Value->Device = KeyHandle;
    memcpy(Value->Name, ValueName->Buffer, min(ValueName->Length, sizeof(Value->Name) - 2));
    Value->Type = Type;
    Value->Length = DataSize;
    memcpy(Value->Data, Data, DataSize);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length,
                               PULONG ResultLength)
{
    PKEY_VALUE_FULL_INFORMATION Full = Buffer;
    ULONG i;

    for (i = 0; i < RegistryCount; i++)
    {
        if (Registry[i].Device != KeyHandle || memcmp(Registry[i].Name, ValueName->Buffer, ValueName->Length) ||
            Registry[i].Name[ValueName->Length / sizeof(WCHAR)])
            continue;
        HOST_CHECK(Class == KeyValueFullInformation && sizeof(*Full) + Registry[i].Length <= Length);
        Full->DataOffset = sizeof(*Full);
        Full->DataLength = Registry[i].Length;
        memcpy(Full + 1, Registry[i].Data, Registry[i].Length);
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static VOID SetPortValue(PDEVICE_OBJECT Device, PCWSTR Name, ULONG Value)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    ZwSetValueKey(Device, &String, 0, REG_DWORD, &Value, sizeof(Value));
}

static const REGISTRY_VALUE *FindValue(PCWSTR Name)
{
    ULONG i;

    for (i = 0; i < RegistryCount; i++)
        if (Registry[i].Device == &RootHubPdo && !memcmp(Registry[i].Name, Name, (wcslen(Name) + 1) * sizeof(WCHAR)))
            return &Registry[i];
    return NULL;
}

/* Companions and miniport */
static LONG References;
static ULONG OwnedPorts;
static BOOLEAN IsRouted;

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &CompanionFdo);
    return ++References;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return --References;
}

NTSTATUS NTAPI USBPORT_GetSymbolicName(PDEVICE_OBJECT Pdo, PUNICODE_STRING Name)
{
    HOST_CHECK(Pdo == &CompanionHub && References > 0);
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, sizeof(L"USB#CC"), USB_PORT_TAG);
    memcpy(Name->Buffer, L"USB#CC", sizeof(L"USB#CC"));
    Name->MaximumLength = sizeof(L"USB#CC");
    Name->Length = sizeof(L"USB#CC") - sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static MPSTATUS NTAPI ReadPortStatus(PVOID MiniPortExtension, USHORT Port, PUSB_PORT_STATUS_AND_CHANGE Status)
{
    CHECK_LOCKED("RH_GetPortStatus");
    Status->AsUlong32 = 0x100;
    if (OwnedPorts & 1u << Port)
        Status->PortStatus.Usb20PortStatus.Reserved1 = USB20_PORT_STATUS_RESERVED1_OWNED_BY_COMPANION;
    return MP_STATUS_SUCCESS;
}

static BOOLEAN NTAPI QueryCompanion(PVOID MiniPortExtension, USHORT Port, PUSBPORT_COMPANION_PORT_INFO Info)
{
    if (!IsRouted || Port > 2)
        return FALSE;
    Info->CompanionIndex = 1;
    Info->CompanionPortNumber = 3 - Port;
    return TRUE;
}

static BOOLEAN NTAPI QueryAttributes(PVOID MiniPortExtension, USHORT Port, PULONG Attributes)
{
    *Attributes = USB_PORTATTR_DEBUG_CAPABLE;
    return Port == 6;
}

static VOID Start(ULONG MiniportFlags)
{
    BlockCount = 0;
    StartController(MiniportFlags, TOTAL_USB11_BUS_BANDWIDTH);
    memset(&Companion, 0, sizeof(Companion));
    memset(&CompanionHubExtension, 0, sizeof(CompanionHubExtension));
    memset(&Descriptors, 0, sizeof(Descriptors));
    InitializeListHead(&USBPORT_USB1FdoList);
    InitializeListHead(&USBPORT_USB2FdoList);
    Descriptors.Hub.bNumberOfPorts = PORTS;
    RootHub.FdoDevice = &Fdo;
    RootHub.HubDescriptors = &Descriptors;
    Controller.Extension.CommonExtension.SelfDevice = &Fdo;
    Controller.Extension.CommonExtension.LowerDevice = &Acpi;
    Controller.Extension.CommonExtension.LowerPdoDevice = &ControllerPdo;
    Controller.Extension.PciFunctionNumber = 7;
    Interface.Packet.RH_GetPortStatus = ReadPortStatus;
    CompanionFdo.DeviceExtension = &Companion.Extension;
    CompanionHub.DeviceExtension = &CompanionHubExtension;
    CompanionHubExtension.FdoDevice = &CompanionFdo;
    Companion.Extension.CommonExtension.SelfDevice = &CompanionFdo;
    Companion.Extension.CommonExtension.LowerPdoDevice = &CompanionPdo;
    Companion.Extension.MiniPortInterface = &Interface;
    Companion.Extension.RootHubPdo = &CompanionHub;
    HasFirmware = IsPending = IsAnswerCut = IsRouted = FALSE;
    FillerCount = ListCalls = RegistryCount = OwnedPorts = 0;
    References = 0;
    Hub = QueryHubInterface(&RootHubPdo);
}

static VOID Query(PCSTR Name)
{
    ULONG Length = 1, i;
    NTSTATUS Status;

    memset(&Information, 0xA5, sizeof(Information));
    Status = Hub.GetExtendedHubInformation(&RootHubPdo, &RootHubPdo, &Information, sizeof(Information), &Length);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Length == sizeof(Information) && Information.NumberOfPorts == PORTS,
                   "%s: status %x, %u bytes", Name, (unsigned)Status, (unsigned)Length);
    for (i = 0; i < PORTS; i++)
        HOST_CHECK(Information.Port[i].PhysicalPortNumber == i + 1 && Information.Port[i].PortLabelNumber == i &&
                   !Information.Port[i].VidOverride && !Information.Port[i].PidOverride);
    HOST_CHECK_MSG(!PoolBlocks && !References && !OpenKeys, "%s: %u blocks, %d references and %u keys are left", Name, (unsigned)PoolBlocks,
                   (int)References, (unsigned)OpenKeys);
}

static VOID CheckPorts(PCSTR Name, const ULONG *Firmware, ULONG Common)
{
    ULONG i;

    for (i = 0; i < PORTS; i++)
        HOST_CHECK_MSG(Information.Port[i].PortAttributes == ((Firmware ? Firmware[i] : 0) | Common), "%s: port %u has %08x, not %08x", Name,
                       (unsigned)i + 1, (unsigned)Information.Port[i].PortAttributes, (unsigned)((Firmware ? Firmware[i] : 0) | Common));
}

static VOID TestLimits(VOID)
{
    ULONG Length = 1;

    Start(0);
    memset(&Information, 0xA5, sizeof(Information));
    HOST_CHECK(Hub.GetExtendedHubInformation(&RootHubPdo, &CompanionHub, &Information, sizeof(Information), &Length) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Length && Information.NumberOfPorts == 0xA5A5A5A5);
    Length = 1;
    HOST_CHECK(Hub.GetExtendedHubInformation(&RootHubPdo, &RootHubPdo, &Information, sizeof(Information) - 1, &Length) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(!Length && Information.NumberOfPorts == 0xA5A5A5A5);
    Query("no firmware");
    CheckPorts("no firmware", NULL, 0);
    IsPending = TRUE;
    Query("no firmware, answered late");
    CheckPorts("no firmware, answered late", NULL, 0);
}

static VOID TestFirmware(VOID)
{
    Start(0);
    HasFirmware = TRUE;
    Query("a USB 1.1 controller");
    CheckPorts("a USB 1.1 controller", FirmwareAttributes, 0);
    HOST_CHECK(ListCalls == 1);

    IsPending = TRUE;
    Query("slow firmware");
    CheckPorts("slow firmware", FirmwareAttributes, 0);

    ListCalls = 0;
    FillerCount = 0x300;
    Query("a long list");
    CheckPorts("a long list", FirmwareAttributes, 0);
    HOST_CHECK(ListCalls == 2);

    IsAnswerCut = TRUE;
    Query("an answer without its values");
    CheckPorts("an answer without its values", NULL, 0);

    Start(USB_MINIPORT_FLAGS_USB2);
    HasFirmware = TRUE;
    Query("a USB 2 controller");
    CheckPorts("a USB 2 controller", FirmwareAttributes, USB_PORTATTR_SHARED_USB2);
}

static VOID TestRegistry(VOID)
{
    ULONG Expected[PORTS] = { 0x100, 0x100, USB_PORTATTR_OEM_CONNECTOR, 0x100, 0x100, 0x100 };

    Start(0);
    SetPortValue(&ControllerPdo, L"PortAttrX", 0x100);
    SetPortValue(&ControllerPdo, L"PortAttr03", USB_PORTATTR_OEM_CONNECTOR);
    Query("values in the registry");
    CheckPorts("values in the registry", Expected, 0);
}

static VOID TestMiniport(VOID)
{
    ULONG Expected[PORTS] = { 0, 0, 0, USB_PORTATTR_OWNED_BY_CC, 0, USB_PORTATTR_DEBUG_CAPABLE };

    Start(USB_MINIPORT_FLAGS_USB2);
    OwnedPorts = 1u << 4;
    Interface.Packet.QueryPortAttributes = QueryAttributes;
    Query("a USB 2 controller");
    CheckPorts("a USB 2 controller", Expected, USB_PORTATTR_SHARED_USB2);

    /* The registers of a sleeping controller are out of reach */
    Controller.Extension.Flags |= USBPORT_HC_SUSPENDED;
    Controller.Extension.MiniPortFlags |= USBPORT_MPFLAG_SUSPENDED;
    Expected[3] = 0;
    Query("a sleeping USB 2 controller");
    CheckPorts("a sleeping USB 2 controller", Expected, USB_PORTATTR_SHARED_USB2);
}

static VOID TestCompanions(VOID)
{
    ULONG Expected[PORTS] = { 0 };
    const REGISTRY_VALUE *Value;

    /* The miniport knows the wires */
    Start(USB_MINIPORT_FLAGS_USB2);
    Companion.Extension.Flags = USBPORT_HC_STARTED | USBPORT_HC_COMPANION;
    USBPORT_AddUSB1Fdo(&CompanionFdo);
    Interface.Packet.QueryCompanionPortInfo = QueryCompanion;
    IsRouted = TRUE;
    Expected[0] = 1u << USB_PORTATTR_COMPANION_INDEX_SHIFT | 2u << USB_PORTATTR_COMPANION_PORT_SHIFT;
    Expected[1] = 1u << USB_PORTATTR_COMPANION_INDEX_SHIFT | 1u << USB_PORTATTR_COMPANION_PORT_SHIFT;
    Query("a USB 2 controller with a companion");
    CheckPorts("a USB 2 controller with a companion", Expected, USB_PORTATTR_SHARED_USB2);
    Value = FindValue(L"CompanionHub02");
    HOST_CHECK_MSG(Value != NULL, "the hub driver does not find the name of the companion");
    if (Value)
        HOST_CHECK(Value->Type == REG_SZ && Value->Length == sizeof(L"USB#CC") && !memcmp(Value->Data, L"USB#CC", Value->Length));
    HOST_CHECK(!FindValue(L"CompanionHub03") && RegistryCount == 2);

    /* ... or not, then nobody does */
    RegistryCount = 0;
    IsRouted = FALSE;
    Query("a USB 2 controller without routing");
    CheckPorts("a USB 2 controller without routing", NULL, USB_PORTATTR_SHARED_USB2);
    HOST_CHECK(!RegistryCount);

    /* The other side */
    Start(0);
    Controller.Extension.Flags |= USBPORT_HC_COMPANION;
    Query("a companion alone");
    CheckPorts("a companion alone", NULL, 0);
    Companion.Extension.Flags = USBPORT_HC_STARTED;
    USBPORT_AddUSB1Fdo(&Fdo);
    USBPORT_AddUSB2Fdo(&CompanionFdo);
    Query("a companion");
    CheckPorts("a companion", NULL, USB_PORTATTR_NO_OVERCURRENT_UI);
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestLimits, TestFirmware, TestRegistry, TestMiniport, TestCompanions };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    return HOST_CHECK_DONE();
}
