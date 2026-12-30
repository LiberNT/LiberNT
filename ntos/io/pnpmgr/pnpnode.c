/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The tree of device nodes and what each node remembers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include <devpkey.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

PDEVICE_NODE IopRootDeviceNode = NULL;
PDRIVER_OBJECT IopRootDriverObject = NULL;
ULONG IopNumberDeviceNodes = 0;

LIST_ENTRY PpDeviceReferenceTable;
KGUARDED_MUTEX PpDeviceReferenceTableLock;

#define PI_MAX_SERVICE_NAME 256

/* PRIVATE DATA ***************************************************************/

static const CHAR *IopDevNodeStateNames[] =
{
    "DeviceNodeUnspecified",
    "DeviceNodeUninitialized",
    "DeviceNodeInitialized",
    "DeviceNodeDriversAdded",
    "DeviceNodeResourcesAssigned",
    "DeviceNodeStartPending",
    "DeviceNodeStartCompletion",
    "DeviceNodeStartPostWork",
    "DeviceNodeStarted",
    "DeviceNodeQueryStopped",
    "DeviceNodeStopped",
    "DeviceNodeRestartCompletion",
    "DeviceNodeEnumeratePending",
    "DeviceNodeEnumerateCompletion",
    "DeviceNodeAwaitingQueuedDeletion",
    "DeviceNodeAwaitingQueuedRemoval",
    "DeviceNodeQueryRemoved",
    "DeviceNodeRemovePendingCloses",
    "DeviceNodeRemoved",
    "DeviceNodeDeletePendingCloses",
    "DeviceNodeDeleted"
};

/* PRIVATE FUNCTIONS **********************************************************/

PCSTR
PipGetDeviceNodeStateName(
    _In_ PNP_DEVNODE_STATE State)
{
    ULONG Index;

    if (State < DeviceNodeUnspecified || State > DeviceNodeDeleted)
    {
        return "DeviceNodeUnknown";
    }

    Index = (ULONG)State - (ULONG)DeviceNodeUnspecified;

    return IopDevNodeStateNames[Index];
}

VOID
PpInitializeDeviceReferenceTable(VOID)
{
    InitializeListHead(&PpDeviceReferenceTable);
    KeInitializeGuardedMutex(&PpDeviceReferenceTableLock);
}

LONG
PiCompareInstancePath(
    _In_ PCUNICODE_STRING First,
    _In_ PCUNICODE_STRING Second)
{
    return RtlCompareUnicodeString((PUNICODE_STRING)First,
                                   (PUNICODE_STRING)Second,
                                   TRUE);
}

PIOP_DEVICE_REFERENCE
PiAllocateGenericTableEntry(
    _In_ PUNICODE_STRING InstancePath)
{
    PIOP_DEVICE_REFERENCE Entry;
    PWCHAR Buffer;

    PAGED_CODE();

    Entry = ExAllocatePoolZero(PagedPool,
                               sizeof(IOP_DEVICE_REFERENCE),
                               TAG_IO_DEVNODE);
    if (Entry == NULL) return NULL;

    Buffer = ExAllocatePoolZero(PagedPool,
                                InstancePath->Length + sizeof(WCHAR),
                                TAG_IO_DEVNODE);
    if (Buffer == NULL)
    {
        ExFreePoolWithTag(Entry, TAG_IO_DEVNODE);
        return NULL;
    }

    RtlCopyMemory(Buffer, InstancePath->Buffer, InstancePath->Length);

    Entry->InstancePath.Buffer = Buffer;
    Entry->InstancePath.Length = InstancePath->Length;
    Entry->InstancePath.MaximumLength =
        InstancePath->Length + sizeof(WCHAR);

    return Entry;
}

VOID
PiFreeGenericTableEntry(
    _In_ PIOP_DEVICE_REFERENCE Entry)
{
    PAGED_CODE();

    if (Entry->InstancePath.Buffer != NULL)
    {
        ExFreePoolWithTag(Entry->InstancePath.Buffer, TAG_IO_DEVNODE);
    }

    ExFreePoolWithTag(Entry, TAG_IO_DEVNODE);
}

PDEVICE_NODE
FASTCALL
IopGetDeviceNode(
    IN PDEVICE_OBJECT DeviceObject)
{
    if (DeviceObject == NULL) return NULL;
    if (DeviceObject->DeviceObjectExtension == NULL) return NULL;

    return IoGetDevObjExtension(DeviceObject)->DeviceNode;
}

