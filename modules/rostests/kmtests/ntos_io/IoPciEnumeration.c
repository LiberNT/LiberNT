/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Every PCI function in configuration space has a PnP device, whatever its device number
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ntstrsafe.h>
#include <cfg.h>
#include <initguid.h>
#include <devpkey.h>

#define NDEBUG
#include <debug.h>

#define PCI_ENUM_ROOT L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\PCI"
#define PCI_SCAN_MAX_DEPTH 16

typedef struct _PCI_SCAN_CONTEXT
{
    BOOLEAN SeenBus[PCI_MAX_BRIDGE_NUMBER + 1];
    UCHAR Present[PCI_MAX_BRIDGE_NUMBER + 1][PCI_MAX_DEVICES];
    PDEVICE_OBJECT TestPort;
    ULONG Functions;
    ULONG FunctionsAfterDeviceZeroGap;
} PCI_SCAN_CONTEXT, *PPCI_SCAN_CONTEXT;

static PVOID
ReadProperty(PDEVICE_OBJECT Pdo, DEVICE_REGISTRY_PROPERTY Property, PULONG Size)
{
    ULONG Bytes = 0;
    PVOID Buffer;
    NTSTATUS Status = IoGetDeviceProperty(Pdo, Property, 0, NULL, &Bytes);

    *Size = 0;
    if (NT_SUCCESS(Status) && !Bytes)
        return NULL;
    ok(Status == STATUS_BUFFER_TOO_SMALL && Bytes, "PCI property %u size status %lx, %lu bytes\n", Property, Status, Bytes);
    if (Status != STATUS_BUFFER_TOO_SMALL || !Bytes)
        return NULL;
    Buffer = ExAllocatePoolWithTag(PagedPool, Bytes, 'tPmK');
    ok(Buffer != NULL, "No memory for PCI property %u\n", Property);
    if (!Buffer)
        return NULL;
    Status = IoGetDeviceProperty(Pdo, Property, Bytes, Buffer, Size);
    ok(NT_SUCCESS(Status) && *Size <= Bytes, "PCI property %u status %lx, %lu bytes\n", Property, Status, *Size);
    if (!NT_SUCCESS(Status) || *Size > Bytes)
    {
        ExFreePoolWithTag(Buffer, 'tPmK');
        *Size = 0;
        return NULL;
    }
    return Buffer;
}

/* What the registers of a function in D1 to D3 read as is up to the function */
static
BOOLEAN
Sleeps(
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _In_ PPCI_COMMON_HEADER Header)
{
    PCI_PM_CAPABILITY Power;
    UCHAR Offset;

    if (!(Header->Status & PCI_STATUS_CAPABILITIES_LIST) || PCI_CONFIGURATION_TYPE(Header) > PCI_BRIDGE_TYPE)
        return FALSE;
    Offset = Header->u.type0.CapabilitiesPtr & ~3;
    for (ULONG Left = 48; Offset >= PCI_COMMON_HDR_LENGTH && Left; --Left)
    {
        if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Power, Offset, sizeof(Power)) != sizeof(Power))
            return FALSE;
        if (Power.Header.CapabilityID == PCI_CAPABILITY_ID_POWER_MANAGEMENT)
            return Power.PMCSR.ControlStatus.PowerState != 0;
        Offset = Power.Header.Next & ~3;
    }
    return FALSE;
}

