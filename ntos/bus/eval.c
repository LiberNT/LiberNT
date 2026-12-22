/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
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

NTSTATUS __cdecl
LntAcpiRegisterOpRegionHandler(PDEVICE_OBJECT Owner, ULONG Access, ULONG Space, PACPI_OP_REGION_HANDLER Handler,
                               PVOID Context, ULONG Flags, PVOID *Handle)
{
    BUS_REGION_HANDLER *Entry;
    PDEVICE_OBJECT Base;
    PBUS_DEVICE Device;

    PAGED_CODE();
    if (!Owner || !Handle || !Handler || Space > MAXUCHAR ||
        (Access != ACPI_OPREGION_ACCESS_AS_RAW && Access != ACPI_OPREGION_ACCESS_AS_COOKED))
        return STATUS_INVALID_PARAMETER;
    if (Flags)
        return STATUS_NOT_SUPPORTED;
    Base = IoGetDeviceAttachmentBaseRef(Owner);
    Device = LbpOurDevice(Base);
    if (!Device || !Device->Node)
    {
        ObDereferenceObject(Base);
        return STATUS_NO_SUCH_DEVICE;
    }
    LbpAcquireAml();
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
        Entry->Callback = Handler;
        Entry->Space = Space;
        Entry->Context = Context;
        Entry->Active = 0;
        Entry->Next = LbpHandlers;
        LbpHandlers = Entry;
        *Handle = Entry;
    }
    LbpReleaseAml();
    ObDereferenceObject(Base);
    return Entry ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS __cdecl
LntAcpiDeRegisterOpRegionHandler(PDEVICE_OBJECT Owner, PVOID Handle)
{
    BUS_REGION_HANDLER **Link, *Entry;
    PAGED_CODE();
    LbpAcquireAml();
    for (Link = &LbpHandlers; (Entry = *Link) != NULL; Link = &Entry->Next)
    {
        if (Entry == Handle && Entry->Owner == Owner)
        {
            if (Entry->Active)
            {
                LbpReleaseAml();
                return STATUS_DEVICE_BUSY;
            }
            *Link = Entry->Next;
            LbpReleaseAml();
            ObDereferenceObject(Owner);
            ExFreePoolWithTag(Entry, BUS_TAG);
            return STATUS_SUCCESS;
        }
    }
    LbpReleaseAml();
    return STATUS_INVALID_PARAMETER;
}

static int
LbpRegionPci(AML_NODE *Node, ULONG Offset, unsigned Width, int Write, uint64_t *Value)
{
    AML_NODE *Scope, *Id;
    ULONG Device = MAXULONG, Function = 0, Bus = 0, Segment = 0;
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Done;
    PBUS_DEVICE Entry;

    for (Scope = Node->Parent; Scope; Scope = Scope->Parent)
    {
        for (Entry = LbpFunctions; Entry; Entry = Entry->NextFunction)
        {
            if (Entry->Node == Scope)
            {
                Segment = Entry->Segment;
                Bus = Entry->BusNumber;
                Device = Entry->SlotNumber.u.bits.DeviceNumber;
                Function = Entry->SlotNumber.u.bits.FunctionNumber;
                goto Transfer;
            }
        }
        Id = AmlChild(Scope, "_ADR");
        if (Id && Id->Value.Kind == AmlInteger && Device == MAXULONG)
        {
            if (Id->Value.Number > MAXULONG)
                return 0;
            Device = (ULONG)Id->Value.Number >> 16;
            Function = (ULONG)Id->Value.Number & 0xffff;
        }
        Id = AmlChild(Scope, "_BBN");
        if (Id && Id->Value.Kind == AmlInteger)
        {
            if (Id->Value.Number > MAXUCHAR)
                return 0;
            Bus = (ULONG)Id->Value.Number;
        }
        Id = AmlChild(Scope, "_SEG");
        if (Id && Id->Value.Kind == AmlInteger)
        {
            if (Id->Value.Number > MAXUSHORT)
                return 0;
            Segment = (ULONG)Id->Value.Number;
        }
    }
Transfer:
    if (Device >= PCI_MAX_DEVICES || Function >= PCI_MAX_FUNCTION || Width > PCI_EXTENDED_CONFIG_LENGTH ||
        Offset > PCI_EXTENDED_CONFIG_LENGTH - Width)
        return 0;
    Slot.u.bits.DeviceNumber = Device;
    Slot.u.bits.FunctionNumber = Function;
    if (Write)
        Done = PciHalWriteConfig((USHORT)Segment, Bus, Slot.u.AsULONG, Value, Offset, Width);
    else
        Done = PciHalReadConfig((USHORT)Segment, Bus, Slot.u.AsULONG, Value, Offset, Width);
    return Done == Width;
}

