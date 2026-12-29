/*
 * PROJECT:     LiberNT twinui.appcore.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shell verbs that open files and links in the applications of packages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <shobjidl.h>
#include "activation.h"

typedef struct _PACKAGE_VERB
{
    IExecuteCommand IExecuteCommand_iface;
    IInitializeCommand IInitializeCommand_iface;
    IObjectWithSelection IObjectWithSelection_iface;
    LONG References;
    SIGDN NameForm;
    BSTR ApplicationUserModelId;
    BSTR Parameters;
    IShellItemArray *Selection;
} PACKAGE_VERB, *PPACKAGE_VERB;

static
PPACKAGE_VERB
VerbFromCommand(
    _In_ IExecuteCommand *This)
{
    return CONTAINING_RECORD(This, PACKAGE_VERB, IExecuteCommand_iface);
}

static
PPACKAGE_VERB
VerbFromInitialize(
    _In_ IInitializeCommand *This)
{
    return CONTAINING_RECORD(This, PACKAGE_VERB, IInitializeCommand_iface);
}

static
PPACKAGE_VERB
VerbFromSelection(
    _In_ IObjectWithSelection *This)
{
    return CONTAINING_RECORD(This, PACKAGE_VERB, IObjectWithSelection_iface);
}

static
HRESULT
STDMETHODCALLTYPE
CommandQueryInterface(
    IExecuteCommand *This,
    REFIID Iid,
    void **Object)
{
    PPACKAGE_VERB Verb = VerbFromCommand(This);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IExecuteCommand))
        *Object = &Verb->IExecuteCommand_iface;
    else if (IsEqualGUID(Iid, &IID_IInitializeCommand))
        *Object = &Verb->IInitializeCommand_iface;
    else if (IsEqualGUID(Iid, &IID_IObjectWithSelection))
        *Object = &Verb->IObjectWithSelection_iface;
    else
        return E_NOINTERFACE;
    IExecuteCommand_AddRef(This);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
CommandAddRef(
    IExecuteCommand *This)
{
    return InterlockedIncrement(&VerbFromCommand(This)->References);
}

static
ULONG
STDMETHODCALLTYPE
CommandRelease(
    IExecuteCommand *This)
{
    PPACKAGE_VERB Verb = VerbFromCommand(This);
    LONG References = InterlockedDecrement(&Verb->References);

    if (!References)
    {
        if (Verb->Selection)
            IShellItemArray_Release(Verb->Selection);
        SysFreeString(Verb->ApplicationUserModelId);
        SysFreeString(Verb->Parameters);
        HeapFree(GetProcessHeap(), 0, Verb);
        InterlockedDecrement(&ModuleUses);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetKeyState(
    IExecuteCommand *This,
    DWORD KeyState)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(KeyState);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetParameters(
    IExecuteCommand *This,
    LPCWSTR Parameters)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Parameters);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetPosition(
    IExecuteCommand *This,
    POINT Position)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Position);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetShowWindow(
    IExecuteCommand *This,
    int Show)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Show);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetNoShowUI(
    IExecuteCommand *This,
    BOOL NoShowUI)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(NoShowUI);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
CommandSetDirectory(
    IExecuteCommand *This,
    LPCWSTR Directory)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Directory);
    return S_OK;
}

/* %1 and %L stand for the item, %% for a percent sign, and any other letter for nothing */
static
SIZE_T
Expand(
    _In_ PCWSTR Format,
    _In_ PCWSTR Item,
    _Out_opt_ PWSTR Result)
{
    const SIZE_T ItemLength = wcslen(Item);
    SIZE_T Length = 0;

    for (; *Format; Format++)
    {
        if (*Format != L'%' || !Format[1])
        {
            if (Result)
                Result[Length] = *Format;
            Length++;
            continue;
        }
        Format++;
        if (*Format == L'%')
        {
            if (Result)
                Result[Length] = L'%';
            Length++;
        }
        else if (*Format == L'1' || *Format == L'L' || *Format == L'l')
        {
            if (Result)
                CopyMemory(Result + Length, Item, ItemLength * sizeof(WCHAR));
            Length += ItemLength;
        }
    }
    if (Result)
        Result[Length] = UNICODE_NULL;
    return Length;
}

