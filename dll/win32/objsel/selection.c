/*
 * PROJECT:     LiberNT Object Picker
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The chosen accounts as a data object with a DS_SELECTION_LIST
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "picker.h"

typedef struct _SELECTION {
    IDataObject IDataObject_iface;
    LONG References;
    CLIPFORMAT Format;
    HGLOBAL Memory;             /* fixed: the list points into it */
    DS_SELECTION_LIST *List;
} SELECTION, *PSELECTION;

static PSELECTION
SelectionOf(IDataObject *Data)
{
    return CONTAINING_RECORD(Data, SELECTION, IDataObject_iface);
}

static VOID
SelectionFree(PSELECTION Selection)
{
    ULONG Item, Attribute;

    for (Item = 0; Selection->List != NULL && Item < Selection->List->cItems; Item++)
    {
        for (Attribute = 0; Attribute < Selection->List->cFetchedAttributes; Attribute++)
            VariantClear(&Selection->List->aDsSelection[Item].pvarFetchedAttributes[Attribute]);
    }
    GlobalFree(Selection->Memory);
    HeapFree(GetProcessHeap(), 0, Selection);
}

static HRESULT STDMETHODCALLTYPE
Selection_QueryInterface(IDataObject *Data, REFIID Id, PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualGUID(Id, &IID_IUnknown) && !IsEqualGUID(Id, &IID_IDataObject))
        return E_NOINTERFACE;
    *Object = Data;
    IDataObject_AddRef(Data);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE
Selection_AddRef(IDataObject *Data)
{
    return InterlockedIncrement(&SelectionOf(Data)->References);
}

static ULONG STDMETHODCALLTYPE
Selection_Release(IDataObject *Data)
{
    ULONG References = InterlockedDecrement(&SelectionOf(Data)->References);

    if (References == 0)
        SelectionFree(SelectionOf(Data));
    return References;
}

static HRESULT STDMETHODCALLTYPE
Selection_QueryGetData(IDataObject *Data, FORMATETC *Format)
{
    if (Format == NULL)
        return E_INVALIDARG;
    if (Format->cfFormat != SelectionOf(Data)->Format)
        return DV_E_FORMATETC;
    return Format->tymed & TYMED_HGLOBAL ? S_OK : DV_E_TYMED;
}

