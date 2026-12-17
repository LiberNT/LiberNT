/*
 * PROJECT:     LiberNT Broadcast Driver Architecture Support Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Template topologies of filters for broadcast receivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <windef.h>
#include <ks.h>
#include <ksmedia.h>
#include <bdatypes.h>
#include <bdamedia.h>
#include <bdasup.h>

#define BDA_TAG 'SadB'

#define FILTER ((ULONG)KSFILTER_NODE)
#define NO_PIN MAXULONG

typedef struct _PIN
{
    ULONG Type;
    BOOLEAN Deleted;
} PIN, *PPIN;

typedef struct _PAIR
{
    ULONG Input;
    ULONG Output;
} PAIR, *PPAIR;

/* What belongs to one filter. It is in the bag of the filter, and whoever uses it holds the control mutex of the filter */
typedef struct _BDA_CONTEXT
{
    LIST_ENTRY Link;
    PKSFILTER Filter;
    const BDA_FILTER_TEMPLATE *Template;
    ULONG PinCount;
    ULONG PairCount;
    PPIN Pins;
    PPAIR Pairs;
} BDA_CONTEXT, *PBDA_CONTEXT;

static LIST_ENTRY Contexts = { &Contexts, &Contexts };
static KSPIN_LOCK ListLock;

static DEFINE_KSMETHOD_TABLE(ConfigurationItems)
{
    DEFINE_KSMETHOD_ITEM_BDA_CREATE_PIN_FACTORY((PFNKSHANDLER)BdaMethodCreatePin, NULL),
    DEFINE_KSMETHOD_ITEM_BDA_DELETE_PIN_FACTORY((PFNKSHANDLER)BdaMethodDeletePin, NULL),
    DEFINE_KSMETHOD_ITEM_BDA_CREATE_TOPOLOGY((PFNKSHANDLER)BdaMethodCreateTopology, NULL)
};
static DEFINE_KSPROPERTY_TABLE(TopologyItems)
{
    DEFINE_KSPROPERTY_ITEM_BDA_NODE_TYPES((PFNKSHANDLER)BdaPropertyNodeTypes, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_PIN_TYPES((PFNKSHANDLER)BdaPropertyPinTypes, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_TEMPLATE_CONNECTIONS((PFNKSHANDLER)BdaPropertyTemplateConnections, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_NODE_METHODS((PFNKSHANDLER)BdaPropertyNodeMethods, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_NODE_PROPERTIES((PFNKSHANDLER)BdaPropertyNodeProperties, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_NODE_EVENTS((PFNKSHANDLER)BdaPropertyNodeEvents, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_CONTROLLING_PIN_ID((PFNKSHANDLER)BdaPropertyGetControllingPinId, NULL),
    DEFINE_KSPROPERTY_ITEM_BDA_NODE_DESCRIPTORS((PFNKSHANDLER)BdaPropertyNodeDescriptors, NULL)
};
static const GUID ConfigurationSet = { 0x71985f45, 0x1ca1, 0x11d3, { 0x9c, 0xc8, 0x00, 0xc0, 0x4f, 0x79, 0x71, 0xe0 } };
static const GUID TopologySet = { 0xa14ee835, 0x0a23, 0x11d3, { 0x9c, 0xc7, 0x00, 0xc0, 0x4f, 0x79, 0x71, 0xe0 } };
static DEFINE_KSMETHOD_SET_TABLE(FilterMethods)
{
    DEFINE_KSMETHOD_SET(&ConfigurationSet, SIZEOF_ARRAY(ConfigurationItems), ConfigurationItems, 0, NULL)
};
static DEFINE_KSPROPERTY_SET_TABLE(FilterProperties)
{
    DEFINE_KSPROPERTY_SET(&TopologySet, SIZEOF_ARRAY(TopologyItems), TopologyItems, 0, NULL)
};
static DEFINE_KSAUTOMATION_TABLE(FilterAutomation)
{
    DEFINE_KSAUTOMATION_PROPERTIES(FilterProperties),
    DEFINE_KSAUTOMATION_METHODS(FilterMethods),
    DEFINE_KSAUTOMATION_EVENTS_NULL
};

NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    KeInitializeSpinLock(&ListLock);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DllUnload(VOID)
{
    ASSERT(IsListEmpty(&Contexts));
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
FreeContext(
    _In_ PVOID Data)
{
    PBDA_CONTEXT Context = Data;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ListLock, &OldIrql);
    RemoveEntryList(&Context->Link);
    KeReleaseSpinLock(&ListLock, OldIrql);
    if (Context->Pins != NULL)
        ExFreePoolWithTag(Context->Pins, BDA_TAG);
    if (Context->Pairs != NULL)
        ExFreePoolWithTag(Context->Pairs, BDA_TAG);
    ExFreePoolWithTag(Context, BDA_TAG);
}

/* The caller has a reference to the filter, so what is found stays */
static
PBDA_CONTEXT
FindContext(
    _In_opt_ PKSFILTER Filter)
{
    PBDA_CONTEXT Found = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ListLock, &OldIrql);
    for (Entry = Contexts.Flink; Filter != NULL && Entry != &Contexts && Found == NULL; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, BDA_CONTEXT, Link)->Filter == Filter)
            Found = CONTAINING_RECORD(Entry, BDA_CONTEXT, Link);
    }
    KeReleaseSpinLock(&ListLock, OldIrql);
    return Found;
}

static
const BDA_FILTER_TEMPLATE *
FindTemplate(
    _In_opt_ PKSFILTER Filter)
{
    PBDA_CONTEXT Context = FindContext(Filter);

    return Context != NULL ? Context->Template : NULL;
}

static
const KSPIN_DESCRIPTOR_EX *
TemplatePin(
    _In_ const BDA_FILTER_TEMPLATE *Template,
    _In_ ULONG Type)
{
    const KSFILTER_DESCRIPTOR *Filter = Template->pFilterDescriptor;

    ASSERT(Type < Filter->PinDescriptorsCount);
    return (const KSPIN_DESCRIPTOR_EX *)((const UCHAR *)Filter->PinDescriptors + (SIZE_T)Type * Filter->PinDescriptorSize);
}

static
const KSNODE_DESCRIPTOR *
TemplateNode(
    _In_ const BDA_FILTER_TEMPLATE *Template,
    _In_ ULONG Type)
{
    const KSFILTER_DESCRIPTOR *Filter = Template->pFilterDescriptor;

    ASSERT(Type < Filter->NodeDescriptorsCount);
    return (const KSNODE_DESCRIPTOR *)((const UCHAR *)Filter->NodeDescriptors + (SIZE_T)Type * Filter->NodeDescriptorSize);
}

/* Filter factories */

NTSTATUS
NTAPI
BdaCreateFilterFactoryEx(
    _In_ PKSDEVICE pKSDevice,
    _In_ const KSFILTER_DESCRIPTOR *pFilterDescriptor,
    _In_ const BDA_FILTER_TEMPLATE *pBdaFilterTemplate,
    _Out_opt_ PKSFILTERFACTORY *ppKSFilterFactory)
{
    PKSFILTER_DESCRIPTOR Descriptor;
    PKSFILTERFACTORY Factory;
    NTSTATUS Status;

    PAGED_CODE();
    if (ppKSFilterFactory != NULL)
        *ppKSFilterFactory = NULL;
    if (pKSDevice == NULL || pFilterDescriptor == NULL || pBdaFilterTemplate == NULL)
        return STATUS_INVALID_PARAMETER;

    /* The factory goes on using the descriptor, and both go with the device */
    Descriptor = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Descriptor), BDA_TAG);
    if (Descriptor == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Descriptor = *pFilterDescriptor;
    Status = KsAddItemToObjectBag(pKSDevice->Bag, Descriptor, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Descriptor, BDA_TAG);
        return Status;
    }

    /* The filter answers requests for its template in addition to its own ones, which take precedence. A driver that can change has the methods for that itself */
    Status = KsMergeAutomationTables((PKSAUTOMATION_TABLE *)&Descriptor->AutomationTable, (PKSAUTOMATION_TABLE)pFilterDescriptor->AutomationTable,
                                     (PKSAUTOMATION_TABLE)&FilterAutomation, pKSDevice->Bag);
    if (NT_SUCCESS(Status))
        Status = KsCreateFilterFactory(pKSDevice->FunctionalDeviceObject, Descriptor, NULL, NULL, 0, NULL, NULL, &Factory);
    if (NT_SUCCESS(Status) && ppKSFilterFactory != NULL)
        *ppKSFilterFactory = Factory;
    return Status;
}

NTSTATUS
NTAPI
BdaCreateFilterFactory(
    _In_ PKSDEVICE pKSDevice,
    _In_ const KSFILTER_DESCRIPTOR *pFilterDescriptor,
    _In_ const BDA_FILTER_TEMPLATE *pBdaFilterTemplate)
{
    PAGED_CODE();
    return BdaCreateFilterFactoryEx(pKSDevice, pFilterDescriptor, pBdaFilterTemplate, NULL);
}

NTSTATUS
NTAPI
BdaFilterFactoryUpdateCacheData(
    _In_ PKSFILTERFACTORY pFilterFactory,
    _In_opt_ const KSFILTER_DESCRIPTOR *pFilterDescriptor)
{
    PAGED_CODE();
    return KsFilterFactoryUpdateCacheData(pFilterFactory, pFilterDescriptor);
}

/* Filters */

NTSTATUS
NTAPI
BdaInitFilter(
    _In_ PKSFILTER pKSFilter,
    _In_ const BDA_FILTER_TEMPLATE *pBdaFilterTemplate)
{
    const ULONG Count = pKSFilter->Descriptor->PinDescriptorsCount;
    PBDA_CONTEXT Context;
    NTSTATUS Status;
    KIRQL OldIrql;
    ULONG i;

    PAGED_CODE();
    if (pBdaFilterTemplate == NULL)
        return STATUS_INVALID_PARAMETER;
    Context = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Context), BDA_TAG);
    if (Context == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Context->Filter = pKSFilter;
    Context->Template = pBdaFilterTemplate;
    KeAcquireSpinLock(&ListLock, &OldIrql);
    InsertTailList(&Contexts, &Context->Link);
    KeReleaseSpinLock(&ListLock, OldIrql);
    Status = KsAddItemToObjectBag(pKSFilter->Bag, Context, FreeContext);
    if (!NT_SUCCESS(Status))
    {
        FreeContext(Context);
        return Status;
    }
    if (Count == 0)
        return STATUS_SUCCESS;

    /* The pins that a filter has from the start are the first ones of the template */
    Context->Pins = ExAllocatePoolZero(NonPagedPoolNx, Count * sizeof(PIN), BDA_TAG);
    if (Context->Pins == NULL)
    {
        KsRemoveItemFromObjectBag(pKSFilter->Bag, Context, TRUE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (i = 0; i < Count; i++)
        Context->Pins[i].Type = i;
    Context->PinCount = Count;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
BdaUninitFilter(
    _In_ PKSFILTER pKSFilter)
{
    PBDA_CONTEXT Context = FindContext(pKSFilter);

    PAGED_CODE();
    if (Context != NULL)
        KsRemoveItemFromObjectBag(pKSFilter->Bag, Context, TRUE);
    return STATUS_SUCCESS;
}

/* Makes room for one more element behind the last one */
static
BOOLEAN
Grow(
    _Inout_ PVOID *Array,
    _In_ ULONG Count,
    _In_ ULONG ElementSize)
{
    PVOID New = ExAllocatePoolZero(NonPagedPoolNx, ((SIZE_T)Count + 1) * ElementSize, BDA_TAG);

    if (New == NULL)
        return FALSE;
    if (*Array != NULL)
    {
        RtlCopyMemory(New, *Array, (SIZE_T)Count * ElementSize);
        ExFreePoolWithTag(*Array, BDA_TAG);
    }
    *Array = New;
    return TRUE;
}

NTSTATUS
NTAPI
BdaCreatePin(
    _In_ PKSFILTER pKSFilter,
    _In_ ULONG ulPinType,
    _Out_opt_ PULONG pulPinId)
{
    PBDA_CONTEXT Context = FindContext(pKSFilter);
    ULONG Id = NO_PIN;
    NTSTATUS Status;

    PAGED_CODE();
    if (pulPinId != NULL)
        *pulPinId = 0;
    if (Context == NULL || ulPinType >= Context->Template->pFilterDescriptor->PinDescriptorsCount)
        return STATUS_INVALID_PARAMETER;

    /* The one who calls may have this mutex already */
    KsFilterAcquireControl(pKSFilter);
    Status = KsFilterCreatePinFactory(pKSFilter, TemplatePin(Context->Template, ulPinType), &Id);
    KsFilterReleaseControl(pKSFilter);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Id >= Context->PinCount);
    while (Context->PinCount <= Id)
    {
        if (!Grow((PVOID *)&Context->Pins, Context->PinCount, sizeof(PIN)))
            return STATUS_INSUFFICIENT_RESOURCES;
        Context->Pins[Context->PinCount].Type = NO_PIN;
        Context->PinCount++;
    }
    Context->Pins[Id].Type = ulPinType;
    if (pulPinId != NULL)
        *pulPinId = Id;
    return STATUS_SUCCESS;
}

/* Kernel streaming cannot take a pin away from a filter again; it only has no part in the topology any more */
NTSTATUS
NTAPI
BdaDeletePin(
    _In_ PKSFILTER pKSFilter,
    _In_ PULONG pulPinId)
{
    PBDA_CONTEXT Context = FindContext(pKSFilter);

    PAGED_CODE();
    if (Context == NULL || pulPinId == NULL || *pulPinId >= Context->PinCount || Context->Pins[*pulPinId].Deleted)
        return STATUS_INVALID_PARAMETER;
    Context->Pins[*pulPinId].Deleted = TRUE;
    return STATUS_SUCCESS;
}

static
const BDA_PIN_PAIRING *
FindPairing(
    _In_ const BDA_CONTEXT *Context,
    _In_ ULONG Input,
    _In_ ULONG Output)
{
    const BDA_PIN_PAIRING *Pairing;
    ULONG i;

    if (Input >= Context->PinCount || Output >= Context->PinCount || Context->Pins[Input].Deleted || Context->Pins[Output].Deleted)
        return NULL;
    for (i = 0; i < Context->Template->ulcPinPairs; i++)
    {
        Pairing = &Context->Template->pPinPairs[i];
        if (Pairing->ulInputPin == Context->Pins[Input].Type && Pairing->ulOutputPin == Context->Pins[Output].Type)
            return Pairing;
    }
    return NULL;
}

/* The connections of the template with the pins of the filter in place of the types of pins; those of other types of pins are left out */
NTSTATUS
NTAPI
BdaCreateTopology(
    _In_ PKSFILTER pKSFilter,
    _In_ ULONG InputPinId,
    _In_ ULONG OutputPinId)
{
    PBDA_CONTEXT Context = FindContext(pKSFilter);
    const KSFILTER_DESCRIPTOR *Template;
    const BDA_PIN_PAIRING *Pairing;
    PKSTOPOLOGY_CONNECTION New, Connection;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i, Count = 0;

    PAGED_CODE();
    if (Context == NULL)
        return STATUS_INVALID_PARAMETER;
    Pairing = FindPairing(Context, InputPinId, OutputPinId);
    if (Pairing == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    Template = Context->Template->pFilterDescriptor;
    if (!Grow((PVOID *)&Context->Pairs, Context->PairCount, sizeof(PAIR)))
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Template->ConnectionsCount != 0)
    {
        New = ExAllocatePoolZero(NonPagedPoolNx, (SIZE_T)Template->ConnectionsCount * sizeof(*New), BDA_TAG);
        if (New == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        for (i = 0; i < Template->ConnectionsCount; i++)
        {
            Connection = &New[Count];
            *Connection = Template->Connections[i];
            if (Connection->FromNode == FILTER)
            {
                if (Connection->FromNodePin != Pairing->ulInputPin)
                    continue;
                Connection->FromNodePin = InputPinId;
            }
            if (Connection->ToNode == FILTER)
            {
                if (Connection->ToNodePin != Pairing->ulOutputPin)
                    continue;
                Connection->ToNodePin = OutputPinId;
            }
            Count++;
        }
        KsFilterAcquireControl(pKSFilter);
        if (Count != 0)
            Status = KsFilterAddTopologyConnections(pKSFilter, Count, New);
        KsFilterReleaseControl(pKSFilter);
        ExFreePoolWithTag(New, BDA_TAG);
    }
    if (!NT_SUCCESS(Status))
        return Status;
    Context->Pairs[Context->PairCount].Input = InputPinId;
    Context->Pairs[Context->PairCount].Output = OutputPinId;
    Context->PairCount++;
    return STATUS_SUCCESS;
}

/* Changes of the topology take effect at once, so none is ever pending */

static
NTSTATUS
CheckFilter(
    _In_ PIRP Irp)
{
    return FindContext(KsGetFilterFromIrp(Irp)) != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
BdaStartChanges(
    _In_ PIRP pIrp)
{
    PAGED_CODE();
    return CheckFilter(pIrp);
}

NTSTATUS
NTAPI
BdaCheckChanges(
    _In_ PIRP pIrp)
{
    PAGED_CODE();
    return CheckFilter(pIrp);
}

NTSTATUS
NTAPI
BdaCommitChanges(
    _In_ PIRP pIrp)
{
    PAGED_CODE();
    return CheckFilter(pIrp);
}

NTSTATUS
NTAPI
BdaGetChangeState(
    _In_ PIRP pIrp,
    _Out_opt_ PBDA_CHANGE_STATE pChangeState)
{
    PAGED_CODE();
    if (!NT_SUCCESS(CheckFilter(pIrp)) || pChangeState == NULL)
        return STATUS_INVALID_PARAMETER;
    *pChangeState = BDA_CHANGES_COMPLETE;
    pIrp->IoStatus.Information = sizeof(*pChangeState);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
BdaMethodCreatePin(
    _In_ PIRP pIrp,
    _In_ PKSMETHOD pKSMethod,
    _Out_opt_ PULONG pulPinFactoryID)
{
    PKSFILTER Filter = KsGetFilterFromIrp(pIrp);
    NTSTATUS Status;

    PAGED_CODE();
    if (Filter == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = BdaCreatePin(Filter, ((PKSM_PIN)pKSMethod)->PinType, pulPinFactoryID);
    if (NT_SUCCESS(Status) && pulPinFactoryID != NULL)
        pIrp->IoStatus.Information = sizeof(*pulPinFactoryID);
    return Status;
}

NTSTATUS
NTAPI
BdaMethodDeletePin(
    _In_ PIRP pIrp,
    _In_ PKSMETHOD pKSMethod,
    _In_opt_ PVOID pvIgnored)
{
    PKSFILTER Filter = KsGetFilterFromIrp(pIrp);

    UNREFERENCED_PARAMETER(pvIgnored);
    PAGED_CODE();
    if (Filter == NULL)
        return STATUS_INVALID_PARAMETER;
    return BdaDeletePin(Filter, &((PKSM_PIN)pKSMethod)->PinId);
}

NTSTATUS
NTAPI
BdaMethodCreateTopology(
    _In_ PIRP pIrp,
    _In_ PKSMETHOD pKSMethod,
    _In_opt_ PVOID pvIgnored)
{
    PKSFILTER Filter = KsGetFilterFromIrp(pIrp);
    PKSM_PIN_PAIR Pair = (PKSM_PIN_PAIR)pKSMethod;

    UNREFERENCED_PARAMETER(pvIgnored);
    PAGED_CODE();
    if (Filter == NULL)
        return STATUS_INVALID_PARAMETER;
    return BdaCreateTopology(Filter, Pair->InputPinId, Pair->OutputPinId);
}

/* What the template describes. A request without room learns the size, and so does one with too little room for some of the lists */
static
NTSTATUS
CheckLength(
    _In_ PIRP Irp,
    _In_ SIZE_T Needed,
    _In_ NTSTATUS Empty,
    _In_ NTSTATUS Short)
{
    const ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;

    Irp->IoStatus.Information = Needed;
    if (Length == 0)
        return Empty;
    if (Length >= Needed)
        return STATUS_SUCCESS;
    if (Short == STATUS_BUFFER_TOO_SMALL)
        Irp->IoStatus.Information = 0;
    return Short;
}

static
NTSTATUS
AnswerNumbers(
    _In_ PIRP Irp,
    _In_ ULONG Count,
    _In_ NTSTATUS Empty,
    _Out_ PULONG Numbers)
{
    NTSTATUS Status = CheckLength(Irp, (SIZE_T)Count * sizeof(ULONG), Empty, STATUS_BUFFER_TOO_SMALL);
    ULONG i;

    for (i = 0; Status == STATUS_SUCCESS && i < Count; i++)
        Numbers[i] = i;
    return Status;
}

NTSTATUS
NTAPI
BdaPropertyNodeTypes(
    _In_ PIRP pIrp,
    _In_ PKSPROPERTY pKSProperty,
    _Out_ PULONG pulProperty)
{
    const BDA_FILTER_TEMPLATE *Template = FindTemplate(KsGetFilterFromIrp(pIrp));

    UNREFERENCED_PARAMETER(pKSProperty);
    PAGED_CODE();
    return Template != NULL ? AnswerNumbers(pIrp, Template->pFilterDescriptor->NodeDescriptorsCount, STATUS_MORE_ENTRIES, pulProperty) : STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
BdaPropertyPinTypes(
    _In_ PIRP pIrp,
    _In_ PKSPROPERTY pKSProperty,
    _Out_ PULONG pulProperty)
{
    const BDA_FILTER_TEMPLATE *Template = FindTemplate(KsGetFilterFromIrp(pIrp));

    UNREFERENCED_PARAMETER(pKSProperty);
    PAGED_CODE();
    return Template != NULL ? AnswerNumbers(pIrp, Template->pFilterDescriptor->PinDescriptorsCount, STATUS_BUFFER_OVERFLOW, pulProperty) : STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
BdaPropertyTemplateConnections(
    _In_ PIRP pIrp,
    _In_ PKSPROPERTY pKSProperty,
    _Out_opt_ PKSTOPOLOGY_CONNECTION pConnectionProperty)
{
    const BDA_FILTER_TEMPLATE *Template = FindTemplate(KsGetFilterFromIrp(pIrp));
    NTSTATUS Status;
    SIZE_T Size;

    UNREFERENCED_PARAMETER(pKSProperty);
    PAGED_CODE();
    if (Template == NULL)
        return STATUS_NOT_FOUND;
    Size = (SIZE_T)Template->pFilterDescriptor->ConnectionsCount * sizeof(*pConnectionProperty);
    Status = CheckLength(pIrp, Size, STATUS_BUFFER_OVERFLOW, STATUS_BUFFER_TOO_SMALL);
    if (Status == STATUS_SUCCESS && Size != 0)
        RtlCopyMemory(pConnectionProperty, Template->pFilterDescriptor->Connections, Size);
    return Status;
}

NTSTATUS
NTAPI
BdaPropertyNodeDescriptors(
    _In_ PIRP pIrp,
    _In_ PKSPROPERTY pKSProperty,
    _Out_opt_ BDANODE_DESCRIPTOR *pNodeDescriptorProperty)
{
    static const GUID Nothing = { 0 };
    const BDA_FILTER_TEMPLATE *Template = FindTemplate(KsGetFilterFromIrp(pIrp));
    const KSNODE_DESCRIPTOR *Node;
    NTSTATUS Status;
    ULONG i;

    UNREFERENCED_PARAMETER(pKSProperty);
    PAGED_CODE();
    if (Template == NULL)
        return STATUS_NOT_FOUND;
    Status = CheckLength(pIrp, (SIZE_T)Template->pFilterDescriptor->NodeDescriptorsCount * sizeof(*pNodeDescriptorProperty), STATUS_MORE_ENTRIES, STATUS_MORE_ENTRIES);
    for (i = 0; Status == STATUS_SUCCESS && i < Template->pFilterDescriptor->NodeDescriptorsCount; i++)
    {
        Node = TemplateNode(Template, i);
        pNodeDescriptorProperty[i].ulBdaNodeType = i;
        pNodeDescriptorProperty[i].guidFunction = Node->Type != NULL ? *Node->Type : Nothing;
        pNodeDescriptorProperty[i].guidName = Node->Name != NULL ? *Node->Name : Nothing;
    }
    return Status;
}

/* The sets of one kind that a node has; each kind begins its sets with a pointer to the identifier */
static
NTSTATUS
AnswerSets(
    _In_ PIRP Irp,
    _In_ ULONG NodeType,
    _In_ ULONG CountOffset,
    _In_ ULONG SetsOffset,
    _In_ ULONG SetSize,
    _In_ NTSTATUS Short,
    _Out_opt_ GUID *Identifiers)
{
    const BDA_FILTER_TEMPLATE *Template = FindTemplate(KsGetFilterFromIrp(Irp));
    const KSAUTOMATION_TABLE *Automation;
    const UCHAR *Sets = NULL;
    ULONG Count = 0, i;
    NTSTATUS Status;

    if (Template == NULL)
        return STATUS_NOT_FOUND;
    if (NodeType >= Template->pFilterDescriptor->NodeDescriptorsCount)
        return STATUS_INVALID_PARAMETER;
    Automation = TemplateNode(Template, NodeType)->AutomationTable;
    if (Automation != NULL)
    {
        Count = *(const ULONG *)((const UCHAR *)Automation + CountOffset);
        Sets = *(const UCHAR *const *)((const UCHAR *)Automation + SetsOffset);
    }
    Status = CheckLength(Irp, (SIZE_T)Count * sizeof(GUID), STATUS_MORE_ENTRIES, Short);
    for (i = 0; Status == STATUS_SUCCESS && i < Count; i++)
        Identifiers[i] = **(const GUID *const *)(Sets + (SIZE_T)i * SetSize);
    return Status;
}

NTSTATUS
NTAPI
BdaPropertyNodeProperties(
    _In_ PIRP pIrp,
    _In_ PKSP_NODE pKSProperty,
    _Out_opt_ GUID *pguidProperty)
{
    PAGED_CODE();
    C_ASSERT(FIELD_OFFSET(KSPROPERTY_SET, Set) == 0);
    return AnswerSets(pIrp, pKSProperty->NodeId, FIELD_OFFSET(KSAUTOMATION_TABLE, PropertySetsCount), FIELD_OFFSET(KSAUTOMATION_TABLE, PropertySets),
                      sizeof(KSPROPERTY_SET), STATUS_MORE_ENTRIES, pguidProperty);
}

NTSTATUS
NTAPI
BdaPropertyNodeMethods(
    _In_ PIRP pIrp,
    _In_ PKSP_NODE pKSProperty,
    _Out_opt_ GUID *pguidProperty)
{
    PAGED_CODE();
    C_ASSERT(FIELD_OFFSET(KSMETHOD_SET, Set) == 0);
    return AnswerSets(pIrp, pKSProperty->NodeId, FIELD_OFFSET(KSAUTOMATION_TABLE, MethodSetsCount), FIELD_OFFSET(KSAUTOMATION_TABLE, MethodSets),
                      sizeof(KSMETHOD_SET), STATUS_BUFFER_TOO_SMALL, pguidProperty);
}

NTSTATUS
NTAPI
BdaPropertyNodeEvents(
    _In_ PIRP pIrp,
    _In_ PKSP_NODE pKSProperty,
    _Out_opt_ GUID *pguidProperty)
{
    PAGED_CODE();
    C_ASSERT(FIELD_OFFSET(KSEVENT_SET, Set) == 0);
    return AnswerSets(pIrp, pKSProperty->NodeId, FIELD_OFFSET(KSAUTOMATION_TABLE, EventSetsCount), FIELD_OFFSET(KSAUTOMATION_TABLE, EventSets),
                      sizeof(KSEVENT_SET), STATUS_BUFFER_TOO_SMALL, pguidProperty);
}

/* Follows the connections of the template from the input pin to the joint. The input pin has the controls of the nodes on this way, and the output pin has
   those of all others */
static
BOOLEAN
IsAtInput(
    _In_ const KSFILTER_DESCRIPTOR *Template,
    _In_ const BDA_PIN_PAIRING *Pairing,
    _In_ ULONG NodeType)
{
    const KSTOPOLOGY_CONNECTION *Connection;
    ULONG Node = FILTER, Step, i, j;

    /* A path that is longer than the number of connections is a circle */
    for (Step = 0; Step < Template->ConnectionsCount; Step++)
    {
        for (i = 0; i < Template->ConnectionsCount; i++)
        {
            Connection = &Template->Connections[i];
            if (Connection->FromNode == Node && (Node != FILTER || Connection->FromNodePin == Pairing->ulInputPin))
                break;
        }
        if (i == Template->ConnectionsCount)
            return FALSE;
        for (j = 0; j < Pairing->ulcTopologyJoints; j++)
        {
            if (Pairing->pTopologyJoints[j] == i)
                return FALSE;
        }
        Node = Template->Connections[i].ToNode;
        if (Node == NodeType)
            return TRUE;
        if (Node == FILTER)
            return FALSE;
    }
    return FALSE;
}

/* Two pins whose types are not a pair are taken for one of the first pairing */
static
NTSTATUS
ControllingPin(
    _In_ const BDA_CONTEXT *Context,
    _In_ ULONG NodeType,
    _In_ ULONG InputPinId,
    _In_ ULONG OutputPinId,
    _Out_ PULONG Pin)
{
    const BDA_PIN_PAIRING *Pairing = FindPairing(Context, InputPinId, OutputPinId);

    *Pin = NO_PIN;
    if (InputPinId >= Context->PinCount || OutputPinId >= Context->PinCount || Context->Template->ulcPinPairs == 0)
        return STATUS_INVALID_PARAMETER;
    if (Pairing == NULL)
        Pairing = Context->Template->pPinPairs;
    *Pin = IsAtInput(Context->Template->pFilterDescriptor, Pairing, NodeType) ? InputPinId : OutputPinId;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
BdaPropertyGetControllingPinId(
    _In_ PIRP Irp,
    _In_ PKSP_BDA_NODE_PIN Property,
    _Out_opt_ PULONG pulControllingPinId)
{
    PBDA_CONTEXT Context = FindContext(KsGetFilterFromIrp(Irp));

    PAGED_CODE();
    if (Context == NULL || pulControllingPinId == NULL)
        return STATUS_INVALID_PARAMETER;
    return ControllingPin(Context, Property->ulNodeType, Property->ulInputPinId, Property->ulOutputPinId, pulControllingPinId);
}

NTSTATUS
NTAPI
BdaPropertyGetPinControl(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_opt_ PULONG pulProperty)
{
    PKSPIN Pin = KsGetPinFromIrp(Irp);
    PBDA_CONTEXT Context = Pin != NULL ? FindContext(KsPinGetParentFilter(Pin)) : NULL;

    PAGED_CODE();
    if (Context == NULL || pulProperty == NULL || Pin->Id >= Context->PinCount)
        return STATUS_INVALID_PARAMETER;
    switch (Property->Id)
    {
        case KSPROPERTY_BDA_PIN_ID:
            *pulProperty = Pin->Id;
            return STATUS_SUCCESS;

        case KSPROPERTY_BDA_PIN_TYPE:
            *pulProperty = Context->Pins[Pin->Id].Type;
            return STATUS_SUCCESS;
    }
    return STATUS_NOT_FOUND;
}

/* A node answers to the pin that controls it on one of the paths through that pin */
NTSTATUS
NTAPI
BdaValidateNodeProperty(
    _In_ PIRP pIrp,
    _In_ PKSPROPERTY pProperty)
{
    PKSPIN Pin = KsGetPinFromIrp(pIrp);
    PBDA_CONTEXT Context = Pin != NULL ? FindContext(KsPinGetParentFilter(Pin)) : NULL;
    ULONG NodeType, Controlling, i;

    PAGED_CODE();
    if (Context == NULL || IoGetCurrentIrpStackLocation(pIrp)->Parameters.DeviceIoControl.InputBufferLength < sizeof(KSP_NODE))
        return STATUS_INVALID_PARAMETER;
    NodeType = ((PKSP_NODE)pProperty)->NodeId;
    for (i = 0; i < Context->PairCount; i++)
    {
        if (Context->Pairs[i].Input != Pin->Id && Context->Pairs[i].Output != Pin->Id)
            continue;
        if (NT_SUCCESS(ControllingPin(Context, NodeType, Context->Pairs[i].Input, Context->Pairs[i].Output, &Controlling)) && Controlling == Pin->Id)
            return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}