static
HRESULT
OpenItem(
    _In_ PPACKAGE_VERB Verb,
    _In_ IShellItem *Item)
{
    PCWSTR Format = Verb->Parameters;
    PWSTR Name, Arguments;
    DWORD ProcessId;
    HRESULT hr;

    if (!Format)
        Format = Verb->NameForm == SIGDN_FILESYSPATH ? L"\"%1\"" : L"%1";
    hr = IShellItem_GetDisplayName(Item, Verb->NameForm, &Name);
    if (FAILED(hr))
        return hr;
    Arguments = HeapAlloc(GetProcessHeap(), 0, (Expand(Format, Name, NULL) + 1) * sizeof(WCHAR));
    if (Arguments)
    {
        Expand(Format, Name, Arguments);
        hr = LntActivateApplication(Verb->ApplicationUserModelId, Arguments, &ProcessId);
        HeapFree(GetProcessHeap(), 0, Arguments);
    }
    else
        hr = E_OUTOFMEMORY;
    CoTaskMemFree(Name);
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
CommandExecute(
    IExecuteCommand *This)
{
    PPACKAGE_VERB Verb = VerbFromCommand(This);
    IShellItem *Item;
    DWORD Count, Index;
    HRESULT hr;

    if (!Verb->Selection || !Verb->ApplicationUserModelId)
        return E_UNEXPECTED;
    hr = IShellItemArray_GetCount(Verb->Selection, &Count);
    for (Index = 0; SUCCEEDED(hr) && Index < Count; Index++)
    {
        hr = IShellItemArray_GetItemAt(Verb->Selection, Index, &Item);
        if (FAILED(hr))
            break;
        hr = OpenItem(Verb, Item);
        IShellItem_Release(Item);
    }
    return hr;
}

static IExecuteCommandVtbl CommandVtbl =
{
    CommandQueryInterface,
    CommandAddRef,
    CommandRelease,
    CommandSetKeyState,
    CommandSetParameters,
    CommandSetPosition,
    CommandSetShowWindow,
    CommandSetNoShowUI,
    CommandSetDirectory,
    CommandExecute
};

static
HRESULT
STDMETHODCALLTYPE
InitializeQueryInterface(
    IInitializeCommand *This,
    REFIID Iid,
    void **Object)
{
    return CommandQueryInterface(&VerbFromInitialize(This)->IExecuteCommand_iface, Iid, Object);
}

static
ULONG
STDMETHODCALLTYPE
InitializeAddRef(
    IInitializeCommand *This)
{
    return CommandAddRef(&VerbFromInitialize(This)->IExecuteCommand_iface);
}

static
ULONG
STDMETHODCALLTYPE
InitializeRelease(
    IInitializeCommand *This)
{
    return CommandRelease(&VerbFromInitialize(This)->IExecuteCommand_iface);
}

static
BSTR
ReadText(
    _In_ IPropertyBag *Bag,
    _In_ PCWSTR Name)
{
    VARIANT Value;

    VariantInit(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = NULL;
    if (FAILED(IPropertyBag_Read(Bag, Name, &Value, NULL)))
        return NULL;
    if (V_VT(&Value) == VT_BSTR)
        return V_BSTR(&Value);
    VariantClear(&Value);
    return NULL;
}

static
HRESULT
STDMETHODCALLTYPE
InitializeInitialize(
    IInitializeCommand *This,
    LPCWSTR CommandName,
    IPropertyBag *Bag)
{
    PPACKAGE_VERB Verb = VerbFromInitialize(This);

    UNREFERENCED_PARAMETER(CommandName);
    if (!Bag)
        return E_INVALIDARG;
    SysFreeString(Verb->ApplicationUserModelId);
    SysFreeString(Verb->Parameters);
    Verb->ApplicationUserModelId = ReadText(Bag, L"AppUserModelID");
    Verb->Parameters = ReadText(Bag, L"Parameters");
    return S_OK;
}

static IInitializeCommandVtbl InitializeVtbl =
{
    InitializeQueryInterface,
    InitializeAddRef,
    InitializeRelease,
    InitializeInitialize
};

static
HRESULT
STDMETHODCALLTYPE
SelectionQueryInterface(
    IObjectWithSelection *This,
    REFIID Iid,
    void **Object)
{
    return CommandQueryInterface(&VerbFromSelection(This)->IExecuteCommand_iface, Iid, Object);
}

static
ULONG
STDMETHODCALLTYPE
SelectionAddRef(
    IObjectWithSelection *This)
{
    return CommandAddRef(&VerbFromSelection(This)->IExecuteCommand_iface);
}

static
ULONG
STDMETHODCALLTYPE
SelectionRelease(
    IObjectWithSelection *This)
{
    return CommandRelease(&VerbFromSelection(This)->IExecuteCommand_iface);
}

static
HRESULT
STDMETHODCALLTYPE
SelectionSetSelection(
    IObjectWithSelection *This,
    IShellItemArray *Selection)
{
    PPACKAGE_VERB Verb = VerbFromSelection(This);

    if (Selection)
        IShellItemArray_AddRef(Selection);
    if (Verb->Selection)
        IShellItemArray_Release(Verb->Selection);
    Verb->Selection = Selection;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
SelectionGetSelection(
    IObjectWithSelection *This,
    REFIID Iid,
    void **Object)
{
    PPACKAGE_VERB Verb = VerbFromSelection(This);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    return Verb->Selection ? IShellItemArray_QueryInterface(Verb->Selection, Iid, Object) : E_FAIL;
}

static IObjectWithSelectionVtbl SelectionVtbl =
{
    SelectionQueryInterface,
    SelectionAddRef,
    SelectionRelease,
    SelectionSetSelection,
    SelectionGetSelection
};

HRESULT
CreatePackageVerb(
    _In_ BOOL ForProtocol,
    _In_ REFIID Iid,
    _Outptr_ void **Object)
{
    PPACKAGE_VERB Verb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Verb));
    HRESULT hr;

    if (!Verb)
        return E_OUTOFMEMORY;
    Verb->IExecuteCommand_iface.lpVtbl = &CommandVtbl;
    Verb->IInitializeCommand_iface.lpVtbl = &InitializeVtbl;
    Verb->IObjectWithSelection_iface.lpVtbl = &SelectionVtbl;
    Verb->References = 1;
    Verb->NameForm = ForProtocol ? SIGDN_DESKTOPABSOLUTEPARSING : SIGDN_FILESYSPATH;
    InterlockedIncrement(&ModuleUses);
    hr = IExecuteCommand_QueryInterface(&Verb->IExecuteCommand_iface, Iid, Object);
    IExecuteCommand_Release(&Verb->IExecuteCommand_iface);
    return hr;
}
