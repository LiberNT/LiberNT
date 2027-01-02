/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI enumeration, method evaluation and operation regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <oprghdlr.h>

typedef struct _BUS_REGION_HANDLER
{
    struct _BUS_REGION_HANDLER *Next;
    PDEVICE_OBJECT Owner;
    AML_NODE *Scope;
    PACPI_OP_REGION_HANDLER Callback;
    PVOID Context;
    PVOID Transition;
    ULONG Space;
    ULONG Active;
} BUS_REGION_HANDLER;

static BUS_REGION_HANDLER *LbpHandlers;

/*
 * The PnP bus lock precedes the AML mutex. Publish only fully enumerated
 * functions. Readers hold the AML mutex until the evaluation has finished,
 * so removal cannot invalidate their location or operation-region target.
 */
static PBUS_DEVICE LbpFunctions;

PBUS_DEVICE
LbpController(AML_NODE *Node)
{
    PBUS_DEVICE Device;

    ASSERT(Node != NULL);
    for (Device = LbpFunctions; Device; Device = Device->NextFunction)
        if (Device->Node == Node)
            return Device;
    return Node->Binding;
}

PBUS_DEVICE
LbpScopeFunction(PBUS_DEVICE Child)
{
    PBUS_DEVICE Function;

    ASSERT(LbpAmlOwned());
    ASSERT(Child->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Child->PciScope != NULL);
    for (Function = LbpFunctions; Function; Function = Function->NextFunction)
    {
        if (Function->Node->Parent == Child->PciScope->Parent && Function->Address == Child->ScopeAddress)
            return Function;
    }
    return NULL;
}

VOID
LbpBindFunction(PBUS_DEVICE Device)
{
    ASSERT(Device->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Fdo);
    ASSERT(Device->Pci);
    ASSERT(Device->Node != NULL);
    LbpAcquireAml();
    Device->NextFunction = LbpFunctions;
    LbpFunctions = Device;
    LbpResetWake(Device);
    LbpReleaseAml();
}

VOID
LbpUnbindFunction(PBUS_DEVICE Device)
{
    PBUS_DEVICE *Link;

    ASSERT(Device->Parent->Lock.OwnerThread == KeGetCurrentThread());
    LbpAcquireAml();
    for (Link = &LbpFunctions; *Link; Link = &(*Link)->NextFunction)
    {
        if (*Link == Device)
        {
            *Link = Device->NextFunction;
            Device->NextFunction = NULL;
            break;
        }
    }
    if (Device->Node->Table)
    {
        ASSERT(Device->Node->Pins);
        --Device->Node->Pins;
    }
    Device->Node = NULL;
    LbpReleaseAml();
}

static AML_NODE *
LbpPciScope(PBUS_DEVICE Device, ULONG Segment, ULONG Bus, ULONG Slot, ULONG Function)
{
    PBUS_DEVICE Entry;

    if (Device->Pci && !Device->Fdo)
        return Device->Node;
    if (Device->Pci || !Device->Fdo || Segment > MAXUSHORT || Bus > MAXUCHAR ||
        Slot >= PCI_MAX_DEVICES || Function >= PCI_MAX_FUNCTION)
        return NULL;
    for (Entry = LbpFunctions; Entry; Entry = Entry->NextFunction)
    {
        if (Entry->Segment == Segment && Entry->BusNumber == Bus &&
            Entry->SlotNumber.u.bits.DeviceNumber == Slot && Entry->SlotNumber.u.bits.FunctionNumber == Function)
            return Entry->Node;
    }
    return NULL;
}

static VOID
LbpUnlinkHandler(BUS_REGION_HANDLER *Entry)
{
    BUS_REGION_HANDLER **Link;

    ASSERT(!Entry->Active);
    ASSERT(Entry->Transition == KeGetCurrentThread());
    for (Link = &LbpHandlers; *Link != Entry; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Entry->Next;
    if (Entry->Scope->Table)
    {
        ASSERT(Entry->Scope->Pins);
        --Entry->Scope->Pins;
    }
}

NTSTATUS __cdecl
LntAcpiRegisterOpRegionHandler(PDEVICE_OBJECT Owner, ULONG Access, ULONG Space, PACPI_OP_REGION_HANDLER Handler,
                               PVOID Context, ULONG Flags, PVOID *Handle)
{
    BUS_REGION_HANDLER *Entry;
    PDEVICE_OBJECT Base;
    PBUS_DEVICE Device;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;

    PAGED_CODE();
    if (!Owner || !Handle || !Handler || Space > MAXUCHAR ||
        (Access != ACPI_OPREGION_ACCESS_AS_RAW && Access != ACPI_OPREGION_ACCESS_AS_COOKED))
        return STATUS_INVALID_PARAMETER;
    if (Flags)
        return STATUS_NOT_SUPPORTED;
    Base = IoGetDeviceAttachmentBaseRef(Owner);
    Device = LbpOurDevice(Base);
    if (!Device)
    {
        ObDereferenceObject(Base);
        return STATUS_NO_SUCH_DEVICE;
    }
    LbpAcquireAml();
    if (!Device->Node)
    {
        LbpReleaseAml();
        ObDereferenceObject(Base);
        return STATUS_NO_SUCH_DEVICE;
    }
    for (Entry = LbpHandlers; Entry; Entry = Entry->Next)
    {
        if (Entry->Space == Space && Entry->Scope == Device->Node)
        {
            LbpReleaseAml();
            ObDereferenceObject(Base);
            return STATUS_OBJECT_NAME_COLLISION;
        }
    }
    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), BUS_TAG);
    if (Entry)
    {
        ObReferenceObject(Owner);
        Entry->Owner = Owner;
        Entry->Scope = Device->Node;
        if (Entry->Scope->Table)
            ++Entry->Scope->Pins;
        Entry->Callback = Handler;
        Entry->Space = Space;
        Entry->Context = Context;
        Entry->Active = 0;
        Entry->Transition = KeGetCurrentThread();
        Entry->Next = LbpHandlers;
        LbpHandlers = Entry;
        if (LbpRegionRegistration(Device->Fdo ? Device : Device->Parent, Entry->Scope, Space, TRUE))
        {
            Entry->Transition = NULL;
            *Handle = Entry;
            Status = STATUS_SUCCESS;
        }
        else
        {
            LbpUnlinkHandler(Entry);
            Status = STATUS_ACPI_INVALID_DATA;
        }
    }
    LbpReleaseAml();
    if (Status == STATUS_ACPI_INVALID_DATA)
    {
        ObDereferenceObject(Owner);
        ExFreePoolWithTag(Entry, BUS_TAG);
    }
    ObDereferenceObject(Base);
    return Status;
}