PDEVICE_NODE
PipAllocateDeviceNode(
    IN PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDEVICE_NODE DeviceNode;

    PAGED_CODE();

    DeviceNode = ExAllocatePoolZero(NonPagedPool,
                                    sizeof(DEVICE_NODE),
                                    TAG_IO_DEVNODE);
    if (DeviceNode == NULL) return NULL;

    if (PhysicalDeviceObject != NULL)
    {
        if (IoGetDevObjExtension(PhysicalDeviceObject)->DeviceNode != NULL)
        {
            ExFreePoolWithTag(DeviceNode, TAG_IO_DEVNODE);
            return NULL;
        }

        DeviceNode->PhysicalDeviceObject = PhysicalDeviceObject;
        IoGetDevObjExtension(PhysicalDeviceObject)->DeviceNode = DeviceNode;

        ObReferenceObject(PhysicalDeviceObject);
    }

    DeviceNode->InterfaceType = InterfaceTypeUndefined;
    DeviceNode->ChildInterfaceType = InterfaceTypeUndefined;
    DeviceNode->ChildBusTypeIndex = (USHORT)-1;
    DeviceNode->RemovalPolicy = RemovalPolicyExpectNoRemoval;
    DeviceNode->HardwareRemovalPolicy = RemovalPolicyExpectNoRemoval;
    DeviceNode->State = DeviceNodeUninitialized;
    DeviceNode->PreviousState = DeviceNodeUnspecified;
    DeviceNode->CompletionStatus = STATUS_SUCCESS;

    InitializeListHead(&DeviceNode->DeviceArbiterList);
    InitializeListHead(&DeviceNode->DeviceTranslatorList);
    InitializeListHead(&DeviceNode->TargetDeviceNotify);
    InitializeListHead(&DeviceNode->DockInfo.ListEntry);
    InitializeListHead(&DeviceNode->PendedSetInterfaceState);
    InitializeListHead(&DeviceNode->LegacyBusListEntry);

    InterlockedIncrement((PLONG)&IopNumberDeviceNodes);

    return DeviceNode;
}

VOID
PiInsertDevNode(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PDEVICE_NODE ParentNode)
{
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(DeviceNode->Parent == NULL);
    ASSERT(!ExIsResourceAcquiredSharedLite(&IopDeviceTreeResource));

    /* The tree's walkers hold its resource: a node joins the tree only while none of them runs */
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&IopDeviceTreeResource, TRUE);
    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    DeviceNode->Parent = ParentNode;
    DeviceNode->Level = ParentNode->Level + 1;
    DeviceNode->Sibling = NULL;

    if (ParentNode->LastChild == NULL)
    {
        ParentNode->Child = DeviceNode;
    }
    else
    {
        ParentNode->LastChild->Sibling = DeviceNode;
    }

    ParentNode->LastChild = DeviceNode;

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
    ExReleaseResourceLite(&IopDeviceTreeResource);
    KeLeaveCriticalRegion();
}

