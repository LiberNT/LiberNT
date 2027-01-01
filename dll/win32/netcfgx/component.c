/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A network component with its names, its parameters and its property pages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define CONTROL_KEY L"SYSTEM\\CurrentControlSet\\Control\\"
#define SERVICES_KEY L"SYSTEM\\CurrentControlSet\\Services\\"
#define GUID_TEXT_LENGTH 39
#define MAX_KEY_PATH 512

static
COMPONENT *
FromComponent(
    _In_ INetCfgComponent *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT, Component);
}

static
COMPONENT *
FromPrivate(
    _In_ INetCfgComponentPrivate *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT, Private);
}

static
BOOL
IsAdapter(
    _In_ const COMPONENT *Component)
{
    return IsAdapterClass(&Component->ClassGuid);
}

/* What is not there becomes an empty text */
HRESULT
CopyText(
    _In_opt_ PCWSTR Text,
    _Out_ LPWSTR *Copy)
{
    SIZE_T Size;

    if (Text == NULL)
        Text = L"";
    Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    *Copy = CoTaskMemAlloc(Size);
    if (*Copy == NULL)
        return E_OUTOFMEMORY;

    CopyMemory(*Copy, Text, Size);
    return S_OK;
}

HRESULT
CheckComponent(
    _In_ const COMPONENT *Component)
{
    if (!Component->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;
    return Component->Present ? S_OK : E_UNEXPECTED;
}

static
HRESULT
GetText(
    _In_ INetCfgComponent *Interface,
    _In_ COMPONENT_TEXT Text,
    _Out_ LPWSTR *Copy)
{
    const COMPONENT *Component = FromComponent(Interface);
    HRESULT hr;

    if (Copy == NULL)
        return E_POINTER;
    hr = CheckComponent(Component);
    return FAILED(hr) ? hr : CopyText(Component->Texts[Text], Copy);
}

VOID
ReleaseNotifyObject(
    _Inout_ COMPONENT *Component)
{
    INetCfgComponentPropertyUi *PropertyUi = Component->PropertyUi;
    INetCfgComponentControl *Control = Component->Control;

    Component->PropertyUi = NULL;
    Component->Control = NULL;
    Component->bChanged = FALSE;
    if (PropertyUi != NULL)
        INetCfgComponentPropertyUi_Release(PropertyUi);
    if (Control != NULL)
        INetCfgComponentControl_Release(Control);
}

/* The object is made when it is needed first. S_FALSE for a component that has none */
static
HRESULT
LoadNotifyObject(
    _Inout_ COMPONENT *Component)
{
    CLSID ClassId;
    HRESULT hr;

    if (Component->Control != NULL)
        return S_OK;
    if (Component->Texts[TextNotifyObject] == NULL ||
        FAILED(CLSIDFromString(Component->Texts[TextNotifyObject], &ClassId)))
    {
        return S_FALSE;
    }

    hr = CoCreateInstance(&ClassId, NULL, CLSCTX_INPROC_SERVER, &IID_INetCfgComponentControl,
                          (PVOID *)&Component->Control);
    if (FAILED(hr))
    {
        Component->Control = NULL;
        return hr;
    }

    if (FAILED(INetCfgComponentControl_QueryInterface(Component->Control, &IID_INetCfgComponentPropertyUi,
                                                      (PVOID *)&Component->PropertyUi)))
    {
        Component->PropertyUi = NULL;
    }

    /* TODO: The object is not told about changes, INetCfgComponentNotifyBinding and INetCfgComponentNotifyGlobal */
    hr = INetCfgComponentControl_Initialize(Component->Control, &Component->Component,
                                            &Component->Configuration->Configuration, FALSE);
    if (FAILED(hr))
    {
        ReleaseNotifyObject(Component);
        return hr;
    }
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Component_QueryInterface(
    INetCfgComponent *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    COMPONENT *Component = FromComponent(Interface);

    if (Object == NULL)
        return E_POINTER;

    if (IsEqualIID(InterfaceId, &IID_IUnknown) || IsEqualIID(InterfaceId, &IID_INetCfgComponent))
    {
        *Object = &Component->Component;
    }
    else if (IsEqualIID(InterfaceId, &IID_INetCfgComponentBindings))
    {
        *Object = &Component->Bindings;
    }
    else if (IsEqualIID(InterfaceId, &IID_INetCfgComponentPrivate))
    {
        *Object = &Component->Private;
    }
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    INetCfgComponent_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Component_AddRef(
    INetCfgComponent *Interface)
{
    return INetCfg_AddRef(&FromComponent(Interface)->Configuration->Configuration);
}

static
ULONG
STDMETHODCALLTYPE
Component_Release(
    INetCfgComponent *Interface)
{
    return INetCfg_Release(&FromComponent(Interface)->Configuration->Configuration);
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetDisplayName(
    INetCfgComponent *Interface,
    LPWSTR *DisplayName)
{
    return GetText(Interface, TextDisplayName, DisplayName);
}

static
HRESULT
WriteFriendlyName(
    _In_ PCWSTR DeviceId,
    _In_ PCWSTR Name)
{
    const SIZE_T Size = (wcslen(Name) + 1) * sizeof(WCHAR);
    HDEVINFO Devices = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DEVINFO_DATA Device;
    DWORD Error = ERROR_SUCCESS;

    if (Devices == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    Device.cbSize = sizeof(Device);
    if (!SetupDiOpenDeviceInfoW(Devices, DeviceId, NULL, 0, &Device) ||
        !SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_FRIENDLYNAME, (const BYTE *)Name, (DWORD)Size))
    {
        Error = GetLastError();
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return HRESULT_FROM_WIN32(Error);
}

/* The new name is there at once, neither Apply nor Cancel has a part in it */
static
HRESULT
STDMETHODCALLTYPE
Component_SetDisplayName(
    INetCfgComponent *Interface,
    LPCWSTR DisplayName)
{
    COMPONENT *Component = FromComponent(Interface);
    LPWSTR Copy;
    HRESULT hr;

    if (DisplayName == NULL)
        return E_POINTER;
    if (!IsAdapter(Component))
        return E_NOTIMPL;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;
    if (Component->Configuration->LockHolder == NULL)
        return NETCFG_E_NO_WRITE_LOCK;
    if (Component->Texts[TextDeviceId] == NULL)
        return NETCFG_E_ADAPTER_NOT_FOUND;

    hr = CopyText(DisplayName, &Copy);
    if (FAILED(hr))
        return hr;
    hr = WriteFriendlyName(Component->Texts[TextDeviceId], DisplayName);
    if (FAILED(hr))
    {
        CoTaskMemFree(Copy);
        return hr;
    }

    CoTaskMemFree(Component->Texts[TextDisplayName]);
    Component->Texts[TextDisplayName] = Copy;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetHelpText(
    INetCfgComponent *Interface,
    LPWSTR *HelpText)
{
    /* TODO: A text that names a resource, as in @file,-1 */
    return GetText(Interface, TextHelp, HelpText);
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetId(
    INetCfgComponent *Interface,
    LPWSTR *ComponentId)
{
    return GetText(Interface, TextId, ComponentId);
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetCharacteristics(
    INetCfgComponent *Interface,
    LPDWORD Characteristics)
{
    const COMPONENT *Component = FromComponent(Interface);
    HRESULT hr;

    if (Characteristics == NULL)
        return E_POINTER;

    *Characteristics = 0;
    hr = CheckComponent(Component);
    if (SUCCEEDED(hr))
        *Characteristics = Component->Characteristics;
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetInstanceGuid(
    INetCfgComponent *Interface,
    GUID *InstanceGuid)
{
    const COMPONENT *Component = FromComponent(Interface);
    HRESULT hr;

    if (InstanceGuid == NULL)
        return E_POINTER;

    hr = CheckComponent(Component);
    if (SUCCEEDED(hr))
        *InstanceGuid = Component->InstanceGuid;
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetPnpDevNodeId(
    INetCfgComponent *Interface,
    LPWSTR *DeviceId)
{
    if (!IsAdapter(FromComponent(Interface)))
        return E_NOTIMPL;
    return GetText(Interface, TextDeviceId, DeviceId);
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetClassGuid(
    INetCfgComponent *Interface,
    GUID *ClassGuid)
{
    const COMPONENT *Component = FromComponent(Interface);
    HRESULT hr;

    if (ClassGuid == NULL)
        return E_POINTER;

    ZeroMemory(ClassGuid, sizeof(*ClassGuid));
    hr = CheckComponent(Component);
    if (SUCCEEDED(hr))
        *ClassGuid = Component->ClassGuid;
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetBindName(
    INetCfgComponent *Interface,
    LPWSTR *BindName)
{
    return GetText(Interface, TextBindName, BindName);
}

static
HRESULT
STDMETHODCALLTYPE
Component_GetDeviceStatus(
    INetCfgComponent *Interface,
    ULONG *DeviceStatus)
{
    const COMPONENT *Component = FromComponent(Interface);
    ULONG Status, Problem;
    HRESULT hr;

    if (DeviceStatus == NULL)
        return E_POINTER;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;
    if (!IsAdapter(Component))
        return E_UNEXPECTED;

    if (CM_Get_DevNode_Status(&Status, &Problem, Component->Device, 0) != CR_SUCCESS)
        return NETCFG_E_ADAPTER_NOT_FOUND;
    *DeviceStatus = (Status & DN_HAS_PROBLEM) ? Problem : 0;
    return S_OK;
}

/* An adapter keeps its parameters with its driver, a component with a service there, any other one with itself */
static
HRESULT
FormatParameterPath(
    _In_ const COMPONENT *Component,
    _Out_writes_(Length) PWSTR Path,
    _In_ SIZE_T Length)
{
    WCHAR ClassText[GUID_TEXT_LENGTH];

    if (IsAdapter(Component))
    {
        if (Component->Texts[TextDriverKey] == NULL)
            return NETCFG_E_ADAPTER_NOT_FOUND;
        return StringCchPrintfW(Path, Length, CONTROL_KEY L"Class\\%s", Component->Texts[TextDriverKey]);
    }
    if (Component->Texts[TextService] != NULL)
        return StringCchPrintfW(Path, Length, SERVICES_KEY L"%s\\Parameters", Component->Texts[TextService]);
    if (StringFromGUID2(&Component->ClassGuid, ClassText, ARRAYSIZE(ClassText)) == 0)
        return E_UNEXPECTED;
    return StringCchPrintfW(Path, Length, CONTROL_KEY L"Network\\%s\\%s", ClassText, Component->Texts[TextInstance]);
}

static
HRESULT
STDMETHODCALLTYPE
Component_OpenParamKey(
    INetCfgComponent *Interface,
    HKEY *Key)
{
    const COMPONENT *Component = FromComponent(Interface);
    WCHAR Path[MAX_KEY_PATH];
    LONG Error;
    HRESULT hr;

    if (Key == NULL)
        return E_POINTER;

    *Key = NULL;
    hr = CheckComponent(Component);
    if (SUCCEEDED(hr))
        hr = FormatParameterPath(Component, Path, ARRAYSIZE(Path));
    if (FAILED(hr))
        return hr;

    if (!IsAdapter(Component) && Component->Texts[TextService] != NULL)
        Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, NULL,
                                Key, NULL);
    else
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_WRITE, Key);
    if (Error != ERROR_SUCCESS)
        *Key = NULL;
    return HRESULT_FROM_WIN32(Error);
}

static
HRESULT
ShowPropertySheet(
    _Inout_ COMPONENT *Component,
    _In_ HWND Parent)
{
    HPROPSHEETPAGE *Pages = NULL;
    PROPSHEETHEADERW Header;
    LPCWSTR StartPage = NULL;
    DWORD DefaultPages = 0;
    UINT PageCount = 0;
    INT_PTR Result;
    HRESULT hr;

    hr = INetCfgComponentPropertyUi_MergePropPages(Component->PropertyUi, &DefaultPages, (BYTE **)&Pages, &PageCount,
                                                   Parent, &StartPage);
    if (hr != S_OK || PageCount == 0)
    {
        if (SUCCEEDED(hr))
            CoTaskMemFree(Pages);
        return hr;
    }

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPTITLE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP;
    Header.hwndParent = Parent;
    Header.hInstance = netcfgx_hInstance;
    Header.pszCaption = Component->Texts[TextDisplayName];
    Header.nPages = PageCount;
    Header.u3.phpage = Pages;
    if (StartPage != NULL)
    {
        Header.dwFlags |= PSH_USEPSTARTPAGE;
        Header.u2.pStartPage = StartPage;
    }

    Result = PropertySheetW(&Header);
    CoTaskMemFree(Pages);
    if (Result < 0)
        return E_FAIL;
    if (Result == 0)
    {
        INetCfgComponentPropertyUi_CancelProperties(Component->PropertyUi);
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }

    hr = INetCfgComponentPropertyUi_ApplyProperties(Component->PropertyUi);
    if (SUCCEEDED(hr))
        Component->bChanged = TRUE;
    return SUCCEEDED(hr) ? S_OK : hr;
}

static
HRESULT
STDMETHODCALLTYPE
Component_RaisePropertyUi(
    INetCfgComponent *Interface,
    HWND Parent,
    DWORD Flags,
    IUnknown *Context)
{
    COMPONENT *Component = FromComponent(Interface);
    HRESULT hr;

    if (Flags != NCRP_QUERY_PROPERTY_UI && Flags != NCRP_SHOW_PROPERTY_UI)
        return E_INVALIDARG;
    if (Flags == NCRP_SHOW_PROPERTY_UI && !IsWindow(Parent))
        return E_INVALIDARG;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;

    /* TODO: The pages of a dial-up connection, INetRasConnectionIpUiInfo, need no lock */
    if (Component->Configuration->LockHolder == NULL)
        return NETCFG_E_NO_WRITE_LOCK;
    if (!(Component->Characteristics & NCF_HAS_UI))
        return S_FALSE;

    hr = LoadNotifyObject(Component);
    if (hr != S_OK)
        return hr;
    if (Component->PropertyUi == NULL)
        return S_FALSE;
    if (Flags == NCRP_QUERY_PROPERTY_UI)
        return INetCfgComponentPropertyUi_QueryPropertyUi(Component->PropertyUi, Context);

    if (Context != NULL)
    {
        hr = INetCfgComponentPropertyUi_SetContext(Component->PropertyUi, Context);
        if (FAILED(hr))
            return hr;
    }
    hr = ShowPropertySheet(Component, Parent);
    if (Context != NULL && Component->PropertyUi != NULL)
        INetCfgComponentPropertyUi_SetContext(Component->PropertyUi, NULL);
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Private_QueryInterface(
    INetCfgComponentPrivate *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfgComponent_QueryInterface(&FromPrivate(Interface)->Component, InterfaceId, Object);
}

static
ULONG
STDMETHODCALLTYPE
Private_AddRef(
    INetCfgComponentPrivate *Interface)
{
    return INetCfgComponent_AddRef(&FromPrivate(Interface)->Component);
}

static
ULONG
STDMETHODCALLTYPE
Private_Release(
    INetCfgComponentPrivate *Interface)
{
    return INetCfgComponent_Release(&FromPrivate(Interface)->Component);
}

static
HRESULT
STDMETHODCALLTYPE
Private_QueryNotifyObject(
    INetCfgComponentPrivate *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    COMPONENT *Component = FromPrivate(Interface);
    HRESULT hr;

    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    hr = CheckComponent(Component);
    if (SUCCEEDED(hr))
        hr = LoadNotifyObject(Component);
    if (FAILED(hr))
        return hr;
    return hr == S_OK ? INetCfgComponentControl_QueryInterface(Component->Control, InterfaceId, Object) : E_NOINTERFACE;
}

static INetCfgComponentVtbl ComponentFunctions =
{
    Component_QueryInterface,
    Component_AddRef,
    Component_Release,
    Component_GetDisplayName,
    Component_SetDisplayName,
    Component_GetHelpText,
    Component_GetId,
    Component_GetCharacteristics,
    Component_GetInstanceGuid,
    Component_GetPnpDevNodeId,
    Component_GetClassGuid,
    Component_GetBindName,
    Component_GetDeviceStatus,
    Component_OpenParamKey,
    Component_RaisePropertyUi
};

static INetCfgComponentPrivateVtbl PrivateFunctions =
{
    Private_QueryInterface,
    Private_AddRef,
    Private_Release,
    Private_QueryNotifyObject
};

VOID
InitializeComponent(
    _Out_ COMPONENT *Component,
    _In_ CONFIGURATION *Configuration,
    _In_ const GUID *ClassGuid)
{
    ZeroMemory(Component, sizeof(*Component));
    Component->Component.lpVtbl = &ComponentFunctions;
    Component->Bindings.lpVtbl = &BindingsFunctions;
    Component->Private.lpVtbl = &PrivateFunctions;
    Component->Configuration = Configuration;
    Component->ClassGuid = *ClassGuid;
    Component->pItem = Component;
}
