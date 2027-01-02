/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that every PCI Express function below a port uses the port's Max_Payload_Size
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include <cfg.h>
#include <initguid.h>
#include <devpkey.h>

#define NDEBUG
#include <debug.h>

#define DevProp_PciDevice_BridgeType_PciExpressRootPort 8

static
UCHAR
FindExpressCapability(
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot)
{
    USHORT Status;
    UCHAR Pointer;
    UCHAR Id;
    ULONG Guard;

    if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Status,
                              FIELD_OFFSET(PCI_COMMON_CONFIG, Status), sizeof(Status)) != sizeof(Status) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Pointer,
                              FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr), sizeof(Pointer)) != sizeof(Pointer))
    {
        return 0;
    }

    for (Guard = 0; Pointer >= 0x40 && Guard < 48; Guard++)
    {
        Pointer &= ~3;
        if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Id, Pointer, sizeof(Id)) != sizeof(Id))
            return 0;
        if (Id == PCI_CAPABILITY_ID_PCI_EXPRESS)
            return Pointer;
        if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Pointer, Pointer + 1, sizeof(Pointer)) != sizeof(Pointer))
            return 0;
    }
    return 0;
}

static
BOOLEAN
ReadExpress(
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _Out_ PPCI_EXPRESS_CAPABILITIES_REGISTER Express,
    _Out_ PPCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Capabilities,
    _Out_ PPCI_EXPRESS_DEVICE_CONTROL_REGISTER Control)
{
    UCHAR Offset = FindExpressCapability(Bus, Slot);

    return Offset != 0 &&
           HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Express->AsUSHORT,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities),
                                 sizeof(Express->AsUSHORT)) == sizeof(Express->AsUSHORT) &&
           HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Capabilities->AsULONG,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities),
                                 sizeof(Capabilities->AsULONG)) == sizeof(Capabilities->AsULONG) &&
           HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Control->AsUSHORT,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                                 sizeof(Control->AsUSHORT)) == sizeof(Control->AsUSHORT);
}

static BOOLEAN
Unstarted(PDEVICE_OBJECT *List, ULONG Count, ULONG Bus, ULONG Address)
{
    ULONG Number, Location, Size, Flags;
    DEVPROPTYPE Type;

    for (ULONG I = 0; I < Count; ++I)
    {
        PDEVICE_OBJECT Pdo = List[I];

        if ((Pdo->Flags & DO_BUS_ENUMERATED_DEVICE) &&
            NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Number), &Number, &Size)) && Number == Bus &&
            NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Location), &Location, &Size)) && Location == Address)
        {
            return NT_SUCCESS(IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Size, &Type)) &&
                   Type == DEVPROP_TYPE_UINT32 && Size == sizeof(Flags) && !(Flags & DN_STARTED);
        }
    }
    return FALSE;
}

