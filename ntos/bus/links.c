/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Configure PCI interrupt links on first line use and restore them after sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

typedef struct _BUS_LINK_ROUTE
{
    struct _BUS_LINK_ROUTE *Next;
    HAL_ACPI_PCI_ROUTE_ENTRY Entry;
} BUS_LINK_ROUTE, *PBUS_LINK_ROUTE;

typedef struct _BUS_LINK
{
    struct _BUS_LINK *Next;
    AML_NODE *Node;
    PBUS_LINK_ROUTE Routes;
    KEVENT Ready;
    BOOLEAN Active, Busy, Restore;
    ULONG Size;
    UCHAR Settings[ANYSIZE_ARRAY];
} BUS_LINK, *PBUS_LINK;

static PBUS_LINK LbpLinks;

static PBUS_LINK
LbpFindLink(AML_NODE *Node)
{
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    for (Link = LbpLinks; Link; Link = Link->Next)
        if (Link->Node == Node)
            return Link;
    return NULL;
}

static PBUS_LINK
LbpSaveLink(AML_NODE *Node, const AML_VALUE *Settings, BOOLEAN Active)
{
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    ASSERT(Settings->Kind == AmlBuffer);
    ASSERT(Settings->Size != 0);
    ASSERT(!LbpFindLink(Node));
    if (Settings->Size > MAXULONG - FIELD_OFFSET(BUS_LINK, Settings) || (Node->Table && Node->Pins == MAXULONG))
        return NULL;
    Link = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(BUS_LINK, Settings) + Settings->Size, BUS_TAG);
    if (!Link)
    {
        DPRINT1("ACPI: no memory for the settings of interrupt link %.4s\n", Node->Name);
        return NULL;
    }
    Link->Node = Node;
    Link->Routes = NULL;
    Link->Active = Link->Restore = Active;
    Link->Busy = FALSE;
    KeInitializeEvent(&Link->Ready, NotificationEvent, TRUE);
    Link->Size = Settings->Size;
    RtlCopyMemory(Link->Settings, Settings->Bytes, Settings->Size);
    if (Node->Table)
        ++Node->Pins;
    Link->Next = LbpLinks;
    LbpLinks = Link;
    return Link;
}

VOID
LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings)
{
    ASSERT(LbpAmlOwned());
    if (AmlChild(Node, "_SRS") && !LbpFindLink(Node))
        LbpSaveLink(Node, Settings, TRUE);
}

VOID
LbpDiscardLinks(VOID)
{
    PBUS_LINK Link;
    PBUS_LINK_ROUTE Route;

    ASSERT(LbpAmlOwned());
    while ((Link = LbpLinks) != NULL)
    {
        ASSERT(!Link->Busy);
        LbpLinks = Link->Next;
        while ((Route = Link->Routes) != NULL)
        {
            Link->Routes = Route->Next;
            ExFreePoolWithTag(Route, BUS_TAG);
        }
        if (Link->Node->Table)
        {
            ASSERT(Link->Node->Pins != 0);
            --Link->Node->Pins;
        }
        ExFreePoolWithTag(Link, BUS_TAG);
    }
}

static ULONG
LbpLinePriority(ULONG Vector)
{
    AML_NODE *Node, *Root;

    ASSERT(LbpAmlOwned());
    if (!Vector)
        return 0;
    if (Vector == 1 || Vector == 2 || Vector == 8 || Vector == 13)
        return 1;
    Root = LbpFirmwareRoot();
    ASSERT(Root != NULL);
    for (Node = Root->Child; Node; Node = LbpNextNode(Node))
    {
        PBUS_DEVICE Device = Node->Binding;
        PCM_PARTIAL_RESOURCE_LIST Boot;

        if (!Device || Device->Pci || Node->Absent || Device->FirmwareDisabled || !Device->Resources)
            continue;
        ASSERT(Device->Resources->Count == 1);
        Boot = &Device->Resources->List->PartialResourceList;
        for (ULONG I = 0; I < Boot->Count; ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &Boot->PartialDescriptors[I];

            if (Item->Type == CmResourceTypeInterrupt && Item->u.Interrupt.Vector == Vector)
                return 1;
        }
    }
    return Vector == 7 ? 2 : 3;
}

static ULONG
LbpLegacyLine(ULONG Mask)
{
    ULONG Lines[16], Count = 0, First = 2, Best = 0, Selected = 0;
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    ASSERT(Mask != 0);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Lines); ++I)
        if (Mask & (1u << I))
            Lines[Count++] = I;
    ASSERT(Count > 0);
    /* FIXME: starting at slot two, rotating per link and demoting IRQ 7 approximate the measured pairs, not Windows arbitration order. */
    for (Link = LbpLinks; Link; Link = Link->Next)
        if (Link->Routes && Link->Routes->Entry.Gsi < 16 && (Mask & (1u << Link->Routes->Entry.Gsi)))
            ++First;
    for (ULONG I = 0; I < Count; ++I)
    {
        ULONG Vector = Lines[(First + I) % Count];
        ULONG Priority = LbpLinePriority(Vector);

        if (Priority > Best)
        {
            Best = Priority;
            Selected = Vector;
            if (Best == 3)
                break;
        }
    }
    ASSERT(Selected || Mask == 1);
    ASSERT(Mask & (1u << Selected));
    return Selected;
}

