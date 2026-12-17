/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus of the software devices that exist once somebody opens them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <swenum.h>
#include <ntstrsafe.h>

#define KSP_BUS_TAG 'uBsK'

#define KSP_BUS_TYPE   'FBsK'
#define KSP_CHILD_TYPE 'CBsK'

/* The device id, the reference string and the interface id are the levels of the registry tree */
#define KSP_BUS_LEVELS 3

/* How long an open waits for the driver of its device */
#define KSP_CHILD_TIMEOUT (15LL * 10 * 1000 * 1000)

typedef struct _KSP_BUS
{
    ULONG Type;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT PhysicalDevice;
    PDEVICE_OBJECT LowerDevice;
    BOOLEAN Attached;
    BOOLEAN Started;
    BOOLEAN HasClass;
    GUID Class;
    UNICODE_STRING Link;

    /*
     * Changes comes before Mutex and is held while interfaces come, go, or change their state, which calls out to whoever
     * is notified of it. Mutex protects the lists and is never held then, because the one who is notified may open a device.
     */
    KMUTEX Changes;
    FAST_MUTEX Mutex;
    LIST_ENTRY Interfaces;
    LIST_ENTRY Children;
    UNICODE_STRING Identifier;
    UNICODE_STRING DevicesPath;

    /* Runs while a child has a deadline; Idle is set when nothing of it is under way */
    BOOLEAN Armed;
    KTIMER Timer;
    KDPC TimerDpc;
    PIO_WORKITEM WorkItem;
    KEVENT Idle;
} KSP_BUS, *PKSP_BUS;

/* The reference is the device id and the reference string with an ampersand between them */
typedef struct _KSP_BUS_INTERFACE
{
    LIST_ENTRY ListEntry;
    GUID Class;
    UNICODE_STRING Reference;
    USHORT DeviceIdLength;
    UNICODE_STRING Link;
    BOOLEAN Enabled;
    BOOLEAN Expired;
} KSP_BUS_INTERFACE, *PKSP_BUS_INTERFACE;

typedef struct _KSP_BUS_CHILD
{
    ULONG Type;
    PKSP_BUS Bus;
    LIST_ENTRY ListEntry;
    PDEVICE_OBJECT DeviceObject;
    ULONG Number;
    UNICODE_STRING Reference;
    USHORT DeviceIdLength;
    LONG References;
    BOOLEAN Started;
    BOOLEAN Ready;
    BOOLEAN Missing;
    BOOLEAN Expired;
    BOOLEAN Reported; /* The plug and play manager knows the device and will remove it */
    ULONGLONG Deadline; /* Until when the device has to be there, or 0 */
    KSPIN_LOCK CreatesLock;
    LIST_ENTRY Creates;
} KSP_BUS_CHILD, *PKSP_BUS_CHILD;

static LONG KspLastChild;

static
VOID
KspAcquireBus(
    _Inout_ PKSP_BUS Bus)
{
    KeEnterCriticalRegion();
    ExAcquireFastMutexUnsafe(&Bus->Mutex);
}

static
VOID
KspReleaseBus(
    _Inout_ PKSP_BUS Bus)
{
    ExReleaseFastMutexUnsafe(&Bus->Mutex);
    KeLeaveCriticalRegion();
}

static
VOID
KspBeginBusChange(
    _Inout_ PKSP_BUS Bus)
{
    PAGED_CODE();
    KeWaitForSingleObject(&Bus->Changes, Executive, KernelMode, FALSE, NULL);
}

static
VOID
KspEndBusChange(
    _Inout_ PKSP_BUS Bus)
{
    KeReleaseMutex(&Bus->Changes, FALSE);
}

/* The device extension of a bus and of its children begins with a pointer to what is kept here */
static
PVOID
KspBusObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Type)
{
    PULONG Object;

    if (DeviceObject->DeviceExtension == NULL)
        return NULL;
    Object = *(PULONG *)DeviceObject->DeviceExtension;
    return Object != NULL && *Object == Type ? Object : NULL;
}