static
VOID
CheckPort(
    _In_ PDEVICE_OBJECT Pdo,
    _In_reads_(Count) PDEVICE_OBJECT *List,
    _In_ ULONG Count,
    _Inout_ PULONG Checked)
{
    static const DEVPROPKEY DEVPKEY_PciDevice_DeviceType = {{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 1};
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER PortCapabilities, Capabilities;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER PortControl, Control;
    PCI_EXPRESS_CAPABILITIES_REGISTER PortExpress, Express;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot, Child;
    ULONG Bus, Address, Size, Device, Function, Kind;
    DEVPROPTYPE Type;
    BOOLEAN NativeRoot;
    USHORT VendorId;

    if (!NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Size)) ||
        !NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Address), &Address, &Size)))
    {
        return;
    }

    Slot.u.AsULONG = 0;
    Slot.u.bits.DeviceNumber = Address >> 16;
    Slot.u.bits.FunctionNumber = Address & 0xFFFF;
    if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Header, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH ||
        PCI_CONFIGURATION_TYPE(&Header) != PCI_BRIDGE_TYPE ||
        !ReadExpress(Bus, Slot, &PortExpress, &PortCapabilities, &PortControl) ||
        (PortExpress.DeviceType != PciExpressRootPort && PortExpress.DeviceType != PciExpressUpstreamSwitchPort &&
         PortExpress.DeviceType != PciExpressDownstreamSwitchPort))
    {
        return;
    }

    NativeRoot = NT_SUCCESS(IoGetDevicePropertyData(Pdo, &DEVPKEY_PciDevice_DeviceType, LOCALE_NEUTRAL, 0, sizeof(Kind), &Kind, &Size, &Type)) &&
                 Type == DEVPROP_TYPE_UINT32 && Size == sizeof(Kind) && Kind == DevProp_PciDevice_BridgeType_PciExpressRootPort;
    for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
    {
        for (Function = 0; Function < PCI_MAX_FUNCTION; Function++)
        {
            Child.u.AsULONG = 0;
            Child.u.bits.DeviceNumber = Device;
            Child.u.bits.FunctionNumber = Function;
            if (HalGetBusDataByOffset(PCIConfiguration, Header.u.type1.SecondaryBus, Child.u.AsULONG, &VendorId, 0,
                                      sizeof(VendorId)) != sizeof(VendorId) ||
                VendorId == PCI_INVALID_VENDORID || VendorId == 0)
            {
                continue;
            }
            if (!ReadExpress(Header.u.type1.SecondaryBus, Child, &Express, &Capabilities, &Control))
                continue;

            trace("Port %lu:%lx.%lx (%u bytes) -> %u:%lx.%lx max payload %u bytes, supports %u\n",
                  Bus, Address >> 16, Address & 0xFFFF, 128U << PortControl.MaxPayloadSize,
                  Header.u.type1.SecondaryBus, Device, Function, 128U << Control.MaxPayloadSize,
                  128U << Capabilities.MaxPayloadSizeSupported);
            if (NativeRoot && (Express.DeviceType == PciExpressEndpoint || Express.DeviceType == PciExpressLegacyEndpoint))
            {
                ok(PortControl.MaxPayloadSize <= Capabilities.MaxPayloadSizeSupported,
                   "Root port %lu:%lx limits payload to %u bytes, %u:%lx.%lx supports %u\n", Bus, Address,
                   128U << PortControl.MaxPayloadSize, Header.u.type1.SecondaryBus, Device, Function, 128U << Capabilities.MaxPayloadSizeSupported);
                (*Checked)++;
            }
            else if (PortExpress.DeviceType == PciExpressDownstreamSwitchPort &&
                     Capabilities.MaxPayloadSizeSupported < PortControl.MaxPayloadSize)
            {
                ok(Control.MaxPayloadSize <= Capabilities.MaxPayloadSizeSupported,
                   "%u:%lx.%lx set to %u bytes, supports %u below a %u-byte switch port\n",
                   Header.u.type1.SecondaryBus, Device, Function, 128U << Control.MaxPayloadSize,
                   128U << Capabilities.MaxPayloadSizeSupported, 128U << PortControl.MaxPayloadSize);
                (*Checked)++;
                continue;
            }
            else if (Capabilities.MaxPayloadSizeSupported < PortControl.MaxPayloadSize)
            {
                skip(FALSE, "%u:%lx.%lx cannot receive the %u bytes of its port\n", Header.u.type1.SecondaryBus, Device,
                     Function, 128U << PortControl.MaxPayloadSize);
                continue;
            }
            /* Windows leaves the firmware setting on a function without a driver. */
            if (Unstarted(List, Count, Header.u.type1.SecondaryBus, (Device << 16) | Function))
                continue;
            ok(Control.MaxPayloadSize == PortControl.MaxPayloadSize,
               "%u:%lx.%lx max payload %u bytes, its port %lu:%lx.%lx %u bytes\n",
               Header.u.type1.SecondaryBus, Device, Function, 128U << Control.MaxPayloadSize,
               Bus, Address >> 16, Address & 0xFFFF, 128U << PortControl.MaxPayloadSize);
            (*Checked)++;
        }
    }
}