int
LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    BUS_REGION_HANDLER *Entry;
    AML_NODE *Scope;
    NTSTATUS Status;
    PHYSICAL_ADDRESS Physical;
    PUCHAR Memory;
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
            if (Width > sizeof(ULONG) || Address > MAXULONG || Entry->Active)
                return 0;
            Entry->Active++;
            Status = Entry->Callback(Write, Entry, (ULONG)Address, Width, (PULONG)Value, (ULONG_PTR)Entry->Context, NULL, NULL);
            Entry->Active--;
            return Status == STATUS_SUCCESS;
        }
    }
    if (Node->Space == ACPI_OPREGION_REGION_SPACE_PCI_CONFIG && Address <= MAXULONG)
        return LbpRegionPci(Node, (ULONG)Address, Width, Write, Value);
    if (Node->Space != ACPI_OPREGION_REGION_SPACE_MEMORY || Width > 4 || (Address & (Width - 1)))
        return 0;
    Physical.QuadPart = (LONGLONG)Address;
    Memory = MmMapIoSpace(Physical, Width, MmNonCached);
    if (!Memory)
        return 0;
    if (Write)
    {
        if (Width == 1)
            WRITE_REGISTER_UCHAR(Memory, (UCHAR)*Value);
        else if (Width == 2)
            WRITE_REGISTER_USHORT((PUSHORT)Memory, (USHORT)*Value);
        else
            WRITE_REGISTER_ULONG((PULONG)Memory, (ULONG)*Value);
    }
    else if (Width == 1)
        *Value = READ_REGISTER_UCHAR(Memory);
    else if (Width == 2)
        *Value = READ_REGISTER_USHORT((PUSHORT)Memory);
    else
        *Value = READ_REGISTER_ULONG((PULONG)Memory);
    MmUnmapIoSpace(Memory, Width);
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
    PACPI_METHOD_ARGUMENT Arg = (PACPI_METHOD_ARGUMENT)Buffer;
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
                Status = LbpArgument(&Value->Items[I], Width, Buffer ? Arg->Data + Length : NULL, &Part, Depth + 1);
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
        Arg->Type = Type;
        Arg->DataLength = (USHORT)Length;
        if (Data && Length)
            RtlCopyMemory(Arg->Data, Data, Length);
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

    if (!Out || Value->Kind == AmlEmpty)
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
LbpDecodeArgs(AML_CONTEXT *Context, PUCHAR Bytes, ULONG Size, ULONG Count, AML_VALUE *Args)
{
    ULONG Index, Length;
    PACPI_METHOD_ARGUMENT Arg;

    for (Index = 0; Index < Count; Index++)
    {
        if (Size < sizeof(*Arg))
            return STATUS_INFO_LENGTH_MISMATCH;
        Arg = (PACPI_METHOD_ARGUMENT)Bytes;
        Length = (ULONG)ACPI_METHOD_ARGUMENT_LENGTH_FROM_ARGUMENT(Arg);
        if (Length > Size)
            return STATUS_INFO_LENGTH_MISMATCH;
        if (Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER)
        {
            if (Arg->DataLength != sizeof(ULONG) && Arg->DataLength != sizeof(ULONGLONG))
                return STATUS_ACPI_INVALID_DATA;
            Args[Index].Kind = AmlInteger;
            RtlCopyMemory(&Args[Index].Number, Arg->Data, Arg->DataLength);
        }
        else if (Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER || Arg->Type == ACPI_METHOD_ARGUMENT_STRING)
        {
            if (Arg->Type == ACPI_METHOD_ARGUMENT_STRING && (!Arg->DataLength || Arg->Data[Arg->DataLength - 1]))
                return STATUS_ACPI_INVALID_DATA;
            Args[Index].Kind = Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER ? AmlBuffer : AmlString;
            Args[Index].Size = Arg->DataLength;
            Args[Index].Bytes = Context->Allocate(Context->Heap, Arg->DataLength + 1);
            if (!Args[Index].Bytes)
                return STATUS_INSUFFICIENT_RESOURCES;
            RtlCopyMemory(Args[Index].Bytes, Arg->Data, Arg->DataLength);
        }
        else
            return STATUS_NOT_SUPPORTED;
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
        Status = LbpDecodeArgs(Context, Input + Header, In - Header, Count, Args);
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
    if (!AmlEvaluate(Context, Method, Args, Count, &Result))
    {
        if (Context->Error == AmlFatal)
            return STATUS_ACPI_FATAL;
        if (Context->Error == AmlInvalidArgType)
            return STATUS_ACPI_INVALID_ARGTYPE;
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
        Status = LbpEvaluate(&Context, Node, Extended, Input, In, Irp->AssociatedIrp.SystemBuffer, Out, &Irp->IoStatus.Information);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Status;
}
