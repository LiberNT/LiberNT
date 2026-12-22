/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware namespace, resource discovery and interrupt links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpi.h>

typedef struct _BUS_BLOCK
{
    SINGLE_LIST_ENTRY Link;
    SIZE_T Used, Capacity;
    ULONGLONG Data[1];
} BUS_BLOCK;

static KMUTEX LbpAmlMutex;
static BUS_HEAP LbpNamespaceHeap;
static AML_NODE *LbpNamespace;
static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static volatile LONG LbpRouteCount;

VOID
LbpInitializeAml(VOID)
{
    KeInitializeMutex(&LbpAmlMutex, 0);
}

VOID
LbpAcquireAml(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&LbpAmlMutex, Executive, KernelMode, FALSE, NULL);
}

VOID
LbpReleaseAml(VOID)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    KeReleaseMutex(&LbpAmlMutex, FALSE);
}

static VOID
LbpRequestCheck(PBUS_DEVICE Bus)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (Bus && Bus->Node && Bus->Node->Binding == Bus && !Bus->Rescan)
    {
        ASSERT(Bus->Fdo && !Bus->Pci);
        Bus->Rescan = TRUE;
        IoInvalidateDeviceRelations(Bus->Physical, BusRelations);
    }
}

static int
LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code)
{
    ASSERT(Node != NULL);
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (Code == 0 || Code == 1)
        LbpRequestCheck(Context->Root->Binding);
    return 1;
}

static BOOLEAN
LbpGpioRegistration(AML_NODE *Node, BOOLEAN Available)
{
    AML_NODE *Method = AmlChild(Node, "_REG"), *Region;
    AML_VALUE Args[2] = {{AmlInteger, 0, {8}}, {AmlInteger, 0, {Available}}}, Result;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    BOOLEAN Success;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (!Method)
        return TRUE;
    for (Region = Node->Child; Region; Region = Region->Next)
    {
        if (Region->Value.Kind != AmlRegion || Region->Space != 8)
            continue;
        /* ACPI 6.6 section 6.5.4 specifies one notification per space and scope. */
        LbpOpenContext(&Context, &Heap);
        Success = AmlEvaluate(&Context, Method, Args, 2, &Result) != 0;
        LbpFreeHeap(&Heap);
        return Success;
    }
    return TRUE;
}

NTSTATUS NTAPI
LbpGpioConnect(PVOID Context, PACPI_GPIO_REGION_ACCESS Access, PVOID AccessContext)
{
    PBUS_DEVICE Device = Context;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    if (!Device || !Access)
        return STATUS_INVALID_PARAMETER;
    LbpAcquireAml();
    if (!Device->Node || Device->Node->Binding != Device)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Device->GpioAccess)
        Status = STATUS_OBJECT_NAME_COLLISION;
    else
    {
        Device->GpioContext = AccessContext;
        Device->GpioAccess = Access;
        if (LbpGpioRegistration(Device->Node, TRUE))
            LbpRequestCheck(Device->Parent);
        else
        {
            Device->GpioAccess = NULL;
            Device->GpioContext = NULL;
            Status = STATUS_ACPI_INVALID_DATA;
        }
    }
    LbpReleaseAml();
    return Status;
}

VOID NTAPI
LbpGpioDisconnect(PVOID Context)
{
    PBUS_DEVICE Device = Context;

    PAGED_CODE();
    ASSERT(Device != NULL);
    LbpAcquireAml();
    if (Device->GpioAccess && Device->Node->Binding == Device)
    {
        (void)LbpGpioRegistration(Device->Node, FALSE);
        LbpRequestCheck(Device->Parent);
    }
    Device->GpioAccess = NULL;
    Device->GpioContext = NULL;
    LbpReleaseAml();
}

VOID
LbpDetachNode(PBUS_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(!Device->Pci);
    LbpAcquireAml();
    if (Device->Node->Binding == Device)
    {
        if (Device->GpioAccess)
            (void)LbpGpioRegistration(Device->Node, FALSE);
        Device->Node->Binding = NULL;
    }
    if (!Device->Fdo && Device->Reported && Device->Missing && !Device->Absent)
        LbpRequestCheck(Device->Parent);
    Device->GpioAccess = NULL;
    Device->GpioContext = NULL;
    LbpReleaseAml();
}