/* Allocates a string together with its terminator */
static
NTSTATUS
KspFormatString(
    _Out_ PUNICODE_STRING String,
    _In_z_ PCWSTR First,
    _In_ WCHAR Separator,
    _In_ PCUNICODE_STRING Second)
{
    SIZE_T Length = (wcslen(First) + 1) * sizeof(WCHAR) + Second->Length;

    RtlZeroMemory(String, sizeof(*String));
    if (Length > MAXUSHORT - sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;
    String->Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), KSP_BUS_TAG);
    if (String->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    String->MaximumLength = (USHORT)(Length + sizeof(WCHAR));
    RtlAppendUnicodeToString(String, First);
    String->Buffer[String->Length / sizeof(WCHAR)] = Separator;
    String->Length += sizeof(WCHAR);
    RtlAppendUnicodeStringToString(String, Second);
    String->Buffer[String->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

static
VOID
KspFreeString(
    _Inout_ PUNICODE_STRING String)
{
    if (String->Buffer != NULL)
        ExFreePoolWithTag(String->Buffer, KSP_BUS_TAG);
    RtlZeroMemory(String, sizeof(*String));
}

static
VOID
KspFreeBusInterface(
    _In_ PKSP_BUS_INTERFACE Interface)
{
    if (Interface->Link.Buffer != NULL)
    {
        (VOID)IoSetDeviceInterfaceState(&Interface->Link, FALSE);
        RtlFreeUnicodeString(&Interface->Link);
    }
    KspFreeString(&Interface->Reference);
    ExFreePoolWithTag(Interface, KSP_BUS_TAG);
}

static
PKSP_BUS_INTERFACE
KspFindBusInterface(
    _In_ PKSP_BUS Bus,
    _In_opt_ const GUID *Class,
    _In_ PCUNICODE_STRING Reference)
{
    PKSP_BUS_INTERFACE Interface;
    PLIST_ENTRY Current;

    for (Current = Bus->Interfaces.Flink; Current != &Bus->Interfaces; Current = Current->Flink)
    {
        Interface = CONTAINING_RECORD(Current, KSP_BUS_INTERFACE, ListEntry);
        if ((Class == NULL || IsEqualGUID(Class, &Interface->Class)) && RtlEqualUnicodeString(&Interface->Reference, Reference, TRUE))
            return Interface;
    }
    return NULL;
}

/* Called during a change of the bus */
static
NTSTATUS
KspAddBusInterface(
    _Inout_ PKSP_BUS Bus,
    _In_reads_(KSP_BUS_LEVELS) const UNICODE_STRING *Names)
{
    PKSP_BUS_INTERFACE Interface;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    ASSERT(KeReadStateMutex(&Bus->Changes) <= 0);
    Interface = ExAllocatePoolWithTag(PagedPool, sizeof(*Interface), KSP_BUS_TAG);
    if (Interface == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Interface, sizeof(*Interface));
    Interface->DeviceIdLength = Names[0].Length;
    Status = RtlGUIDFromString((PUNICODE_STRING)&Names[2], &Interface->Class);
    if (NT_SUCCESS(Status))
        Status = KspFormatString(&Interface->Reference, Names[0].Buffer, L'&', &Names[1]);
    if (NT_SUCCESS(Status))
    {
        KspAcquireBus(Bus);
        Found = KspFindBusInterface(Bus, &Interface->Class, &Interface->Reference) != NULL;
        KspReleaseBus(Bus);
        if (!Found)
            Status = IoRegisterDeviceInterface(Bus->PhysicalDevice, &Interface->Class, &Interface->Reference, &Interface->Link);
    }
    if (Found || !NT_SUCCESS(Status))
    {
        KspFreeBusInterface(Interface);
        return Status;
    }

    /* Whoever hears of it can open the device at once, so it is in the list before */
    Interface->Enabled = TRUE;
    KspAcquireBus(Bus);
    InsertTailList(&Bus->Interfaces, &Interface->ListEntry);
    KspReleaseBus(Bus);
    Status = IoSetDeviceInterfaceState(&Interface->Link, TRUE);
    if (!NT_SUCCESS(Status))
    {
        KspAcquireBus(Bus);
        RemoveEntryList(&Interface->ListEntry);
        KspReleaseBus(Bus);
        KspFreeBusInterface(Interface);
    }
    return Status;
}

static
NTSTATUS
KspOpenBusKey(
    _In_opt_ HANDLE Parent,
    _In_ PCUNICODE_STRING Name,
    _In_ BOOLEAN Create,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;

    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    if (Create)
        return ZwCreateKey(Key, KEY_READ | KEY_WRITE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    return ZwOpenKey(Key, KEY_READ | DELETE, &Attributes);
}

/* A key that cannot be used is passed over, the others still count */
static
VOID
KspScanBusKey(
    _Inout_ PKSP_BUS Bus,
    _In_ HANDLE Key,
    _Inout_updates_(KSP_BUS_LEVELS) PUNICODE_STRING Names,
    _In_ ULONG Level)
{
    PKEY_BASIC_INFORMATION Information;
    NTSTATUS Status;
    HANDLE Child;
    ULONG Length, Returned, i;

    Length = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + (MAX_PATH + 1) * sizeof(WCHAR);
    Information = ExAllocatePoolWithTag(PagedPool, Length, KSP_BUS_TAG);
    if (Information == NULL)
        return;
    for (i = 0; ; i++)
    {
        Status = ZwEnumerateKey(Key, i, KeyBasicInformation, Information, Length - sizeof(WCHAR), &Returned);
        if (Status == STATUS_BUFFER_OVERFLOW)
            continue;
        if (!NT_SUCCESS(Status))
            break;
        Information->Name[Information->NameLength / sizeof(WCHAR)] = UNICODE_NULL;
        RtlInitUnicodeString(&Names[Level], Information->Name);
        if (Level == KSP_BUS_LEVELS - 1)
        {
            KspAddBusInterface(Bus, Names);
            continue;
        }
        Status = KspOpenBusKey(Key, &Names[Level], FALSE, &Child);
        if (!NT_SUCCESS(Status))
            continue;
        KspScanBusKey(Bus, Child, Names, Level + 1);
        ZwClose(Child);
    }
    ExFreePoolWithTag(Information, KSP_BUS_TAG);
}

static
VOID
KspStartBus(
    _Inout_ PKSP_BUS Bus)
{
    UNICODE_STRING Names[KSP_BUS_LEVELS];
    HANDLE Key;

    PAGED_CODE();
    KspBeginBusChange(Bus);
    if (!Bus->Started)
    {
        Bus->Started = TRUE;
        if (Bus->HasClass && NT_SUCCESS(IoRegisterDeviceInterface(Bus->PhysicalDevice, &Bus->Class, NULL, &Bus->Link)))
            (VOID)IoSetDeviceInterfaceState(&Bus->Link, TRUE);
        if (Bus->DevicesPath.Buffer != NULL && NT_SUCCESS(KspOpenBusKey(NULL, &Bus->DevicesPath, FALSE, &Key)))
        {
            KspScanBusKey(Bus, Key, Names, 0);
            ZwClose(Key);
        }
    }
    KspEndBusChange(Bus);
}

/* The open goes on to the device object of the child, which knows its filter by the reference string */
static
VOID
KspRedirectCreate(
    _In_ PKSP_BUS_CHILD Child,
    _In_ PIRP Irp)
{
    PUNICODE_STRING Name = &IoGetCurrentIrpStackLocation(Irp)->FileObject->FileName;
    ULONG Skip = Child->DeviceIdLength / sizeof(WCHAR) + 1;
    SIZE_T Size = sizeof(L"\\Device\\KSENUM#00000000\\") + Child->Reference.Length;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    PWSTR Buffer;

    Buffer = ExAllocatePoolWithTag(PagedPool, Size, KSP_BUS_TAG);
    if (Buffer != NULL)
        Status = RtlStringCbPrintfW(Buffer, Size, L"\\Device\\KSENUM#%08x\\%s", Child->Number, Child->Reference.Buffer + Skip);
    if (!NT_SUCCESS(Status))
    {
        if (Buffer != NULL)
            ExFreePoolWithTag(Buffer, KSP_BUS_TAG);
        KspCompleteIrp(Irp, Status);
        return;
    }
    ExFreePool(Name->Buffer);
    RtlInitUnicodeString(Name, Buffer);
    Name->MaximumLength = (USHORT)Size;
    Irp->IoStatus.Information = IO_REPARSE;
    KspCompleteIrp(Irp, STATUS_REPARSE);
}

static
VOID
KspEndCreates(
    _In_ PKSP_BUS_CHILD Child,
    _In_ NTSTATUS Status)
{
    PIRP Irp;

    for (;;)
    {
        Irp = KsRemoveIrpFromCancelableQueue(&Child->Creates, &Child->CreatesLock, KsListEntryHead, KsAcquireAndRemove);
        if (Irp == NULL)
            break;
        if (NT_SUCCESS(Status))
            KspRedirectCreate(Child, Irp);
        else
            KspCompleteIrp(Irp, Status);
    }
}

static
VOID
KspFreeChild(
    _In_ PKSP_BUS_CHILD Child)
{
    ASSERT(IsListEmpty(&Child->Creates));
    RemoveEntryList(&Child->ListEntry);
    if (Child->DeviceObject != NULL)
    {
        *(PVOID *)Child->DeviceObject->DeviceExtension = NULL;
        IoDeleteDevice(Child->DeviceObject);
    }
    KspFreeString(&Child->Reference);
    Child->Type = 0;
    ExFreePoolWithTag(Child, KSP_BUS_TAG);
}

static
NTSTATUS
KspCreateChild(
    _Inout_ PKSP_BUS Bus,
    _In_ const KSP_BUS_INTERFACE *Interface,
    _Outptr_ PKSP_BUS_CHILD *NewChild)
{
    WCHAR Buffer[sizeof("\\Device\\KSENUM#00000000")];
    UNICODE_STRING Name;
    PKSP_BUS_CHILD Child;
    NTSTATUS Status;

    Child = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Child), KSP_BUS_TAG);
    if (Child == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Child, sizeof(*Child));
    Child->Type = KSP_CHILD_TYPE;
    Child->Bus = Bus;
    Child->Number = InterlockedIncrement(&KspLastChild);
    Child->DeviceIdLength = Interface->DeviceIdLength;
    KeInitializeSpinLock(&Child->CreatesLock);
    InitializeListHead(&Child->Creates);
    InsertTailList(&Bus->Children, &Child->ListEntry);

    Child->Reference.Buffer = ExAllocatePoolWithTag(PagedPool, Interface->Reference.MaximumLength, KSP_BUS_TAG);
    Status = Child->Reference.Buffer != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Child->Reference.Buffer, Interface->Reference.Buffer, Interface->Reference.MaximumLength);
        Child->Reference.Length = Interface->Reference.Length;
        Child->Reference.MaximumLength = Interface->Reference.MaximumLength;
        Status = RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\Device\\KSENUM#%08x", Child->Number);
    }
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, Buffer);
        Status = IoCreateDevice(Bus->DeviceObject->DriverObject, sizeof(PVOID), &Name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE,
                                &Child->DeviceObject);
    }
    if (!NT_SUCCESS(Status))
    {
        KspFreeChild(Child);
        return Status;
    }
    *(PVOID *)Child->DeviceObject->DeviceExtension = Child;
    Child->DeviceObject->Flags |= DO_POWER_PAGABLE;
    Child->DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    *NewChild = Child;
    return STATUS_SUCCESS;
}