static VOID
CheckBars(PDEVICE_OBJECT Pdo, ULONG Bus, ULONG Address)
{
    const ULONG Offset = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors);
    const ULONG First = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors);
    PCI_SLOT_NUMBER Slot = {0};
    PCI_COMMON_HEADER Header;
    PCM_RESOURCE_LIST Raw;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Items = NULL;
    ULONGLONG Sizes[PCI_TYPE0_ADDRESSES] = {0};
    ULONG Size, Flags = 0, Problem = 0, Count = 0, Bars;
    DEVPROPTYPE Type;
    NTSTATUS Status;
    BOOLEAN Started, Debugger;

    Slot.u.bits.DeviceNumber = Address >> 16;
    Slot.u.bits.FunctionNumber = Address & 0xFFFF;
    Size = HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Header, 0, sizeof(Header));
    ok(Size == sizeof(Header), "%lu:%lx header %lu bytes\n", Bus, Address, Size);
    if (Size != sizeof(Header))
        return;
    Bars = PCI_CONFIGURATION_TYPE(&Header) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES :
           PCI_CONFIGURATION_TYPE(&Header) == PCI_DEVICE_TYPE ? PCI_TYPE0_ADDRESSES : 0;
    Status = IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Size, &Type);
    ok(NT_SUCCESS(Status) && Type == DEVPROP_TYPE_UINT32 && Size == sizeof(Flags), "%lu:%lx devnode status %lx\n", Bus, Address, Status);
    Started = !!(Flags & DN_STARTED);
    Status = IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_ProblemCode, LOCALE_NEUTRAL, 0, sizeof(Problem), &Problem, &Size, &Type);
    Debugger = NT_SUCCESS(Status) && Type == DEVPROP_TYPE_UINT32 && Problem == CM_PROB_USED_BY_DEBUGGER;
    Raw = ReadProperty(Pdo, Debugger ? DevicePropertyBootConfiguration : DevicePropertyAllocatedResources, &Size);
    if (Raw)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Raw->List->PartialResourceList;

        ok(Size >= Offset && Raw->Count == 1 && List->Count <= (Size - Offset) / sizeof(*Items), "%lu:%lx invalid resource list\n", Bus, Address);
        if (Size >= Offset && Raw->Count == 1 && List->Count <= (Size - Offset) / sizeof(*Items))
        {
            Count = List->Count;
            Items = List->PartialDescriptors;
        }
    }
    trace("PCI %02lx:%05lx %04x:%04x class %02x started %u problem %lu resources %lu\n",
          Bus, Address, Header.VendorID, Header.DeviceID, Header.BaseClass, Started, Problem, Count);
    for (ULONG I = 0; I < Count; ++I)
    {
        ULONG Data[4] = {0};

        C_ASSERT(sizeof(Items[I].u) <= sizeof(Data));
        RtlCopyMemory(Data, &Items[I].u, sizeof(Items[I].u));
        trace("PCI %02lx:%05lx #%lu %u %u %x %lx %lx %lx %lx\n", Bus, Address, I, Items[I].Type, Items[I].ShareDisposition,
              Items[I].Flags, Data[0], Data[1], Data[2], Data[3]);
    }
    Requirements = ReadProperty(Pdo, DevicePropertyResourceRequirements, &Size);
    if (Requirements && Size >= First && Requirements->AlternativeLists && Requirements->List->Count <= (Size - First) / sizeof(IO_RESOURCE_DESCRIPTOR))
    {
        for (ULONG I = 1; I < Requirements->List->Count; ++I)
        {
            PIO_RESOURCE_DESCRIPTOR Tag = &Requirements->List->Descriptors[I];
            ULONG Index;

            if (Tag->Type != CmResourceTypeDevicePrivate || Tag->u.DevicePrivate.Data[0] != 1)
                continue;
            Index = Tag->u.DevicePrivate.Data[1];
            if (Index < Bars && (Tag[-1].Type == CmResourceTypePort || Tag[-1].Type == CmResourceTypeMemory || Tag[-1].Type == CmResourceTypeMemoryLarge))
                Sizes[Index] = RtlIoDecodeMemIoResource(Tag - 1, NULL, NULL, NULL);
        }
    }
    for (ULONG I = 0; I < Bars && (Started || Debugger) && !Sleeps(Bus, Slot, &Header); ++I)
    {
        ULONG Index = I, Value = Header.u.type0.BaseAddresses[I], J;
        BOOLEAN Port = !!(Value & PCI_ADDRESS_IO_SPACE);
        ULONGLONG Base = Value & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);

        if (!Port && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT && I + 1 < Bars)
            Base |= (ULONGLONG)Header.u.type0.BaseAddresses[++I] << 32;
        if (!Base && !Sizes[Index])
            continue;
        for (J = 0; J < Count; ++J)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR D = &Items[J];
            ULONGLONG Start, Length;

            if (Port ? D->Type != CmResourceTypePort || (D->Flags & CM_RESOURCE_PORT_WINDOW_DECODE) :
                (D->Type != CmResourceTypeMemory && D->Type != CmResourceTypeMemoryLarge) || (D->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE))
                continue;
            Length = RtlCmDecodeMemIoResource(D, &Start);
            if (Start == Base && Length && !(Length & (Length - 1)) && (!Sizes[Index] || Length == Sizes[Index]))
                break;
        }
        ok(J < Count, "%lu:%lx BAR %lu at %I64x length %I64x missing from %s resources\n",
           Bus, Address, Index, Base, Sizes[Index], Debugger ? "debugger boot" : "allocated");
    }
    if (Requirements)
        ExFreePoolWithTag(Requirements, 'tPmK');
    if (Raw)
        ExFreePoolWithTag(Raw, 'tPmK');
}

