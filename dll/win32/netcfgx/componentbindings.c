/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells which components a component is bound to and which ones it could be bound to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define DEVICE_PREFIX L"\\Device\\"

typedef BOOL (*IS_LINKED)(_In_ const COMPONENT *Upper, _In_ const COMPONENT *Lower);

static
COMPONENT *
FromBindings(
    _In_ INetCfgComponentBindings *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT, Bindings);
}

static const WCHAR Separators[] = L", ";

static
PCWSTR
FirstName(
    _In_ PCWSTR Names,
    _Out_ SIZE_T *Length)
{
    Names += wcsspn(Names, Separators);
    *Length = wcscspn(Names, Separators);
    return Names;
}

/* Case matters, and a part of a name is another name */
static
BOOL
IsInRange(
    _In_opt_ PCWSTR Range,
    _In_ PCWSTR Name,
    _In_ SIZE_T Length)
{
    SIZE_T ItemLength;

    if (Range == NULL || Length == 0)
        return FALSE;

    for (Range = FirstName(Range, &ItemLength); ItemLength != 0; Range = FirstName(Range + ItemLength, &ItemLength))
    {
        if (ItemLength == Length && wcsncmp(Range, Name, Length) == 0)
            return TRUE;
    }
    return FALSE;
}

/* The first of the names that is in the range as well */
BOOL
FindSharedName(
    _In_opt_ PCWSTR Names,
    _In_opt_ PCWSTR Range,
    _Out_opt_ PCWSTR *Shared,
    _Out_opt_ SIZE_T *SharedLength)
{
    SIZE_T Length;

    if (Names == NULL)
        return FALSE;

    for (Names = FirstName(Names, &Length); Length != 0; Names = FirstName(Names + Length, &Length))
    {
        if (!IsInRange(Range, Names, Length))
            continue;
        if (Shared != NULL)
            *Shared = Names;
        if (SharedLength != NULL)
            *SharedLength = Length;
        return TRUE;
    }
    return FALSE;
}

