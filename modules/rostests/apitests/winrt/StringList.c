/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A list of one string for the factories that take languages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

typedef struct
{
    IIterable_HSTRING Iterable;
    IIterator_HSTRING Iterator;
    LONG References;
    BOOL Done;
    WCHAR Text[LOCALE_NAME_MAX_LENGTH];
} STRING_LIST;

static STRING_LIST *FromIterable(IIterable_HSTRING *This)
{
    return CONTAINING_RECORD(This, STRING_LIST, Iterable);
}

static STRING_LIST *FromIterator(IIterator_HSTRING *This)
{
    return CONTAINING_RECORD(This, STRING_LIST, Iterator);
}

static HRESULT WINAPI ListQueryInterface(IIterable_HSTRING *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IInspectable) &&
        !IsEqualIID(Iid, &IID_IAgileObject) && !IsEqualIID(Iid, &IID_IIterable_HSTRING))
    {
        return E_NOINTERFACE;
    }
    IIterable_HSTRING_AddRef(This);
    *Object = This;
    return S_OK;
}

static ULONG WINAPI ListAddRef(IIterable_HSTRING *This)
{
    return InterlockedIncrement(&FromIterable(This)->References);
}

static ULONG WINAPI ListRelease(IIterable_HSTRING *This)
{
    LONG References = InterlockedDecrement(&FromIterable(This)->References);

    if (!References)
        free(FromIterable(This));
    return References;
}

static HRESULT WINAPI ListGetIids(IIterable_HSTRING *This, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI ListGetRuntimeClassName(IIterable_HSTRING *This, HSTRING *Name)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI ListGetTrustLevel(IIterable_HSTRING *This, TrustLevel *Level)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI ListFirst(IIterable_HSTRING *This, IIterator_HSTRING **Iterator)
{
    STRING_LIST *List = FromIterable(This);

    List->Done = FALSE;
    IIterable_HSTRING_AddRef(This);
    *Iterator = &List->Iterator;
    return S_OK;
}

static IIterable_HSTRINGVtbl ListVtbl =
{
    ListQueryInterface, ListAddRef, ListRelease, ListGetIids, ListGetRuntimeClassName, ListGetTrustLevel, ListFirst
};

static HRESULT WINAPI IteratorQueryInterface(IIterator_HSTRING *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IInspectable) &&
        !IsEqualIID(Iid, &IID_IAgileObject) && !IsEqualIID(Iid, &IID_IIterator_HSTRING))
    {
        return E_NOINTERFACE;
    }
    IIterator_HSTRING_AddRef(This);
    *Object = This;
    return S_OK;
}

static ULONG WINAPI IteratorAddRef(IIterator_HSTRING *This)
{
    return IIterable_HSTRING_AddRef(&FromIterator(This)->Iterable);
}

static ULONG WINAPI IteratorRelease(IIterator_HSTRING *This)
{
    return IIterable_HSTRING_Release(&FromIterator(This)->Iterable);
}

static HRESULT WINAPI IteratorGetIids(IIterator_HSTRING *This, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI IteratorGetRuntimeClassName(IIterator_HSTRING *This, HSTRING *Name)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI IteratorGetTrustLevel(IIterator_HSTRING *This, TrustLevel *Level)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI IteratorGetCurrent(IIterator_HSTRING *This, HSTRING *Value)
{
    STRING_LIST *List = FromIterator(This);

    *Value = NULL;
    if (List->Done)
        return E_BOUNDS;
    *Value = CreateHString(List->Text);
    return S_OK;
}

static HRESULT WINAPI IteratorGetHasCurrent(IIterator_HSTRING *This, boolean *Value)
{
    *Value = !FromIterator(This)->Done;
    return S_OK;
}

static HRESULT WINAPI IteratorMoveNext(IIterator_HSTRING *This, boolean *Value)
{
    FromIterator(This)->Done = TRUE;
    *Value = FALSE;
    return S_OK;
}

static HRESULT WINAPI IteratorGetMany(IIterator_HSTRING *This, UINT32 Size, HSTRING *Items, UINT32 *Count)
{
    *Count = 0;
    if (Size && SUCCEEDED(IteratorGetCurrent(This, Items)))
    {
        FromIterator(This)->Done = TRUE;
        *Count = 1;
    }
    return S_OK;
}

static IIterator_HSTRINGVtbl IteratorVtbl =
{
    IteratorQueryInterface, IteratorAddRef, IteratorRelease, IteratorGetIids, IteratorGetRuntimeClassName,
    IteratorGetTrustLevel, IteratorGetCurrent, IteratorGetHasCurrent, IteratorMoveNext, IteratorGetMany
};

IIterable_HSTRING *
CreateStringList(
    _In_ const WCHAR *Text)
{
    STRING_LIST *List = calloc(1, sizeof(*List));

    if (!List)
        return NULL;
    List->Iterable.lpVtbl = &ListVtbl;
    List->Iterator.lpVtbl = &IteratorVtbl;
    List->References = 1;
    lstrcpynW(List->Text, Text, ARRAYSIZE(List->Text));
    return &List->Iterable;
}