VOID
PiUnlinkDevNode(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_NODE Parent = DeviceNode->Parent;
    PDEVICE_NODE Previous = NULL;
    PDEVICE_NODE Current;
    KIRQL OldIrql;

    if (Parent == NULL) return;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    Current = Parent->Child;
    while (Current != NULL && Current != DeviceNode)
    {
        Previous = Current;
        Current = Current->Sibling;
    }

    if (Current == DeviceNode)
    {
        if (Previous == NULL)
        {
            Parent->Child = DeviceNode->Sibling;
        }
        else
        {
            Previous->Sibling = DeviceNode->Sibling;
        }

        if (Parent->LastChild == DeviceNode) Parent->LastChild = Previous;
    }

    DeviceNode->PreviousParent = Parent;
    DeviceNode->Parent = NULL;
    DeviceNode->Sibling = NULL;

    Parent->DeletedChildren++;

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

NTSTATUS
IopFreeDeviceNode(
    IN PDEVICE_NODE DeviceNode)
{
    PAGED_CODE();

    if (DeviceNode == NULL) return STATUS_INVALID_PARAMETER;
    if (DeviceNode->Child != NULL) return STATUS_DEVICE_BUSY;

    PiUnlinkDevNode(DeviceNode);

    if (DeviceNode->PhysicalDeviceObject != NULL)
        PipDeleteDeviceDependencies(DeviceNode->PhysicalDeviceObject);

    if (DeviceNode->ResourceList != NULL)
    {
        ExFreePool(DeviceNode->ResourceList);
        DeviceNode->ResourceList = NULL;
    }

    if (DeviceNode->ResourceListTranslated != NULL)
    {
        ExFreePool(DeviceNode->ResourceListTranslated);
        DeviceNode->ResourceListTranslated = NULL;
    }

    if (DeviceNode->ResourceRequirements != NULL)
    {
        ExFreePool(DeviceNode->ResourceRequirements);
        DeviceNode->ResourceRequirements = NULL;
    }

    if (DeviceNode->BootResources != NULL)
    {
        ExFreePool(DeviceNode->BootResources);
        DeviceNode->BootResources = NULL;
    }

    if (DeviceNode->BootResourcesTranslated != NULL)
    {
        ExFreePool(DeviceNode->BootResourcesTranslated);
        DeviceNode->BootResourcesTranslated = NULL;
    }

    if (DeviceNode->InstancePath.Buffer != NULL)
    {
        ExFreePool(DeviceNode->InstancePath.Buffer);
        RtlInitEmptyUnicodeString(&DeviceNode->InstancePath, NULL, 0);
    }

    if (DeviceNode->ServiceName.Buffer != NULL)
    {
        ExFreePool(DeviceNode->ServiceName.Buffer);
        RtlInitEmptyUnicodeString(&DeviceNode->ServiceName, NULL, 0);
    }

    if (DeviceNode->DockInfo.SerialNumber != NULL)
    {
        ExFreePool(DeviceNode->DockInfo.SerialNumber);
        DeviceNode->DockInfo.SerialNumber = NULL;
    }

    IopResDbRelease(DeviceNode);

    if (DeviceNode->PhysicalDeviceObject != NULL)
    {
        IoGetDevObjExtension(DeviceNode->PhysicalDeviceObject)->DeviceNode =
            NULL;
        if (DeviceNode->State != DeviceNodeDeleted)
        {
            ObDereferenceObject(DeviceNode->PhysicalDeviceObject);
        }
        DeviceNode->PhysicalDeviceObject = NULL;
    }

    InterlockedDecrement((PLONG)&IopNumberDeviceNodes);

    ExFreePoolWithTag(DeviceNode, TAG_IO_DEVNODE);

    return STATUS_SUCCESS;
}

static
VOID
PiClearSafeRemovalRequired(
    _In_ PDEVICE_NODE DeviceNode)
{
    DEVPROP_BOOLEAN Required = DEVPROP_FALSE;
    HANDLE InstanceKey;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeRemoved);

    if (DeviceNode->PhysicalDeviceObject == NULL) return;

    Status = PnpDeviceObjectToDeviceInstance(DeviceNode->PhysicalDeviceObject, &InstanceKey, KEY_ALL_ACCESS);
    if (!NT_SUCCESS(Status)) return;

    PiSetInstanceProperty(InstanceKey, &DEVPKEY_Device_SafeRemovalRequired, DEVPROP_TYPE_BOOLEAN, sizeof(Required), &Required);
    ZwClose(InstanceKey);
}

