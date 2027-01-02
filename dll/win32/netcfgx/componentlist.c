/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads the installed components and adapters into the list of a configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define NETWORK_KEY L"SYSTEM\\CurrentControlSet\\Control\\Network\\"
#define SERVICES_KEY L"SYSTEM\\CurrentControlSet\\Services\\"
#define MAX_KEY_NAME 256
#define MAX_KEY_PATH 512

typedef struct
{
    COMPONENT_TEXT Text;
    PCWSTR SubKey;
    PCWSTR Name;
} TEXT_VALUE;

static const TEXT_VALUE SoftwareValues[] =
{
    { TextId, NULL, L"ComponentId" },
    { TextDisplayName, NULL, L"Description" },
    { TextHelp, L"Ndi", L"HelpText" },
    { TextBindName, L"Ndi", L"BindForm" },
    { TextService, L"Ndi", L"Service" },
    { TextNotifyObject, L"Ndi", L"ClsID" },
    { TextUpperRange, L"Ndi\\Interfaces", L"UpperRange" },
    { TextLowerRange, L"Ndi\\Interfaces", L"LowerRange" },
    { TextFilterMedia, L"Ndi\\Interfaces", L"FilterMediaTypes" }
};

static const TEXT_VALUE AdapterValues[] =
{
    { TextInstance, NULL, L"NetCfgInstanceId" },
    { TextBindName, NULL, L"NetCfgInstanceId" },
    { TextId, NULL, L"ComponentId" },
    { TextUpperRange, L"Ndi\\Interfaces", L"UpperRange" },
    { TextLowerRange, L"Ndi\\Interfaces", L"LowerRange" }
};

/* In the order of the list. The adapters have devices and no key */
static const struct
{
    const GUID *ClassGuid;
    PCWSTR Key;
} Classes[] =
{
    { &GUID_DEVCLASS_NETSERVICE, NETWORK_KEY L"{4D36E974-E325-11CE-BFC1-08002BE10318}" },
    { &GUID_DEVCLASS_NET, NULL },
    { &GUID_DEVCLASS_NETTRANS, NETWORK_KEY L"{4D36E975-E325-11CE-BFC1-08002BE10318}" },
    { &GUID_DEVCLASS_NETCLIENT, NETWORK_KEY L"{4D36E973-E325-11CE-BFC1-08002BE10318}" }
};

BOOL
IsAdapterClass(
    _In_ const GUID *ClassGuid)
{
    return IsEqualGUID(ClassGuid, &GUID_DEVCLASS_NET) || IsEqualGUID(ClassGuid, &GUID_DEVCLASS_INFRARED);
}

static
ULONG
ClassIndex(
    _In_ const GUID *ClassGuid)
{
    ULONG Index = 0;

    while (Index < ARRAYSIZE(Classes) && !IsEqualGUID(ClassGuid, Classes[Index].ClassGuid))
        Index++;
    return Index;
}

BOOL
IsComponentClass(
    _In_ const GUID *ClassGuid)
{
    return IsAdapterClass(ClassGuid) || ClassIndex(ClassGuid) < ARRAYSIZE(Classes);
}

COMPONENT *
NextComponent(
    _In_opt_ COMPONENT *Component,
    _In_opt_ const GUID *ClassGuid)
{
    if (ClassGuid != NULL && IsAdapterClass(ClassGuid))
        ClassGuid = &GUID_DEVCLASS_NET;
    while (Component != NULL &&
           (!Component->Present || (ClassGuid != NULL && !IsEqualGUID(&Component->ClassGuid, ClassGuid))))
    {
        Component = Component->Next;
    }
    return Component;
}

COMPONENT *
FindComponent(
    _In_ const CONFIGURATION *Configuration,
    _In_opt_ const GUID *ClassGuid,
    _In_ PCWSTR ComponentId)
{
    COMPONENT *Component = NextComponent(Configuration->Components, ClassGuid);

    while (Component != NULL &&
           (Component->Texts[TextId] == NULL || *Component->Texts[TextId] == UNICODE_NULL ||
            _wcsicmp(Component->Texts[TextId], ComponentId) != 0))
    {
        Component = NextComponent(Component->Next, ClassGuid);
    }
    return Component;
}