static
PKSP_BUS_CHILD
KspFindChild(
    _In_ PKSP_BUS Bus,
    _In_ PCUNICODE_STRING Reference)
{
    PKSP_BUS_CHILD Child;
    PLIST_ENTRY Current;

    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
    {
        Child = CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry);
        if (!Child->Missing && RtlEqualUnicodeString(&Child->Reference, Reference, TRUE))
            return Child;
    }
    return NULL;
}

/* Called with the mutex of the bus. The device is not there any more, nor is an open that waited for it */
static
VOID
KspLoseChild(
    _Inout_ PKSP_BUS_CHILD Child)
{
    ASSERT(!Child->Missing);
    Child->Missing = TRUE;
    Child->Deadline = 0;
    KspEndCreates(Child, STATUS_OBJECT_NAME_NOT_FOUND);
    if (!Child->Reported)
        KspFreeChild(Child);
}

/* Called with the mutex of the bus */
static
VOID
KspArmBus(
    _Inout_ PKSP_BUS Bus)
{
    ULONGLONG Now = KeQueryInterruptTime(), First = 0;
    LARGE_INTEGER Due;
    PKSP_BUS_CHILD Child;
    PLIST_ENTRY Current;

    if (Bus->Armed)
        return;
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
    {
        Child = CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry);
        if (Child->Deadline != 0 && (First == 0 || Child->Deadline < First))
            First = Child->Deadline;
    }
    if (First == 0)
        return;
    Bus->Armed = TRUE;
    KeClearEvent(&Bus->Idle);
    Due.QuadPart = First > Now ? -(LONGLONG)(First - Now) : -1;
    KeSetTimer(&Bus->Timer, Due, &Bus->TimerDpc);
}

/* Called with the mutex of the bus */
static
VOID
KspExpireInterfaces(
    _Inout_ PKSP_BUS Bus,
    _In_ PCUNICODE_STRING Reference)
{
    PKSP_BUS_INTERFACE Interface;
    PLIST_ENTRY Current;

    for (Current = Bus->Interfaces.Flink; Current != &Bus->Interfaces; Current = Current->Flink)
    {
        Interface = CONTAINING_RECORD(Current, KSP_BUS_INTERFACE, ListEntry);
        if (RtlEqualUnicodeString(&Interface->Reference, Reference, TRUE))
            Interface->Expired = TRUE;
    }
}

/* Called during a change of the bus. Whoever is notified may remove interfaces, so the list is looked at anew each time */
static
VOID
KspDisableExpired(
    _Inout_ PKSP_BUS Bus)
{
    PKSP_BUS_INTERFACE Interface;
    PLIST_ENTRY Current;

    PAGED_CODE();
    ASSERT(KeReadStateMutex(&Bus->Changes) <= 0);
    Current = Bus->Interfaces.Flink;
    while (Current != &Bus->Interfaces)
    {
        Interface = CONTAINING_RECORD(Current, KSP_BUS_INTERFACE, ListEntry);
        Current = Current->Flink;
        if (!Interface->Expired || !Interface->Enabled)
            continue;
        Interface->Enabled = FALSE;
        (VOID)IoSetDeviceInterfaceState(&Interface->Link, FALSE);
        Current = Bus->Interfaces.Flink;
    }
}

/* No driver has started these devices in time. Their interfaces stay off until they are removed and installed again */
static IO_WORKITEM_ROUTINE KspEndChildren;

