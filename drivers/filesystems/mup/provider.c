/*
 * PROJECT:     LiberNT Multiple UNC Provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers and deregisters the UNC providers and keeps them in their order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mup.h"

static ERESOURCE MupProviderLock;
static LIST_ENTRY MupProviderList;
static BOOLEAN MupProviderOrderRead;

CODE_SEG("INIT")
VOID
MupInitializeProviders(VOID)
{
    ExInitializeResourceLite(&MupProviderLock);
    InitializeListHead(&MupProviderList);
}

static
PMUP_PROVIDER
MupFindProviderByDeviceName(
    _In_ PCUNICODE_STRING DeviceName)
{
    PMUP_PROVIDER Provider;
    PLIST_ENTRY Entry;

    for (Entry = MupProviderList.Flink; Entry != &MupProviderList; Entry = Entry->Flink)
    {
        Provider = CONTAINING_RECORD(Entry, MUP_PROVIDER, Links);
        if (RtlEqualUnicodeString(&Provider->DeviceName, DeviceName, TRUE))
        {
            return Provider;
        }
    }

    return NULL;
}

static
PMUP_PROVIDER
MupAddProvider(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ ULONG Order)
{
    PMUP_PROVIDER Provider;
    PLIST_ENTRY Entry;

    Provider = ExAllocatePool2(POOL_FLAG_NON_PAGED, FIELD_OFFSET(MUP_PROVIDER, Buffer) + DeviceName->Length, TAG_MUP);
    if (Provider == NULL)
    {
        return NULL;
    }

    Provider->References = 1;
    Provider->State = MupProviderKnown;
    Provider->Order = Order;
    Provider->DeviceName.Buffer = Provider->Buffer;
    Provider->DeviceName.MaximumLength = DeviceName->Length;
    RtlCopyUnicodeString(&Provider->DeviceName, DeviceName);

    for (Entry = MupProviderList.Flink; Entry != &MupProviderList; Entry = Entry->Flink)
    {
        if (Order < CONTAINING_RECORD(Entry, MUP_PROVIDER, Links)->Order)
        {
            break;
        }
    }
    InsertTailList(Entry, &Provider->Links);

    return Provider;
}

static
NTSTATUS
MupQueryRegistryString(
    _In_ ULONG RelativeTo,
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _Out_ PUNICODE_STRING String)
{
    RTL_QUERY_REGISTRY_TABLE Table[2];
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(String, NULL, 0);
    RtlZeroMemory(Table, sizeof(Table));
    Table[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
    Table[0].Name = (PWSTR)ValueName;
    Table[0].EntryContext = String;
    Table[0].DefaultType = (REG_SZ << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_NONE;

    Status = RtlQueryRegistryValues(RelativeTo, Path, Table, NULL, NULL);
    return (Status == STATUS_NO_MEMORY) ? STATUS_INSUFFICIENT_RESOURCES : Status;
}

static
NTSTATUS
MupAddServiceProvider(
    _In_ PCUNICODE_STRING Service,
    _In_ ULONG Order)
{
    static const UNICODE_STRING Key = RTL_CONSTANT_STRING(L"\\NetworkProvider");
    UNICODE_STRING Path, DeviceName;
    ULONG Size = Service->Length + Key.Length + sizeof(UNICODE_NULL);
    NTSTATUS Status;

    if (Service->Length == 0 || Size > MAXUSHORT)
    {
        return STATUS_SUCCESS;
    }

    Path.Length = 0;
    Path.MaximumLength = (USHORT)Size;
    Path.Buffer = ExAllocatePool2(POOL_FLAG_PAGED, Size, TAG_MUP);
    if (Path.Buffer == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyUnicodeString(&Path, Service);
    RtlAppendUnicodeStringToString(&Path, &Key);
    Status = MupQueryRegistryString(RTL_REGISTRY_SERVICES, Path.Buffer, L"DeviceName", &DeviceName);
    if (DeviceName.Length != 0 &&
        MupFindProviderByDeviceName(&DeviceName) == NULL &&
        MupAddProvider(&DeviceName, Order) == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlFreeUnicodeString(&DeviceName);
    ExFreePoolWithTag(Path.Buffer, TAG_MUP);
    return Status;
}

static
BOOLEAN
MupIsBlank(
    _In_ WCHAR Char)
{
    return Char == L' ' || Char == L'\t';
}

static
NTSTATUS
MupReadProviderOrder(VOID)
{
    USHORT Start, End, Next, Count;
    UNICODE_STRING List, Service;
    NTSTATUS Status;
    ULONG Order = 0;

    Status = MupQueryRegistryString(RTL_REGISTRY_CONTROL, L"NetworkProvider\\Order", L"ProviderOrder", &List);
    Count = List.Length / sizeof(WCHAR);
    for (Start = 0; Start < Count && Status != STATUS_INSUFFICIENT_RESOURCES; Start = Next + 1)
    {
        for (Next = Start; Next < Count && List.Buffer[Next] != L','; ++Next);
        for (End = Next; End > Start && MupIsBlank(List.Buffer[End - 1]); --End);
        for (; Start < End && MupIsBlank(List.Buffer[Start]); ++Start);

        Service.Buffer = &List.Buffer[Start];
        Service.Length = (End - Start) * sizeof(WCHAR);
        Service.MaximumLength = Service.Length;
        Status = MupAddServiceProvider(&Service, Order++);
    }
    RtlFreeUnicodeString(&List);

    return (Status == STATUS_INSUFFICIENT_RESOURCES) ? Status : STATUS_SUCCESS;
}

static
VOID
MupGetShortName(
    _In_ PCUNICODE_STRING DeviceName,
    _Out_ PUNICODE_STRING ShortName)
{
    USHORT Index = DeviceName->Length / sizeof(WCHAR);

    while (Index > 0 && DeviceName->Buffer[Index - 1] != L'\\')
    {
        --Index;
    }

    ShortName->Buffer = &DeviceName->Buffer[Index];
    ShortName->Length = DeviceName->Length - Index * sizeof(WCHAR);
    ShortName->MaximumLength = ShortName->Length;
}

static
NTSTATUS
MupCreateProviderLink(
    _In_ PMUP_PROVIDER Provider)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\Device\\Mup\\;");
    UNICODE_STRING ShortName, Target;
    NTSTATUS Status;

    MupGetShortName(&Provider->DeviceName, &ShortName);
    if (ShortName.Length == 0 || ShortName.Length > MAXUSHORT - Prefix.Length)
    {
        return STATUS_OBJECT_NAME_INVALID;
    }

    Target.Length = 0;
    Target.MaximumLength = Prefix.Length + ShortName.Length;
    Target.Buffer = ExAllocatePool2(POOL_FLAG_PAGED, Target.MaximumLength, TAG_MUP);
    if (Target.Buffer == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyUnicodeString(&Target, &Prefix);
    RtlAppendUnicodeStringToString(&Target, &ShortName);

    Status = IoDeleteSymbolicLink(&Provider->DeviceName);
    if (NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        Status = IoCreateSymbolicLink(&Provider->DeviceName, &Target);
        Provider->LinkCreated = NT_SUCCESS(Status);
    }

    ExFreePoolWithTag(Target.Buffer, TAG_MUP);
    return Status;
}

static
NTSTATUS
MupClaimProvider(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ ULONG Flags,
    _Out_ PMUP_PROVIDER *ClaimedProvider)
{
    PMUP_PROVIDER Provider = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&MupProviderLock);
    /* TODO: follow later changes of the order */
    if (!MupProviderOrderRead)
    {
        Status = MupReadProviderOrder();
        MupProviderOrderRead = NT_SUCCESS(Status);
    }

    if (NT_SUCCESS(Status))
    {
        Provider = MupFindProviderByDeviceName(DeviceName);
        if (Provider == NULL)
        {
            Provider = MupAddProvider(DeviceName, MAXLONG);
        }
    }

    if (Provider == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else if (Provider->State != MupProviderKnown)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        Provider->State = MupProviderRegistering;
        Provider->Flags = Flags;
        InterlockedIncrement(&Provider->References);
    }
    ExReleaseResourceAndLeaveCriticalRegion(&MupProviderLock);

    *ClaimedProvider = Provider;
    return Status;
}