/* NULL if the component belongs to another configuration or to nobody here */
COMPONENT *
FromInterface(
    _In_ const CONFIGURATION *Configuration,
    _In_ const INetCfgComponent *Interface)
{
    COMPONENT *Component = Configuration->Components;

    while (Component != NULL && &Component->Component != Interface)
        Component = Component->Next;
    return Component;
}

static
VOID
FreeComponent(
    _In_ COMPONENT *Component)
{
    ULONG Index;

    for (Index = 0; Index < TextCount; Index++)
        CoTaskMemFree(Component->Texts[Index]);
    CoTaskMemFree(Component);
}

VOID
FreeComponents(
    _Inout_ CONFIGURATION *Configuration)
{
    COMPONENT *Component;

    for (Component = Configuration->Components; Component != NULL; Component = Component->Next)
        ReleaseNotifyObject(Component);
    while ((Component = Configuration->Components) != NULL)
    {
        Configuration->Components = Component->Next;
        FreeComponent(Component);
    }
}

/* A value that is not there or is no text leaves NULL behind and is no error */
static
HRESULT
ReadText(
    _In_ HKEY Key,
    _In_opt_ PCWSTR SubKey,
    _In_ PCWSTR Name,
    _In_ DWORD Type,
    _Out_ PWSTR *Text)
{
    DWORD Size = 0;
    LONG Error = RegGetValueW(Key, SubKey, Name, Type, NULL, NULL, &Size);

    *Text = NULL;
    while (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
    {
        CoTaskMemFree(*Text);
        *Text = CoTaskMemAlloc(Size);
        if (*Text == NULL)
            return E_OUTOFMEMORY;

        Error = RegGetValueW(Key, SubKey, Name, Type, NULL, *Text, &Size);
        if (Error == ERROR_SUCCESS)
            return S_OK;
    }
    CoTaskMemFree(*Text);
    *Text = NULL;
    return S_OK;
}

static
HRESULT
ReadValues(
    _In_ HKEY Key,
    _In_reads_(Count) const TEXT_VALUE *Values,
    _In_ ULONG Count,
    _Inout_ COMPONENT *Component)
{
    DWORD Size = sizeof(Component->Characteristics);
    HRESULT hr = S_OK;
    ULONG Index;

    if (RegGetValueW(Key, NULL, L"Characteristics", RRF_RT_REG_DWORD, NULL, &Component->Characteristics, &Size) !=
        ERROR_SUCCESS)
    {
        Component->Characteristics = 0;
    }
    for (Index = 0; SUCCEEDED(hr) && Index < Count; Index++)
    {
        hr = ReadText(Key, Values[Index].SubKey, Values[Index].Name, RRF_RT_REG_SZ,
                      &Component->Texts[Values[Index].Text]);
    }
    return hr;
}

static
COMPONENT *
NewComponent(
    _In_ CONFIGURATION *Configuration,
    _In_ const GUID *ClassGuid)
{
    COMPONENT *Component = CoTaskMemAlloc(sizeof(*Component));

    if (Component != NULL)
        InitializeComponent(Component, Configuration, ClassGuid);
    return Component;
}

/* Somebody may hold the object of a component that was read before, so it stays and takes the new values over */
static
BOOL
RefreshComponent(
    _In_ const CONFIGURATION *Configuration,
    _In_ COMPONENT *New)
{
    COMPONENT *Known = Configuration->Components;
    PWSTR Text;
    ULONG Index;

    while (Known != NULL && (!IsEqualGUID(&Known->ClassGuid, &New->ClassGuid) ||
                             _wcsicmp(Known->Texts[TextInstance], New->Texts[TextInstance]) != 0))
    {
        Known = Known->Next;
    }
    if (Known == NULL)
        return FALSE;

    for (Index = 0; Index < TextCount; Index++)
    {
        Text = Known->Texts[Index];
        Known->Texts[Index] = New->Texts[Index];
        New->Texts[Index] = Text;
    }
    Known->Characteristics = New->Characteristics;
    Known->Device = New->Device;
    Known->Present = TRUE;
    return TRUE;
}

static
VOID
AddComponent(
    _Inout_ CONFIGURATION *Configuration,
    _In_ COMPONENT *New)
{
    COMPONENT **End = &Configuration->Components;

    if (RefreshComponent(Configuration, New))
    {
        FreeComponent(New);
        return;
    }

    while (*End != NULL && ClassIndex(&(*End)->ClassGuid) <= ClassIndex(&New->ClassGuid))
        End = &(*End)->Next;
    New->Present = TRUE;
    New->Next = *End;
    *End = New;
}

static
HRESULT
ReadBindings(
    _Inout_ COMPONENT *Component)
{
    WCHAR Path[MAX_KEY_PATH];

    if (Component->Texts[TextService] == NULL)
        return S_OK;
    if (Component->Texts[TextBindName] == NULL &&
        FAILED(CopyText(Component->Texts[TextService], &Component->Texts[TextBindName])))
    {
        return E_OUTOFMEMORY;
    }
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), SERVICES_KEY L"%s\\Linkage", Component->Texts[TextService])))
        return S_OK;
    return ReadText(HKEY_LOCAL_MACHINE, Path, L"Bind", RRF_RT_REG_MULTI_SZ, &Component->Texts[TextBindings]);
}

