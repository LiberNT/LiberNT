/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marshaling of class objects and contexts by value
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <assert.h>
#include "wmirepo.h"

const CLSID CLSID_WmiObjectMarshaler =
    { 0x4590f812, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };

typedef struct _WMI_MARSHAL
{
    IMarshal IMarshal_iface;
    LONG Refs;
    IUnknown *Object;
    WMI_MARSHAL_KIND Kind;
} WMI_MARSHAL;

typedef struct _WMI_MARSHAL_DATA
{
    ULONG Flags;
    ULONG Kind;
    ULONG64 Copy;
    GUID Secret;
} WMI_MARSHAL_DATA;

C_ASSERT(sizeof(WMI_MARSHAL_DATA) == 32);

static INIT_ONCE WmiMarshalSecretOnce = INIT_ONCE_STATIC_INIT;
static GUID WmiMarshalSecret;

static BOOL WINAPI
WmiMarshalCreateSecret(INIT_ONCE *Once, void *Parameter, void **Context)
{
    return SUCCEEDED(CoCreateGuid(&WmiMarshalSecret));
}

static const GUID *
WmiMarshalGetSecret(void)
{
    if (!InitOnceExecuteOnce(&WmiMarshalSecretOnce, WmiMarshalCreateSecret, NULL, NULL))
        return NULL;
    return &WmiMarshalSecret;
}

static inline WMI_MARSHAL *
WmiMarshalFromIface(IMarshal *Iface)
{
    return CONTAINING_RECORD(Iface, WMI_MARSHAL, IMarshal_iface);
}

