/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the object a method is called on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wbemcli.h>
#include <wchar.h>
#include "wbemprox_private.h"

typedef struct _WMI_INSTANCE_METHOD
{
    const WCHAR *Class;
    const WCHAR *Method;
} WMI_INSTANCE_METHOD;

static const WMI_INSTANCE_METHOD InstanceMethods[] =
{
    { L"Win32_Process", L"GetOwner" },
    { L"Win32_Process", L"GetOwnerSid" },
    { L"Win32_Process", L"Terminate" },
    { L"Win32_Service", L"PauseService" },
    { L"Win32_Service", L"ResumeService" },
    { L"Win32_Service", L"StartService" },
    { L"Win32_Service", L"StopService" },
    { L"Win32_SystemDriver", L"PauseService" },
    { L"Win32_SystemDriver", L"ResumeService" },
    { L"Win32_SystemDriver", L"StartService" },
    { L"Win32_SystemDriver", L"StopService" }
};

HRESULT
WmiCheckMethodTarget(const WCHAR *Class, const WCHAR *Method, BOOL HasKeys, UINT Objects)
{
    ULONG i;

    if (HasKeys)
        return Objects ? S_OK : WBEM_E_NOT_FOUND;
    for (i = 0; i < ARRAYSIZE(InstanceMethods); i++)
    {
        if (!_wcsicmp(InstanceMethods[i].Class, Class) && !_wcsicmp(InstanceMethods[i].Method, Method))
            return WBEM_E_INVALID_METHOD_PARAMETERS;
    }
    return S_OK;
}
