/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry key objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

class CRegistryKey : public IRegistryKey, public CUnknown
{
private:
    HANDLE m_Key;
    BOOLEAN m_Deleted;

public:
    DECLARE_STD_UNKNOWN();

    CRegistryKey(_In_opt_ PUNKNOWN OuterUnknown, _In_ HANDLE Key) : CUnknown(OuterUnknown), m_Key(Key), m_Deleted(FALSE)
    {
    }

    ~CRegistryKey()
    {
        if (m_Key != NULL)
            ZwClose(m_Key);
    }

    IMP_IRegistryKey;
};

STDMETHODIMP_(NTSTATUS)
CRegistryKey::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return PcpQueryInterface<IRegistryKey>(this, IID_IRegistryKey, InterfaceId, Interface);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::QueryKey(
    _In_ KEY_INFORMATION_CLASS KeyInformationClass,
    _Out_ PVOID KeyInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength)
{
    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return ZwQueryKey(m_Key, KeyInformationClass, KeyInformation, Length, ResultLength);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::EnumerateKey(
    _In_ ULONG Index,
    _In_ KEY_INFORMATION_CLASS KeyInformationClass,
    _Out_ PVOID KeyInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength)
{
    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return ZwEnumerateKey(m_Key, Index, KeyInformationClass, KeyInformation, Length, ResultLength);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::QueryValueKey(
    _In_ PUNICODE_STRING ValueName,
    _In_ KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
    _Out_ PVOID KeyValueInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength)
{
    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return ZwQueryValueKey(m_Key, ValueName, KeyValueInformationClass, KeyValueInformation, Length, ResultLength);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::EnumerateValueKey(
    _In_ ULONG Index,
    _In_ KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
    _Out_ PVOID KeyValueInformation,
    _In_ ULONG Length,
    _Out_ PULONG ResultLength)
{
    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return ZwEnumerateValueKey(m_Key, Index, KeyValueInformationClass, KeyValueInformation, Length, ResultLength);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::SetValueKey(
    _In_opt_ PUNICODE_STRING ValueName,
    _In_ ULONG Type,
    _In_ PVOID Data,
    _In_ ULONG DataSize)
{
    UNICODE_STRING Default = { 0, 0, NULL };

    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return ZwSetValueKey(m_Key, ValueName != NULL ? ValueName : &Default, 0, Type, Data, DataSize);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::QueryRegistryValues(
    _In_ PRTL_QUERY_REGISTRY_TABLE QueryTable,
    _In_opt_ PVOID Context)
{
    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    return RtlQueryRegistryValues(RTL_REGISTRY_HANDLE, static_cast<PCWSTR>(m_Key), QueryTable, Context, NULL);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::NewSubKey(
    _Out_ IRegistryKey **RegistrySubKey,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ PUNICODE_STRING SubKeyName,
    _In_ ULONG CreateOptions,
    _Out_opt_ PULONG Disposition)
{
    OBJECT_ATTRIBUTES Attributes;

    PAGED_CODE();
    *RegistrySubKey = NULL;
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    InitializeObjectAttributes(&Attributes, SubKeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, m_Key, NULL);
    return PcNewRegistryKey(RegistrySubKey, OuterUnknown, GeneralRegistryKey, DesiredAccess, NULL, NULL, &Attributes, CreateOptions, Disposition);
}

STDMETHODIMP_(NTSTATUS)
CRegistryKey::DeleteKey()
{
    NTSTATUS Status;

    PAGED_CODE();
    if (m_Deleted)
        return STATUS_INVALID_HANDLE;
    Status = ZwDeleteKey(m_Key);
    if (NT_SUCCESS(Status))
        m_Deleted = TRUE;
    return Status;
}

NTSTATUS
PcpWrapRegistryKey(
    _Out_ PREGISTRYKEY *OutRegistryKey,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ HANDLE Key)
{
    CRegistryKey *Object = new(PagedPool, PCP_TAG) CRegistryKey(OuterUnknown, Key);

    if (Object == NULL)
        ZwClose(Key);
    return PcpReturnNew<CRegistryKey, IRegistryKey>(Object, STATUS_SUCCESS, OutRegistryKey);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewRegistryKey(
    _Out_ PREGISTRYKEY *OutRegistryKey,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ ULONG RegistryKeyType,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ PVOID DeviceObject,
    _In_opt_ PVOID SubDevice,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ ULONG CreateOptions,
    _Out_opt_ PULONG Disposition)
{
    PDEVICE_OBJECT Pdo;
    ULONG KeyType;
    NTSTATUS Status;
    HANDLE Key;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(SubDevice);

    *OutRegistryKey = NULL;
    switch (RegistryKeyType)
    {
        case GeneralRegistryKey:
            if (ObjectAttributes == NULL)
                return STATUS_INVALID_PARAMETER;
            Status = ZwCreateKey(&Key, DesiredAccess, ObjectAttributes, 0, NULL, CreateOptions, Disposition);
            return NT_SUCCESS(Status) ? PcpWrapRegistryKey(OutRegistryKey, OuterUnknown, Key) : Status;
        case DeviceRegistryKey:
            KeyType = PLUGPLAY_REGKEY_DEVICE;
            break;
        case DriverRegistryKey:
            KeyType = PLUGPLAY_REGKEY_DRIVER;
            break;
        case HwProfileRegistryKey:
            KeyType = PLUGPLAY_REGKEY_DEVICE | PLUGPLAY_REGKEY_CURRENT_HWPROFILE;
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }
    if (DeviceObject == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = PcGetPhysicalDeviceObject(static_cast<PDEVICE_OBJECT>(DeviceObject), &Pdo);
    if (NT_SUCCESS(Status))
        Status = IoOpenDeviceRegistryKey(Pdo, KeyType, DesiredAccess, &Key);
    return NT_SUCCESS(Status) ? PcpWrapRegistryKey(OutRegistryKey, OuterUnknown, Key) : Status;
}