static BOOLEAN
LbpChooseInterrupt(const AML_VALUE *Possible, HAL_ACPI_PCI_ROUTE_ENTRY *Route, AML_VALUE *Settings)
{
    const uint8_t *At = Possible->Bytes, *End = At + Possible->Size, *Data;
    ULONG Size, Vector, Mask, J;
    UCHAR Type;
    PUCHAR Bytes = Settings->Bytes;

    ASSERT(Possible->Kind == AmlBuffer);
    ASSERT(Settings->Size >= 12);
    if (!LbpDescriptor(&At, End, &Type, &Size, &Data))
        return FALSE;
    if (Type == 0x20 && (Size == 2 || Size == 3))
    {
        Mask = (ULONG)LbpLittle(Data, 2);
        if (!Mask)
            return FALSE;
        Vector = LbpLegacyLine(Mask);
        if (!Vector)
            return FALSE;
        Mask = 1u << Vector;
        Bytes[0] = (UCHAR)(Type | Size);
        RtlCopyMemory(Bytes + 1, &Mask, 2);
        if (Size == 3)
            Bytes[3] = Data[2];
        Bytes[Size + 1] = 0x79;
        /* Windows 11 ends a shared, active-low level IRQ link with 79 E8 00. */
        if (Size == 3 && Data[2] == 0x18)
            Bytes[Size + 2] = 0xe8;
        Settings->Size = Size + 4;
        if (!LbpInterrupt(Type, Bytes + 1, Size, Route))
            return FALSE;
    }
    else if (Type == 0x89 && Size >= 6 && Data[1] && Size == 2u + 4u * Data[1])
    {
        ULONG Best = 0;

        Vector = 0;
        for (J = Data[1]; J; --J)
        {
            ULONG Line = (ULONG)LbpLittle(Data + 2 + (SIZE_T)4 * (J - 1), 4);
            ULONG Priority = LbpLinePriority(Line);

            if (Priority > Best)
            {
                Best = Priority;
                Vector = Line;
                if (Best == 3)
                    break;
            }
        }
        ASSERT(Vector || !Best);
        if (!Vector)
            return FALSE;
        Bytes[0] = Type;
        Bytes[1] = 6;
        Bytes[3] = Data[0];
        Bytes[4] = 1;
        RtlCopyMemory(Bytes + 5, &Vector, 4);
        Bytes[9] = 0x79;
        Settings->Size = 12;
        if (!LbpInterrupt(Type, Bytes + 3, 6, Route))
            return FALSE;
    }
    else
        return FALSE;
    ASSERT(Route->Gsi == Vector);
    return LbpDescriptor(&At, End, &Type, &Size, &Data) && Type == 0x78 && Size == 1;
}

BOOLEAN
LbpPlanLink(AML_CONTEXT *Context, AML_NODE *Node, ULONG Index, HAL_ACPI_PCI_ROUTE_ENTRY *Route)
{
    AML_VALUE Possible;
    UCHAR Bytes[12] = {0};
    AML_VALUE Settings = {.Kind = AmlBuffer, .Size = sizeof(Bytes), .Bytes = Bytes};
    PBUS_LINK Link;
    PBUS_LINK_ROUTE Binding;

    ASSERT(LbpAmlOwned());
    if (Index || !AmlChild(Node, "_SRS") || !AmlChild(Node, "_PRS"))
        return FALSE;
    Link = LbpFindLink(Node);
    if (Link)
    {
        if (!Link->Routes)
            return FALSE;
        Route->Gsi = Link->Routes->Entry.Gsi;
        Route->Polarity = Link->Routes->Entry.Polarity;
        Route->TriggerMode = Link->Routes->Entry.TriggerMode;
    }
    else if (!LbpValue(Context, Node, "_PRS", &Possible) || Possible.Kind != AmlBuffer || !Possible.Size ||
             !LbpChooseInterrupt(&Possible, Route, &Settings))
        return FALSE;

    ASSERT(Route->Gsi != 0);
    ASSERT(!Link || Route->Gsi == Link->Routes->Entry.Gsi);
    Binding = ExAllocatePoolWithTag(PagedPool, sizeof(*Binding), BUS_TAG);
    if (!Binding)
        return FALSE;
    if (!Link)
        Link = LbpSaveLink(Node, &Settings, FALSE);
    if (!Link)
    {
        ExFreePoolWithTag(Binding, BUS_TAG);
        return FALSE;
    }
    Binding->Entry = *Route;
    Binding->Next = Link->Routes;
    Link->Routes = Binding;
    return TRUE;
}