static int
LbpGpioAccess(AML_NODE *Node, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, int Write, uint64_t *Bits)
{
    PBUS_DEVICE Device;
    ULONG64 Value = *Bits;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Count > 0 && Count <= 64);
    Device = Node->Binding;
    if (!Device || !Device->GpioAccess)
        return 0;
    ASSERT(Device->Node == Node);
    Status = Device->GpioAccess(Device->GpioContext, Write != 0, Data, Size, Index, Count, &Value);
    if (!NT_SUCCESS(Status))
        return 0;
    *Bits = Value;
    return 1;
}

static PVOID
LbpAllocate(PVOID Opaque, size_t Size)
{
    BUS_HEAP *Heap = Opaque;
    BUS_BLOCK *Block = (BUS_BLOCK *)Heap->Blocks.Next;
    SIZE_T Capacity;
    PVOID Data;

    if (Size > ((SIZE_T)16 * 1024 * 1024))
        return NULL;
    Size = (Size + 7) & ~(SIZE_T)7;
    if (!Block || Block->Capacity - Block->Used < Size)
    {
        Capacity = max(4096, Size);
        if (Heap->Bytes > ((SIZE_T)16 * 1024 * 1024) - Capacity)
            return NULL;
        Block = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_BLOCK, Data) + Capacity, BUS_TAG);
        if (!Block)
            return NULL;
        Heap->Bytes += Capacity;
        Block->Used = 0;
        Block->Capacity = Capacity;
        PushEntryList(&Heap->Blocks, &Block->Link);
    }
    ASSERT(Block->Used + Size <= Block->Capacity);
    Data = (PUCHAR)Block->Data + Block->Used;
    Block->Used += Size;
    return Data;
}

VOID
LbpFreeHeap(BUS_HEAP *Heap)
{
    PSINGLE_LIST_ENTRY Entry;
    while ((Entry = PopEntryList(&Heap->Blocks)) != NULL)
        ExFreePoolWithTag(Entry, BUS_TAG);
    Heap->Bytes = 0;
}

static int
LbpStackAvailable(VOID)
{
    return IoGetRemainingStackSize() >= PAGE_SIZE;
}

VOID
LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Heap = Heap;
    Context->Allocate = LbpAllocate;
    Context->StackAvailable = LbpStackAvailable;
    Context->Access = LbpAccessRegion;
    Context->Gpio = LbpGpioAccess;
    Context->Notify = LbpNotify;
    Context->Root = LbpNamespace;
}

NTSTATUS
LbpTableControl(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG Length = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    ACPI_GET_SYSTEM_TABLE_INPUT Input;
    PACPI_ENUM_SYSTEM_TABLES_ENTRY Entries = Buffer;
    PDESCRIPTION_HEADER Table;
    ULONG Index, Instance = 0;

    if (Code == IOCTL_ACPI_GET_SYSTEM_TABLE)
    {
        if (!Buffer || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(Input))
            return STATUS_INFO_LENGTH_MISMATCH;
        RtlCopyMemory(&Input, Buffer, sizeof(Input));
        for (Index = 0; (Table = LbpFirmwareTable(Index)) != NULL; ++Index)
        {
            if (RtlEqualMemory(&Table->Signature, Input.Signature, 4) && ++Instance == Input.Instance)
            {
                Length = min(Length, Table->Length);
                RtlCopyMemory(Buffer, Table, Length);
                Irp->IoStatus.Information = Length;
                return Length < Table->Length ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
            }
        }
        return STATUS_NOT_FOUND;
    }
    if (Code != IOCTL_ACPI_ENUM_SYSTEM_TABLES)
        return STATUS_NOT_SUPPORTED;
    for (Index = 0; (Table = LbpFirmwareTable(Index)) != NULL; ++Index)
    {
        if (Index >= Length / sizeof(*Entries))
            return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Entries[Index].Signature, &Table->Signature, 4);
        Entries[Index].Instance = 1;
        for (ULONG I = 0; I < Index; I++)
            if (RtlEqualMemory(Entries[Index].Signature, Entries[I].Signature, 4))
                Entries[Index].Instance++;
    }
    Irp->IoStatus.Information = Index * sizeof(*Entries);
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpLoadNamespace(VOID)
{
    AML_CONTEXT Context;
    PDESCRIPTION_HEADER Header;
    ULONG Index, Pass;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (LbpNamespace)
        return STATUS_SUCCESS;
    LbpOpenContext(&Context, &LbpNamespaceHeap);
    Context.Access = NULL;
    Context.Gpio = NULL;
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Index = 0; (Header = LbpFirmwareTable(Index)) != NULL; ++Index)
        {
            if (Header->Signature != (Pass ? SSDT_SIGNATURE : DSDT_SIGNATURE))
                continue;
            if (Header->Length < sizeof(*Header) ||
                !AmlLoad(&Context, (PUCHAR)(Header + 1), Header->Length - sizeof(*Header)))
            {
                DPRINT1("ACPI: failed to load %.4s at byte %lu\n", (PCSTR)&Header->Signature,
                        Context.Fault ? (ULONG)(Context.Fault - (PUCHAR)Header) : 0);
                LbpFreeHeap(&LbpNamespaceHeap);
                return STATUS_ACPI_INVALID_DATA;
            }
            if (!Pass)
                break;
        }
    }
    LbpNamespace = Context.Root;
    return STATUS_SUCCESS;
}