static
VOID
PiUpdateServiceEnumEntry(
    _In_ PCUNICODE_STRING ServiceName,
    _In_ PCUNICODE_STRING InstancePath,
    _In_ BOOLEAN Add)
{
    static const WCHAR ServicesPath[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";
    UNICODE_STRING KeyName, ValueName, CountName, NextName;
    PKEY_VALUE_FULL_INFORMATION Information;
    WCHAR IndexBuffer[12], NextBuffer[12];
    ULONG Count = 0, Index, Found, Hash = 0, i;
    HANDLE EnumKey;
    NTSTATUS Status;
    PKMUTEX Lock;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT((ServiceName->Length % sizeof(WCHAR)) == 0);
    ASSERT((InstancePath->Length % sizeof(WCHAR)) == 0);

    if (ServiceName->Length == 0 || ServiceName->Length > PI_MAX_SERVICE_NAME * sizeof(WCHAR) || InstancePath->Length == 0) return;

    KeyName.MaximumLength = (USHORT)(sizeof(ServicesPath) + ServiceName->Length + sizeof(L"\\Enum"));
    KeyName.Length = 0;
    KeyName.Buffer = ExAllocatePoolWithTag(PagedPool, KeyName.MaximumLength, TAG_IO);
    if (KeyName.Buffer == NULL) return;
    RtlAppendUnicodeToString(&KeyName, ServicesPath);
    RtlAppendUnicodeStringToString(&KeyName, ServiceName);
    RtlAppendUnicodeToString(&KeyName, L"\\Enum");

    for (i = 0; i < ServiceName->Length / sizeof(WCHAR); i++)
        Hash = Hash * 31 + RtlUpcaseUnicodeChar(ServiceName->Buffer[i]);
    Lock = &IopServiceEnumLocks[Hash % IOP_SERVICE_ENUM_LOCK_COUNT];
    KeWaitForSingleObject(Lock, Executive, KernelMode, FALSE, NULL);

    Status = Add ? IopCreateRegistryKeyEx(&EnumKey, NULL, &KeyName, KEY_ALL_ACCESS, REG_OPTION_VOLATILE, NULL)
                 : IopOpenRegistryKeyEx(&EnumKey, NULL, &KeyName, KEY_ALL_ACCESS);
    ExFreePoolWithTag(KeyName.Buffer, TAG_IO);
    if (!NT_SUCCESS(Status))
    {
        KeReleaseMutex(Lock, FALSE);
        return;
    }

    if (NT_SUCCESS(IopGetRegistryValue(EnumKey, L"Count", &Information)))
    {
        if (Information->Type == REG_DWORD && Information->DataLength == sizeof(ULONG))
            Count = *(PULONG)((PUCHAR)Information + Information->DataOffset);
        ExFreePool(Information);
    }

    Found = MAXULONG;
    for (Index = 0; Index < Count && Found == MAXULONG; Index++)
    {
        RtlStringCbPrintfW(IndexBuffer, sizeof(IndexBuffer), L"%lu", Index);
        if (!NT_SUCCESS(IopGetRegistryValue(EnumKey, IndexBuffer, &Information))) continue;
        if (Information->Type == REG_SZ)
        {
            UNICODE_STRING Listed;

            Listed.Buffer = (PWCHAR)((PUCHAR)Information + Information->DataOffset);
            Listed.Length = (USHORT)Information->DataLength;
            while (Listed.Length >= sizeof(WCHAR) && Listed.Buffer[Listed.Length / sizeof(WCHAR) - 1] == UNICODE_NULL)
                Listed.Length -= sizeof(WCHAR);
            Listed.MaximumLength = Listed.Length;
            if (RtlEqualUnicodeString(&Listed, InstancePath, TRUE)) Found = Index;
        }
        ExFreePool(Information);
    }

    RtlInitUnicodeString(&CountName, L"Count");
    RtlInitUnicodeString(&NextName, L"NextInstance");

    if (Add && Found == MAXULONG)
    {
        RtlStringCbPrintfW(IndexBuffer, sizeof(IndexBuffer), L"%lu", Count);
        RtlInitUnicodeString(&ValueName, IndexBuffer);
        Status = ZwSetValueKey(EnumKey, &ValueName, 0, REG_SZ, InstancePath->Buffer,
                               InstancePath->Length + sizeof(WCHAR));
        if (NT_SUCCESS(Status))
        {
            Count++;
            ZwSetValueKey(EnumKey, &CountName, 0, REG_DWORD, &Count, sizeof(Count));
            ZwSetValueKey(EnumKey, &NextName, 0, REG_DWORD, &Count, sizeof(Count));
        }
    }
    else if (!Add && Found != MAXULONG)
    {
        ASSERT(Found < Count);
        for (Index = Found + 1; Index < Count; Index++)
        {
            RtlStringCbPrintfW(IndexBuffer, sizeof(IndexBuffer), L"%lu", Index);
            if (!NT_SUCCESS(IopGetRegistryValue(EnumKey, IndexBuffer, &Information))) continue;
            RtlStringCbPrintfW(NextBuffer, sizeof(NextBuffer), L"%lu", Index - 1);
            RtlInitUnicodeString(&ValueName, NextBuffer);
            ZwSetValueKey(EnumKey, &ValueName, 0, Information->Type,
                          (PUCHAR)Information + Information->DataOffset, Information->DataLength);
            ExFreePool(Information);
        }
        RtlStringCbPrintfW(IndexBuffer, sizeof(IndexBuffer), L"%lu", Count - 1);
        RtlInitUnicodeString(&ValueName, IndexBuffer);
        ZwDeleteValueKey(EnumKey, &ValueName);
        Count--;
        ZwSetValueKey(EnumKey, &CountName, 0, REG_DWORD, &Count, sizeof(Count));
        ZwSetValueKey(EnumKey, &NextName, 0, REG_DWORD, &Count, sizeof(Count));
    }

    ZwClose(EnumKey);
    KeReleaseMutex(Lock, FALSE);
}

static
VOID
PiUpdateFilterEnum(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ PCUNICODE_STRING InstancePath,
    _In_ BOOLEAN Add)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    PUNICODE_STRING Filters = NULL;
    ULONG FilterCount = 0, Index;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopGetRegistryValue(Key, (PWSTR)ValueName, &Information);
    if (!NT_SUCCESS(Status)) return;

    Status = PnpRegMultiSzToUnicodeStrings(Information, &Filters, &FilterCount);
    ExFreePool(Information);
    if (!NT_SUCCESS(Status)) return;

    for (Index = 0; Index < FilterCount; Index++)
        PiUpdateServiceEnumEntry(&Filters[Index], InstancePath, Add);

    PnpFreeUnicodeStringList(Filters, FilterCount);
}