static
VOID
NTAPI
KspEndChildren(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    BOOLEAN Changed = FALSE;
    PKSP_BUS_CHILD Child;
    PLIST_ENTRY Current, Next;
    PKSP_BUS Bus = Context;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    KspBeginBusChange(Bus);
    KspAcquireBus(Bus);
    ASSERT(Bus->Armed);
    Bus->Armed = FALSE;
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
    {
        Child = CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry);
        if (Child->Deadline == 0 || Child->Deadline > KeQueryInterruptTime())
            continue;
        ASSERT(!Child->Ready);
        Child->Deadline = 0;
        Child->Expired = TRUE;
        KspExpireInterfaces(Bus, &Child->Reference);
    }
    KspReleaseBus(Bus);
    KspDisableExpired(Bus);

    /* Only now, so that those who wait for an answer do not find the interface any more */
    KspAcquireBus(Bus);
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Next)
    {
        Next = Current->Flink;
        Child = CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry);
        if (!Child->Expired || Child->Missing)
            continue;
        KspLoseChild(Child);
        Changed = TRUE;
    }
    KspArmBus(Bus);
    if (Changed)
        IoInvalidateDeviceRelations(Bus->PhysicalDevice, BusRelations);
    if (!Bus->Armed)
        KeSetEvent(&Bus->Idle, IO_NO_INCREMENT, FALSE);
    KspReleaseBus(Bus);
    KspEndBusChange(Bus);
}

static KDEFERRED_ROUTINE KspBusTimer;

static
VOID
NTAPI
KspBusTimer(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    PKSP_BUS Bus = Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    IoQueueWorkItem(Bus->WorkItem, KspEndChildren, DelayedWorkQueue, Bus);
}

/* After this the timer does not touch the bus any more. The children have no deadline that could start it again */
static
VOID
KspDisarmBus(
    _Inout_ PKSP_BUS Bus)
{
    PLIST_ENTRY Current;

    PAGED_CODE();
    KspAcquireBus(Bus);
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
        CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry)->Deadline = 0;
    if (Bus->Armed && KeCancelTimer(&Bus->Timer))
    {
        Bus->Armed = FALSE;
        KeSetEvent(&Bus->Idle, IO_NO_INCREMENT, FALSE);
    }
    KspReleaseBus(Bus);

    /* The work item sets the event before it ends its change */
    KeWaitForSingleObject(&Bus->Idle, Executive, KernelMode, FALSE, NULL);
    KspBeginBusChange(Bus);
    ASSERT(!Bus->Armed);
    KspEndBusChange(Bus);
}

NTSTATUS
NTAPI
KsServiceBusEnumCreateRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNICODE_STRING Name = IoGetCurrentIrpStackLocation(Irp)->FileObject->FileName;
    PKSP_BUS Bus = KspBusObject(DeviceObject, KSP_BUS_TYPE);
    PKSP_BUS_INTERFACE Interface;
    BOOLEAN Created = FALSE;
    PKSP_BUS_CHILD Child;
    NTSTATUS Status;

    PAGED_CODE();
    if (Bus == NULL)
        return KspCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST);
    if (Name.Length >= sizeof(WCHAR) && Name.Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        Name.Buffer++;
        Name.Length -= sizeof(WCHAR);
    }
    if (Name.Length == 0)
        return KspCompleteIrp(Irp, STATUS_SUCCESS);

    KspAcquireBus(Bus);
    Interface = KspFindBusInterface(Bus, NULL, &Name);
    if (Interface == NULL || Interface->Expired)
    {
        KspReleaseBus(Bus);
        return KspCompleteIrp(Irp, STATUS_OBJECT_NAME_NOT_FOUND);
    }
    Child = KspFindChild(Bus, &Name);
    if (Child != NULL && Child->Ready)
    {
        KspRedirectCreate(Child, Irp);
        KspReleaseBus(Bus);
        return STATUS_REPARSE;
    }
    if (Child == NULL)
    {
        Status = KspCreateChild(Bus, Interface, &Child);
        if (!NT_SUCCESS(Status))
        {
            KspReleaseBus(Bus);
            return KspCompleteIrp(Irp, Status);
        }
        Created = TRUE;
    }

    /* Also a device that was there before can be without a driver now */
    ASSERT(!Child->Expired);
    if (Child->Deadline == 0)
    {
        Child->Deadline = KeQueryInterruptTime() + KSP_CHILD_TIMEOUT;
        KspArmBus(Bus);
    }

    IoMarkIrpPending(Irp);
    KsAddIrpToCancelableQueue(&Child->Creates, &Child->CreatesLock, Irp, KsListEntryTail, NULL);
    KspReleaseBus(Bus);
    if (Created)
        IoInvalidateDeviceRelations(Bus->PhysicalDevice, BusRelations);
    return STATUS_PENDING;
}

static
NTSTATUS
KspAddBusRelations(
    _Inout_ PKSP_BUS Bus,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Old = (PDEVICE_RELATIONS)Irp->IoStatus.Information, New;
    ULONG Count = Old != NULL && NT_SUCCESS(Irp->IoStatus.Status) ? Old->Count : 0, Kept = Count;
    PKSP_BUS_CHILD Child;
    PLIST_ENTRY Current;

    KspAcquireBus(Bus);
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
        Count++;
    New = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects) + max(Count, 1) * sizeof(New->Objects[0]), KSP_BUS_TAG);
    if (New == NULL)
    {
        KspReleaseBus(Bus);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    New->Count = Kept;
    if (Kept != 0)
        RtlCopyMemory(New->Objects, Old->Objects, Kept * sizeof(New->Objects[0]));
    for (Current = Bus->Children.Flink; Current != &Bus->Children; Current = Current->Flink)
    {
        Child = CONTAINING_RECORD(Current, KSP_BUS_CHILD, ListEntry);
        if (Child->Missing)
            continue;
        Child->Reported = TRUE;
        ObReferenceObject(Child->DeviceObject);
        New->Objects[New->Count++] = Child->DeviceObject;
    }
    KspReleaseBus(Bus);
    if (Old != NULL)
        ExFreePool(Old);
    Irp->IoStatus.Information = (ULONG_PTR)New;
    return STATUS_SUCCESS;
}