NTSTATUS __cdecl
LntAcpiDeRegisterOpRegionHandler(PDEVICE_OBJECT Owner, PVOID Handle)
{
    BUS_REGION_HANDLER *Entry;
    PAGED_CODE();
    LbpAcquireAml();
    for (Entry = LbpHandlers; Entry; Entry = Entry->Next)
    {
        if (Entry == Handle && Entry->Owner == Owner)
        {
            if (Entry->Active || Entry->Transition)
            {
                LbpReleaseAml();
                return STATUS_DEVICE_BUSY;
            }
            Entry->Transition = KeGetCurrentThread();
            (void)LbpRegionRegistration(NULL, Entry->Scope, Entry->Space, FALSE);
            LbpUnlinkHandler(Entry);
            LbpReleaseAml();
            ObDereferenceObject(Owner);
            ExFreePoolWithTag(Entry, BUS_TAG);
            return STATUS_SUCCESS;
        }
    }
    LbpReleaseAml();
    return STATUS_INVALID_PARAMETER;
}

typedef struct _BUS_NUMBERING
{
    struct _BUS_NUMBERING *Next;
    PVOID Thread;
} BUS_NUMBERING;

static BUS_NUMBERING *LbpNumbering;

/* An object that is a method runs, also while its table still loads. One that needs its own answer gets none */
static BOOLEAN
LbpFunctionObject(AML_NODE *Node, BUS_HEAP *Heap, AML_VALUE *Value)
{
    BUS_NUMBERING Call, **Link;
    AML_CONTEXT Context;
    BOOLEAN Done;

    ASSERT(LbpAmlOwned());
    if (Node->Value.Kind != AmlMethod)
    {
        *Value = Node->Value;
        return TRUE;
    }
    Call.Thread = KeGetCurrentThread();
    for (Call.Next = LbpNumbering; Call.Next; Call.Next = Call.Next->Next)
        if (Call.Next->Thread == Call.Thread)
            return FALSE;
    Call.Next = LbpNumbering;
    LbpNumbering = &Call;
    LbpOpenContext(&Context, Heap);
    for (Context.Root = Node; Context.Root->Parent; Context.Root = Context.Root->Parent)
        ;
    Done = AmlEvaluate(&Context, Node, NULL, 0, Value) != 0;
    if (!Done)
        DPRINT1("ACPI: %.4s of %.4s failed, error %u\n", Node->Name, Node->Parent->Name, Context.Error);
    ASSERT(LbpAmlOwned());
    for (Link = &LbpNumbering; *Link != &Call; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Call.Next;
    return Done;
}

static ULONGLONG
LbpFunctionNumber(AML_NODE *Node)
{
    BUS_HEAP Heap = {0};
    AML_VALUE Value;
    ULONGLONG Number = 0;

    if (LbpFunctionObject(Node, &Heap, &Value) && Value.Kind == AmlInteger)
        Number = Value.Number;
    LbpFreeHeap(&Heap);
    return Number;
}

static int
LbpPciRootId(AML_NODE *Node)
{
    BUS_HEAP Heap = {0};
    AML_VALUE Value, *Item;
    ULONG I, Count;
    int Found = 0;

    if (!Node)
        return 0;
    if (LbpFunctionObject(Node, &Heap, &Value))
    {
        Count = Value.Kind == AmlPackage ? Value.Size : 1;
        for (I = 0; I < Count && !Found; ++I)
        {
            Item = Value.Kind == AmlPackage ? &Value.Items[I] : &Value;
            Found = (Item->Kind == AmlInteger && (Item->Number == 0x030ad041 || Item->Number == 0x080ad041)) ||
                    (Item->Kind == AmlString && Item->Size == 8 &&
                     (!memcmp(Item->Bytes, "PNP0A03", 8) || !memcmp(Item->Bytes, "PNP0A08", 8)));
        }
    }
    LbpFreeHeap(&Heap);
    return Found;
}

static BOOLEAN
LbpFunctionMissing(USHORT Segment, ULONG Bus, PCI_SLOT_NUMBER Slot)
{
    USHORT Vendor = 0;

    return PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Vendor, FIELD_OFFSET(PCI_COMMON_HEADER, VendorID), sizeof(Vendor)) ==
               sizeof(Vendor) &&
           Vendor == PCI_INVALID_VENDORID;
}

