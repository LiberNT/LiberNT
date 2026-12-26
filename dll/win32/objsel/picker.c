/*
 * PROJECT:     LiberNT Object Picker
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the caller lets the user choose from
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "picker.h"

VOID
PickerClear(PPICKER Picker)
{
    ULONG Index;

    for (Index = 0; Index < Picker->AttributeCount; Index++)
        HeapFree(GetProcessHeap(), 0, Picker->Attributes[Index]);
    HeapFree(GetProcessHeap(), 0, Picker->Attributes);
    HeapFree(GetProcessHeap(), 0, Picker->Place.Server);
    HeapFree(GetProcessHeap(), 0, Picker->Place.Name);
    ZeroMemory(Picker, sizeof(*Picker));
}

static BOOL
SetPlace(PPICKER_PLACE Place, PCWSTR Server)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Path[MAX_PATH];
    DWORD Length = _countof(Computer);

    if (!GetComputerNameW(Computer, &Length))
        return FALSE;
    while (Server != NULL && *Server == L'\\')
        Server++;
    if (Server == NULL || !*Server || !_wcsicmp(Server, Computer))
    {
        Place->Name = TextCopy(Computer);
        return Place->Name != NULL;
    }
    if (FAILED(StringCchPrintfW(Path, _countof(Path), L"\\\\%s", Server)))
        return FALSE;
    Place->Name = TextCopy(Server);
    Place->Server = TextCopy(Path);
    return Place->Name != NULL && Place->Server != NULL;
}

HRESULT
PickerInitialize(PPICKER Picker, const DSOP_INIT_INFO *Info)
{
    const DSOP_SCOPE_INIT_INFO *Scope = NULL;
    PICKER New = { { 0 } };
    ULONG Index, Filter;

    if (Info == NULL || Info->cbSize != sizeof(*Info) || Info->cDsScopeInfos == 0 || Info->aDsScopeInfos == NULL ||
        (Info->cAttributesToFetch != 0 && Info->apwzAttributeNames == NULL))
        return E_INVALIDARG;
    /* TODO: choosing from a domain */
    for (Index = 0; Index < Info->cDsScopeInfos && Scope == NULL; Index++)
    {
        if ((Info->aDsScopeInfos[Index].flType & DSOP_SCOPE_TYPE_TARGET_COMPUTER) &&
            Info->aDsScopeInfos[Index].FilterFlags.flDownlevel != 0)
            Scope = &Info->aDsScopeInfos[Index];
    }
    if (Scope == NULL)
        return E_INVALIDARG;

    Filter = Scope->FilterFlags.flDownlevel & ~0x80000000;
    New.Options = Info->flOptions;
    New.Place.Filter = Filter;
    if (Filter & DSOP_DOWNLEVEL_FILTER_USERS)
        New.Kinds |= PICK_USERS;
    if (Filter & (DSOP_DOWNLEVEL_FILTER_LOCAL_GROUPS | DSOP_DOWNLEVEL_FILTER_GLOBAL_GROUPS) & ~0x80000000)
        New.Kinds |= PICK_GROUPS;
    if (Filter & ~(DSOP_DOWNLEVEL_FILTER_USERS | DSOP_DOWNLEVEL_FILTER_LOCAL_GROUPS | DSOP_DOWNLEVEL_FILTER_GLOBAL_GROUPS |
                   DSOP_DOWNLEVEL_FILTER_COMPUTERS | DSOP_DOWNLEVEL_FILTER_EXCLUDE_BUILTIN_GROUPS))
        New.Kinds |= PICK_WELL_KNOWN;
    New.Chosen = New.Kinds;
    if (!(Scope->flScope & DSOP_SCOPE_FLAG_DEFAULT_FILTER_GROUPS) && (New.Kinds & ~PICK_GROUPS))
        New.Chosen &= ~PICK_GROUPS;

    if (Info->cAttributesToFetch != 0)
    {
        New.Attributes = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Info->cAttributesToFetch * sizeof(PWSTR));
        if (New.Attributes == NULL)
            return E_OUTOFMEMORY;
        New.AttributeCount = Info->cAttributesToFetch;
    }
    for (Index = 0; Index < New.AttributeCount; Index++)
    {
        New.Attributes[Index] = TextCopy(Info->apwzAttributeNames[Index]);
        if (New.Attributes[Index] == NULL)
        {
            PickerClear(&New);
            return E_OUTOFMEMORY;
        }
    }
    if (!SetPlace(&New.Place, Info->pwzTargetComputer))
    {
        PickerClear(&New);
        return E_OUTOFMEMORY;
    }
    New.Ready = TRUE;
    PickerClear(Picker);
    *Picker = New;
    return S_OK;
}

HRESULT
PickerInvoke(PPICKER Picker, HWND Owner, IDataObject **Data)
{
    LIST_ENTRY Accounts;
    HRESULT hr;

    if (Data == NULL)
        return E_POINTER;
    *Data = NULL;
    if (Owner == NULL)
        return E_INVALIDARG;
    if (!Picker->Ready)
        return E_UNEXPECTED;
    InitializeListHead(&Accounts);
    hr = PickerShow(Picker, Owner, &Accounts);
    if (hr == S_OK)
        hr = SelectionCreate(Picker, &Accounts, Data);
    AccountsFree(&Accounts);
    return hr;
}