static
BOOLEAN
CollectDevices(
    _Inout_ PPCI_SCAN_CONTEXT Context)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *Devices;
    ULONG Count = 0, Size, Bus, Address, Index;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Devices = ExAllocatePoolWithTag(NonPagedPoolNx, (Count + 16) * sizeof(*Devices), 'tPmK');
    if (!Devices)
    {
        ObDereferenceObject(Driver);
        return FALSE;
    }
    Status = IoEnumerateDeviceObjectList(Driver, Devices, (Count + 16) * sizeof(*Devices), &Count);
    ObDereferenceObject(Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
    {
        PDEVICE_OBJECT Pdo = Devices[Index];

        if ((Pdo->Flags & DO_BUS_ENUMERATED_DEVICE) &&
            NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Size)) &&
            NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Address), &Address, &Size)) &&
            Bus <= PCI_MAX_BRIDGE_NUMBER && (Address >> 16) < PCI_MAX_DEVICES && (Address & 0xFFFF) < PCI_MAX_FUNCTION)
        {
            CheckBars(Pdo, Bus, Address);
            Context->Present[Bus][Address >> 16] |= (UCHAR)(1u << (Address & 0xFFFF));
            if (Bus == 0 && Address == (10u << 16) && !Context->TestPort)
            {
                ObReferenceObject(Pdo);
                Context->TestPort = Pdo;
            }
        }
        ObDereferenceObject(Pdo);
    }
    ExFreePoolWithTag(Devices, 'tPmK');
    return NT_SUCCESS(Status);
}

static
HANDLE
OpenKey(
    _In_opt_ HANDLE Parent,
    _In_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Key = NULL;

    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_READ, &ObjectAttributes)))
        return NULL;
    return Key;
}

static
BOOLEAN
InstanceHasAddress(
    _In_ HANDLE DeviceKey,
    _In_ ULONG Address)
{
    static const UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Address");
    UCHAR Buffer[sizeof(KEY_BASIC_INFORMATION) + 256 * sizeof(WCHAR)];
    PKEY_BASIC_INFORMATION Basic = (PKEY_BASIC_INFORMATION)Buffer;
    UCHAR ValueBuffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)ValueBuffer;
    ULONG Index;
    ULONG Length;

    for (Index = 0; ; Index++)
    {
        UNICODE_STRING Name;
        HANDLE Instance;
        BOOLEAN Match = FALSE;

        if (!NT_SUCCESS(ZwEnumerateKey(DeviceKey, Index, KeyBasicInformation, Basic, sizeof(Buffer) - sizeof(WCHAR), &Length)))
            return FALSE;

        Name.Buffer = Basic->Name;
        Name.Length = Name.MaximumLength = (USHORT)Basic->NameLength;
        Instance = OpenKey(DeviceKey, &Name);
        if (!Instance)
            continue;

        if (NT_SUCCESS(ZwQueryValueKey(Instance, (PUNICODE_STRING)&ValueName, KeyValuePartialInformation,
                                       Value, sizeof(ValueBuffer), &Length)) &&
            Value->DataLength == sizeof(ULONG) &&
            *(PULONG)Value->Data == Address)
        {
            Match = TRUE;
        }
        ZwClose(Instance);
        if (Match)
            return TRUE;
    }
}

