/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marshal WMI objects to other apartments and processes by value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include "wmirepo.h"

typedef struct _WMI_MARSHAL
{
    IMarshal IMarshal_iface;
    LONG Refs;
    IWbemClassObject *Object;
} WMI_MARSHAL;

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
        return IWbemClassObject_QueryInterface(Marshal->Object, Iid, Result);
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

    if (!Refs)
    {
        if (Marshal->Object)
            IWbemClassObject_Release(Marshal->Object);
        free(Marshal);
    }
    return Refs;
}

static HRESULT WINAPI
WmiMarshal_GetUnmarshalClass(IMarshal *Iface, REFIID Iid, void *Interface, DWORD Context, void *Reserved, DWORD Flags,
                             CLSID *Class)
{
    if (!Class)
        return E_POINTER;
    *Class = CLSID_WmiObjectProxy;
    return S_OK;
}

static HRESULT
WmiMarshalSerialize(IMarshal *Iface, WMI_BUFFER *Buffer)
{
    WMI_MARSHAL *Marshal = WmiMarshalFromIface(Iface);
    HRESULT hr;

    memset(Buffer, 0, sizeof(*Buffer));
    if (!Marshal->Object)
        return E_UNEXPECTED;
    hr = WmiObjectSerialize(Marshal->Object, Buffer);
    if (FAILED(hr))
        WmiBufferFree(Buffer);
    return hr;
}

static HRESULT WINAPI
WmiMarshal_GetMarshalSizeMax(IMarshal *Iface, REFIID Iid, void *Interface, DWORD Context, void *Reserved, DWORD Flags,
                             DWORD *Size)
{
    WMI_BUFFER Buffer;
    HRESULT hr;

    if (!Size)
        return E_POINTER;
    *Size = 0;
    hr = WmiMarshalSerialize(Iface, &Buffer);
    if (FAILED(hr))
        return hr;
    *Size = sizeof(ULONG) + (DWORD)Buffer.Size;
    WmiBufferFree(&Buffer);
    return S_OK;
}

static HRESULT WINAPI
WmiMarshal_MarshalInterface(IMarshal *Iface, IStream *Stream, REFIID Iid, void *Interface, DWORD Context,
                            void *Reserved, DWORD Flags)
{
    WMI_BUFFER Buffer;
    ULONG Size;
    HRESULT hr;

    hr = WmiMarshalSerialize(Iface, &Buffer);
    if (FAILED(hr))
        return hr;
    Size = (ULONG)Buffer.Size;
    hr = IStream_Write(Stream, &Size, sizeof(Size), NULL);
    if (SUCCEEDED(hr))
        hr = IStream_Write(Stream, Buffer.Data, Size, NULL);
    WmiBufferFree(&Buffer);
    return hr;
}

static HRESULT WINAPI
WmiMarshal_UnmarshalInterface(IMarshal *Iface, IStream *Stream, REFIID Iid, void **Result)
{
    IWbemClassObject *Object = NULL;
    WMI_READER Reader = { 0 };
    ULONG Size = 0, Read = 0;
    BYTE *Data;
    HRESULT hr;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    hr = IStream_Read(Stream, &Size, sizeof(Size), &Read);
    if (FAILED(hr) || Read != sizeof(Size))
        return FAILED(hr) ? hr : STG_E_READFAULT;
    if (!(Data = malloc(max(Size, 1))))
        return E_OUTOFMEMORY;
    hr = IStream_Read(Stream, Data, Size, &Read);
    if (SUCCEEDED(hr) && Read != Size)
        hr = STG_E_READFAULT;
    if (SUCCEEDED(hr))
    {
        Reader.Data = Data;
        Reader.Size = Size;
        hr = WmiObjectDeserialize(&Reader, &Object);
    }
    free(Data);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_QueryInterface(Object, Iid, Result);
    IWbemClassObject_Release(Object);
    return hr;
}

static HRESULT WINAPI
WmiMarshal_ReleaseMarshalData(IMarshal *Iface, IStream *Stream)
{
    LARGE_INTEGER Offset;
    ULONG Size = 0, Read = 0;
    HRESULT hr;

    hr = IStream_Read(Stream, &Size, sizeof(Size), &Read);
    if (FAILED(hr) || Read != sizeof(Size))
        return FAILED(hr) ? hr : STG_E_READFAULT;
    Offset.QuadPart = Size;
    return IStream_Seek(Stream, Offset, STREAM_SEEK_CUR, NULL);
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
WmiObjectGetMarshal(IWbemClassObject *Object, void **Result)
{
    WMI_MARSHAL *Marshal = calloc(1, sizeof(*Marshal));

    *Result = NULL;
    if (!Marshal)
        return E_OUTOFMEMORY;
    Marshal->IMarshal_iface.lpVtbl = &WmiMarshalVtbl;
    Marshal->Refs = 1;
    Marshal->Object = Object;
    if (Object)
        IWbemClassObject_AddRef(Object);
    *Result = &Marshal->IMarshal_iface;
    return S_OK;
}

HRESULT
WmiObjectProxyCreate(void **Object, REFIID Iid)
{
    return WmiObjectGetMarshal(NULL, Object);
}
