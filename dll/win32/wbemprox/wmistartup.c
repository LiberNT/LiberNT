/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Startup information of the processes Win32_Process.Create starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"

#define WMI_STARTED 0
#define WMI_UNKNOWN_FAILURE 8
#define WMI_INVALID_PARAMETER 21

#define WMI_CREATE_FLAGS (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS | CREATE_SUSPENDED | DETACHED_PROCESS | \
                          CREATE_NEW_CONSOLE | CREATE_NEW_PROCESS_GROUP | CREATE_UNICODE_ENVIRONMENT | \
                          CREATE_DEFAULT_ERROR_MODE)

static BOOL
WmiReadNumber(IWbemClassObject *Object, const WCHAR *Name, DWORD *Number)
{
    VARIANT Value;
    BOOL Found;

    VariantInit(&Value);
    Found = SUCCEEDED(IWbemClassObject_Get(Object, Name, 0, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4;
    if (Found)
        *Number = V_I4(&Value);
    VariantClear(&Value);
    return Found;
}

static UINT32
WmiReadPair(IWbemClassObject *Object, const WCHAR *First, const WCHAR *Second, DWORD Flag, DWORD *FirstNumber,
            DWORD *SecondNumber, DWORD *Flags)
{
    BOOL HasFirst = WmiReadNumber(Object, First, FirstNumber);
    BOOL HasSecond = WmiReadNumber(Object, Second, SecondNumber);

    if (HasFirst != HasSecond)
        return WMI_INVALID_PARAMETER;
    if (HasFirst)
        *Flags |= Flag;
    return WMI_STARTED;
}

static UINT32
WmiReadWindow(IWbemClassObject *Object, STARTUPINFOW *Info)
{
    DWORD Number;
    UINT32 Result;

    if (WmiReadNumber(Object, L"ShowWindow", &Number))
    {
        Info->wShowWindow = (WORD)Number;
        Info->dwFlags |= STARTF_USESHOWWINDOW;
    }
    if (WmiReadNumber(Object, L"FillAttribute", &Info->dwFillAttribute))
        Info->dwFlags |= STARTF_USEFILLATTRIBUTE;
    Result = WmiReadPair(Object, L"X", L"Y", STARTF_USEPOSITION, &Info->dwX, &Info->dwY, &Info->dwFlags);
    if (Result == WMI_STARTED)
        Result = WmiReadPair(Object, L"XSize", L"YSize", STARTF_USESIZE, &Info->dwXSize, &Info->dwYSize,
                             &Info->dwFlags);
    if (Result == WMI_STARTED)
        Result = WmiReadPair(Object, L"XCountChars", L"YCountChars", STARTF_USECOUNTCHARS, &Info->dwXCountChars,
                             &Info->dwYCountChars, &Info->dwFlags);
    return Result;
}

static UINT32
WmiReadFlags(IWbemClassObject *Object, DWORD *Flags)
{
    DWORD Number;

    if (WmiReadNumber(Object, L"CreateFlags", &Number))
    {
        if (Number & ~WMI_CREATE_FLAGS)
            return WMI_INVALID_PARAMETER;
        *Flags = Number;
    }
    if (!WmiReadNumber(Object, L"PriorityClass", &Number))
        return WMI_STARTED;
    switch (Number)
    {
        case NORMAL_PRIORITY_CLASS:
        case IDLE_PRIORITY_CLASS:
        case HIGH_PRIORITY_CLASS:
        case REALTIME_PRIORITY_CLASS:
        case BELOW_NORMAL_PRIORITY_CLASS:
        case ABOVE_NORMAL_PRIORITY_CLASS:
            *Flags |= Number;
            return WMI_STARTED;
        default:
            return WMI_INVALID_PARAMETER;
    }
}

static UINT32
WmiReadTitle(IWbemClassObject *Object, WMI_STARTUP *Startup)
{
    VARIANT Value;

    VariantInit(&Value);
    if (SUCCEEDED(IWbemClassObject_Get(Object, L"Title", 0, &Value, NULL, NULL)) && V_VT(&Value) == VT_BSTR &&
        !(Startup->Info.lpTitle = wcsdup(V_BSTR(&Value))))
    {
        VariantClear(&Value);
        return WMI_UNKNOWN_FAILURE;
    }
    VariantClear(&Value);
    return WMI_STARTED;
}

static UINT32
WmiBuildEnvironment(BSTR *Entries, ULONG Count, WCHAR **Environment)
{
    SIZE_T Length = 2;
    WCHAR *Next;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (!Entries[i] || !wcschr(Entries[i], '='))
            return WMI_INVALID_PARAMETER;
        Length += wcslen(Entries[i]) + 1;
    }
    if (!(*Environment = calloc(Length, sizeof(WCHAR))))
        return WMI_UNKNOWN_FAILURE;
    for (i = 0, Next = *Environment; i < Count; i++)
    {
        wcscpy(Next, Entries[i]);
        Next += wcslen(Next) + 1;
    }
    assert(Next + 2 == *Environment + Length);
    return WMI_STARTED;
}

static UINT32
WmiReadEnvironment(IWbemClassObject *Object, WMI_STARTUP *Startup)
{
    UINT32 Result = WMI_STARTED;
    LONG Lower, Upper;
    BSTR *Entries;
    VARIANT Value;

    VariantInit(&Value);
    if (SUCCEEDED(IWbemClassObject_Get(Object, L"EnvironmentVariables", 0, &Value, NULL, NULL)) &&
        V_VT(&Value) == (VT_BSTR | VT_ARRAY))
    {
        if (FAILED(SafeArrayGetLBound(V_ARRAY(&Value), 1, &Lower)) ||
            FAILED(SafeArrayGetUBound(V_ARRAY(&Value), 1, &Upper)) ||
            FAILED(SafeArrayAccessData(V_ARRAY(&Value), (void **)&Entries)))
        {
            Result = WMI_UNKNOWN_FAILURE;
        }
        else
        {
            assert(Upper - Lower + 1 >= 0);
            Result = WmiBuildEnvironment(Entries, Upper - Lower + 1, &Startup->Environment);
            SafeArrayUnaccessData(V_ARRAY(&Value));
        }
    }
    VariantClear(&Value);
    return Result;
}

UINT32
WmiReadStartup(const VARIANT *Value, WMI_STARTUP *Startup)
{
    IWbemClassObject *Object;
    UINT32 Result;

    memset(Startup, 0, sizeof(*Startup));
    Startup->Info.cb = sizeof(Startup->Info);
    if (V_VT(Value) == VT_UNKNOWN && V_UNKNOWN(Value))
    {
        if (FAILED(IUnknown_QueryInterface(V_UNKNOWN(Value), &IID_IWbemClassObject, (void **)&Object)))
            return WMI_INVALID_PARAMETER;
        /* TODO: the ErrorMode and WinstationDesktop properties */
        Result = WmiReadWindow(Object, &Startup->Info);
        if (Result == WMI_STARTED)
            Result = WmiReadFlags(Object, &Startup->Flags);
        if (Result == WMI_STARTED)
            Result = WmiReadTitle(Object, Startup);
        if (Result == WMI_STARTED)
            Result = WmiReadEnvironment(Object, Startup);
        IWbemClassObject_Release(Object);
        if (Result != WMI_STARTED)
            return Result;
    }
    Startup->Flags |= CREATE_UNICODE_ENVIRONMENT;
    if (!(Startup->Flags & DETACHED_PROCESS))
        Startup->Flags |= CREATE_NEW_CONSOLE;
    return WMI_STARTED;
}

void
WmiFreeStartup(WMI_STARTUP *Startup)
{
    free(Startup->Info.lpTitle);
    free(Startup->Environment);
    memset(Startup, 0, sizeof(*Startup));
}