/* A device is listed below every driver of its stack, the filters as well as the function driver */
VOID
NTAPI
PiUpdateServiceEnum(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Add)
{
    HANDLE InstanceKey, ClassKey;

    PAGED_CODE();
    ASSERT(DeviceNode != NULL);

    PiUpdateServiceEnumEntry(&DeviceNode->ServiceName, &DeviceNode->InstancePath, Add);

    if (DeviceNode->PhysicalDeviceObject == NULL) return;
    if (!NT_SUCCESS(PnpDeviceObjectToDeviceInstance(DeviceNode->PhysicalDeviceObject, &InstanceKey, KEY_READ))) return;

    PiUpdateFilterEnum(InstanceKey, L"LowerFilters", &DeviceNode->InstancePath, Add);
    PiUpdateFilterEnum(InstanceKey, L"UpperFilters", &DeviceNode->InstancePath, Add);

    ClassKey = PiOpenDeviceClassKey(InstanceKey);
    if (ClassKey != NULL)
    {
        PiUpdateFilterEnum(ClassKey, L"LowerFilters", &DeviceNode->InstancePath, Add);
        PiUpdateFilterEnum(ClassKey, L"UpperFilters", &DeviceNode->InstancePath, Add);
        ZwClose(ClassKey);
    }
    ZwClose(InstanceKey);
}

PNP_DEVNODE_STATE
PiSetDevNodeState(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PNP_DEVNODE_STATE NewState)
{
    PNP_DEVNODE_STATE Previous;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    Previous = DeviceNode->State;

    if (NewState != Previous)
    {
        DeviceNode->StateHistory[DeviceNode->StateHistoryEntry] = Previous;
        DeviceNode->StateHistoryEntry =
            (DeviceNode->StateHistoryEntry + 1) % DEVNODE_HISTORY_SIZE;

        DeviceNode->PreviousState = Previous;
        DeviceNode->State = NewState;

        /* The stack that asked for it is gone, the next one is asked when it starts */
        if (NewState == DeviceNodeRemoved) IopDeviceNodeClearUserFlag(DeviceNode, DNUF_NOT_DISABLEABLE);
    }

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    if (NewState == DeviceNodeRemoved && Previous != DeviceNodeRemoved)
    {
        PiUpdateServiceEnum(DeviceNode, FALSE);
        PiClearSafeRemovalRequired(DeviceNode);
    }

    DPRINT("PnP: %wZ moved from %s to %s\n",
           &DeviceNode->InstancePath,
           PipGetDeviceNodeStateName(Previous),
           PipGetDeviceNodeStateName(NewState));

    return Previous;
}

VOID
PiSetDevNodeProblem(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ UINT32 Problem)
{
    PiSetDevNodeProblemStatus(DeviceNode, Problem, STATUS_SUCCESS);
}

VOID
PiSetDevNodeProblemStatus(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ UINT32 Problem,
    _In_ NTSTATUS Status)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    ASSERT(Status == STATUS_SUCCESS || !NT_SUCCESS(Status));
    InterlockedOr((PLONG)&DeviceNode->Flags, DNF_HAS_PROBLEM);
    DeviceNode->Problem = Problem;
    DeviceNode->ProblemStatus = Status;

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

