/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input helpers of the Windows App SDK
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>

#include "private.h"

typedef struct _INPUT_OBJECT
{
    const void *Table;
    LONG References;
    INT ActivatePolicy;
    INT EatPolicy;
} INPUT_OBJECT;

static ULONG WINAPI
InputObject_AddRef(INPUT_OBJECT *This)
{
    return InterlockedIncrement(&This->References);
}

static ULONG WINAPI
InputObject_Release(INPUT_OBJECT *This)
{
    ULONG References = InterlockedDecrement(&This->References);

    if (References == 0)
        free(This);
    return References;
}

static HRESULT WINAPI
InputObject_QueryInterface(INPUT_OBJECT *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    InputObject_AddRef(This);
    *Object = This;
    return S_OK;
}

static HRESULT
CreateInputObject(const void *Table, void **Object)
{
    INPUT_OBJECT *This = calloc(1, sizeof(*This));

    *Object = This;
    if (!This)
        return E_OUTOFMEMORY;
    This->Table = Table;
    This->References = 1;
    return S_OK;
}

static HRESULT WINAPI
Configuration_PutActivatePolicy(INPUT_OBJECT *This, INT Policy)
{
    This->ActivatePolicy = Policy;
    return S_OK;
}

static HRESULT WINAPI
Configuration_GetActivatePolicy(INPUT_OBJECT *This, INT *Policy)
{
    *Policy = This->ActivatePolicy;
    return S_OK;
}

static HRESULT WINAPI
Configuration_PutEatPolicy(INPUT_OBJECT *This, INT Policy)
{
    This->EatPolicy = Policy;
    return S_OK;
}

static HRESULT WINAPI
Configuration_GetEatPolicy(INPUT_OBJECT *This, INT *Policy)
{
    *Policy = This->EatPolicy;
    return S_OK;
}

static const void * const SiteTable[] =
{
    InputObject_QueryInterface,
    InputObject_AddRef,
    InputObject_Release
};

static const void * const ConfigurationTable[] =
{
    InputObject_QueryInterface,
    InputObject_AddRef,
    InputObject_Release,
    Configuration_PutActivatePolicy,
    Configuration_GetActivatePolicy,
    Configuration_PutEatPolicy,
    Configuration_GetEatPolicy
};

/* TODO: the site is not connected to the input sink yet, it only carries its activation configuration */
HRESULT __cdecl
InputPrivates_InputSite_GetForInputSink(HANDLE Sink, IUnknown **Site)
{
    UNREFERENCED_PARAMETER(Sink);
    return CreateInputObject(SiteTable, (void **)Site);
}

/* TODO: win32k does not read the policies */
HRESULT __cdecl
InputPrivates_GetActivationConfiguration(IUnknown *Site, void **Configuration)
{
    UNREFERENCED_PARAMETER(Site);
    return CreateInputObject(ConfigurationTable, Configuration);
}

/* Windows 11 takes any window and any value */
/* TODO: pass it to the touch keyboard, which has no predictions yet */
HRESULT
__cdecl
TextInput_SetTextPrediction(
    _In_ HWND Window,
    _In_ INT Enabled)
{
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Enabled);

    return S_OK;
}

/* TODO: the touch keyboard has one look only */
HRESULT
__cdecl
TextInput_SetKeyboardSkin(
    _In_ INT Skin,
    _In_ HWND Window)
{
    UNREFERENCED_PARAMETER(Window);

    return (UINT)Skin <= 1 ? S_OK : E_INVALIDARG;
}