static BOOLEAN
LbpValue(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, AML_VALUE *Result)
{
    return AmlEvaluate(Context, AmlChild(Scope, Name), NULL, 0, Result) != 0;
}

static ULONGLONG
LbpInteger(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, ULONGLONG Default)
{
    AML_VALUE Value;
    if (LbpValue(Context, Scope, Name, &Value) && Value.Kind == AmlInteger)
        return Value.Number;
    return Default;
}

AML_NODE *
LbpFindFunction(AML_NODE *Root, ULONG Address)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Node = NULL;

    if (!Root)
        return NULL;
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    for (Node = Root->Child; Node; Node = Node->Next)
    {
        if (Node->Value.Kind == AmlDevice && LbpInteger(&Context, Node, "_ADR", MAXULONGLONG) == Address)
            break;
    }
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Node;
}

static BOOLEAN
LbpId(AML_VALUE *Value, PWSTR Text, SIZE_T Capacity, BOOLEAN Eisa)
{
    ULONG Id;
    if (Value->Kind == AmlPackage && Value->Size)
        Value = Value->Items;
    if (Value->Kind == AmlInteger)
    {
        if (!Eisa)
            return NT_SUCCESS(RtlStringCchPrintfW(Text, Capacity, L"%I64X", (ULONGLONG)Value->Number));
        Id = RtlUlongByteSwap((ULONG)Value->Number);
        return NT_SUCCESS(RtlStringCchPrintfW(Text, Capacity, L"%c%c%c%04X",
                                             '@' + ((Id >> 26) & 31), '@' + ((Id >> 21) & 31),
                                             '@' + ((Id >> 16) & 31), Id & 0xffff));
    }
    if (Value->Kind != AmlString || Value->Size < 2 || Value->Size > Capacity)
        return FALSE;
    for (ULONG I = 0; I < Value->Size - 1; I++)
    {
        UCHAR Ch = Value->Bytes[I];
        if (Ch <= ' ' || Ch > 0x7e || Ch == '\\' || Ch == ',' || Ch == '/')
            return FALSE;
        Text[I] = Ch;
    }
    Text[Value->Size - 1] = 0;
    return TRUE;
}

static ULONGLONG
LbpLittle(const uint8_t *Bytes, unsigned Width)
{
    ULONGLONG Value = 0;
    RtlCopyMemory(&Value, Bytes, Width);
    return Value;
}

static BOOLEAN
LbpDescriptor(const uint8_t **At, const uint8_t *End, UCHAR *Type, ULONG *Length, const uint8_t **Data)
{
    const uint8_t *P = *At;
    if (P >= End)
        return FALSE;
    *Type = *P++;
    if (*Type & 0x80)
    {
        if (End - P < 2)
            return FALSE;
        *Length = (ULONG)LbpLittle(P, 2);
        P += 2;
    }
    else
    {
        *Length = *Type & 7;
        *Type &= 0x78;
    }
    if (*Length > (SIZE_T)(End - P))
        return FALSE;
    *At = P + *Length;
    *Data = P;
    return TRUE;
}

static BOOLEAN
LbpInterrupt(UCHAR Type, const uint8_t *Data, ULONG Size, HAL_ACPI_PCI_ROUTE_ENTRY *Route)
{
    UCHAR Flags;
    if (Type == 0x89 && Size >= 6 && Data[1] && Data[1] <= (Size - 2) / 4)
    {
        Route->Gsi = (ULONG)LbpLittle(Data + 2, 4);
        Flags = Data[0] >> 1;
    }
    else if (Type == 0x20 && Size >= 2 && (Data[0] || Data[1]))
    {
        ULONG Mask = (ULONG)LbpLittle(Data, 2);
        Route->Gsi = 0;
        while (!(Mask & (1u << Route->Gsi)))
            Route->Gsi++;
        Flags = Size > 2 ? (Data[2] & 1) | ((Data[2] >> 2) & 2) : 1;
    }
    else
        return FALSE;
    Route->Polarity = (Flags & 2) ? HAL_ACPI_POLARITY_LOW : HAL_ACPI_POLARITY_HIGH;
    Route->TriggerMode = (Flags & 1) ? HAL_ACPI_TRIGGER_EDGE : HAL_ACPI_TRIGGER_LEVEL;
    return TRUE;
}