VOID
PiClearDevNodeProblem(
    _In_ PDEVICE_NODE DeviceNode)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    InterlockedAnd((PLONG)&DeviceNode->Flags, ~DNF_HAS_PROBLEM);
    DeviceNode->Problem = 0;
    DeviceNode->ProblemStatus = STATUS_SUCCESS;

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

VOID
PiSetDevNodeFlag(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ ULONG Flags)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    InterlockedOr((PLONG)&DeviceNode->Flags, Flags);
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

VOID
PiClearDevNodeFlag(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ ULONG Flags)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    InterlockedAnd((PLONG)&DeviceNode->Flags, ~Flags);
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

VOID
PiSetDevNodeText(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey)
{
    UNICODE_STRING ValueName;
    PWSTR DeviceText = NULL;
    ULONG TextSize, ResultLength;
    NTSTATUS Status;

    PAGED_CODE();

    Status = PiIrpQueryDeviceText(DeviceNode,
                                  PsDefaultSystemLocaleId,
                                  DeviceTextDescription,
                                  &DeviceText);
    if (NT_SUCCESS(Status) && DeviceText != NULL)
    {
        TextSize = (ULONG)((wcslen(DeviceText) + 1) * sizeof(WCHAR));
        PiSetInstanceProperty(InstanceKey,
                              &DEVPKEY_Device_BusReportedDeviceDesc,
                              DEVPROP_TYPE_STRING,
                              TextSize,
                              DeviceText);

        RtlInitUnicodeString(&ValueName, L"DeviceDesc");
        if (ZwQueryValueKey(InstanceKey,
                            &ValueName,
                            KeyValuePartialInformation,
                            NULL,
                            0,
                            &ResultLength) == STATUS_OBJECT_NAME_NOT_FOUND)
        {
            ZwSetValueKey(InstanceKey,
                          &ValueName,
                          0,
                          REG_SZ,
                          DeviceText,
                          TextSize);
        }

        ExFreePool(DeviceText);
        DeviceText = NULL;
    }

    Status = PiIrpQueryDeviceText(DeviceNode,
                                  PsDefaultSystemLocaleId,
                                  DeviceTextLocationInformation,
                                  &DeviceText);
    if (NT_SUCCESS(Status) && DeviceText != NULL)
    {
        RtlInitUnicodeString(&ValueName, L"LocationInformation");

        ZwSetValueKey(InstanceKey,
                      &ValueName,
                      0,
                      REG_SZ,
                      DeviceText,
                      (ULONG)((wcslen(DeviceText) + 1) * sizeof(WCHAR)));

        ExFreePool(DeviceText);
    }
}

/* Whatever device of a stack was closed, the device node hangs off the bottom of the stack */
VOID
NTAPI
PiDeviceObjectClosed(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDEVICE_OBJECT PhysicalDeviceObject = DeviceObject;
    PDEVICE_NODE DeviceNode;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    while (IoGetDevObjExtension(PhysicalDeviceObject)->AttachedTo != NULL)
    {
        PhysicalDeviceObject = IoGetDevObjExtension(PhysicalDeviceObject)->AttachedTo;
    }
    ObReferenceObject(PhysicalDeviceObject);

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    DeviceNode = IoGetDevObjExtension(PhysicalDeviceObject)->DeviceNode;

    if (DeviceNode != NULL &&
        (DeviceNode->State == DeviceNodeRemovePendingCloses ||
         DeviceNode->State == DeviceNodeDeletePendingCloses))
    {
        PiQueueDeviceAction(PhysicalDeviceObject,
                            PiActionCloseRemovedDevice,
                            NULL,
                            NULL);
    }

    ObDereferenceObject(PhysicalDeviceObject);
}

static
NTSTATUS
IopWalkDeviceTree(
    PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    PDEVICE_NODE Node;
    NTSTATUS Status;

    Node = Context->FirstDeviceNode;
    if (Node == NULL) return STATUS_SUCCESS;

    while (TRUE)
    {
        Context->DeviceNode = Node;

        Status = Context->Action(Node, Context->Context);
        if (Status == STATUS_UNSUCCESSFUL) return STATUS_SUCCESS;
        if (!NT_SUCCESS(Status)) return Status;

        if (Node->Child != NULL)
        {
            Node = Node->Child;
            continue;
        }

        while (Node != Context->FirstDeviceNode && Node->Sibling == NULL)
        {
            Node = Node->Parent;
            if (Node == NULL) return STATUS_SUCCESS;
        }

        if (Node == Context->FirstDeviceNode) return STATUS_SUCCESS;

        Node = Node->Sibling;
    }
}