static HRESULT STDMETHODCALLTYPE
Selection_GetData(IDataObject *Data, FORMATETC *Format, STGMEDIUM *Medium)
{
    HRESULT hr = Selection_QueryGetData(Data, Format);

    if (Medium == NULL)
        return E_INVALIDARG;
    if (hr != S_OK)
        return hr;
    Medium->tymed = TYMED_HGLOBAL;
    Medium->hGlobal = SelectionOf(Data)->Memory;
    Medium->pUnkForRelease = (IUnknown *)Data;
    IDataObject_AddRef(Data);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Selection_GetDataHere(IDataObject *Data, FORMATETC *Format, STGMEDIUM *Medium)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
Selection_GetCanonicalFormatEtc(IDataObject *Data, FORMATETC *In, FORMATETC *Out)
{
    if (Out == NULL)
        return E_INVALIDARG;
    Out->ptd = NULL;
    return DATA_S_SAMEFORMATETC;
}

static HRESULT STDMETHODCALLTYPE
Selection_SetData(IDataObject *Data, FORMATETC *Format, STGMEDIUM *Medium, BOOL Release)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
Selection_EnumFormatEtc(IDataObject *Data, DWORD Direction, IEnumFORMATETC **Formats)
{
    if (Formats != NULL)
        *Formats = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
Selection_DAdvise(IDataObject *Data, FORMATETC *Format, DWORD Flags, IAdviseSink *Sink, DWORD *Connection)
{
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE
Selection_DUnadvise(IDataObject *Data, DWORD Connection)
{
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE
Selection_EnumDAdvise(IDataObject *Data, IEnumSTATDATA **Connections)
{
    return OLE_E_ADVISENOTSUPPORTED;
}

static IDataObjectVtbl SelectionVtbl = {
    Selection_QueryInterface,
    Selection_AddRef,
    Selection_Release,
    Selection_GetData,
    Selection_GetDataHere,
    Selection_QueryGetData,
    Selection_GetCanonicalFormatEtc,
    Selection_SetData,
    Selection_EnumFormatEtc,
    Selection_DAdvise,
    Selection_DUnadvise,
    Selection_EnumDAdvise,
};

static BOOL
FetchAttribute(const PICKER_ACCOUNT *Account, PCWSTR Attribute, VARIANT *Value)
{
    ULONG Length;

    if (!_wcsicmp(Attribute, L"objectSid"))
    {
        Length = GetLengthSid((PSID)Account->Sid);
        V_ARRAY(Value) = SafeArrayCreateVector(VT_UI1, 0, Length);
        if (V_ARRAY(Value) == NULL)
            return FALSE;
        V_VT(Value) = VT_ARRAY | VT_UI1;
        memcpy(V_ARRAY(Value)->pvData, Account->Sid, Length);
    }
    else if (!_wcsicmp(Attribute, L"Description") && Account->Description != NULL)
    {
        V_BSTR(Value) = SysAllocString(Account->Description);
        if (V_BSTR(Value) == NULL)
            return FALSE;
        V_VT(Value) = VT_BSTR;
    }
    return TRUE;
}

static PWSTR
PutText(PWSTR *Free, PCWSTR Text)
{
    PWSTR Put = *Free;
    SIZE_T Length = wcslen(Text) + 1;

    memcpy(Put, Text, Length * sizeof(WCHAR));
    *Free += Length;
    return Put;
}

HRESULT
SelectionCreate(const PICKER *Picker, PLIST_ENTRY Accounts, IDataObject **Data)
{
    static const WCHAR User[] = L"User", Group[] = L"Group";
    NETSETUP_JOIN_STATUS Join;
    PSELECTION Selection;
    PPICKER_ACCOUNT Account;
    WCHAR Path[1024], Prefix[512];
    PWSTR Place = NULL, Text;
    DS_SELECTION *Item;
    VARIANT *Values;
    PLIST_ENTRY Next;
    SIZE_T Size;
    ULONG Count = 0, Attribute;

    *Data = NULL;
    if (NetGetJoinInformation(Picker->Place.Server, &Place, &Join) == NERR_Success && Place != NULL && Place[0] != UNICODE_NULL)
        StringCchPrintfW(Prefix, _countof(Prefix), L"WinNT://%s/", Place);
    else
        StringCchCopyW(Prefix, _countof(Prefix), L"WinNT://");
    if (Place != NULL)
        NetApiBufferFree(Place);

    Size = 0;
    for (Next = Accounts->Flink; Next != Accounts; Next = Next->Flink, Count++)
    {
        Account = CONTAINING_RECORD(Next, PICKER_ACCOUNT, Entry);
        Size += (2 * wcslen(Account->Name) + wcslen(Account->Folder) + wcslen(Prefix) + 4) * sizeof(WCHAR) + sizeof(Group);
    }
    Size += FIELD_OFFSET(DS_SELECTION_LIST, aDsSelection[Count]) + Count * Picker->AttributeCount * sizeof(VARIANT) + sizeof(VARIANT);

    Selection = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Selection));
    if (Selection == NULL)
        return E_OUTOFMEMORY;
    Selection->IDataObject_iface.lpVtbl = &SelectionVtbl;
    Selection->References = 1;
    Selection->Format = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_DSOP_DS_SELECTION_LIST);
    Selection->Memory = GlobalAlloc(GPTR, Size);
    if (Selection->Memory == NULL)
    {
        HeapFree(GetProcessHeap(), 0, Selection);
        return E_OUTOFMEMORY;
    }
    Selection->List = (DS_SELECTION_LIST *)Selection->Memory;
    Selection->List->cFetchedAttributes = Picker->AttributeCount;
    Values = (VARIANT *)ALIGN_UP_BY((ULONG_PTR)&Selection->List->aDsSelection[Count], TYPE_ALIGNMENT(VARIANT));
    Text = (PWSTR)(Values + Count * Picker->AttributeCount);

    for (Next = Accounts->Flink; Next != Accounts; Next = Next->Flink)
    {
        Account = CONTAINING_RECORD(Next, PICKER_ACCOUNT, Entry);
        Item = &Selection->List->aDsSelection[Selection->List->cItems++];
        Item->flScopeType = DSOP_SCOPE_TYPE_TARGET_COMPUTER;
        Item->pvarFetchedAttributes = Picker->AttributeCount ? Values : NULL;
        Values += Picker->AttributeCount;
        Path[0] = UNICODE_NULL;
        if (Account->Kind != PICK_WELL_KNOWN)
            StringCchPrintfW(Path, _countof(Path), L"%s%s/%s", Prefix, Account->Folder, Account->Name);
        Item->pwzName = PutText(&Text, Account->Name);
        Item->pwzADsPath = PutText(&Text, Path);
        Item->pwzClass = PutText(&Text, Account->Kind == PICK_USERS ? User : Group);
        Item->pwzUPN = PutText(&Text, L"");
        for (Attribute = 0; Attribute < Picker->AttributeCount; Attribute++)
        {
            if (!FetchAttribute(Account, Picker->Attributes[Attribute], &Item->pvarFetchedAttributes[Attribute]))
            {
                SelectionFree(Selection);
                return E_OUTOFMEMORY;
            }
        }
    }
    ASSERT((PBYTE)Text <= (PBYTE)Selection->Memory + Size);
    *Data = &Selection->IDataObject_iface;
    return S_OK;
}
