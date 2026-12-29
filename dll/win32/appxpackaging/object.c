/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the objects of the API share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackaging_p.h"

#define COPY_MAX (64 * 1024 * 1024)

typedef struct _ENUMERATOR
{
    COM_OBJECT Object;
    LONG Index;
    ULONG Count;
    PCREATE_ITEM CreateItem;
} ENUMERATOR, *PENUMERATOR;

typedef struct _ENUMERATOR_TABLE
{
    HRESULT (WINAPI *QueryInterface)(PVOID, REFIID, PVOID *);
    ULONG (WINAPI *AddRef)(PVOID);
    ULONG (WINAPI *Release)(PVOID);
    HRESULT (WINAPI *GetCurrent)(PENUMERATOR, PVOID *);
    HRESULT (WINAPI *GetHasCurrent)(PENUMERATOR, PBOOL);
    HRESULT (WINAPI *MoveNext)(PENUMERATOR, PBOOL);
} ENUMERATOR_TABLE;

PVOID
ObjectCreate(
    _In_ SIZE_T Size,
    _In_ const VOID *Table,
    _In_ const IID *Iid,
    _In_opt_ PVOID Owner)
{
    PCOM_OBJECT Object;

    assert(Size >= sizeof(*Object));
    Object = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Object)
        return NULL;
    Object->Table = Table;
    Object->References = 1;
    Object->Iid = Iid;
    Object->Owner = Owner;
    if (Owner)
        ObjectAddRef(Owner);
    ModuleReference(1);
    return Object;
}

HRESULT
WINAPI
ObjectQueryInterface(
    PVOID iface,
    REFIID Iid,
    PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, ((PCOM_OBJECT)iface)->Iid))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = iface;
    ObjectAddRef(iface);
    return S_OK;
}

ULONG
WINAPI
ObjectAddRef(
    PVOID iface)
{
    return InterlockedIncrement(&((PCOM_OBJECT)iface)->References);
}

ULONG
WINAPI
ObjectRelease(
    PVOID iface)
{
    PCOM_OBJECT Object = iface;
    ULONG References = InterlockedDecrement(&Object->References);

    if (!References)
    {
        if (Object->Destroy)
            Object->Destroy(Object);
        if (Object->Owner)
            ObjectRelease(Object->Owner);
        HeapFree(GetProcessHeap(), 0, Object);
        ModuleReference(-1);
    }
    return References;
}

static
HRESULT
WINAPI
Enumerator_GetCurrent(
    PENUMERATOR Enumerator,
    PVOID *Item)
{
    ULONG Index;

    if (!Item)
        return E_POINTER;
    Index = InterlockedCompareExchange(&Enumerator->Index, 0, 0);
    if (Index >= Enumerator->Count)
        return E_BOUNDS;
    return Enumerator->CreateItem(Enumerator->Object.Owner, Index, Item);
}

static
HRESULT
WINAPI
Enumerator_GetHasCurrent(
    PENUMERATOR Enumerator,
    PBOOL HasCurrent)
{
    if (!HasCurrent)
        return E_POINTER;
    *HasCurrent = (ULONG)Enumerator->Index < Enumerator->Count;
    return S_OK;
}

static
HRESULT
WINAPI
Enumerator_MoveNext(
    PENUMERATOR Enumerator,
    PBOOL HasNext)
{
    ULONG Index;

    if (!HasNext)
        return E_POINTER;
    do
    {
        Index = InterlockedCompareExchange(&Enumerator->Index, 0, 0);
        if (Index >= Enumerator->Count)
            return E_BOUNDS;
    } while (InterlockedCompareExchange(&Enumerator->Index, Index + 1, Index) != (LONG)Index);
    *HasNext = Index + 1 < Enumerator->Count;
    return S_OK;
}

static const ENUMERATOR_TABLE EnumeratorTable =
{
    ObjectQueryInterface,
    ObjectAddRef,
    ObjectRelease,
    Enumerator_GetCurrent,
    Enumerator_GetHasCurrent,
    Enumerator_MoveNext
};

HRESULT
EnumeratorCreate(
    _In_ PVOID Owner,
    _In_ const IID *Iid,
    _In_ ULONG Count,
    _In_ PCREATE_ITEM CreateItem,
    _Outptr_ PVOID *Enumerator)
{
    PENUMERATOR New;

    if (!Enumerator)
        return E_POINTER;
    New = ObjectCreate(sizeof(*New), &EnumeratorTable, Iid, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Count = Count;
    New->CreateItem = CreateItem;
    *Enumerator = New;
    return S_OK;
}

HRESULT
StringReturn(
    _In_opt_ PCWSTR Text,
    _Outptr_result_maybenull_ PWSTR *Result)
{
    SIZE_T Size;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!Text)
        return S_OK;
    Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    *Result = CoTaskMemAlloc(Size);
    if (!*Result)
        return E_OUTOFMEMORY;
    CopyMemory(*Result, Text, Size);
    return S_OK;
}

HRESULT
StreamReopen(
    _In_ IStream *Stream,
    _Outptr_ IStream **Result)
{
    LARGE_INTEGER Start = { 0 };
    IStream *New;
    HRESULT hr;

    if (!Result)
        return E_POINTER;
    hr = IStream_Clone(Stream, &New);
    if (FAILED(hr))
        return hr;
    hr = IStream_Seek(New, Start, STREAM_SEEK_SET, NULL);
    if (FAILED(hr))
        IStream_Release(New);
    else
        *Result = New;
    return hr;
}

HRESULT
StreamCopy(
    _In_ IStream *Stream,
    _Outptr_ IStream **Copy)
{
    ULARGE_INTEGER Size, Read;
    IStream *New;
    HRESULT hr;

    hr = CreateStreamOnHGlobal(NULL, TRUE, &New);
    if (FAILED(hr))
        return hr;
    Size.QuadPart = COPY_MAX;
    hr = IStream_CopyTo(Stream, New, Size, &Read, NULL);
    if (SUCCEEDED(hr) && Read.QuadPart == COPY_MAX)
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr))
        hr = StreamReopen(New, Copy);
    IStream_Release(New);
    return hr;
}