static HRESULT WINAPI
WmiMarshal_QueryInterface(IMarshal *Iface, REFIID Iid, void **Result)
{
    WMI_MARSHAL *Marshal = WmiMarshalFromIface(Iface);

    if (!Result)
        return E_POINTER;
    if (IsEqualGUID(Iid, &IID_IMarshal) || (!Marshal->Object && IsEqualGUID(Iid, &IID_IUnknown)))
    {
        *Result = Iface;
        IMarshal_AddRef(Iface);
        return S_OK;
    }
    if (Marshal->Object)
        return IUnknown_QueryInterface(Marshal->Object, Iid, Result);
    *Result = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
WmiMarshal_AddRef(IMarshal *Iface)
{
    return InterlockedIncrement(&WmiMarshalFromIface(Iface)->Refs);
}

static ULONG WINAPI
WmiMarshal_Release(IMarshal *Iface)
{
    WMI_MARSHAL *Marshal = WmiMarshalFromIface(Iface);
    LONG Refs = InterlockedDecrement(&Marshal->Refs);

    assert(Refs >= 0);
    if (!Refs)
    {
        if (Marshal->Object)
            IUnknown_Release(Marshal->Object);
        free(Marshal);
    }
    return Refs;
}

static const CLSID *
WmiMarshalClass(WMI_MARSHAL_KIND Kind)
{
    return Kind == WmiMarshalContext ? &CLSID_WbemContext : &CLSID_WmiObjectMarshaler;
}

static BOOL
WmiMarshalContextSupported(DWORD DestContext)
{
    return DestContext == MSHCTX_INPROC || DestContext == MSHCTX_CROSSCTX;
}

static HRESULT WINAPI
WmiMarshal_GetUnmarshalClass(IMarshal *Iface, REFIID Iid, void *Object, DWORD DestContext, void *Reserved,
                             DWORD Flags, CLSID *Clsid)
{
    WMI_MARSHAL *Marshal = WmiMarshalFromIface(Iface);

    if (!Clsid)
        return E_POINTER;
    *Clsid = *WmiMarshalClass(Marshal->Kind);
    return S_OK;
}

static HRESULT WINAPI
WmiMarshal_GetMarshalSizeMax(IMarshal *Iface, REFIID Iid, void *Object, DWORD DestContext, void *Reserved,
                             DWORD Flags, DWORD *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = sizeof(WMI_MARSHAL_DATA);
    return S_OK;
}

static HRESULT
WmiMarshalCopy(WMI_MARSHAL *Marshal, REFIID Iid, IUnknown **Result)
{
    IWbemClassObject *Object, *ObjectCopy = NULL;
    IWbemContext *Context, *ContextCopy = NULL;
    HRESULT hr;

    *Result = NULL;
    if (Marshal->Kind == WmiMarshalContext)
    {
        hr = IUnknown_QueryInterface(Marshal->Object, &IID_IWbemContext, (void **)&Context);
        if (FAILED(hr))
            return hr;
        hr = IWbemContext_Clone(Context, &ContextCopy);
        IWbemContext_Release(Context);
        if (FAILED(hr))
            return hr;
        assert(ContextCopy);
        hr = IWbemContext_QueryInterface(ContextCopy, Iid, (void **)Result);
        IWbemContext_Release(ContextCopy);
        return hr;
    }

    assert(Marshal->Kind == WmiMarshalObject);
    hr = IUnknown_QueryInterface(Marshal->Object, &IID_IWbemClassObject, (void **)&Object);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_Clone(Object, &ObjectCopy);
    IWbemClassObject_Release(Object);
    if (FAILED(hr))
        return hr;
    assert(ObjectCopy);
    hr = IWbemClassObject_QueryInterface(ObjectCopy, Iid, (void **)Result);
    IWbemClassObject_Release(ObjectCopy);
    return hr;
}

static HRESULT WINAPI
WmiMarshal_MarshalInterface(IMarshal *Iface, IStream *Stream, REFIID Iid, void *Object, DWORD DestContext,
                            void *Reserved, DWORD Flags)
{
    WMI_MARSHAL *Marshal = WmiMarshalFromIface(Iface);
    const GUID *Secret = WmiMarshalGetSecret();
    WMI_MARSHAL_DATA Data;
    IUnknown *Copy;
    ULONG Written;
    HRESULT hr;

    if (!Stream)
        return E_INVALIDARG;
    if (!Marshal->Object)
        return E_UNEXPECTED;
    /* TODO: serialize the object for other processes and machines */
    if (!WmiMarshalContextSupported(DestContext))
        return E_NOTIMPL;
    if (!Secret)
        return E_UNEXPECTED;

    hr = WmiMarshalCopy(Marshal, Iid, &Copy);
    if (FAILED(hr))
        return hr;
    Data.Flags = Flags;
    Data.Kind = Marshal->Kind;
    Data.Copy = (ULONG_PTR)Copy;
    Data.Secret = *Secret;
    hr = IStream_Write(Stream, &Data, sizeof(Data), &Written);
    if (SUCCEEDED(hr) && Written != sizeof(Data))
        hr = STG_E_MEDIUMFULL;
    if (FAILED(hr))
        IUnknown_Release(Copy);
    return hr;
}

static HRESULT
WmiMarshalRead(IStream *Stream, WMI_MARSHAL_DATA *Data, BOOL *Trusted)
{
    const GUID *Secret;
    ULONG Read;
    HRESULT hr;

    *Trusted = FALSE;
    if (!Stream)
        return E_INVALIDARG;
    hr = IStream_Read(Stream, Data, sizeof(*Data), &Read);
    if (FAILED(hr))
        return hr;
    if (Read != sizeof(*Data))
        return STG_E_READFAULT;
    Secret = WmiMarshalGetSecret();
    *Trusted = Secret && IsEqualGUID(&Data->Secret, Secret);
    if (*Trusted && (!Data->Copy || (Data->Kind != WmiMarshalObject && Data->Kind != WmiMarshalContext)))
        return STG_E_READFAULT;
    return S_OK;
}

static HRESULT WINAPI
WmiMarshal_UnmarshalInterface(IMarshal *Iface, IStream *Stream, REFIID Iid, void **Result)
{
    WMI_MARSHAL_DATA Data;
    IUnknown *Copy;
    BOOL Trusted;
    HRESULT hr;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    hr = WmiMarshalRead(Stream, &Data, &Trusted);
    if (FAILED(hr))
        return hr;
    if (!Trusted)
        return E_UNEXPECTED;
    Copy = (IUnknown *)(ULONG_PTR)Data.Copy;
    hr = IUnknown_QueryInterface(Copy, Iid, Result);
    if (!(Data.Flags & (MSHLFLAGS_TABLESTRONG | MSHLFLAGS_TABLEWEAK)))
        IUnknown_Release(Copy);
    return hr;
}

static HRESULT WINAPI
WmiMarshal_ReleaseMarshalData(IMarshal *Iface, IStream *Stream)
{
    WMI_MARSHAL_DATA Data;
    BOOL Trusted;
    HRESULT hr;

    hr = WmiMarshalRead(Stream, &Data, &Trusted);
    if (FAILED(hr))
        return hr;
    if (!Trusted)
        return S_OK;
    IUnknown_Release((IUnknown *)(ULONG_PTR)Data.Copy);
    return S_OK;
}

static HRESULT WINAPI
WmiMarshal_DisconnectObject(IMarshal *Iface, DWORD Reserved)
{
    return S_OK;
}

static const IMarshalVtbl WmiMarshalVtbl =
{
    WmiMarshal_QueryInterface,
    WmiMarshal_AddRef,
    WmiMarshal_Release,
    WmiMarshal_GetUnmarshalClass,
    WmiMarshal_GetMarshalSizeMax,
    WmiMarshal_MarshalInterface,
    WmiMarshal_UnmarshalInterface,
    WmiMarshal_ReleaseMarshalData,
    WmiMarshal_DisconnectObject
};

HRESULT
WmiMarshalCreate(IUnknown *Object, WMI_MARSHAL_KIND Kind, void **Result)
{
    WMI_MARSHAL *Marshal;

    assert(Kind == WmiMarshalObject || Kind == WmiMarshalContext);
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    Marshal = malloc(sizeof(*Marshal));
    if (!Marshal)
        return E_OUTOFMEMORY;
    Marshal->IMarshal_iface.lpVtbl = &WmiMarshalVtbl;
    Marshal->Refs = 1;
    Marshal->Object = Object;
    Marshal->Kind = Kind;
    if (Object)
        IUnknown_AddRef(Object);
    *Result = &Marshal->IMarshal_iface;
    return S_OK;
}

HRESULT
WmiObjectUnmarshalerCreate(void **Result, REFIID Iid)
{
    IMarshal *Marshal;
    HRESULT hr;

    hr = WmiMarshalCreate(NULL, WmiMarshalObject, (void **)&Marshal);
    if (FAILED(hr))
        return hr;
    hr = IMarshal_QueryInterface(Marshal, Iid, Result);
    IMarshal_Release(Marshal);
    return hr;
}