static
VOID
KspDisableBus(
    _Inout_ PKSP_BUS Bus)
{
    LIST_ENTRY Interfaces;

    KspBeginBusChange(Bus);
    InitializeListHead(&Interfaces);
    KspAcquireBus(Bus);
    while (!IsListEmpty(&Bus->Interfaces))
        InsertTailList(&Interfaces, RemoveHeadList(&Bus->Interfaces));
    KspReleaseBus(Bus);
    while (!IsListEmpty(&Interfaces))
        KspFreeBusInterface(CONTAINING_RECORD(RemoveHeadList(&Interfaces), KSP_BUS_INTERFACE, ListEntry));
    if (Bus->Link.Buffer != NULL)
    {
        (VOID)IoSetDeviceInterfaceState(&Bus->Link, FALSE);
        RtlFreeUnicodeString(&Bus->Link);
    }
    Bus->Started = FALSE;
    KspEndBusChange(Bus);
}

/* The children have been removed before, only their device objects are left */
static
VOID
KspRemoveBus(
    _In_ PKSP_BUS Bus)
{
    PKSP_BUS_CHILD Child;

    KspDisableBus(Bus);
    KspDisarmBus(Bus);
    IoFreeWorkItem(Bus->WorkItem);
    while (!IsListEmpty(&Bus->Children))
    {
        Child = CONTAINING_RECORD(Bus->Children.Flink, KSP_BUS_CHILD, ListEntry);
        KspEndCreates(Child, STATUS_DELETE_PENDING);
        KspFreeChild(Child);
    }
    if (Bus->Attached)
        IoDetachDevice(Bus->LowerDevice);
    *(PVOID *)Bus->DeviceObject->DeviceExtension = NULL;
    KspFreeString(&Bus->Identifier);
    KspFreeString(&Bus->DevicesPath);
    Bus->Type = 0;
    ExFreePoolWithTag(Bus, KSP_BUS_TAG);
}

static
NTSTATUS
KspServiceBus(
    _In_ PKSP_BUS Bus,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = KsForwardAndCatchIrp(Bus->LowerDevice, Irp, IoStack->FileObject, KsStackCopyToNewLocation);
            if (NT_SUCCESS(Status))
                KspStartBus(Bus);
            return KspCompleteIrp(Irp, Status);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (IoStack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;
            Status = KspAddBusRelations(Bus, Irp);
            if (!NT_SUCCESS(Status))
                return KspCompleteIrp(Irp, Status);
            Irp->IoStatus.Status = Status;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_SURPRISE_REMOVAL:
            KspDisableBus(Bus);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            KspDisableBus(Bus);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Bus->LowerDevice, Irp);
            KspRemoveBus(Bus);
            return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Bus->LowerDevice, Irp);
}

/* A device id is the name of the bus and the first part of the reference, the rest is the instance */
static
NTSTATUS
KspQueryChildId(
    _In_ PKSP_BUS_CHILD Child,
    _In_ BUS_QUERY_ID_TYPE Type,
    _Inout_ PIRP Irp)
{
    PCUNICODE_STRING Bus = &Child->Bus->Identifier;
    UNICODE_STRING Device = { Child->DeviceIdLength, Child->DeviceIdLength, Child->Reference.Buffer };
    PWSTR Instance = Child->Reference.Buffer + Child->DeviceIdLength / sizeof(WCHAR) + 1, Buffer;
    SIZE_T Size;

    if (Type != BusQueryDeviceID && Type != BusQueryHardwareIDs && Type != BusQueryInstanceID)
        return Irp->IoStatus.Status;
    Size = Type == BusQueryInstanceID ? (wcslen(Instance) + 1) * sizeof(WCHAR) : Bus->Length + Device.Length + 3 * sizeof(WCHAR);
    Buffer = ExAllocatePoolWithTag(PagedPool, Size, KSP_BUS_TAG);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Buffer, Size);
    if (Type == BusQueryInstanceID)
        RtlStringCbCopyW(Buffer, Size, Instance);
    else
        RtlStringCbPrintfW(Buffer, Size, L"%wZ\\%wZ", Bus, &Device);
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
KspReferenceChild(
    _In_ PVOID Context)
{
    PKSP_BUS_CHILD Child = Context;

    ASSERT(Child->Type == KSP_CHILD_TYPE);
    InterlockedIncrement(&Child->References);
}

static
VOID
NTAPI
KspDereferenceChild(
    _In_ PVOID Context)
{
    PKSP_BUS_CHILD Child = Context;
    LONG References = InterlockedDecrement(&Child->References);

    ASSERT(Child->Type == KSP_CHILD_TYPE);
    ASSERT(References >= 0);
    DBG_UNREFERENCED_LOCAL_VARIABLE(References);
}