static
BOOLEAN
FunctionHasDevice(
    _In_ USHORT VendorId,
    _In_ USHORT DeviceId,
    _In_ ULONG Address)
{
    UNICODE_STRING RootName = RTL_CONSTANT_STRING(PCI_ENUM_ROOT);
    UCHAR Buffer[sizeof(KEY_BASIC_INFORMATION) + 256 * sizeof(WCHAR)];
    PKEY_BASIC_INFORMATION Basic = (PKEY_BASIC_INFORMATION)Buffer;
    WCHAR Prefix[32];
    SIZE_T PrefixLength;
    HANDLE Root;
    ULONG Index;
    ULONG Length;
    BOOLEAN Found = FALSE;

    Root = OpenKey(NULL, &RootName);
    if (!Root)
        return FALSE;

    RtlStringCbPrintfW(Prefix, sizeof(Prefix), L"VEN_%04X&DEV_%04X&", VendorId, DeviceId);
    PrefixLength = wcslen(Prefix) * sizeof(WCHAR);

    for (Index = 0; !Found; Index++)
    {
        UNICODE_STRING Name;
        HANDLE DeviceKey;

        if (!NT_SUCCESS(ZwEnumerateKey(Root, Index, KeyBasicInformation, Basic, sizeof(Buffer) - sizeof(WCHAR), &Length)))
            break;
        if (Basic->NameLength < PrefixLength ||
            _wcsnicmp(Basic->Name, Prefix, PrefixLength / sizeof(WCHAR)) != 0)
        {
            continue;
        }

        Name.Buffer = Basic->Name;
        Name.Length = Name.MaximumLength = (USHORT)Basic->NameLength;
        DeviceKey = OpenKey(Root, &Name);
        if (DeviceKey)
        {
            Found = InstanceHasAddress(DeviceKey, Address);
            ZwClose(DeviceKey);
        }
    }

    ZwClose(Root);
    return Found;
}

static
VOID
ScanBus(
    _Inout_ PPCI_SCAN_CONTEXT Context,
    _In_ ULONG Bus,
    _In_ ULONG Depth)
{
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot;
    ULONG Device;
    ULONG Function;
    BOOLEAN DeviceZeroPresent = FALSE;

    if (Bus > PCI_MAX_BRIDGE_NUMBER || Context->SeenBus[Bus] || Depth > PCI_SCAN_MAX_DEPTH)
        return;
    Context->SeenBus[Bus] = TRUE;

    Slot.u.AsULONG = 0;
    for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
    {
        Slot.u.bits.DeviceNumber = Device;
        for (Function = 0; Function < PCI_MAX_FUNCTION; Function++)
        {
            Slot.u.bits.FunctionNumber = Function;
            RtlZeroMemory(&Header, sizeof(Header));
            HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Header, 0, sizeof(Header));
            if (Header.VendorID == PCI_INVALID_VENDORID || Header.VendorID == 0)
            {
                if (Function == 0)
                    break;
                continue;
            }

            if (Device == 0)
                DeviceZeroPresent = TRUE;
            Context->Functions++;
            if (Bus != 0 && !DeviceZeroPresent)
                Context->FunctionsAfterDeviceZeroGap++;

            ok((Context->Present[Bus][Device] & (1u << Function)) != 0,
               "%02lx:%02lx.%lx has no PCI PDO at this bus and address\n", Bus, Device, Function);
            ok(FunctionHasDevice(Header.VendorID, Header.DeviceID, (Device << 16) | Function),
               "%02lx:%02lx.%lx %04x:%04x has no PnP device\n",
               Bus, Device, Function, Header.VendorID, Header.DeviceID);

            if (PCI_CONFIGURATION_TYPE(&Header) == PCI_BRIDGE_TYPE &&
                Header.u.type1.SecondaryBus > Bus)
            {
                ScanBus(Context, Header.u.type1.SecondaryBus, Depth + 1);
            }

            if (Function == 0 && !PCI_MULTIFUNCTION_DEVICE(&Header))
                break;
        }
    }
}

static BOOLEAN
ReadHeader(ULONG Bus, ULONG Device, PPCI_COMMON_HEADER Header)
{
    PCI_SLOT_NUMBER Slot = {0};

    Slot.u.bits.DeviceNumber = Device;
    return HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, Header, 0, sizeof(*Header)) == sizeof(*Header) &&
           Header->VendorID != PCI_INVALID_VENDORID && Header->VendorID != 0;
}

static VOID
RescanPort(PDEVICE_OBJECT Port)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    PDEVICE_OBJECT Top = IoGetAttachedDeviceReference(Port);
    PDEVICE_RELATIONS Relations;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &IoStatus);
    ok(Irp != NULL, "Cannot build BusRelations request\n");
    if (Irp)
    {
        Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
        Irp->IoStatus.Information = 0;
        Stack = IoGetNextIrpStackLocation(Irp);
        Stack->MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        Stack->Parameters.QueryDeviceRelations.Type = BusRelations;
        Status = IoCallDriver(Top, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = IoStatus.Status;
        }
        ok_eq_hex(Status, STATUS_SUCCESS);
        Relations = NT_SUCCESS(Status) ? (PDEVICE_RELATIONS)IoStatus.Information : NULL;
        ok(Relations && Relations->Count >= 2, "Rescan missed the functions under the cleared port\n");
        if (Relations)
        {
            for (ULONG I = 0; I < Relations->Count; ++I)
                ObDereferenceObject(Relations->Objects[I]);
            ExFreePool(Relations);
        }
    }
    ObDereferenceObject(Top);
}

