/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the queries for events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wchar.h>
#include "wmirepo.h"

/* TODO: nothing reports these events yet, a query for them only waits */
static const WCHAR *const ProviderEvents[] =
{
    L"RegistryKeyChangeEvent",
    L"RegistryTreeChangeEvent",
    L"RegistryValueChangeEvent",
    L"Win32_ComputerShutdownEvent",
    L"Win32_DeviceChangeEvent",
    L"Win32_IP4RouteTableEvent",
    L"Win32_ModuleLoadTrace",
    L"Win32_PowerManagementEvent",
    L"Win32_ProcessStartTrace",
    L"Win32_ProcessStopTrace",
    L"Win32_ProcessTrace",
    L"Win32_SystemConfigurationChangeEvent",
    L"Win32_ThreadStartTrace",
    L"Win32_ThreadStopTrace",
    L"Win32_ThreadTrace",
    L"Win32_VolumeChangeEvent"
};

static BOOL
WmiIsProviderEvent(const WCHAR *Class)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(ProviderEvents); i++)
    {
        if (!_wcsicmp(ProviderEvents[i], Class))
            return TRUE;
    }
    return FALSE;
}

static HRESULT
WmiCheckEventClass(IWbemServices *Services, const WCHAR *Class)
{
    IWbemClassObject *Object = NULL;
    BSTR Path;
    HRESULT hr;

    if (!wcsncmp(Class, L"__", 2) || WmiIsProviderEvent(Class))
        return S_FALSE;
    Path = SysAllocString(Class);
    if (!Path)
        return WBEM_E_OUT_OF_MEMORY;
    hr = IWbemServices_GetObject(Services, Path, 0, NULL, &Object, NULL);
    SysFreeString(Path);
    if (hr == WBEM_E_NOT_FOUND)
        return WBEM_E_INVALID_CLASS;
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_InheritsFrom(Object, L"__Event") == S_OK ? S_FALSE : WBEM_E_NOT_EVENT_CLASS;
    IWbemClassObject_Release(Object);
    return hr;
}

HRESULT
WmiCheckEventQuery(IWbemServices *Services, const WCHAR *Language, const WCHAR *Text)
{
    WMI_QUERY *Query;
    HRESULT hr;

    if (!Language || !Text)
        return WBEM_E_INVALID_PARAMETER;
    if (_wcsicmp(Language, L"WQL"))
        return WBEM_E_INVALID_QUERY_TYPE;
    hr = WmiCheckInstanceEventQuery(Text);
    if (hr != S_FALSE)
        return hr;
    hr = WmiParseEventQuery(Text, &Query);
    if (FAILED(hr))
        return hr;
    hr = WmiCheckEventClass(Services, WmiQueryClass(Query));
    WmiFreeQuery(Query);
    return hr;
}