static int
LbpRegionPci(AML_NODE *Node, ULONG Offset, unsigned Width, int Write, uint64_t *Value)
{
    AML_NODE *Scope, *Id, *Base, *Group;
    PBUS_DEVICE Entry;
    PCI_SLOT_NUMBER Slot = {0};
    UCHAR Route[PCI_MAX_BRIDGE_NUMBER + 1], Header, Secondary;
    ULONG Count = 0, Bus = 0, Done;
    USHORT Segment = 0;
    ULONGLONG Number;
    int Root, Downstream = 0;

    if (!Width || Width > sizeof(*Value) || (Width & (Width - 1)) || Offset > PCI_EXTENDED_CONFIG_LENGTH - Width)
        return 0;
    for (Scope = Node->Parent; Scope; Scope = Scope->Parent)
    {
        for (Entry = LbpFunctions; Entry; Entry = Entry->NextFunction)
            if (Entry->Node == Scope)
                break;
        if (Entry)
        {
            if (Entry->BusNumber > MAXUCHAR || Count == sizeof(Route))
                return 0;
            Segment = Entry->Segment;
            Bus = Entry->BusNumber;
            Route[Count++] = (UCHAR)Entry->SlotNumber.u.AsULONG;
            break;
        }
        Base = AmlChild(Scope, "_BBN");
        Group = AmlChild(Scope, "_SEG");
        Root = Base || Group || LbpPciRootId(AmlChild(Scope, "_HID")) || LbpPciRootId(AmlChild(Scope, "_CID"));
        if (Root && Scope->Binding)
        {
            Entry = Scope->Binding;
            Bus = Entry->BusNumber;
            Segment = Entry->Segment;
            if (Count)
                break;
        }
        else if (Root)
        {
            Number = Base ? LbpFunctionNumber(Base) : 0;
            if (Number > MAXUCHAR)
                goto Missing;
            Bus = (ULONG)Number;
            Segment = Group ? (USHORT)LbpFunctionNumber(Group) : 0;
            if (Count)
                break;
        }
        Id = AmlChild(Scope, "_ADR");
        if (Id)
        {
            if (Count == sizeof(Route))
                return 0;
            Number = LbpFunctionNumber(Id);
            if (Number >> 16 >= PCI_MAX_DEVICES || (Number & 0xffff) >= PCI_MAX_FUNCTION)
                goto Absent;
            Slot.u.bits.DeviceNumber = (ULONG)(Number >> 16);
            Slot.u.bits.FunctionNumber = (ULONG)(Number & 0xffff);
            Route[Count++] = (UCHAR)Slot.u.AsULONG;
        }
        else if (Scope->Value.Kind == AmlDevice)
            Count = 0;
        if (Root)
            break;
    }
    if (!Count)
        goto Absent;
    Slot.u.AsULONG = Route[--Count];
    while (Count || (Write && Offset < PCI_COMMON_HDR_LENGTH))
    {
        Done = PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Header, FIELD_OFFSET(PCI_COMMON_HEADER, HeaderType), 1);
        if (!Done && Downstream)
            goto Absent;
        if (Done != 1 || Header == MAXUCHAR)
        {
            if (LbpFunctionMissing(Segment, Bus, Slot))
                goto Missing;
            if (Done != 1)
                return 0;
        }
        Header &= ~PCI_MULTIFUNCTION;
        if (!Count || Header == PCI_DEVICE_TYPE)
            break;
        if (Header != PCI_BRIDGE_TYPE && Header != PCI_CARDBUS_BRIDGE_TYPE)
            goto Absent;
        Done = PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Secondary, FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.SecondaryBus), 1);
        if (Done != 1)
            return 0;
        if (!Secondary || Secondary == Bus)
            goto Absent;
        Bus = Secondary;
        Downstream = 1;
        Slot.u.AsULONG = Route[--Count];
    }
    if (Write)
    {
        if (Offset < PCI_COMMON_HDR_LENGTH)
        {
            if (Header != PCI_DEVICE_TYPE ||
                (Offset < FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.InterruptLine) &&
                 (Offset < FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.SubVendorID) ||
                  Offset + Width > FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.ROMBaseAddress))))
                return 1;
        }
        Done = PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, Value, Offset, Width);
    }
    else
    {
        Done = PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, Value, Offset, Width);
        if (!Done && Downstream)
            goto Absent;
        if (!Offset && Width == sizeof(ULONG) &&
            ((Done == sizeof(USHORT) && (USHORT)*Value == PCI_INVALID_VENDORID) ||
             (Done == sizeof(ULONG) && (ULONG)*Value == MAXULONG)))
        {
            *Value = PCI_INVALID_VENDORID;
            return 1;
        }
    }
    if (Done == Width)
        return 1;
    if (!LbpFunctionMissing(Segment, Bus, Slot))
        return 0;

Missing:
    if (!Write && !Offset && Width == sizeof(ULONG))
    {
        *Value = PCI_INVALID_VENDORID;
        return 1;
    }

Absent:
    if (!Write)
        *Value = UINT64_MAX >> ((sizeof(*Value) - Width) * 8);
    return 1;
}

BOOLEAN
LbpBridgeBus(AML_NODE *Node, PUCHAR Bus)
{
    AML_NODE Region = {.Parent = Node};
    uint64_t Header = 0, Secondary = 0;

    if (!LbpRegionPci(&Region, FIELD_OFFSET(PCI_COMMON_HEADER, HeaderType), 1, 0, &Header) ||
        !LbpRegionPci(&Region, FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.SecondaryBus), 1, 0, &Secondary))
        return FALSE;
    Header &= ~(uint64_t)PCI_MULTIFUNCTION;
    if ((Header != PCI_BRIDGE_TYPE && Header != PCI_CARDBUS_BRIDGE_TYPE) || !Secondary)
        return FALSE;
    *Bus = (UCHAR)Secondary;
    return TRUE;
}

