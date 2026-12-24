/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the registry entries of the audio endpoints up to date
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "audioservice.h"
#include "listen.h"
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>

const WCHAR AudioServiceName[] = L"AudioEndpointBuilder";

static IMMDeviceEnumerator *Enumerator;

static HRESULT STDMETHODCALLTYPE
ClientQueryInterface(IMMNotificationClient *Client, REFIID InterfaceId, VOID **Object)
{
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IMMNotificationClient))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    *Object = Client;
    return S_OK;
}

/* The client is a static object, so nothing counts its references */
static ULONG STDMETHODCALLTYPE
ClientReference(IMMNotificationClient *Client)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE
ClientStateChanged(IMMNotificationClient *Client, PCWSTR Id, DWORD State)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ClientDeviceChanged(IMMNotificationClient *Client, PCWSTR Id)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ClientDefaultChanged(IMMNotificationClient *Client, EDataFlow Flow, ERole Role, PCWSTR Id)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ClientPropertyChanged(IMMNotificationClient *Client, PCWSTR Id, const PROPERTYKEY Key)
{
    return S_OK;
}

static IMMNotificationClientVtbl ClientMethods =
{
    ClientQueryInterface,
    ClientReference,
    ClientReference,
    ClientStateChanged,
    ClientDeviceChanged,
    ClientDeviceChanged,
    ClientDefaultChanged,
    ClientPropertyChanged
};

static IMMNotificationClient NotificationClient = { &ClientMethods };

/* The enumerator writes an entry for every endpoint, and with a client registered it follows the changes too */
DWORD
AudioServiceStart(VOID)
{
    HRESULT Result;

    Result = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(Result))
        return HRESULT_CODE(Result);

    Result = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                              &IID_IMMDeviceEnumerator, (VOID **)&Enumerator);
    if (SUCCEEDED(Result))
    {
        Result = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &NotificationClient);
        if (SUCCEEDED(Result))
        {
            ListenStart();
            return NO_ERROR;
        }

        IMMDeviceEnumerator_Release(Enumerator);
        Enumerator = NULL;
    }

    CoUninitialize();
    return HRESULT_CODE(Result);
}

VOID
AudioServiceStop(VOID)
{
    ListenStop();
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &NotificationClient);
    IMMDeviceEnumerator_Release(Enumerator);
    Enumerator = NULL;
    CoUninitialize();
}

VOID
AudioServiceUpdate(VOID)
{
    ListenUpdate();
}