static
VOID
MupSetProviderState(
    _In_ PMUP_PROVIDER Provider,
    _In_ MUP_PROVIDER_STATE State)
{
    ExEnterCriticalRegionAndAcquireResourceExclusive(&MupProviderLock);
    Provider->State = State;
    ExReleaseResourceAndLeaveCriticalRegion(&MupProviderLock);
}

static
NTSTATUS
MupConnectProvider(
    _In_ PDEVICE_OBJECT MupDevice,
    _In_ PMUP_PROVIDER Provider,
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    NTSTATUS Status;

    if (DeviceObject == NULL)
    {
        return IoGetDeviceObjectPointer(&Provider->DeviceName,
                                        FILE_TRAVERSE,
                                        &Provider->FileObject,
                                        &Provider->DeviceObject);
    }

    Status = MupCreateProviderLink(Provider);
    if (NT_SUCCESS(Status))
    {
        ObReferenceObject(DeviceObject);
        Provider->DeviceObject = DeviceObject;

        ExEnterCriticalRegionAndAcquireResourceExclusive(&MupProviderLock);
        if (MupDevice->StackSize <= DeviceObject->StackSize)
        {
            MupDevice->StackSize = DeviceObject->StackSize + 1;
        }
        ExReleaseResourceAndLeaveCriticalRegion(&MupProviderLock);
    }

    return Status;
}