static VOID
CheckClearedPort(PPCI_SCAN_CONTEXT Context)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\ACPI\\LBR0014");
    HANDLE Fixture = OpenKey(NULL, &Name);
    PCI_COMMON_HEADER Port, Other, Controller, Card;
    ULONGLONG Base, Limit, Address;
    ULONG Bus;

    if (!Fixture)
        return;
    ZwClose(Fixture);
    if (!ReadHeader(0, 10, &Port) || !ReadHeader(0, 11, &Other))
    {
        ok(FALSE, "Missing Q35 test port or sibling\n");
        return;
    }
    Bus = Port.u.type1.SecondaryBus;
    ok(Port.u.type1.PrimaryBus == 0 && Bus && Bus <= Port.u.type1.SubordinateBus, "Invalid bus range %lu-%u\n", Bus, Port.u.type1.SubordinateBus);
    ok(Other.u.type1.SecondaryBus && Other.u.type1.SecondaryBus <= Other.u.type1.SubordinateBus, "Invalid sibling range\n");
    ok(Port.u.type1.SubordinateBus < Other.u.type1.SecondaryBus || Bus > Other.u.type1.SubordinateBus, "Port overlaps sibling\n");
    ok(Port.Command & PCI_ENABLE_MEMORY_SPACE, "Port command %x\n", Port.Command);
    ok(Context->TestPort != NULL, "Missing test port PDO\n");
    if (Bus && Context->TestPort)
        RescanPort(Context->TestPort);
    if (!Bus || !ReadHeader(Bus, 0, &Controller) || !ReadHeader(Bus, 1, &Card))
    {
        ok(FALSE, "Missing functions behind the cleared port\n");
        return;
    }
    ok(Controller.VendorID == 0x1B36 && Controller.DeviceID == 0xD, "Wrong controller on bus %lu\n", Bus);
    ok(Card.VendorID == 0x1B36 && Card.DeviceID == 5, "Wrong test device on bus %lu\n", Bus);
    ok(Context->Present[Bus][0] & 1, "No controller PDO\n");
    ok(Context->Present[Bus][1] & 1, "No test device PDO\n");
    Base = (ULONG)(Port.u.type1.MemoryBase & 0xFFF0) << 16;
    Limit = ((ULONG)(Port.u.type1.MemoryLimit & 0xFFF0) << 16) | 0xFFFFF;
    Address = ((ULONGLONG)Controller.u.type0.BaseAddresses[1] << 32) | (Controller.u.type0.BaseAddresses[0] & PCI_ADDRESS_MEMORY_ADDRESS_MASK);
    ok(Controller.Command & PCI_ENABLE_MEMORY_SPACE, "Controller command %x\n", Controller.Command);
    ok(Address && !(Address & 0x3FFF), "Invalid xHCI BAR 0x%I64x\n", Address);
    ok(Base && Address >= Base && Address <= Limit && Limit - Address >= 0x3FFF, "BAR 0x%I64x outside 0x%I64x-0x%I64x\n", Address, Base, Limit);
    trace("Q35 repaired bus %lu-%u, sibling %u-%u, xHCI 0x%I64x, window 0x%I64x-0x%I64x\n", Bus, Port.u.type1.SubordinateBus,
          Other.u.type1.SecondaryBus, Other.u.type1.SubordinateBus, Address, Base, Limit);
}

START_TEST(IoPciEnumeration)
{
    PPCI_SCAN_CONTEXT Context;

    Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), 'tPmK');
    if (!Context)
    {
        skip(FALSE, "no memory for the scan context\n");
        return;
    }

    if (skip(CollectDevices(Context), "Cannot list the PCI devices\n"))
    {
        ExFreePoolWithTag(Context, 'tPmK');
        return;
    }
    ScanBus(Context, 0, 0);
    CheckClearedPort(Context);
    if (Context->TestPort)
        ObDereferenceObject(Context->TestPort);
    ok(Context->Functions != 0, "no PCI function found on bus 0\n");
    trace("%lu PCI functions, %lu on a secondary bus without a device 0\n",
          Context->Functions, Context->FunctionsAfterDeviceZeroGap);

    ExFreePoolWithTag(Context, 'tPmK');
}
