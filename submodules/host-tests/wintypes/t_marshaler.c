/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise both creators of a boxed value's first marshaler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <initguid.h>
#include <objbase.h>
#include <hostcheck.h>

static IUnknown Outer, *Published;
static UINT Created, Releases[2], Queries[2];
static void *Nested;

static HRESULT WINAPI CreateMarshaler(IUnknown *Owner, IUnknown **Result);

#define CoCreateFreeThreadedMarshaler CreateMarshaler
#include "dll/win32/wintypes/property_marshaler.h"
#undef CoCreateFreeThreadedMarshaler

static IUnknown Candidates[2];
static ULONG References[2];

static ULONG WINAPI AddRef(IUnknown *This)
{
    return ++References[This - Candidates];
}

static ULONG WINAPI Release(IUnknown *This)
{
    UINT Index = This - Candidates;

    HOST_CHECK(References[Index] != 0);
    Releases[Index]++;
    return --References[Index];
}

static HRESULT WINAPI Query(IUnknown *This, REFIID Iid, void **Out)
{
    HOST_CHECK(Iid == &IID_IMarshal);
    Queries[This - Candidates]++;
    *Out = This;
    IUnknown_AddRef(This);
    return S_OK;
}

static IUnknownVtbl Methods = {Query, AddRef, Release};

static HRESULT WINAPI CreateMarshaler(IUnknown *Owner, IUnknown **Result)
{
    UINT Index = Created++;
    HRESULT hr;

    HOST_CHECK(Owner == &Outer);
    HOST_CHECK(!Published);
    HOST_CHECK(Index < 2);
    if (Index >= 2)
        return E_UNEXPECTED;
    Candidates[Index].lpVtbl = &Methods;
    References[Index] = 1;
    *Result = &Candidates[Index];
    if (!Index)
    {
        hr = query_property_marshaler(Owner, &Published, &IID_IMarshal, &Nested);
        HOST_CHECK(hr == S_OK);
        HOST_CHECK(Published == &Candidates[1]);
        HOST_CHECK(References[0] == 1);
    }
    return S_OK;
}

int main(void)
{
    void *First = NULL, *Again = NULL;
    HRESULT hr;

    hr = query_property_marshaler(&Outer, &Published, &IID_IMarshal, &First);
    HOST_CHECK(hr == S_OK);
    HOST_CHECK(Created == 2);
    HOST_CHECK(Published == &Candidates[1]);
    HOST_CHECK(First == Published);
    HOST_CHECK(Nested == Published);
    HOST_CHECK(Queries[0] == 0);
    HOST_CHECK(Queries[1] == 2);
    HOST_CHECK(Releases[0] == 1);
    HOST_CHECK(References[0] == 0);
    HOST_CHECK(References[1] == 3);

    hr = query_property_marshaler(&Outer, &Published, &IID_IMarshal, &Again);
    HOST_CHECK(hr == S_OK);
    HOST_CHECK(Again == Published);
    HOST_CHECK(Created == 2);
    HOST_CHECK(References[1] == 4);
    if (First)
        IUnknown_Release((IUnknown *)First);
    if (Nested)
        IUnknown_Release((IUnknown *)Nested);
    if (Again)
        IUnknown_Release((IUnknown *)Again);
    HOST_CHECK(References[1] == 1);
    if (Published)
        IUnknown_Release(Published);
    HOST_CHECK(References[1] == 0);
    HOST_CHECK(Releases[1] == 4);
    return HOST_CHECK_DONE();
}