static BOOLEAN
ReadFixture(PWSTR Name, PULONG Value)
{
    RTL_QUERY_REGISTRY_TABLE Query[2] = {0};

    Query->Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
    Query->Name = Name;
    Query->EntryContext = Value;
    Query->DefaultType = REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT;
    return NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, L"\\Registry\\Machine\\SOFTWARE\\KmtIoPciRanges", Query, NULL, NULL));
}

static VOID
CheckAer(VOID)
{
    static const struct
    {
        UCHAR Bus, Device, Type;
    } Functions[] =
    {
        {0, 14, PciExpressRootPort},
        {0, 15, PciExpressRootPort},
        {3, 0, PciExpressUpstreamSwitchPort},
        {4, 0, PciExpressDownstreamSwitchPort},
        {5, 0, PciExpressEndpoint},
        {6, 0, PciExpressToPciXBridge},
        {2, 0, PciExpressEndpoint},
    };
    ULONG Native = 0;

    if (!ReadFixture(L"AerControl", &Native))
        return;
    for (ULONG I = 0; I < RTL_NUMBER_OF(Functions); ++I)
    {
        PCI_SLOT_NUMBER Slot = {0};
        PCI_EXPRESS_CAPABILITIES_REGISTER Kind;
        PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Caps;
        PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control;
        ULONG Bus = Functions[I].Bus, Size, Command;
        BOOLEAN Found;

        Slot.u.bits.DeviceNumber = Functions[I].Device;
        Found = ReadExpress(Bus, Slot, &Kind, &Caps, &Control);
        ok(Found, "Missing PCIe function %lu:%u.0\n", Bus, Functions[I].Device);
        if (!Found)
            continue;
        ok_eq_uint(Kind.DeviceType, Functions[I].Type);
        ok_eq_hex(Control.AsUSHORT & 0xf, Native && Functions[I].Type != PciExpressEndpoint ? 7 : 0);
        if (Kind.DeviceType == PciExpressRootPort)
        {
            Size = HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Command,
                                         sizeof(PCI_COMMON_CONFIG) + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, RootErrorCommand),
                                         sizeof(Command));
            ok_eq_ulong(Size, (ULONG)sizeof(Command));
            if (Size == sizeof(Command))
                ok_eq_hex(Command, Native ? 7 : 0);
        }
    }
}

static VOID
CheckRestart(VOID)
{
    PCI_SLOT_NUMBER Slot = {0};
    PCI_EXPRESS_CAPABILITY Express;
    ULONG Bus = 0, Offset, Size;

    if (!ReadFixture(L"RestartBus", &Bus))
        return;

    /* Native root, 256-byte NVMe, loss on the first D3hot exit after cycling its parent. */
    Offset = FindExpressCapability(Bus, Slot);
    ok(Offset != 0, "Missing PCIe capability on %lu:0.0\n", Bus);
    if (!Offset)
        return;
    Size = HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Express, Offset, sizeof(Express));
    ok_eq_ulong(Size, (ULONG)sizeof(Express));
    if (Size != sizeof(Express))
        return;
    ok_eq_hex(Express.DeviceControl.AsUSHORT, 0x2030);
    ok_eq_hex(Express.LinkControl.AsUSHORT, 0);
    ok_eq_hex(Express.DeviceControl2.AsUSHORT, 6);
    ok_eq_hex(Express.LinkControl2.AsUSHORT, 1);
}

START_TEST(IoPciMaxPayload)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT PciDriver;
    ULONG Count = 0, Index, Checked = 0;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'pMpK');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE)
                CheckPort(List[Index], List, Count, &Checked);
        }
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'pMpK');
    }
    ObDereferenceObject(PciDriver);

    CheckAer();
    CheckRestart();
    if (Checked == 0)
        skip(FALSE, "No PCI Express function below a root or downstream port\n");
}