static
HRESULT
ReadSoftwareComponent(
    _Inout_ CONFIGURATION *Configuration,
    _In_ const GUID *ClassGuid,
    _In_ HKEY ClassKey,
    _In_ PCWSTR Instance)
{
    COMPONENT *Component;
    GUID InstanceGuid;
    HRESULT hr;
    HKEY Key;

    /* Other keys are there as well, such as the descriptions */
    if (FAILED(CLSIDFromString(Instance, &InstanceGuid)) ||
        RegOpenKeyExW(ClassKey, Instance, 0, KEY_READ, &Key) != ERROR_SUCCESS)
    {
        return S_OK;
    }

    Component = NewComponent(Configuration, ClassGuid);
    if (Component == NULL)
    {
        RegCloseKey(Key);
        return E_OUTOFMEMORY;
    }

    Component->InstanceGuid = InstanceGuid;
    hr = CopyText(Instance, &Component->Texts[TextInstance]);
    if (SUCCEEDED(hr))
        hr = ReadValues(Key, SoftwareValues, ARRAYSIZE(SoftwareValues), Component);
    if (SUCCEEDED(hr))
        hr = ReadBindings(Component);
    RegCloseKey(Key);

    if (SUCCEEDED(hr))
        AddComponent(Configuration, Component);
    else
        FreeComponent(Component);
    return hr;
}