VOID
LbpAccessRegister(PUCHAR Register, unsigned Width, int Write, uint64_t *Value)
{
    ASSERT(Width == 1 || Width == 2 || Width == 4 || Width == sizeof(ULONG_PTR));
    ASSERT(!((ULONG_PTR)Register & (Width - 1)));
    if (Write)
    {
        if (Width == 1)
            WRITE_REGISTER_UCHAR(Register, (UCHAR)*Value);
        else if (Width == 2)
            WRITE_REGISTER_USHORT((PUSHORT)Register, (USHORT)*Value);
        else if (Width == 4)
            WRITE_REGISTER_ULONG((PULONG)Register, (ULONG)*Value);
        else
        {
            KeMemoryBarrier();
            *(volatile ULONG_PTR *)Register = (ULONG_PTR)*Value;
            KeMemoryBarrier();
        }
    }
    else if (Width == 1)
        *Value = READ_REGISTER_UCHAR(Register);
    else if (Width == 2)
        *Value = READ_REGISTER_USHORT((PUSHORT)Register);
    else if (Width == 4)
        *Value = READ_REGISTER_ULONG((PULONG)Register);
    else
    {
        KeMemoryBarrier();
        *Value = *(volatile ULONG_PTR *)Register;
        KeMemoryBarrier();
    }
}

VOID
LbpAccessPort(PUCHAR Port, unsigned Width, int Write, uint64_t *Value)
{
    ASSERT(Width == 1 || Width == 2 || Width == 4);
    if (Write)
    {
        if (Width == 1)
            WRITE_PORT_UCHAR(Port, (UCHAR)*Value);
        else if (Width == 2)
            WRITE_PORT_USHORT((PUSHORT)Port, (USHORT)*Value);
        else
            WRITE_PORT_ULONG((PULONG)Port, (ULONG)*Value);
    }
    else if (Width == 1)
        *Value = READ_PORT_UCHAR(Port);
    else if (Width == 2)
        *Value = READ_PORT_USHORT((PUSHORT)Port);
    else
        *Value = READ_PORT_ULONG((PULONG)Port);
}

int
LbpSpaceAvailable(const AML_NODE *Region, unsigned Space)
{
    BUS_REGION_HANDLER *Entry;
    PBUS_DEVICE Device;
    AML_NODE *Scope;

    ASSERT(LbpAmlOwned());
    /* Windows 11 runs no _REG for a PCI configuration region that a method declares. */
    if (Space == ACPI_OPREGION_REGION_SPACE_PCI_CONFIG)
        return Region->Table != NULL;
    if (Space == ACPI_OPREGION_REGION_SPACE_EC && LbpControllerAvailable(Region))
        return 1;
    Device = LbpController(Region->Parent);
    if (Space == 8)
        return Device && Device->GpioAccess;
    if (Space == 9)
        return Device && Device->SerialReady;
    for (Scope = Region->Parent; Scope; Scope = Scope->Parent)
        for (Entry = LbpHandlers; Entry; Entry = Entry->Next)
            if (Entry->Space == Space && Entry->Scope == Scope && !Entry->Transition)
                return 1;
    return 0;
}

int
LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    BUS_REGION_HANDLER *Entry;
    AML_NODE *Scope;
    NTSTATUS Status;
    PHYSICAL_ADDRESS Physical;
    PUCHAR Memory;
    unsigned Unit, Done;
    uint64_t Address = Node->Address + Offset;

    PAGED_CODE();
    if (!Width || Width > 8 || Width > Node->Value.Size || Offset > Node->Value.Size - Width ||
        Address < Node->Address || (Width & (Width - 1)))
        return 0;
    /* SystemCMOS permits byte transfers only, including registered handlers. */
    if (Node->Space == ACPI_OPREGION_REGION_SPACE_CMOS_CONFIG && Width != 1)
        return 0;
    for (Scope = Node->Parent; Scope; Scope = Scope->Parent)
    {
        for (Entry = LbpHandlers; Entry; Entry = Entry->Next)
        {
            if (Entry->Space != Node->Space || Entry->Scope != Scope)
                continue;
            if (Width > sizeof(ULONG) || Address > MAXULONG || Entry->Active ||
                (Entry->Transition && Entry->Transition != KeGetCurrentThread()))
                return 0;
            Entry->Active++;
            Status = Entry->Callback(Write, Entry, (ULONG)Address, Width, (PULONG)Value, (ULONG_PTR)Entry->Context, NULL, NULL);
            ASSERT(Entry->Active == 1);
            Entry->Active--;
            return Status == STATUS_SUCCESS;
        }
    }
    if (Node->Space == ACPI_OPREGION_REGION_SPACE_EC)
        return LbpAccessController(Node, Address, Width, Write, Value);
    if (Node->Space == ACPI_OPREGION_REGION_SPACE_PCI_CONFIG && Address <= MAXULONG)
        return LbpRegionPci(Node, (ULONG)Address, Width, Write, Value);
    Physical.QuadPart = (LONGLONG)Address;
    if (Node->Space == ACPI_OPREGION_REGION_SPACE_IO)
    {
        ULONG Space = 1;

        if (Width > sizeof(ULONG) || Address > MAXUSHORT + 1 - Width)
            return 0;
        if (AmlPortBlocked(Address))
        {
            if (!Write)
                *Value = 0;
            return 1;
        }
        if (!HalTranslateBusAddress(PCIBus, 0, Physical, &Space, &Physical))
            return 0;
        if (Space)
        {
            LbpAccessPort((PUCHAR)(ULONG_PTR)Physical.QuadPart, Width, Write, Value);
            return 1;
        }
    }
    else if (Node->Space != ACPI_OPREGION_REGION_SPACE_MEMORY)
        return 0;
    Unit = min(Width, sizeof(ULONG_PTR));
    while (Physical.QuadPart & (Unit - 1))
        Unit >>= 1;
    ASSERT(Unit);
    if (!Write)
        *Value = 0;
    for (Done = 0; Done < Width; Done += Unit)
    {
        uint64_t Part = Write ? *Value >> (Done * 8) : 0;

        /* A part is aligned, so it never crosses a page, but the whole register may */
        Memory = LbpMapRegister(Physical, Unit);
        if (!Memory)
            return 0;
        LbpAccessRegister(Memory, Unit, Write, &Part);
        if (!Write)
            *Value |= Part << (Done * 8);
        Physical.QuadPart += Unit;
    }
    ASSERT(Done == Width);
    return 1;
}