static NTSTATUS
LbpDecodeResources(AML_VALUE *Template, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    const uint8_t *At, *End, *Data;
    ULONG Size, Count = 0, Width;
    UCHAR Type;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {0};
    PHAL_ACPI_PCI_WINDOW Window;
    ULONGLONG Base, Length, Translation;
    BOOLEAN Port;

    if (Template->Kind != AmlBuffer)
        return STATUS_ACPI_INVALID_DATA;
    At = Template->Bytes;
    End = At + Template->Size;
    while (At < End)
    {
        if (!LbpDescriptor(&At, End, &Type, &Size, &Data) || ++Count > 4096)
            return STATUS_ACPI_INVALID_DATA;
        if (Type == 0x78)
            break;
    }
    Device->Resources = LbpResources(Count, Root ? PCIBus : Internal, Device->BusNumber);
    if (!Device->Resources)
        return STATUS_INSUFFICIENT_RESOURCES;
    List = &Device->Resources->List->PartialResourceList;
    At = Template->Bytes;
    while (LbpDescriptor(&At, End, &Type, &Size, &Data) && Type != 0x78)
    {
        ASSERT(List->Count < Count);
        Descriptor = &List->PartialDescriptors[List->Count];
        Base = Length = 0;
        Port = FALSE;
        if (LbpInterrupt(Type, Data, Size, &Route))
        {
            Descriptor->Type = CmResourceTypeInterrupt;
            Descriptor->ShareDisposition = CmResourceShareShared;
            Descriptor->Flags = Route.TriggerMode == HAL_ACPI_TRIGGER_EDGE ? CM_RESOURCE_INTERRUPT_LATCHED :
                                                                            CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
            Descriptor->u.Interrupt.Level = Descriptor->u.Interrupt.Vector = Route.Gsi;
            Descriptor->u.Interrupt.Affinity = (KAFFINITY)-1;
            HalpSetAcpiInterruptShape(Route.Gsi, Route.Polarity, Route.TriggerMode);
            List->Count++;
            continue;
        }
        if (Type == 0x86 && Size >= 9)
        {
            Base = LbpLittle(Data + 1, 4);
            Length = LbpLittle(Data + 5, 4);
        }
        else if (Type == 0x40 && Size >= 7)
        {
            Port = TRUE;
            Base = LbpLittle(Data + 1, 2);
            Length = Data[6];
        }
        else if (Type == 0x48 && Size >= 3)
        {
            Port = TRUE;
            Base = LbpLittle(Data, 2);
            Length = Data[2];
        }
        else if (Type == 0x87 || Type == 0x88 || Type == 0x8a)
        {
            Width = Type == 0x88 ? 2 : Type == 0x87 ? 4 : 8;
            if (Size < 3 + Width * 5)
                return STATUS_ACPI_INVALID_DATA;
            Base = LbpLittle(Data + 3 + Width, Width);
            Translation = LbpLittle(Data + 3 + (SIZE_T)3 * Width, Width);
            Length = LbpLittle(Data + 3 + (SIZE_T)4 * Width, Width);
            if (!Length || Base > MAXULONGLONG - (Length - 1))
                continue;
            if (Data[0] == 2 && Root && Base + Length - 1 <= MAXUCHAR)
            {
                Root->BusRangePresent = TRUE;
                Root->BusStart = (ULONG)Base;
                Root->BusEnd = Device->LastBus = (ULONG)(Base + Length - 1);
                Descriptor->Type = CmResourceTypeBusNumber;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->u.BusNumber.Start = (ULONG)Base;
                Descriptor->u.BusNumber.Length = (ULONG)Length;
                List->Count++;
                continue;
            }
            if (Data[0] > 1)
                continue;
            Port = Data[0] == 1;
            if (Root && !(Data[1] & 1))
            {
                Window = Port ? &Root->IoWindow : (Data[2] & 6) == 6 ? &Root->PrefetchWindow : &Root->MemoryWindow;
                if (Window->Present && !Port && !Root->PrefetchWindow.Present)
                    Window = &Root->PrefetchWindow;
                if (!Window->Present)
                {
                    Window->Present = TRUE;
                    Window->HasTranslation = Translation != 0;
                    Window->Base = Base;
                    Window->Limit = Base + Length - 1;
                    Window->Translation = Translation;
                }
                continue;
            }
        }
        if (!Length || Length > MAXULONG || Base > MAXULONGLONG - (Length - 1))
            continue;
        Descriptor->Type = Port ? CmResourceTypePort : CmResourceTypeMemory;
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptor->Flags = Port ? CM_RESOURCE_PORT_IO : CM_RESOURCE_MEMORY_READ_WRITE;
        Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Base;
        Descriptor->u.Memory.Length = (ULONG)Length;
        List->Count++;
    }
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger)
{
    LONG Count = ReadAcquire(&LbpRouteCount);
    UNREFERENCED_PARAMETER(Function);
    ASSERT(Gsi != NULL);
    for (LONG I = 0; I < Count; ++I)
    {
        const HAL_ACPI_PCI_ROUTE_ENTRY *Entry = &LbpRoutes[I];
        if (Entry->Segment != Segment || Entry->Bus != Bus || Entry->Device != Device || Entry->Pin != Pin)
            continue;
        *Gsi = Entry->Gsi;
        if (Polarity)
            *Polarity = Entry->Polarity;
        if (Trigger)
            *Trigger = Entry->TriggerMode;
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
LbpLink(AML_CONTEXT *Context, AML_NODE *Node, ULONG Index, HAL_ACPI_PCI_ROUTE_ENTRY *Route)
{
    AML_VALUE Template;
    const uint8_t *At, *End, *Data;
    ULONG Length;
    UCHAR Type;

    if (!LbpValue(Context, Node, "_CRS", &Template) || Template.Kind != AmlBuffer)
        return FALSE;
    At = Template.Bytes;
    End = At + Template.Size;
    while (LbpDescriptor(&At, End, &Type, &Length, &Data) && Type != 0x78)
        if (!Index--)
            return LbpInterrupt(Type, Data, Length, Route);
    return FALSE;
}

static NTSTATUS
LbpRootRoutes(AML_CONTEXT *Context, PBUS_DEVICE Device, HAL_ACPI_PCI_ROUTE_ENTRY **Entries, PULONG Count)
{
    HAL_ACPI_PCI_ROUTE_ENTRY *Routes, *Route;
    AML_VALUE Table, *Fields;
    ULONG I;

    if (!LbpValue(Context, Device->Node, "_PRT", &Table) || Table.Kind != AmlPackage || !Table.Size)
        return STATUS_SUCCESS;
    if (Table.Size > 65536 - *Count)
        return STATUS_ACPI_INVALID_DATA;
    Routes = ExAllocatePoolWithTag(NonPagedPool, (*Count + Table.Size) * sizeof(*Routes), BUS_TAG);
    if (!Routes)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (*Entries)
    {
        RtlCopyMemory(Routes, *Entries, *Count * sizeof(*Routes));
        ExFreePoolWithTag(*Entries, BUS_TAG);
    }
    *Entries = Routes;
    for (I = 0; I < Table.Size; I++)
    {
        if (Table.Items[I].Kind != AmlPackage || Table.Items[I].Size != 4)
            continue;
        Fields = Table.Items[I].Items;
        if (Fields[0].Kind != AmlInteger || Fields[0].Number >> 16 >= PCI_MAX_DEVICES ||
            Fields[1].Kind != AmlInteger || Fields[1].Number > 3 ||
            Fields[3].Kind != AmlInteger || Fields[3].Number > MAXULONG)
            continue;
        Route = &Routes[*Count];
        RtlZeroMemory(Route, sizeof(*Route));
        Route->Segment = Device->Segment;
        Route->Bus = (UCHAR)Device->BusNumber;
        Route->Device = (UCHAR)(Fields[0].Number >> 16);
        Route->Pin = (UCHAR)(Fields[1].Number + 1);
        if (Fields[2].Kind == AmlReference)
        {
            if (!LbpLink(Context, Fields[2].Object, (ULONG)Fields[3].Number, Route))
                continue;
        }
        else if (Fields[2].Kind == AmlInteger && Fields[2].Number == 0)
        {
            Route->Gsi = (ULONG)Fields[3].Number;
            Route->Polarity = HAL_ACPI_POLARITY_LOW;
            Route->TriggerMode = HAL_ACPI_TRIGGER_LEVEL;
        }
        else
            continue;
        HalpSetAcpiInterruptShape(Route->Gsi, Route->Polarity, Route->TriggerMode);
        ++*Count;
    }
    return STATUS_SUCCESS;
}

static BOOLEAN
LbpDropPower(AML_CONTEXT *Context, PBUS_POWER_SET *Pointer, BOOLEAN Final)
{
    PBUS_POWER_SET Set = *Pointer;
    AML_NODE *Node;
    AML_VALUE Result;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (!Set)
        return TRUE;
    while (Set->Count)
    {
        Node = Set->Nodes[Set->Count - 1];
        ASSERT(Node->Value.Kind == AmlPower);
        ASSERT(Node->PowerUsers != 0);
        if (Node->PowerUsers == 1 && !LbpValue(Context, Node, "_OFF", &Result) && !Final)
            return FALSE;
        --Node->PowerUsers;
        --Set->Count;
    }
    ExFreePoolWithTag(Set, BUS_TAG);
    *Pointer = NULL;
    return TRUE;
}

static NTSTATUS
LbpPowerList(AML_CONTEXT *Context, AML_NODE *Device, PCSTR Name, PBUS_POWER_SET *Pointer)
{
    AML_VALUE List;
    AML_NODE *Node;
    PBUS_POWER_SET Set;
    ULONG I, J, Budget = 100000;

    ASSERT(!*Pointer);
    if (!AmlChild(Device, Name))
        return STATUS_SUCCESS;
    if (!LbpValue(Context, Device, Name, &List) || List.Kind != AmlPackage || List.Size > 65535)
        return STATUS_ACPI_INVALID_DATA;
    if (!List.Size)
        return STATUS_SUCCESS;
    Set = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_POWER_SET, Nodes) + List.Size * sizeof(AML_NODE *), BUS_TAG);
    if (!Set)
        return STATUS_INSUFFICIENT_RESOURCES;
    Set->Count = 0;
    for (I = 0; I < List.Size; ++I)
    {
        if (List.Items[I].Kind != AmlReference)
            goto Invalid;
        Node = List.Items[I].Object;
        if (!Node || Node->Value.Kind != AmlPower || Node->PowerUsers == MAXULONG)
            goto Invalid;
        for (J = I; J; --J)
        {
            if (!Budget)
                goto Invalid;
            --Budget;
            if ((Set->Nodes[J - 1]->Address >> 8) <= (Node->Address >> 8))
                break;
            Set->Nodes[J] = Set->Nodes[J - 1];
        }
        Set->Nodes[J] = Node;
    }
    Set->Count = List.Size;
    *Pointer = Set;
    return STATUS_SUCCESS;

Invalid:
    ExFreePoolWithTag(Set, BUS_TAG);
    return STATUS_ACPI_INVALID_DATA;
}