static
HRESULT
ReadSoftwareClass(
    _Inout_ CONFIGURATION *Configuration,
    _In_ const GUID *ClassGuid,
    _In_ PCWSTR Path)
{
    WCHAR Instance[MAX_KEY_NAME];
    DWORD Index, Length;
    HRESULT hr = S_OK;
    HKEY ClassKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &ClassKey) != ERROR_SUCCESS)
        return S_OK;

    for (Index = 0; SUCCEEDED(hr); Index++)
    {
        Length = ARRAYSIZE(Instance);
        if (RegEnumKeyExW(ClassKey, Index, Instance, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        hr = ReadSoftwareComponent(Configuration, ClassGuid, ClassKey, Instance);
    }
    RegCloseKey(ClassKey);
    return hr;
}

static
HRESULT
ReadDeviceText(
    _In_ HDEVINFO Devices,
    _In_ SP_DEVINFO_DATA *Device,
    _In_ DWORD Property,
    _Out_ PWSTR *Text)
{
    DWORD Size = 0, Type;

    *Text = NULL;
    if (SetupDiGetDeviceRegistryPropertyW(Devices, Device, Property, NULL, NULL, 0, &Size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        return S_OK;
    }

    *Text = CoTaskMemAlloc(Size + sizeof(WCHAR));
    if (*Text == NULL)
        return E_OUTOFMEMORY;

    ZeroMemory(*Text, Size + sizeof(WCHAR));
    if (!SetupDiGetDeviceRegistryPropertyW(Devices, Device, Property, &Type, (PBYTE)*Text, Size, NULL) ||
        Type != REG_SZ)
    {
        CoTaskMemFree(*Text);
        *Text = NULL;
    }
    return S_OK;
}

/* The name that the user has given, else what the device calls itself */
static
HRESULT
ReadAdapterTexts(
    _In_ HDEVINFO Devices,
    _In_ SP_DEVINFO_DATA *Device,
    _In_ HKEY Key,
    _Inout_ COMPONENT *Component)
{
    WCHAR DeviceId[MAX_DEVICE_ID_LEN + 1];
    PWSTR *Name = &Component->Texts[TextDisplayName];
    HRESULT hr = ReadValues(Key, AdapterValues, ARRAYSIZE(AdapterValues), Component);

    if (SUCCEEDED(hr))
        hr = ReadDeviceText(Devices, Device, SPDRP_DRIVER, &Component->Texts[TextDriverKey]);
    if (SUCCEEDED(hr))
        hr = ReadDeviceText(Devices, Device, SPDRP_FRIENDLYNAME, Name);
    if (SUCCEEDED(hr) && *Name == NULL)
        hr = ReadDeviceText(Devices, Device, SPDRP_DEVICEDESC, Name);
    if (SUCCEEDED(hr) && *Name == NULL)
        hr = ReadText(Key, NULL, L"DriverDesc", RRF_RT_REG_SZ, Name);
    if (SUCCEEDED(hr) && SetupDiGetDeviceInstanceIdW(Devices, Device, DeviceId, ARRAYSIZE(DeviceId), NULL))
        hr = CopyText(DeviceId, &Component->Texts[TextDeviceId]);
    return hr;
}

static
HRESULT
ReadAdapter(
    _Inout_ CONFIGURATION *Configuration,
    _In_ HDEVINFO Devices,
    _In_ SP_DEVINFO_DATA *Device)
{
    HKEY Key = SetupDiOpenDevRegKey(Devices, Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
    COMPONENT *Component;
    HRESULT hr;

    if (Key == INVALID_HANDLE_VALUE)
        return S_OK;

    Component = NewComponent(Configuration, &GUID_DEVCLASS_NET);
    if (Component == NULL)
    {
        RegCloseKey(Key);
        return E_OUTOFMEMORY;
    }

    Component->Device = Device->DevInst;
    hr = ReadAdapterTexts(Devices, Device, Key, Component);
    RegCloseKey(Key);

    /* A device without an instance is not installed as an adapter yet */
    if (SUCCEEDED(hr) && Component->Texts[TextInstance] != NULL &&
        SUCCEEDED(CLSIDFromString(Component->Texts[TextInstance], &Component->InstanceGuid)))
    {
        AddComponent(Configuration, Component);
    }
    else
    {
        FreeComponent(Component);
    }
    return hr;
}

static
HRESULT
ReadAdapters(
    _Inout_ CONFIGURATION *Configuration)
{
    HDEVINFO Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    SP_DEVINFO_DATA Device;
    HRESULT hr = S_OK;
    DWORD Index;

    if (Devices == INVALID_HANDLE_VALUE)
        return S_OK;

    Device.cbSize = sizeof(Device);
    for (Index = 0; SUCCEEDED(hr) && SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
        hr = ReadAdapter(Configuration, Devices, &Device);
    SetupDiDestroyDeviceInfoList(Devices);
    return hr;
}

HRESULT
ReadComponents(
    _Inout_ CONFIGURATION *Configuration)
{
    COMPONENT *Component;
    HRESULT hr = S_OK;
    ULONG Index;

    for (Component = Configuration->Components; Component != NULL; Component = Component->Next)
        Component->Present = FALSE;

    for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Classes); Index++)
    {
        if (Classes[Index].Key != NULL)
            hr = ReadSoftwareClass(Configuration, Classes[Index].ClassGuid, Classes[Index].Key);
        else
            hr = ReadAdapters(Configuration);
    }
    return hr;
}