static
BOOL
IsLinked(
    _In_ const COMPONENT *Upper,
    _In_ const COMPONENT *Lower)
{
    const SIZE_T PrefixLength = ARRAYSIZE(DEVICE_PREFIX) - 1;
    PCWSTR Device = Upper->Texts[TextBindings];

    if (Lower->Texts[TextBindName] == NULL)
        return FALSE;

    for (; Device != NULL && *Device != UNICODE_NULL; Device += wcslen(Device) + 1)
    {
        if (_wcsnicmp(Device, DEVICE_PREFIX, PrefixLength) == 0 &&
            _wcsicmp(Device + PrefixLength, Lower->Texts[TextBindName]) == 0)
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* An adapter may come without ranges, then the binding that it has says enough */
static
BOOL
IsLinkable(
    _In_ const COMPONENT *Upper,
    _In_ const COMPONENT *Lower)
{
    return FindSharedName(Upper->Texts[TextLowerRange], Lower->Texts[TextUpperRange], NULL, NULL) || IsLinked(Upper, Lower);
}

/* Follows the links down, also through the components in between */
static
BOOL
Reaches(
    _In_ const COMPONENT *From,
    _In_ const COMPONENT *To,
    _In_ IS_LINKED Linked)
{
    COMPONENT *First = From->Configuration->Components, *Upper, *Lower;
    BOOL Found;

    for (Lower = First; Lower != NULL; Lower = Lower->Next)
        Lower->Reached = FALSE;

    do
    {
        Found = FALSE;
        for (Upper = NextComponent(First, NULL); Upper != NULL; Upper = NextComponent(Upper->Next, NULL))
        {
            if (Upper != From && !Upper->Reached)
                continue;
            for (Lower = NextComponent(First, NULL); Lower != NULL; Lower = NextComponent(Lower->Next, NULL))
            {
                if (Lower->Reached || Lower == From || !Linked(Upper, Lower))
                    continue;
                Lower->Reached = TRUE;
                Found = TRUE;
            }
        }
    } while (Found && !To->Reached);
    return To->Reached;
}

static
HRESULT
CheckLink(
    _In_ INetCfgComponentBindings *Interface,
    _In_ INetCfgComponent *OtherInterface,
    _In_ IS_LINKED Linked)
{
    const COMPONENT *Component = FromBindings(Interface);
    const COMPONENT *Other;
    HRESULT hr;

    if (OtherInterface == NULL)
        return E_POINTER;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;

    Other = FromInterface(Component->Configuration, OtherInterface);
    if (Other == NULL)
        return E_INVALIDARG;
    return Reaches(Component, Other, Linked) ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_QueryInterface(
    INetCfgComponentBindings *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfgComponent_QueryInterface(&FromBindings(Interface)->Component, InterfaceId, Object);
}

static
ULONG
STDMETHODCALLTYPE
Bindings_AddRef(
    INetCfgComponentBindings *Interface)
{
    return INetCfgComponent_AddRef(&FromBindings(Interface)->Component);
}

static
ULONG
STDMETHODCALLTYPE
Bindings_Release(
    INetCfgComponentBindings *Interface)
{
    return INetCfgComponent_Release(&FromBindings(Interface)->Component);
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_BindTo(
    INetCfgComponentBindings *Interface,
    INetCfgComponent *Other)
{
    HRESULT hr = CheckLink(Interface, Other, IsLinkable);

    if (hr != S_OK)
        return hr;

    /* TODO: A binding that is not there yet is not made */
    return CheckLink(Interface, Other, IsLinked) == S_OK ? S_OK : E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_UnbindFrom(
    INetCfgComponentBindings *Interface,
    INetCfgComponent *Other)
{
    HRESULT hr = CheckLink(Interface, Other, IsLinkable);

    if (hr != S_OK)
        return hr;

    /* TODO: A binding that is there is not removed */
    return CheckLink(Interface, Other, IsLinked) == S_OK ? E_NOTIMPL : S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_SupportsBindingInterface(
    INetCfgComponentBindings *Interface,
    DWORD Flags,
    LPCWSTR Name)
{
    const COMPONENT *Component = FromBindings(Interface);
    HRESULT hr;

    if ((Flags & (NCF_LOWER | NCF_UPPER)) == 0)
        return E_INVALIDARG;
    if (Name == NULL)
        return E_POINTER;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;

    return IsInRange(Component->Texts[(Flags & NCF_LOWER) ? TextLowerRange : TextUpperRange], Name, wcslen(Name)) ?
           S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_IsBoundTo(
    INetCfgComponentBindings *Interface,
    INetCfgComponent *Other)
{
    return CheckLink(Interface, Other, IsLinked);
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_IsBindableTo(
    INetCfgComponentBindings *Interface,
    INetCfgComponent *Other)
{
    return CheckLink(Interface, Other, IsLinkable);
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_EnumBindingPaths(
    INetCfgComponentBindings *Interface,
    DWORD Flags,
    IEnumNetCfgBindingPath **Paths)
{
    COMPONENT *Component = FromBindings(Interface);
    HRESULT hr;

    if (Paths == NULL)
        return E_POINTER;
    if (Flags != EBP_ABOVE && Flags != EBP_BELOW)
        return E_INVALIDARG;

    *Paths = NULL;
    hr = CheckComponent(Component);
    if (FAILED(hr))
        return hr;
    return CreatePathEnumerator(Component, Flags, Paths);
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_MoveBefore(
    INetCfgComponentBindings *Interface,
    DWORD Flags,
    INetCfgBindingPath *Path,
    INetCfgBindingPath *Other)
{
    /* TODO: The order of the bindings, the declaration has a parameter too many as well */
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Bindings_MoveAfter(
    INetCfgComponentBindings *Interface,
    DWORD Flags,
    INetCfgBindingPath *Path,
    INetCfgBindingPath *Other)
{
    /* TODO: The order of the bindings, the declaration has a parameter too many as well */
    return E_NOTIMPL;
}

INetCfgComponentBindingsVtbl BindingsFunctions =
{
    Bindings_QueryInterface,
    Bindings_AddRef,
    Bindings_Release,
    Bindings_BindTo,
    Bindings_UnbindFrom,
    Bindings_SupportsBindingInterface,
    Bindings_IsBoundTo,
    Bindings_IsBindableTo,
    Bindings_EnumBindingPaths,
    Bindings_MoveBefore,
    Bindings_MoveAfter
};