NTSTATUS
IopTraverseDeviceTree(
    PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    NTSTATUS Status;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&IopDeviceTreeResource, TRUE);
    Status = IopWalkDeviceTree(Context);
    ExReleaseResourceLite(&IopDeviceTreeResource);
    KeLeaveCriticalRegion();

    return Status;
}

typedef struct _IOP_FIND_INSTANCE_CONTEXT
{
    PUNICODE_STRING InstancePath;
    PDEVICE_OBJECT DeviceObject;
} IOP_FIND_INSTANCE_CONTEXT, *PIOP_FIND_INSTANCE_CONTEXT;

NTSTATUS
IopFindDeviceInstanceTraverse(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PIOP_FIND_INSTANCE_CONTEXT Find = Context;

    if (DeviceNode->InstancePath.Length == 0) return STATUS_SUCCESS;
    if ((DeviceNode->Flags & DNF_DEVICE_GONE) && DeviceNode->State == DeviceNodeRemoved) return STATUS_SUCCESS;

    if (PiCompareInstancePath(&DeviceNode->InstancePath,
                              Find->InstancePath) != 0)
    {
        return STATUS_SUCCESS;
    }

    Find->DeviceObject = DeviceNode->PhysicalDeviceObject;
    ObReferenceObject(Find->DeviceObject);

    return STATUS_UNSUCCESSFUL;
}

PDEVICE_OBJECT
IopGetDeviceObjectFromDeviceInstance(
    _In_ PUNICODE_STRING DeviceInstance)
{
    DEVICETREE_TRAVERSE_CONTEXT Context;
    IOP_FIND_INSTANCE_CONTEXT Find;

    PAGED_CODE();

    if (IopRootDeviceNode == NULL) return NULL;

    Find.InstancePath = DeviceInstance;
    Find.DeviceObject = NULL;

    IopInitDeviceTreeTraverseContext(&Context,
                                     IopRootDeviceNode,
                                     IopFindDeviceInstanceTraverse,
                                     &Find);

    IopTraverseDeviceTree(&Context);

    return Find.DeviceObject;
}

NTSTATUS
IopGetSystemPowerDeviceObject(
    IN PDEVICE_OBJECT *DeviceObject)
{
    *DeviceObject = NULL;

    if (IopRootDeviceNode == NULL) return STATUS_UNSUCCESSFUL;

    *DeviceObject = IopRootDeviceNode->PhysicalDeviceObject;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopGetRelatedTargetDevice(
    IN PFILE_OBJECT FileObject,
    OUT PDEVICE_NODE *DeviceNode)
{
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_RELATIONS Relations = NULL;
    IO_STACK_LOCATION Stack;
    PDEVICE_NODE Node;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    *DeviceNode = NULL;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    if (DeviceObject == NULL) return STATUS_NO_SUCH_DEVICE;

    Node = IopGetDeviceNode(IopGetLowestDevice(DeviceObject));
    if (Node == NULL)
    {
        /* A device outside a PnP stack names its PDO through TargetDeviceRelation (IoGetRelatedTargetDevice documentation) */
        RtlZeroMemory(&Stack, sizeof(Stack));
        Stack.MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        Stack.Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
        Status = IopSynchronousCall(DeviceObject, &Stack, (PVOID *)&Relations);
        if (!NT_SUCCESS(Status) || Relations == NULL) return STATUS_NO_SUCH_DEVICE;

        if (Relations->Count == 1) Node = IopGetDeviceNode(Relations->Objects[0]);
        for (Index = 0; Index < Relations->Count; Index++)
            ObDereferenceObject(Relations->Objects[Index]);
        ExFreePool(Relations);
        if (Node == NULL) return STATUS_NO_SUCH_DEVICE;
    }

    *DeviceNode = Node;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoGetRelatedTargetDevice(
    IN PFILE_OBJECT FileObject,
    OUT PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_NODE DeviceNode;
    NTSTATUS Status;

    PAGED_CODE();

    *DeviceObject = NULL;

    Status = IopGetRelatedTargetDevice(FileObject, &DeviceNode);
    if (!NT_SUCCESS(Status)) return Status;

    ObReferenceObject(DeviceNode->PhysicalDeviceObject);
    *DeviceObject = DeviceNode->PhysicalDeviceObject;

    return STATUS_SUCCESS;
}