NTSTATUS
MupRegisterProvider(
    _In_ PDEVICE_OBJECT MupDevice,
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(Length) PMUP_PROVIDER_REGISTRATION Message,
    _In_ ULONG Length)
{
    UNICODE_STRING DeviceName;
    PMUP_PROVIDER Provider;
    NTSTATUS Status;

    PAGED_CODE();

    if (Length < sizeof(*Message) || Message->Registration == NULL ||
        Message->RedirectorDeviceName.Length == 0 ||
        Message->RedirectorDeviceName.Length % sizeof(WCHAR) != 0 ||
        Message->RedirectorDeviceName.Length > Length - sizeof(*Message))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if ((Message->Registration->Version >> 8) > (FSRTL_UNC_REGISTRATION_VERSION_0200 >> 8))
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (FileObject->FsContext2 != NULL)
    {
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    DeviceName.Buffer = (PWSTR)(Message + 1);
    DeviceName.Length = Message->RedirectorDeviceName.Length;
    DeviceName.MaximumLength = DeviceName.Length;
    Status = MupClaimProvider(&DeviceName, Message->Registration->ProviderFlags, &Provider);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = MupConnectProvider(MupDevice, Provider, Message->DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        MupReleaseProvider(Provider);
        return Status;
    }

    FileObject->FsContext2 = Provider;
    MupSetProviderState(Provider, MupProviderRegistered);
    MupInvalidatePrefixTable();

    return STATUS_SUCCESS;
}

VOID
MupDeregisterProvider(
    _In_ PMUP_PROVIDER Provider)
{
    PAGED_CODE();

    MupSetProviderState(Provider, MupProviderLeaving);
    MupInvalidatePrefixTable();
    MupReleaseProvider(Provider);
}

VOID
MupReleaseProvider(
    _In_ PMUP_PROVIDER Provider)
{
    PVOID Object;

    if (InterlockedDecrement(&Provider->References) != 1)
    {
        return;
    }

    ASSERT(Provider->State != MupProviderRegistered);

    if (Provider->LinkCreated)
    {
        IoDeleteSymbolicLink(&Provider->DeviceName);
        Provider->LinkCreated = FALSE;
    }

    Object = (Provider->FileObject != NULL) ? (PVOID)Provider->FileObject : Provider->DeviceObject;
    if (Object != NULL)
    {
        ObDereferenceObject(Object);
    }
    Provider->FileObject = NULL;
    Provider->DeviceObject = NULL;

    MupSetProviderState(Provider, MupProviderKnown);
}

PMUP_PROVIDER
MupAcquireNextProvider(
    _In_opt_ PMUP_PROVIDER Previous)
{
    PMUP_PROVIDER Provider, Next = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExEnterCriticalRegionAndAcquireResourceShared(&MupProviderLock);
    for (Entry = (Previous != NULL) ? Previous->Links.Flink : MupProviderList.Flink;
         Entry != &MupProviderList && Next == NULL;
         Entry = Entry->Flink)
    {
        Provider = CONTAINING_RECORD(Entry, MUP_PROVIDER, Links);
        if (Provider->State == MupProviderRegistered)
        {
            InterlockedIncrement(&Provider->References);
            Next = Provider;
        }
    }
    ExReleaseResourceAndLeaveCriticalRegion(&MupProviderLock);

    if (Previous != NULL)
    {
        MupReleaseProvider(Previous);
    }

    return Next;
}

PMUP_PROVIDER
MupAcquireMailslotProvider(VOID)
{
    PMUP_PROVIDER Provider = NULL;

    do
    {
        Provider = MupAcquireNextProvider(Provider);
    } while (Provider != NULL && !(Provider->Flags & FSRTL_UNC_PROVIDER_FLAGS_MAILSLOTS_SUPPORTED));

    return Provider;
}

PMUP_PROVIDER
MupAcquireLinkedProvider(
    _In_ PCUNICODE_STRING ShortName)
{
    PMUP_PROVIDER Provider;
    UNICODE_STRING Name;

    for (Provider = MupAcquireNextProvider(NULL); Provider != NULL; Provider = MupAcquireNextProvider(Provider))
    {
        MupGetShortName(&Provider->DeviceName, &Name);
        if (Provider->LinkCreated && RtlEqualUnicodeString(&Name, ShortName, TRUE))
        {
            break;
        }
    }

    return Provider;
}