static
NTSTATUS
NTAPI
KspQueryChildReference(
    _In_ PVOID Context,
    _Inout_ PWCHAR *String)
{
    PKSP_BUS_CHILD Child = Context;
    PWSTR Instance = Child->Reference.Buffer + Child->DeviceIdLength / sizeof(WCHAR) + 1;
    SIZE_T Size = (wcslen(Instance) + 1) * sizeof(WCHAR);

    PAGED_CODE();
    *String = ExAllocatePoolWithTag(PagedPool, Size, KSP_BUS_TAG);
    if (*String == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*String, Instance, Size);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryChildInterface(
    _In_ PKSP_BUS_CHILD Child,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PBUS_INTERFACE_SWENUM Interface = (PBUS_INTERFACE_SWENUM)IoStack->Parameters.QueryInterface.Interface;

    if (!IsEqualGUID(IoStack->Parameters.QueryInterface.InterfaceType, &REFERENCE_BUS_INTERFACE) ||
        IoStack->Parameters.QueryInterface.Size < sizeof(*Interface))
    {
        return Irp->IoStatus.Status;
    }
    Interface->Interface.Size = sizeof(*Interface);
    Interface->Interface.Version = BUS_INTERFACE_SWENUM_VERSION;
    Interface->Interface.Context = Child;
    Interface->Interface.InterfaceReference = KspReferenceChild;
    Interface->Interface.InterfaceDereference = KspDereferenceChild;
    Interface->ReferenceDeviceObject = KspReferenceChild;
    Interface->DereferenceDeviceObject = KspDereferenceChild;
    Interface->QueryReferenceString = KspQueryChildReference;
    KspReferenceChild(Child);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryChildCapabilities(
    _Inout_ PDEVICE_CAPABILITIES Capabilities)
{
    ULONG i;

    if (Capabilities->Version != 1 || Capabilities->Size < sizeof(*Capabilities))
        return STATUS_INVALID_PARAMETER;
    Capabilities->UniqueID = TRUE;
    Capabilities->SilentInstall = TRUE;
    Capabilities->SurpriseRemovalOK = TRUE;
    Capabilities->Address = 0;
    Capabilities->UINumber = 0;
    Capabilities->DeviceState[PowerSystemUnspecified] = PowerDeviceUnspecified;
    Capabilities->DeviceState[PowerSystemWorking] = PowerDeviceD0;
    for (i = PowerSystemSleeping1; i < PowerSystemMaximum; i++)
        Capabilities->DeviceState[i] = PowerDeviceD3;
    Capabilities->SystemWake = PowerSystemUnspecified;
    Capabilities->DeviceWake = PowerDeviceUnspecified;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryChildRelations(
    _In_ PKSP_BUS_CHILD Child,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Relations;

    if (IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        return Irp->IoStatus.Status;
    Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations), KSP_BUS_TAG);
    if (Relations == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ObReferenceObject(Child->DeviceObject);
    Relations->Count = 1;
    Relations->Objects[0] = Child->DeviceObject;
    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryBusInformation(
    _In_ PKSP_BUS Bus,
    _Inout_ PIRP Irp)
{
    PPNP_BUS_INFORMATION Information;

    Information = ExAllocatePoolWithTag(PagedPool, sizeof(*Information), KSP_BUS_TAG);
    if (Information == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Information->BusTypeGuid = Bus->HasClass ? Bus->Class : BUSID_SoftwareDeviceEnumerator;
    Information->LegacyBusType = InterfaceTypeUndefined;
    Information->BusNumber = 0;
    Irp->IoStatus.Information = (ULONG_PTR)Information;
    return STATUS_SUCCESS;
}

/* The plug and play manager asks for the state of a device when its drivers have started it */
static
VOID
KspSetChildReady(
    _Inout_ PKSP_BUS_CHILD Child,
    _In_ BOOLEAN Ready)
{
    KspAcquireBus(Child->Bus);

    /* A driver that comes too late finds the interfaces gone, and the opens are about to end */
    if (!Ready || !Child->Expired)
    {
        Child->Ready = Ready;
        Child->Deadline = 0;
        KspEndCreates(Child, Ready ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE);
    }
    KspReleaseBus(Child->Bus);
}

static
NTSTATUS
KspRemoveChild(
    _In_ PKSP_BUS_CHILD Child)
{
    PKSP_BUS Bus = Child->Bus;

    Child->Started = FALSE;
    KspSetChildReady(Child, FALSE);
    KspAcquireBus(Bus);
    if (Child->Missing)
        KspFreeChild(Child);
    KspReleaseBus(Bus);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspServiceChild(
    _In_ PKSP_BUS_CHILD Child,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Child->Started = TRUE;
            Status = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            if (Child->Started)
                KspSetChildReady(Child, TRUE);
            break;
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Status = STATUS_SUCCESS;
            break;
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Child->Started = FALSE;
            KspSetChildReady(Child, FALSE);
            Status = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_REMOVE_DEVICE:
            Status = ReadNoFence(&Child->References) == 0 ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
            break;
        case IRP_MN_REMOVE_DEVICE:
            Status = KspRemoveChild(Child);
            break;
        case IRP_MN_QUERY_ID:
            Status = KspQueryChildId(Child, IoStack->Parameters.QueryId.IdType, Irp);
            break;
        case IRP_MN_QUERY_CAPABILITIES:
            Status = KspQueryChildCapabilities(IoStack->Parameters.DeviceCapabilities.Capabilities);
            break;
        case IRP_MN_QUERY_DEVICE_RELATIONS:
            Status = KspQueryChildRelations(Child, Irp);
            break;
        case IRP_MN_QUERY_BUS_INFORMATION:
            Status = KspQueryBusInformation(Child->Bus, Irp);
            break;
        case IRP_MN_QUERY_INTERFACE:
            Status = KspQueryChildInterface(Child, Irp);
            break;
    }
    return KspCompleteIrp(Irp, Status);
}

NTSTATUS
NTAPI
KsServiceBusEnumPnpRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVOID Object;

    PAGED_CODE();
    Object = KspBusObject(DeviceObject, KSP_CHILD_TYPE);
    if (Object != NULL)
        return KspServiceChild(Object, Irp);
    Object = KspBusObject(DeviceObject, KSP_BUS_TYPE);
    if (Object != NULL)
        return KspServiceBus(Object, Irp);
    return KspCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

NTSTATUS
NTAPI
KsCreateBusEnumObject(
    _In_ PWSTR BusIdentifier,
    _In_ PDEVICE_OBJECT BusDeviceObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PDEVICE_OBJECT PnpDeviceObject,
    _In_opt_ const GUID *InterfaceGuid,
    _In_opt_ PWSTR ServiceRelativePath)
{
    static const WCHAR Services[] = L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services";
    UNICODE_STRING Name, Service = { 0 };
    NTSTATUS Status = STATUS_SUCCESS;
    PKSP_BUS Bus;

    PAGED_CODE();
    if (BusDeviceObject->DeviceExtension == NULL)
        return STATUS_INVALID_PARAMETER;
    Bus = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Bus), KSP_BUS_TAG);
    if (Bus == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Bus, sizeof(*Bus));
    Bus->Type = KSP_BUS_TYPE;
    Bus->DeviceObject = BusDeviceObject;
    Bus->PhysicalDevice = PhysicalDeviceObject;
    KeInitializeMutex(&Bus->Changes, 0);
    ExInitializeFastMutex(&Bus->Mutex);
    InitializeListHead(&Bus->Interfaces);
    InitializeListHead(&Bus->Children);
    KeInitializeTimer(&Bus->Timer);
    KeInitializeDpc(&Bus->TimerDpc, KspBusTimer, Bus);
    KeInitializeEvent(&Bus->Idle, NotificationEvent, TRUE);
    Bus->WorkItem = IoAllocateWorkItem(BusDeviceObject);
    if (Bus->WorkItem == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    Bus->HasClass = InterfaceGuid != NULL;
    if (InterfaceGuid != NULL)
        Bus->Class = *InterfaceGuid;

    RtlInitUnicodeString(&Name, BusIdentifier);
    Bus->Identifier.Buffer = ExAllocatePoolWithTag(PagedPool, Name.MaximumLength, KSP_BUS_TAG);
    Bus->Identifier.MaximumLength = Name.MaximumLength;
    if (Bus->Identifier.Buffer == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
        RtlCopyUnicodeString(&Bus->Identifier, &Name);
    if (NT_SUCCESS(Status) && ServiceRelativePath != NULL)
    {
        Status = KspFormatString(&Service, Services, L'\\', &BusDeviceObject->DriverObject->DriverExtension->ServiceKeyName);
        RtlInitUnicodeString(&Name, ServiceRelativePath);
        if (NT_SUCCESS(Status))
            Status = KspFormatString(&Bus->DevicesPath, Service.Buffer, L'\\', &Name);
        KspFreeString(&Service);
    }
    if (NT_SUCCESS(Status))
    {
        Bus->Attached = PnpDeviceObject == NULL;
        Bus->LowerDevice = PnpDeviceObject != NULL ? PnpDeviceObject : IoAttachDeviceToDeviceStack(BusDeviceObject, PhysicalDeviceObject);
        if (Bus->LowerDevice == NULL)
            Status = STATUS_DEVICE_REMOVED;
    }
    if (!NT_SUCCESS(Status))
    {
        if (Bus->WorkItem != NULL)
            IoFreeWorkItem(Bus->WorkItem);
        KspFreeString(&Bus->Identifier);
        KspFreeString(&Bus->DevicesPath);
        ExFreePoolWithTag(Bus, KSP_BUS_TAG);
        return Status;
    }
    *(PVOID *)BusDeviceObject->DeviceExtension = Bus;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsGetBusEnumIdentifier(
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSP_BUS Bus = KspBusObject(IoStack->DeviceObject, KSP_BUS_TYPE);
    ULONG Length = IoStack->Parameters.DeviceIoControl.OutputBufferLength, Needed;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    if (Bus == NULL)
        return STATUS_INVALID_PARAMETER;
    Needed = Bus->Identifier.Length + sizeof(WCHAR);
    Status = KspCheckDataLength(Irp, Length, Needed);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForWrite(Irp->UserBuffer, Needed, sizeof(WCHAR));
        RtlCopyMemory(Irp->UserBuffer, Bus->Identifier.Buffer, Needed);
        Irp->IoStatus.Information = Needed;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NTAPI
KsGetBusEnumPnpDeviceObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PDEVICE_OBJECT *PnpDeviceObject)
{
    PKSP_BUS Bus = KspBusObject(DeviceObject, KSP_BUS_TYPE);

    if (Bus == NULL)
        return STATUS_INVALID_PARAMETER;
    *PnpDeviceObject = Bus->LowerDevice;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsGetBusEnumParentFDOFromChildPDO(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PDEVICE_OBJECT *FunctionalDeviceObject)
{
    PKSP_BUS_CHILD Child = KspBusObject(DeviceObject, KSP_CHILD_TYPE);

    if (Child == NULL)
        return STATUS_INVALID_PARAMETER;
    *FunctionalDeviceObject = Child->Bus->DeviceObject;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsIsBusEnumChildDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PBOOLEAN ChildDevice)
{
    *ChildDevice = KspBusObject(DeviceObject, KSP_CHILD_TYPE) != NULL;
    if (!*ChildDevice && KspBusObject(DeviceObject, KSP_BUS_TYPE) == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

/* Splits the request of an installer into the three levels of the registry tree */
typedef struct _KSP_BUS_REQUEST
{
    PKSP_BUS Bus;
    UNICODE_STRING Names[KSP_BUS_LEVELS];
} KSP_BUS_REQUEST, *PKSP_BUS_REQUEST;

static
VOID
KspFreeBusRequest(
    _Inout_ PKSP_BUS_REQUEST Request)
{
    RtlFreeUnicodeString(&Request->Names[0]);
    RtlFreeUnicodeString(&Request->Names[2]);
}

static
NTSTATUS
KspGetBusRequest(
    _In_ PIRP Irp,
    _Out_ PKSP_BUS_REQUEST Request)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const SWENUM_INSTALL_INTERFACE *Install = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = IoStack->Parameters.DeviceIoControl.InputBufferLength, Count, i;
    const LUID Privilege = { SE_LOAD_DRIVER_PRIVILEGE, 0 };
    NTSTATUS Status;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Bus = KspBusObject(IoStack->DeviceObject, KSP_BUS_TYPE);
    if (Request->Bus == NULL || Request->Bus->DevicesPath.Buffer == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!SeSinglePrivilegeCheck(Privilege, Irp->RequestorMode))
        return STATUS_PRIVILEGE_NOT_HELD;
    if (Length < FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;

    Count = (Length - FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString)) / sizeof(WCHAR);
    for (i = 0; i < Count && Install->ReferenceString[i] != UNICODE_NULL; i++)
    {
        if (Install->ReferenceString[i] == OBJ_NAME_PATH_SEPARATOR)
            return STATUS_INVALID_PARAMETER;
    }
    if (i == 0)
        return STATUS_NOT_FOUND;
    if (i == Count || i > MAX_PATH)
        return STATUS_INVALID_PARAMETER;
    RtlInitUnicodeString(&Request->Names[1], Install->ReferenceString);
    Status = RtlStringFromGUID(&Install->DeviceId, &Request->Names[0]);
    if (NT_SUCCESS(Status))
        Status = RtlStringFromGUID(&Install->InterfaceId, &Request->Names[2]);
    if (!NT_SUCCESS(Status))
        KspFreeBusRequest(Request);
    return Status;
}

static
NTSTATUS
KspOpenBusTree(
    _In_ const KSP_BUS_REQUEST *Request,
    _In_ BOOLEAN Create,
    _Out_writes_(KSP_BUS_LEVELS + 1) PHANDLE Keys)
{
    NTSTATUS Status;
    ULONG i;

    RtlZeroMemory(Keys, (KSP_BUS_LEVELS + 1) * sizeof(*Keys));
    Status = KspOpenBusKey(NULL, &Request->Bus->DevicesPath, Create, &Keys[0]);
    for (i = 0; i < KSP_BUS_LEVELS && NT_SUCCESS(Status); i++)
        Status = KspOpenBusKey(Keys[i], &Request->Names[i], Create, &Keys[i + 1]);
    return Status;
}

static
VOID
KspCloseBusTree(
    _In_reads_(KSP_BUS_LEVELS + 1) const HANDLE *Keys)
{
    ULONG i;

    for (i = 0; i <= KSP_BUS_LEVELS; i++)
    {
        if (Keys[i] != NULL)
            ZwClose(Keys[i]);
    }
}

NTSTATUS
NTAPI
KsInstallBusEnumInterface(
    _In_ PIRP Irp)
{
    HANDLE Keys[KSP_BUS_LEVELS + 1];
    KSP_BUS_REQUEST Request;
    NTSTATUS Status;

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    Status = KspGetBusRequest(Irp, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    KspBeginBusChange(Request.Bus);
    Status = KspOpenBusTree(&Request, TRUE, Keys);
    KspCloseBusTree(Keys);
    if (NT_SUCCESS(Status) && Request.Bus->Started)
        Status = KspAddBusInterface(Request.Bus, Request.Names);
    KspEndBusChange(Request.Bus);
    KspFreeBusRequest(&Request);
    return Status;
}

NTSTATUS
NTAPI
KsRemoveBusEnumInterface(
    _In_ PIRP Irp)
{
    HANDLE Keys[KSP_BUS_LEVELS + 1];
    PKSP_BUS_INTERFACE Interface;
    UNICODE_STRING Reference;
    KSP_BUS_REQUEST Request;
    PKSP_BUS_CHILD Child = NULL;
    BOOLEAN Lost = FALSE;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    Status = KspGetBusRequest(Irp, &Request);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspFormatString(&Reference, Request.Names[0].Buffer, L'&', &Request.Names[1]);
    if (!NT_SUCCESS(Status))
    {
        KspFreeBusRequest(&Request);
        return Status;
    }

    KspBeginBusChange(Request.Bus);
    Status = KspOpenBusTree(&Request, FALSE, Keys);
    if (NT_SUCCESS(Status))
        Status = ZwDeleteKey(Keys[KSP_BUS_LEVELS]);

    /* The levels above go as well when nothing else is below them */
    for (i = KSP_BUS_LEVELS - 1; i > 0 && NT_SUCCESS(Status); i--)
    {
        if (!NT_SUCCESS(ZwDeleteKey(Keys[i])))
            break;
    }
    KspCloseBusTree(Keys);
    if (NT_SUCCESS(Status))
    {
        KspAcquireBus(Request.Bus);
        Interface = KspFindBusInterface(Request.Bus, &((const SWENUM_INSTALL_INTERFACE *)Irp->AssociatedIrp.SystemBuffer)->InterfaceId, &Reference);
        if (Interface != NULL)
            RemoveEntryList(&Interface->ListEntry);
        if (KspFindBusInterface(Request.Bus, NULL, &Reference) == NULL)
            Child = KspFindChild(Request.Bus, &Reference);
        Lost = Child != NULL;
        if (Lost)
            KspLoseChild(Child);
        KspReleaseBus(Request.Bus);
        if (Interface != NULL)
            KspFreeBusInterface(Interface);
    }
    KspEndBusChange(Request.Bus);
    if (Lost)
        IoInvalidateDeviceRelations(Request.Bus->PhysicalDevice, BusRelations);
    KspFreeString(&Reference);
    KspFreeBusRequest(&Request);
    return Status;
}

NTSTATUS
NTAPI
KsQuerySoftwareBusInterface(
    _In_ PDEVICE_OBJECT PnpDeviceObject,
    _Out_ PBUS_INTERFACE_SWENUM BusInterface)
{
    IO_STACK_LOCATION Request;

    PAGED_CODE();
    RtlZeroMemory(BusInterface, sizeof(*BusInterface));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.MinorFunction = IRP_MN_QUERY_INTERFACE;
    Request.Parameters.QueryInterface.InterfaceType = &REFERENCE_BUS_INTERFACE;
    Request.Parameters.QueryInterface.Size = sizeof(*BusInterface);
    Request.Parameters.QueryInterface.Version = BUS_INTERFACE_SWENUM_VERSION;
    Request.Parameters.QueryInterface.Interface = (PINTERFACE)BusInterface;
    return KspSendPnp(PnpDeviceObject, &Request, NULL);
}

C_ASSERT(sizeof(BUS_INTERFACE_SWENUM) == sizeof(BUS_INTERFACE_REFERENCE));
C_ASSERT(FIELD_OFFSET(BUS_INTERFACE_SWENUM, ReferenceDeviceObject) == FIELD_OFFSET(BUS_INTERFACE_REFERENCE, ReferenceDeviceObject));
C_ASSERT(FIELD_OFFSET(BUS_INTERFACE_SWENUM, DereferenceDeviceObject) == FIELD_OFFSET(BUS_INTERFACE_REFERENCE, DereferenceDeviceObject));

VOID
KspFreeBusReference(
    _In_ PBUS_INTERFACE_REFERENCE Reference)
{
    if (Reference->Interface.InterfaceDereference != NULL)
        Reference->Interface.InterfaceDereference(Reference->Interface.Context);
    ExFreePoolWithTag(Reference, KSP_BUS_TAG);
}

/* The interface is asked for once and kept until the header of the device is freed */
NTSTATUS
NTAPI
KsReferenceBusObject(
    _In_ KSDEVICE_HEADER Header)
{
    PKSP_DEVICE_HEADER Device = Header;
    PBUS_INTERFACE_REFERENCE Reference;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(Device->PnpDeviceObject != NULL);
    if (Device->BusReference == NULL)
    {
        Reference = ExAllocatePoolWithTag(PagedPool, sizeof(*Reference), KSP_BUS_TAG);
        if (Reference == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = KsQuerySoftwareBusInterface(Device->PnpDeviceObject, (PBUS_INTERFACE_SWENUM)Reference);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Reference, KSP_BUS_TAG);
            return Status;
        }
        if (InterlockedCompareExchangePointer((PVOID *)&Device->BusReference, Reference, NULL) != NULL)
            KspFreeBusReference(Reference);
    }
    Device->BusReference->ReferenceDeviceObject(Device->BusReference->Interface.Context);
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsDereferenceBusObject(
    _In_ KSDEVICE_HEADER Header)
{
    PKSP_DEVICE_HEADER Device = Header;

    PAGED_CODE();
    ASSERT(Device->Type == KSP_DEVICE_HEADER_TYPE);
    ASSERT(Device->BusReference != NULL);
    if (Device->BusReference != NULL)
        Device->BusReference->DereferenceDeviceObject(Device->BusReference->Interface.Context);
}

NTSTATUS
NTAPI
KsReferenceSoftwareBusObject(
    _In_ KSDEVICE_HEADER Header)
{
    return KsReferenceBusObject(Header);
}

VOID
NTAPI
KsDereferenceSoftwareBusObject(
    _In_ KSDEVICE_HEADER Header)
{
    KsDereferenceBusObject(Header);
}