static NTSTATUS
LbpEnableLink(PBUS_DEVICE Bus, PBUS_LINK Link)
{
    AML_VALUE Input = {.Kind = AmlBuffer, .Size = Link->Size};
    AML_NODE *Method;
    BOOLEAN Done;

    ASSERT(LbpAmlOwned());
    ASSERT(Bus != NULL);
    ASSERT(Bus->Fdo);
    while (Link->Busy)
    {
        ULONG Depth = LbpSuspendAml();

        if (!Depth)
            return STATUS_DEVICE_BUSY;
        KeWaitForSingleObject(&Link->Ready, Executive, KernelMode, FALSE, NULL);
        LbpResumeAml(Depth);
    }
    if (Link->Active)
        return STATUS_SUCCESS;
    Method = AmlChild(Link->Node, "_SRS");
    if (!Method || AmlNodeRetired(Link->Node) || Bus->AmlStopping)
        return STATUS_NO_SUCH_DEVICE;
    Input.Bytes = ExAllocatePoolWithTag(PagedPool, Input.Size, BUS_TAG);
    if (!Input.Bytes)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Input.Bytes, Link->Settings, Input.Size);
    Link->Busy = TRUE;
    KeClearEvent(&Link->Ready);
    Done = LbpTellFirmware(Bus, Method, &Input);
    ASSERT(LbpAmlOwned());
    ASSERT(Link->Busy);
    Link->Active = Done;
    if (Done)
        Link->Restore = TRUE;
    Link->Busy = FALSE;
    KeSetEvent(&Link->Ready, IO_NO_INCREMENT, FALSE);
    ExFreePoolWithTag(Input.Bytes, BUS_TAG);
    return Done ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static NTSTATUS
LbpStartLine(PBUS_DEVICE Device, UCHAR Pin, ULONG Line)
{
    PBUS_LINK Link;
    PBUS_LINK_ROUTE Binding;
    PBUS_DEVICE Bus = Device->Parent;
    ULONG Gsi;

    ASSERT(LbpAmlOwned());
    while (!LbpRoute(Device->Segment, (UCHAR)Device->BusNumber, (UCHAR)Device->SlotNumber.u.bits.DeviceNumber,
                     (UCHAR)Device->SlotNumber.u.bits.FunctionNumber, Pin, &Gsi, NULL, NULL))
    {
        if (!Device->Bridge)
            return STATUS_SUCCESS;
        Pin = (UCHAR)((Pin - 1 + Device->SlotNumber.u.bits.DeviceNumber) % 4 + 1);
        ASSERT(Device->Bridge->BusNumber < Device->BusNumber);
        Device = Device->Bridge;
    }
    for (Link = LbpLinks; Link; Link = Link->Next)
    {
        for (Binding = Link->Routes; Binding; Binding = Binding->Next)
        {
            const HAL_ACPI_PCI_ROUTE_ENTRY *Entry = &Binding->Entry;

            if (Entry->Segment == Device->Segment && Entry->Bus == Device->BusNumber &&
                Entry->Device == Device->SlotNumber.u.bits.DeviceNumber && Entry->Pin == Pin && Entry->Gsi == Gsi)
                return Gsi == Line ? LbpEnableLink(Bus, Link) : STATUS_CONFLICTING_ADDRESSES;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
LbpConnectLink(PBUS_DEVICE Device, PCM_RESOURCE_LIST Assigned)
{
    UCHAR Pin = Device->PciConfig.u.type0.InterruptPin;
    PCM_PARTIAL_RESOURCE_LIST List;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Pci);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (!Pin || Pin > 4 || !Assigned || !Assigned->Count)
        return STATUS_SUCCESS;
    List = &Assigned->List->PartialResourceList;
    for (ULONG I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];

        if (Item->Type != CmResourceTypeInterrupt || (Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            continue;
        LbpAcquireAml();
        Status = LbpStartLine(Device, Pin, Item->u.Interrupt.Vector);
        LbpReleaseAml();
        return Status;
    }
    return STATUS_SUCCESS;
}

VOID
LbpRestoreLinks(PBUS_DEVICE Bus)
{
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    for (Link = LbpLinks; Link; Link = Link->Next)
    {
        if (!Link->Restore)
            continue;
        Link->Active = FALSE;
        if (!NT_SUCCESS(LbpEnableLink(Bus, Link)))
            DPRINT1("ACPI: failed to restore interrupt link %.4s\n", Link->Node->Name);
    }
}