static NTSTATUS
LbpChangePower(AML_CONTEXT *Context, PBUS_DEVICE Device, DEVICE_POWER_STATE State)
{
    CHAR List[] = "_PR0", Method[] = "_PS0";
    PBUS_POWER_SET Next = NULL;
    AML_NODE *Node;
    AML_VALUE Result;
    NTSTATUS Status;
    ULONG I, Count;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (State < PowerDeviceD0 || State > PowerDeviceD3)
        return STATUS_INVALID_PARAMETER;
    if (!LbpDropPower(Context, &Device->Retiring, FALSE))
        return STATUS_ACPI_INVALID_DATA;
    if (Device->PowerState == State)
        return STATUS_SUCCESS;
    Method[3] = List[3] = (CHAR)('0' + State - PowerDeviceD0);
    Status = LbpPowerList(Context, Device->Node, List, &Next);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Next)
    {
        Count = Next->Count;
        Next->Count = 0;
        for (I = 0; I < Count; ++I)
        {
            Node = Next->Nodes[I];
            if (Node->PowerUsers == MAXULONG || (!Node->PowerUsers && !LbpValue(Context, Node, "_ON_", &Result)))
                goto Unwind;
            ++Node->PowerUsers;
            ++Next->Count;
        }
    }
    if (AmlChild(Device->Node, Method) && !LbpValue(Context, Device->Node, Method, &Result))
        goto Unwind;
    Device->Retiring = Device->Power;
    Device->Power = Next;
    Device->PowerState = State;
    return LbpDropPower(Context, &Device->Retiring, FALSE) ? STATUS_SUCCESS : STATUS_ACPI_INVALID_DATA;