static NTSTATUS
LbpEnumerate(AML_NODE *Node, PVOID Buffer, ULONG In, ULONG Out, PULONG_PTR Information)
{
    PACPI_ENUM_CHILDREN_INPUT_BUFFER Input = Buffer;
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER Output = Buffer;
    PACPI_ENUM_CHILD Entry;
    ULONG Flags, Length, Offset, Count = 0;
    AML_NODE *Current;
    CHAR Path[256];
    BOOLEAN Filter, Multiple;

    if (In < sizeof(*Input))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Input->Signature != ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE)
        return STATUS_INVALID_PARAMETER_1;
    Flags = Input->Flags;
    Filter = !!(Flags & ENUM_CHILDREN_NAME_IS_FILTER);
    Multiple = !!(Flags & ENUM_CHILDREN_MULTILEVEL);
    if (Multiple == !!(Flags & ENUM_CHILDREN_IMMEDIATE_ONLY))
        return STATUS_ACPI_INVALID_DATA;
    if (Input->NameLength)
    {
        Length = Input->NameLength;
        if (Length > In - FIELD_OFFSET(ACPI_ENUM_CHILDREN_INPUT_BUFFER, Name))
            return STATUS_INFO_LENGTH_MISMATCH;
        if (Length < 2 || Length > 5 || Input->Name[Length - 1] || memchr(Input->Name, '.', Length) ||
            memchr(Input->Name, 0, Length - 1))
            return STATUS_OBJECT_NAME_INVALID;
        if (Input->Name[0] == '\\')
            return STATUS_OBJECT_NAME_NOT_FOUND;
        Node = AmlPath(Node, Input->Name, Length - 1);
        if (!Node)
            return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (Out < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;
    Offset = FIELD_OFFSET(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER, Children);
    Current = Node;
    do
    {
        ULONG Size;
        Length = (ULONG)AmlFormatPath(Current, Path, sizeof(Path));
        if (!Length)
            return STATUS_NAME_TOO_LONG;
        Size = FIELD_OFFSET(ACPI_ENUM_CHILD, Name) + Length;
        if (Offset > MAXULONG - Size)
            return STATUS_INTEGER_OVERFLOW;
        if (Offset + Size <= Out)
        {
            Entry = (PACPI_ENUM_CHILD)((PUCHAR)Buffer + Offset);
            Entry->Flags = Current->Child ? ACPI_OBJECT_HAS_CHILDREN : 0;
            Entry->NameLength = Length;
            RtlCopyMemory(Entry->Name, Path, Length);
        }
        Offset += Size;
        Count++;
        if (Filter)
            break;
        if ((Multiple || Current == Node) && Current->Child)
            Current = Current->Child;
        else
        {
            while (Current != Node && !Current->Next)
                Current = Current->Parent;
            if (Current == Node)
                break;
            Current = Current->Next;
        }
    } while (Current);
    Output->Signature = ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE;
    Output->NumberOfChildren = Offset > Out ? Offset : Count;
    *Information = Offset > Out ? sizeof(*Output) : Offset;
    return Offset > Out ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static NTSTATUS
LbpArgument(AML_VALUE *Value, ULONG Width, PUCHAR Buffer, PULONG Size, ULONG Depth)
{
    const ULONG Prefix = FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data);
    ULONG Length, I, Part;
    USHORT Type;
    const VOID *Data = NULL;
    CHAR Path[256];
    NTSTATUS Status;

    if (Depth > 12 || IoGetRemainingStackSize() < PAGE_SIZE)
        return STATUS_STACK_OVERFLOW;
    switch (Value->Kind)
    {
        case AmlInteger:
            Type = ACPI_METHOD_ARGUMENT_INTEGER;
            Length = Width;
            Data = &Value->Number;
            break;
        case AmlReference:
            Type = ACPI_METHOD_ARGUMENT_STRING;
            Length = (ULONG)AmlFormatReference(Value, Path, sizeof(Path));
            if (!Length)
                return STATUS_NAME_TOO_LONG;
            Data = Path;
            break;
        case AmlString:
        case AmlBuffer:
            Type = Value->Kind == AmlString ? ACPI_METHOD_ARGUMENT_STRING : ACPI_METHOD_ARGUMENT_BUFFER;
            Length = Value->Size;
            Data = Value->Bytes;
            break;
        case AmlPackage:
            Type = ACPI_METHOD_ARGUMENT_PACKAGE;
            Length = 0;
            for (I = 0; I < Value->Size; I++)
            {
                Status = LbpArgument(&Value->Items[I], Width, Buffer ? Buffer + Prefix + Length : NULL, &Part, Depth + 1);
                if (!NT_SUCCESS(Status))
                    return Status;
                Length += Part;
                if (Length > MAXUSHORT)
                    return STATUS_INTEGER_OVERFLOW;
            }
            break;
        default:
            return STATUS_ACPI_INVALID_DATA;
    }
    if (Length > MAXUSHORT)
        return STATUS_INTEGER_OVERFLOW;
    if (Buffer)
    {
        ACPI_METHOD_ARGUMENT Arg = {.Type = Type, .DataLength = (USHORT)Length};

        RtlCopyMemory(Buffer, &Arg, Prefix);
        if (Data && Length)
            RtlCopyMemory(Buffer + Prefix, Data, Length);
    }
    *Size = (ULONG)ACPI_METHOD_ARGUMENT_LENGTH(Length);
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpOutput(AML_VALUE *Value, BOOLEAN Extended, PVOID Buffer, ULONG Out, PULONG_PTR Information)
{
    PACPI_EVAL_OUTPUT_BUFFER Output = Buffer;
    ULONG Count, Offset, Size, Pass, Width, I;
    AML_VALUE *Items;
    NTSTATUS Status;

    if (!Out || Value->Kind == AmlEmpty || Value->Kind == AmlIndirect)
        return STATUS_SUCCESS;
    if (Out < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;
    Width = Extended ? sizeof(ULONGLONG) : sizeof(ULONG);
    Items = Value->Kind == AmlPackage ? Value->Items : Value;
    Count = Value->Kind == AmlPackage ? Value->Size : 1;
    for (Pass = 0; Pass < 2; Pass++)
    {
        Offset = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument);
        for (I = 0; I < Count; ++I)
        {
            Status = LbpArgument(&Items[I], Width, Pass ? (PUCHAR)Buffer + Offset : NULL, &Size, 0);
            if (!NT_SUCCESS(Status))
                return Status;
            if (Size > MAXULONG - Offset)
                return STATUS_INTEGER_OVERFLOW;
            Offset += Size;
        }
        if (!Pass)
        {
            RtlZeroMemory(Buffer, min(Out, max(Offset, sizeof(*Output))));
            Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
            Output->Count = Count;
            Output->Length = Offset;
            if (Out < Offset)
            {
                *Information = sizeof(*Output);
                return STATUS_BUFFER_OVERFLOW;
            }
        }
    }
    *Information = Offset;
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpDecodeArgs(AML_CONTEXT *Context, const UCHAR *Bytes, ULONG Size, ULONG Count, AML_VALUE *Args, ULONG Depth)
{
    const ULONG Prefix = FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data);
    ACPI_METHOD_ARGUMENT Arg;
    const UCHAR *Data;
    ULONG Index, Length;
    NTSTATUS Status;

    if (Depth > 12 || IoGetRemainingStackSize() < PAGE_SIZE)
        return STATUS_STACK_OVERFLOW;
    for (Index = 0; Index < Count; Index++)
    {
        if (Size < sizeof(Arg))
            return STATUS_INFO_LENGTH_MISMATCH;
        RtlCopyMemory(&Arg, Bytes, sizeof(Arg));
        Length = (ULONG)ACPI_METHOD_ARGUMENT_LENGTH(Arg.DataLength);
        if (Length > Size)
            return STATUS_INFO_LENGTH_MISMATCH;
        Data = Bytes + Prefix;
        if (Arg.Type == ACPI_METHOD_ARGUMENT_INTEGER)
        {
            if (Arg.DataLength != sizeof(ULONG) && Arg.DataLength != sizeof(ULONGLONG))
                return STATUS_ACPI_INVALID_DATA;
            Args[Index].Kind = AmlInteger;
            RtlCopyMemory(&Args[Index].Number, Data, Arg.DataLength);
        }
        else if (Arg.Type != ACPI_METHOD_ARGUMENT_PACKAGE_EX)
        {
            if (Arg.Type == ACPI_METHOD_ARGUMENT_STRING && (!Arg.DataLength || Data[Arg.DataLength - 1]))
                return STATUS_ACPI_INVALID_DATA;
            Args[Index].Kind = Arg.Type == ACPI_METHOD_ARGUMENT_STRING ? AmlString : AmlBuffer;
            Args[Index].Size = Arg.DataLength;
            Args[Index].Bytes = Context->Allocate(Context->Heap, Arg.DataLength + 1);
            if (!Args[Index].Bytes)
                return STATUS_INSUFFICIENT_RESOURCES;
            RtlCopyMemory(Args[Index].Bytes, Data, Arg.DataLength);
        }
        else
        {
            ACPI_METHOD_ARGUMENT Item;
            ULONG Items = 0, Offset;

            if (Arg.DataLength && Arg.DataLength < sizeof(Item))
                return STATUS_INVALID_PARAMETER;
            for (Offset = 0; Offset < Arg.DataLength; Offset += (ULONG)ACPI_METHOD_ARGUMENT_LENGTH(Item.DataLength))
            {
                if (Arg.DataLength - Offset < sizeof(Item))
                    return STATUS_OBJECT_TYPE_MISMATCH;
                RtlCopyMemory(&Item, Data + Offset, sizeof(Item));
                if (Item.Type > ACPI_METHOD_ARGUMENT_PACKAGE_EX ||
                    ACPI_METHOD_ARGUMENT_LENGTH(Item.DataLength) > Arg.DataLength - Offset)
                {
                    return STATUS_OBJECT_TYPE_MISMATCH;
                }
                ++Items;
            }
            ASSERT(Offset == Arg.DataLength);
            Args[Index].Kind = AmlPackage;
            Args[Index].Size = Items;
            Args[Index].Items = Context->Allocate(Context->Heap, max(Items, 1) * sizeof(AML_VALUE));
            if (!Args[Index].Items)
                return STATUS_INSUFFICIENT_RESOURCES;
            RtlZeroMemory(Args[Index].Items, max(Items, 1) * sizeof(AML_VALUE));
            Status = LbpDecodeArgs(Context, Data, Arg.DataLength, Items, Args[Index].Items, Depth + 1);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        Bytes += Length;
        Size -= Length;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpEvaluate(AML_CONTEXT *Context, AML_NODE *Scope, BOOLEAN Extended, PUCHAR Input, ULONG In,
            PVOID Output, ULONG Out, PULONG_PTR Information)
{
    ULONG Signature, Header, Length, Count = 0;
    AML_VALUE Args[7] = {0}, Result;
    AML_NODE *Method, *Parent;
    PCSTR Name;
    NTSTATUS Status;

    Header = Extended ? sizeof(ACPI_EVAL_INPUT_BUFFER_EX) : sizeof(ACPI_EVAL_INPUT_BUFFER);
    if (In < Header)
        return STATUS_INFO_LENGTH_MISMATCH;
    RtlCopyMemory(&Signature, Input, sizeof(Signature));
    Name = (PCSTR)Input + sizeof(Signature);
    if (Signature == (Extended ? ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE_EX : ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE))
    {
        if (In - Header < 2 * sizeof(ULONG))
            return STATUS_INFO_LENGTH_MISMATCH;
        RtlCopyMemory(&Count, Input + Header + sizeof(ULONG), sizeof(Count));
        Header += 2 * sizeof(ULONG);
        if (Count > RTL_NUMBER_OF(Args))
            return STATUS_INVALID_PARAMETER;
        Status = LbpDecodeArgs(Context, Input + Header, In - Header, Count, Args, 0);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else if (Signature == (Extended ? ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE_EX :
                                      ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE))
    {
        ULONG Offset = Extended ? FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_EX, IntegerArgument) : Header;
        Length = Extended ? sizeof(ULONGLONG) : sizeof(ULONG);
        if (In < Offset + Length)
            return STATUS_INFO_LENGTH_MISMATCH;
        Count = 1;
        Args[0].Kind = AmlInteger;
        RtlCopyMemory(&Args[0].Number, Input + Offset, Length);
    }
    else if (Signature == (Extended ? ACPI_EVAL_INPUT_BUFFER_SIMPLE_STRING_SIGNATURE_EX :
                                      ACPI_EVAL_INPUT_BUFFER_SIMPLE_STRING_SIGNATURE))
    {
        if (In - Header < sizeof(ULONG))
            return STATUS_INFO_LENGTH_MISMATCH;
        RtlCopyMemory(&Length, Input + Header, sizeof(Length));
        Header += sizeof(ULONG);
        if (Length > In - Header)
            return STATUS_INFO_LENGTH_MISMATCH;
        Count = 1;
        Args[0].Kind = AmlString;
        Args[0].Bytes = Context->Allocate(Context->Heap, Length + 1);
        if (!Args[0].Bytes)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Args[0].Bytes, Input + Header, Length);
        Args[0].Bytes[Length] = 0;
        Args[0].Size = Length + (!Length || Args[0].Bytes[Length - 1]);
    }
    else if (Signature != (Extended ? ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX : ACPI_EVAL_INPUT_BUFFER_SIGNATURE))
        return STATUS_INVALID_PARAMETER_1;
    Length = 4;
    if (Extended)
    {
        PCSTR End = memchr(Name, 0, sizeof(((PACPI_EVAL_INPUT_BUFFER_EX)0)->MethodName));
        if (!End)
            return STATUS_OBJECT_NAME_INVALID;
        Length = (ULONG)(End - Name);
        if (!Length)
            return STATUS_NO_SUCH_DEVICE;
    }
    Method = AmlPath(Scope, Name, Length);
    if (!Method)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    for (Parent = Method->Parent; Parent && Parent != Scope; Parent = Parent->Parent)
        NOTHING;
    if (!Parent)
        return STATUS_OBJECT_PATH_INVALID;
    if (!AmlEvaluateRequest(Context, Method, Args, Count, &Result))
    {
        if (Context->Error == AmlFatal)
            return STATUS_ACPI_FATAL;
        if (Context->Error == AmlInvalidArgType)
            return STATUS_ACPI_INVALID_ARGTYPE;
        if (Context->Error == AmlInvalidObjectType)
            return STATUS_ACPI_INVALID_OBJTYPE;
        if (Context->Error == AmlInvalidTargetType)
            return STATUS_ACPI_INVALID_TARGETTYPE;
        if (Context->Error == AmlInvalidSuperName)
            return STATUS_ACPI_INVALID_SUPERNAME;
        if (Context->Error == AmlInvalidMutexLevel)
            return STATUS_ACPI_INVALID_MUTEX_LEVEL;
        if (Context->Error == AmlMutexNotOwned)
            return STATUS_ACPI_MUTEX_NOT_OWNED;
        if (Context->Error == AmlInvalidParameter)
            return STATUS_INVALID_PARAMETER;
        if (Context->Error == AmlInvalidOpcode)
            return STATUS_ACPI_INVALID_OPCODE;
        if (Context->Error == AmlUnsupported)
            return STATUS_NOT_SUPPORTED;
        if (Context->Error == AmlCancelled)
            return STATUS_CANCELLED;
        if (Context->Error == AmlRemoving)
            return STATUS_DELETE_PENDING;
        if (Context->Error == AmlMissing)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        if (Context->Error == AmlInvalidTable)
            return STATUS_ACPI_INVALID_TABLE;
        if (Context->Error == AmlBusy)
            return STATUS_DEVICE_BUSY;
        if (Context->Error == AmlNoMemory)
            return STATUS_INSUFFICIENT_RESOURCES;
        return STATUS_ACPI_INVALID_DATA;
    }
    return LbpOutput(&Result, Extended, Output, Out, Information);
}

NTSTATUS
LbpAcpiControl(PBUS_DEVICE Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG In = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Out = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PUCHAR Input = Irp->AssociatedIrp.SystemBuffer;
    AML_NODE *Node = Device->Node;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    ACPI_PCI_EVAL_INPUT_BUFFER Envelope = {0};
    BOOLEAN Extended, ForPci = FALSE, ForChild = FALSE;
    ULONG Child = 0;
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_NOT_SUPPORTED;
    if (!Input && (In || Out))
        return STATUS_INVALID_PARAMETER;
    if (Device->Fdo && !Device->Pci &&
        (Code == IOCTL_ACPI_GET_SYSTEM_TABLE || Code == IOCTL_ACPI_ENUM_SYSTEM_TABLES))
        return LbpTableControl(Irp);
    if (Code == IOCTL_ACPI_EVAL_METHOD_FOR_PCI || Code == IOCTL_ACPI_ENUM_CHILDREN_FOR_PCI ||
        Code == IOCTL_ACPI_EVAL_METHOD_FOR_PCI_CHILD)
    {
        ULONG Header;
        if (Code == IOCTL_ACPI_EVAL_METHOD_FOR_PCI_CHILD)
        {
            PACPI_PCI_CHILD_EVAL_INPUT_BUFFER Request = (PVOID)Input;
            Header = sizeof(*Request);
            if (In < Header)
                return STATUS_INFO_LENGTH_MISMATCH;
            if (Request->Signature != ACPI_PCI_CHILD_EVAL_INPUT_BUFFER_SIGNATURE)
                return STATUS_INVALID_PARAMETER_1;
            Envelope.Segment = Request->Segment;
            Envelope.Bus = Request->Bus;
            Envelope.Device = Request->Device;
            Envelope.Function = Request->Function;
            Envelope.TotalSize = Request->TotalSize;
            Envelope.InputBufferOffset = Request->InputBufferOffset;
            Envelope.InputBufferSize = Request->InputBufferSize;
            Child = Request->ChildAcpiUid;
            ForChild = TRUE;
        }
        else
        {
            Header = sizeof(Envelope);
            if (In < Header)
                return STATUS_INFO_LENGTH_MISMATCH;
            RtlCopyMemory(&Envelope, Input, Header);
            if (Envelope.Signature != ACPI_PCI_EVAL_INPUT_BUFFER_SIGNATURE)
                return STATUS_INVALID_PARAMETER_1;
        }
        if (Envelope.TotalSize > In || Envelope.InputBufferOffset < Header ||
            Envelope.InputBufferOffset > Envelope.TotalSize ||
            Envelope.InputBufferSize > Envelope.TotalSize - Envelope.InputBufferOffset)
            return STATUS_INFO_LENGTH_MISMATCH;
        In = Envelope.InputBufferSize;
        Input += Envelope.InputBufferOffset;
        ForPci = TRUE;
        Code = Code == IOCTL_ACPI_ENUM_CHILDREN_FOR_PCI ? IOCTL_ACPI_ENUM_CHILDREN : IOCTL_ACPI_EVAL_METHOD;
    }
    Extended = Code == IOCTL_ACPI_EVAL_METHOD_EX || Code == IOCTL_ACPI_ASYNC_EVAL_METHOD_EX;
    if (!Extended && Code != IOCTL_ACPI_EVAL_METHOD && Code != IOCTL_ACPI_ASYNC_EVAL_METHOD &&
        Code != IOCTL_ACPI_ENUM_CHILDREN)
        return STATUS_NOT_SUPPORTED;
    if (!Node)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    LbpAcquireAml();
    if (Device->AmlStopping)
    {
        LbpReleaseAml();
        return STATUS_DELETE_PENDING;
    }
    if (ForPci)
        Node = LbpPciScope(Device, Envelope.Segment, Envelope.Bus, Envelope.Device, Envelope.Function);
    LbpOpenContext(&Context, &Heap);
    if (ForChild && Node)
    {
        AML_VALUE Address;
        for (Node = Node->Child; Node; Node = Node->Next)
        {
            if (Node->Value.Kind == AmlDevice && AmlEvaluate(&Context, AmlChild(Node, "_ADR"), NULL, 0, &Address) &&
                Address.Kind == AmlInteger && Address.Number == Child)
                break;
        }
    }
    if (!Node)
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    else if (Code == IOCTL_ACPI_ENUM_CHILDREN)
    {
        if (Input != Irp->AssociatedIrp.SystemBuffer)
            RtlMoveMemory(Irp->AssociatedIrp.SystemBuffer, Input, In);
        Status = LbpEnumerate(Node, Irp->AssociatedIrp.SystemBuffer, In, Out, &Irp->IoStatus.Information);
    }
    else
    {
        Context.Invocation = Irp;
        Status = LbpEvaluate(&Context, Node, Extended, Input, In, Irp->AssociatedIrp.SystemBuffer, Out, &Irp->IoStatus.Information);
    }
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Status;
}
