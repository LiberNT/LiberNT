/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry values and resources of drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <ntstrsafe.h>
#include <ntimage.h>
#include <ndk/ldrfuncs.h>

#define KSP_REGISTRY_TAG 'gRsK'

NTSTATUS
KspQueryRegistryValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information;
    UNICODE_STRING ValueName;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *Value = NULL;
    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, NULL, 0, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
        return NT_SUCCESS(Status) ? STATUS_OBJECT_NAME_NOT_FOUND : Status;
    Information = ExAllocatePoolWithTag(PagedPool, Length, KSP_REGISTRY_TAG);
    if (Information == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, Length, &Length);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Information, KSP_REGISTRY_TAG);
        return Status;
    }
    *Value = Information;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspCopyText(
    _In_ const KEY_VALUE_PARTIAL_INFORMATION *Value,
    _In_z_ PCWSTR Prefix,
    _Out_ PUNICODE_STRING Text)
{
    ULONG PrefixLength = (ULONG)wcslen(Prefix) * sizeof(WCHAR);

    if (Value->Type != REG_SZ || Value->DataLength < sizeof(WCHAR) || Value->DataLength > UNICODE_STRING_MAX_BYTES - PrefixLength)
        return STATUS_OBJECT_TYPE_MISMATCH;
    Text->MaximumLength = (USHORT)(PrefixLength + (Value->DataLength & ~(sizeof(WCHAR) - 1)));
    Text->Length = Text->MaximumLength - sizeof(WCHAR);
    Text->Buffer = ExAllocatePoolWithTag(PagedPool, Text->MaximumLength, KSP_REGISTRY_TAG);
    if (Text->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Text->Buffer, Prefix, PrefixLength);
    RtlCopyMemory((PUCHAR)Text->Buffer + PrefixLength, Value->Data, Text->MaximumLength - PrefixLength);
    Text->Buffer[Text->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* The identifier of a resource is a number, or a name that the caller frees like the name of the image */
NTSTATUS
NTAPI
KsGetImageNameAndResourceId(
    _In_ HANDLE RegKey,
    _Out_ PUNICODE_STRING ImageName,
    _Out_ PULONG_PTR ResourceId,
    _Out_ PULONG ValueType)
{
    PKEY_VALUE_PARTIAL_INFORMATION Image, Resource;
    UNICODE_STRING Name;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(ImageName, sizeof(*ImageName));
    *ResourceId = 0;
    Status = KspQueryRegistryValue(RegKey, L"Image", &Image);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KspCopyText(Image, L"\\SystemRoot\\system32\\drivers\\", ImageName);
    ExFreePoolWithTag(Image, KSP_REGISTRY_TAG);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = KspQueryRegistryValue(RegKey, L"ResourceId", &Resource);
    if (NT_SUCCESS(Status))
    {
        *ValueType = Resource->Type;
        if (Resource->Type == REG_DWORD && Resource->DataLength == sizeof(ULONG))
        {
            *ResourceId = *(PULONG)Resource->Data;
        }
        else
        {
            Status = KspCopyText(Resource, L"", &Name);
            if (NT_SUCCESS(Status))
                *ResourceId = (ULONG_PTR)Name.Buffer;
        }
        ExFreePoolWithTag(Resource, KSP_REGISTRY_TAG);
    }
    if (!NT_SUCCESS(Status))
        RtlFreeUnicodeString(ImageName);
    return Status;
}

NTSTATUS
NTAPI
KsMapModuleName(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ PUNICODE_STRING ModuleName,
    _Out_ PUNICODE_STRING ImageName,
    _Out_ PULONG_PTR ResourceId,
    _Out_ PULONG ValueType)
{
    UNICODE_STRING KeyName = { 0, 0, NULL }, Prefix = RTL_CONSTANT_STRING(L"Modules\\");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE SoftwareKey, ModuleKey;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoOpenDeviceRegistryKey(PhysicalDeviceObject, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &SoftwareKey);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ModuleName->Length > UNICODE_STRING_MAX_BYTES - Prefix.Length)
    {
        ZwClose(SoftwareKey);
        return STATUS_INVALID_PARAMETER;
    }
    KeyName.MaximumLength = Prefix.Length + ModuleName->Length;
    KeyName.Buffer = ExAllocatePoolWithTag(PagedPool, KeyName.MaximumLength, KSP_REGISTRY_TAG);
    if (KeyName.Buffer == NULL)
    {
        ZwClose(SoftwareKey);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyUnicodeString(&KeyName, &Prefix);
    RtlAppendUnicodeStringToString(&KeyName, ModuleName);

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, SoftwareKey, NULL);
    Status = ZwOpenKey(&ModuleKey, KEY_READ, &ObjectAttributes);
    ExFreePoolWithTag(KeyName.Buffer, KSP_REGISTRY_TAG);
    ZwClose(SoftwareKey);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KsGetImageNameAndResourceId(ModuleKey, ImageName, ResourceId, ValueType);
    ZwClose(ModuleKey);
    return Status;
}

NTSTATUS
NTAPI
KsLoadResource(
    _In_ PVOID ImageBase,
    _In_ POOL_TYPE PoolType,
    _In_ ULONG_PTR ResourceName,
    _In_ ULONG ResourceType,
    _Outptr_result_bytebuffer_(*ResourceSize) PVOID *Resource,
    _Out_opt_ PULONG ResourceSize)
{
    LDR_RESOURCE_INFO Info = { ResourceType, ResourceName, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    PVOID Source;
    ULONG Size;
    NTSTATUS Status;

    PAGED_CODE();

    *Resource = NULL;
    if (ResourceSize != NULL)
        *ResourceSize = 0;
    Status = LdrFindResource_U(ImageBase, &Info, RESOURCE_DATA_LEVEL, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LdrAccessResource(ImageBase, Entry, &Source, &Size);
    if (!NT_SUCCESS(Status))
        return Status;

    *Resource = ExAllocatePoolWithTag(PoolType, Size, KSP_REGISTRY_TAG);
    if (*Resource == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*Resource, Source, Size);
    if (ResourceSize != NULL)
        *ResourceSize = Size;
    return STATUS_SUCCESS;
}

/* A pin with a medium of its own is found by the interface of its device and its direction below the key of the medium */
NTSTATUS
NTAPI
KsCacheMedium(
    _In_ PUNICODE_STRING SymbolicLink,
    _In_ PKSPIN_MEDIUM Medium,
    _In_ ULONG PinDirection)
{
    UNICODE_STRING GuidString, Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR Buffer[64];
    HANDLE Cache, Key;
    NTSTATUS Status;
    PWCHAR Link;

    PAGED_CODE();

    /* Every device has the standard medium, which says nothing about the connection */
    if (IsEqualGUID(&Medium->Set, &KSMEDIUMSETID_Standard) || IsEqualGUID(&Medium->Set, &GUID_NULL))
        return STATUS_SUCCESS;

    RtlInitUnicodeString(&Name, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\MediumCache");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateKey(&Cache, KEY_WRITE, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlStringFromGUID(&Medium->Set, &GuidString);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Cache);
        return Status;
    }
    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    Status = RtlUnicodeStringPrintf(&Name, L"%wZ-%X-%X", &GuidString, Medium->Id, Medium->Flags);
    RtlFreeUnicodeString(&GuidString);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Cache, NULL);
        Status = ZwCreateKey(&Key, KEY_WRITE, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    }
    ZwClose(Cache);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Programs read the value, so it has the name of the interface that they use */
    Status = STATUS_INSUFFICIENT_RESOURCES;
    Link = ExAllocatePoolWithTag(PagedPool, SymbolicLink->Length + sizeof(WCHAR), KSP_REGISTRY_TAG);
    if (Link != NULL)
    {
        RtlCopyMemory(Link, SymbolicLink->Buffer, SymbolicLink->Length);
        Link[SymbolicLink->Length / sizeof(WCHAR)] = UNICODE_NULL;
        if (SymbolicLink->Length >= 4 * sizeof(WCHAR) && Link[1] == L'?')
            Link[1] = L'\\';
        RtlInitUnicodeString(&Name, Link);
        Status = ZwSetValueKey(Key, &Name, 0, REG_DWORD, &PinDirection, sizeof(PinDirection));
        ExFreePoolWithTag(Link, KSP_REGISTRY_TAG);
    }
    ZwClose(Key);
    return Status;
}

/* Every value holds the header of one property set and its properties, whatever the name of the value */
static
NTSTATUS
KspApplyValues(
    _In_ PFILE_OBJECT FileObject,
    _In_ HANDLE Key)
{
    PKEY_VALUE_FULL_INFORMATION Value;
    const KSPROPERTY_SERIALHDR *Header;
    ULONG Index, Length, Returned;
    KSPROPERTY Property;
    NTSTATUS Status;

    for (Index = 0; ; Index++)
    {
        Status = ZwEnumerateValueKey(Key, Index, KeyValueFullInformation, NULL, 0, &Length);
        if (Status == STATUS_NO_MORE_ENTRIES)
            return STATUS_SUCCESS;
        if (Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
            return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
        Value = ExAllocatePoolWithTag(PagedPool, Length, KSP_REGISTRY_TAG);
        if (Value == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = ZwEnumerateValueKey(Key, Index, KeyValueFullInformation, Value, Length, &Length);
        if (NT_SUCCESS(Status) && (Value->Type != REG_BINARY || Value->DataLength < sizeof(*Header)))
            Status = STATUS_INVALID_PARAMETER;
        if (NT_SUCCESS(Status))
        {
            Header = (const KSPROPERTY_SERIALHDR *)((PUCHAR)Value + Value->DataOffset);
            RtlCopyMemory(&Property.Set, &Header->PropertySet, sizeof(Property.Set));
            Property.Id = 0;
            Property.Flags = KSPROPERTY_TYPE_UNSERIALIZESET;
            Status = KsSynchronousIoControlDevice(FileObject, KernelMode, IOCTL_KS_PROPERTY, &Property, sizeof(Property),
                                                  (PVOID)Header, Value->DataLength, &Returned);
        }
        ExFreePoolWithTag(Value, KSP_REGISTRY_TAG);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

NTSTATUS
NTAPI
KsUnserializeObjectPropertiesFromRegistry(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ HANDLE ParentKey,
    _In_opt_ PUNICODE_STRING RegistryPath)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Key = ParentKey;
    NTSTATUS Status;

    PAGED_CODE();

    if (ParentKey == NULL && RegistryPath == NULL)
        return STATUS_INVALID_PARAMETER;
    if (RegistryPath != NULL)
    {
        InitializeObjectAttributes(&ObjectAttributes, RegistryPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, ParentKey, NULL);
        Status = ZwOpenKey(&Key, KEY_READ, &ObjectAttributes);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = KspApplyValues(FileObject, Key);
    if (RegistryPath != NULL)
        ZwClose(Key);
    return Status;
}