Unwind:
    Device->Retiring = Next;
    LbpDropPower(Context, &Device->Retiring, FALSE);
    return STATUS_ACPI_INVALID_DATA;
}

NTSTATUS
LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    Status = LbpChangePower(&Context, Device, State);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Status;
}

VOID
LbpReleasePower(PBUS_DEVICE Device)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    PAGED_CODE();
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    LbpDropPower(&Context, &Device->Retiring, TRUE);
    LbpDropPower(&Context, &Device->Power, TRUE);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
}

static BOOLEAN
LbpDependenciesReady(AML_CONTEXT *Context, AML_NODE *Node)
{
    AML_VALUE List;
    AML_NODE *Region, *Owner;
    PBUS_DEVICE Controller;
    ULONG I;

    if (!AmlChild(Node, "_DEP"))
        return TRUE;
    if (!LbpValue(Context, Node, "_DEP", &List) || List.Kind != AmlPackage)
        return FALSE;
    for (I = 0; I < List.Size; ++I)
    {
        if (List.Items[I].Kind != AmlReference)
            return FALSE;
        Owner = List.Items[I].Object;
        Controller = Owner->Binding;
        for (Region = Owner->Child; Region; Region = Region->Next)
        {
            if (Region->Value.Kind == AmlRegion && Region->Space == 8 &&
                (!Controller || !Controller->GpioAccess))
                return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN
LbpPresent(AML_CONTEXT *Context, AML_NODE *Node)
{
    AML_VALUE Resources;
    ULONG I;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (!LbpDependenciesReady(Context, Node))
        return FALSE;
    if (LbpValue(Context, Node, "_PR0", &Resources) && Resources.Kind == AmlPackage)
    {
        for (I = 0; I < Resources.Size; ++I)
        {
            if (Resources.Items[I].Kind == AmlReference &&
                !LbpDependenciesReady(Context, Resources.Items[I].Object))
                return FALSE;
        }
    }
    return (LbpInteger(Context, Node, "_STA", 0xf) & 1) != 0;
}

static NTSTATUS
LbpFirmwareDevice(PBUS_DEVICE Bus, AML_NODE *Node, AML_CONTEXT *Context, HAL_ACPI_PCI_ROUTE_ENTRY **Routes, PULONG Count)
{
    AML_VALUE Id, Value;
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    PBUS_DEVICE Device;
    ULONGLONG Segment, Number, Base;
    WCHAR Hardware[48] = {0};
    BOOLEAN Pci;
    NTSTATUS Status;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    Node->Absent = Node->Parent->Absent;
    if (Node->Value.Kind != AmlDevice && Node->Value.Kind != AmlProcessor && Node->Value.Kind != AmlThermal)
        return STATUS_SUCCESS;
    if (!Node->Absent && !LbpPresent(Context, Node))
        Node->Absent = TRUE;
    Device = Node->Binding;
    if (Device)
    {
        ASSERT(Device->Parent == Bus);
        Device->Absent = Node->Absent;
        return STATUS_SUCCESS;
    }
    if (Node->Absent)
        return STATUS_SUCCESS;
    if (Node->Value.Kind == AmlProcessor)
        RtlStringCchCopyW(Hardware, RTL_NUMBER_OF(Hardware), L"ACPI0007");
    else if (Node->Value.Kind == AmlThermal)
        RtlStringCchCopyW(Hardware, RTL_NUMBER_OF(Hardware), L"ThermalZone");
    else if (!LbpValue(Context, Node, "_HID", &Id) || !LbpId(&Id, Hardware, RTL_NUMBER_OF(Hardware), TRUE))
        return STATUS_SUCCESS;
    Status = LbpCreateChild(Bus, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(!Node->Binding);
    Device->Node = Node;
    Node->Binding = Device;
    RtlCopyMemory(Device->Hardware, Hardware, sizeof(Hardware));
    if (LbpValue(Context, Node, "_CID", &Value))
        LbpId(&Value, Device->Compatible, RTL_NUMBER_OF(Device->Compatible), TRUE);
    if (!LbpValue(Context, Node, "_UID", &Value) || !LbpId(&Value, Device->Instance, RTL_NUMBER_OF(Device->Instance), FALSE))
    {
        for (ULONG I = 0; I < sizeof(Node->Name); ++I)
            Device->Instance[I] = (WCHAR)(UCHAR)Node->Name[I];
        Device->Instance[sizeof(Node->Name)] = UNICODE_NULL;
    }
    Device->Address = (ULONG)LbpInteger(Context, Node, "_ADR", MAXULONG);
    Pci = !wcscmp(Hardware, L"PNP0A08") || !wcscmp(Hardware, L"PNP0A03") || !wcscmp(Device->Compatible, L"PNP0A03");
    if (Pci)
    {
        Segment = LbpInteger(Context, Node, "_SEG", 0);
        Number = LbpInteger(Context, Node, "_BBN", 0);
        if (Segment > MAXUSHORT || Number > MAXUCHAR)
            return STATUS_ACPI_INVALID_DATA;
        Device->Segment = (USHORT)Segment;
        Device->BusNumber = (ULONG)Number;
        Root.Segment = Device->Segment;
        Root.Bus = Root.BusStart = Device->BusNumber;
        Root.BusEnd = MAXUCHAR;
        Base = LbpInteger(Context, Node, "_CBA", MAXULONGLONG);
        if (Base != MAXULONGLONG)
        {
            Root.ConfigSpaceBasePresent = TRUE;
            Root.ConfigSpaceBase = Base;
        }
    }
    if (LbpValue(Context, Node, "_CRS", &Value))
    {
        Status = LbpDecodeResources(&Value, Device, Pci ? &Root : NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Pci)
    {
        if (!AmlChild(Node, "_BBN") && Root.BusRangePresent)
            Device->BusNumber = Root.Bus = Root.BusStart;
        HalpConfigurePciRootBridge(&Root);
        return LbpRootRoutes(Context, Device, Routes, Count);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpScanAcpi(PBUS_DEVICE Bus, BOOLEAN Initial)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Node;
    HAL_ACPI_PCI_ROUTE_ENTRY *Routes = NULL;
    ULONG Count = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    LbpAcquireAml();
    if (!Initial && !Bus->Rescan)
    {
        LbpReleaseAml();
        return STATUS_SUCCESS;
    }
    Bus->Rescan = FALSE;
    Status = LbpLoadNamespace();
    if (NT_SUCCESS(Status) && LbpNamespace)
    {
        if (LbpNamespace->Binding && LbpNamespace->Binding != Bus)
        {
            LbpReleaseAml();
            return STATUS_DEVICE_BUSY;
        }
        Bus->Node = LbpNamespace;
        Node = LbpNamespace->Child;
        while (Node)
        {
            LbpOpenContext(&Context, &Heap);
            Status = LbpFirmwareDevice(Bus, Node, &Context, &Routes, &Count);
            LbpFreeHeap(&Heap);
            if (!NT_SUCCESS(Status))
                break;
            if (Node->Child)
            {
                Node = Node->Child;
                continue;
            }
            while (Node && !Node->Next)
                Node = Node->Parent;
            if (Node)
                Node = Node->Next;
        }
        if (NT_SUCCESS(Status) && Count && !LbpRoutes)
        {
            LbpRoutes = Routes;
            WriteRelease(&LbpRouteCount, (LONG)Count);
            HalpSetPciRoutingMap(Routes, Count);
            HalpRegisterPciRouteQuery(LbpRoute);
            Routes = NULL;
        }
    }
    if (NT_SUCCESS(Status) && Bus->Node)
        Bus->Node->Binding = Bus;
    if (!NT_SUCCESS(Status) && !Initial)
        Bus->Rescan = TRUE;
    LbpReleaseAml();
    if (Routes)
        ExFreePoolWithTag(Routes, BUS_TAG);
    return Status;
}

NTSTATUS
LbpRefreshAcpi(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Last = Bus->Children.Blink, Link;
    NTSTATUS Status;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    Status = LbpScanAcpi(Bus, FALSE);
    if (!NT_SUCCESS(Status))
    {
        while (Bus->Children.Blink != Last)
            LbpDeleteChild(CONTAINING_RECORD(Bus->Children.Blink, BUS_DEVICE, Link));
        return Status;
    }
    for (Link = Last->Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        ASSERT(!Child->Reported);
        Child->Self->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
LbpDiscoverAcpi(PBUS_DEVICE Bus)
{
    NTSTATUS Status = LbpScanAcpi(Bus, TRUE);

    if (NT_SUCCESS(Status))
        Status = LbpRegister(Bus, &GUID_ACPI_SYSTEM_INTERFACE, &Bus->SystemInterface);
    if (NT_SUCCESS(Status))
        Status = LbpRegister(Bus, &GUID_ACPI_PCI_INTERFACE, &Bus->Interface);
    return Status;
}
