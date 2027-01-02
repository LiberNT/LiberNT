/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Walks through the XML files of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define XML_DEPTH_MAX 32
#define TEXT_MAX 65536

HRESULT
AppxXmlOpen(
    _Out_ PAPPX_XML Xml,
    _In_ IStream *Stream,
    _In_ HRESULT Invalid)
{
    HRESULT hr;

    ZeroMemory(Xml, sizeof(*Xml));
    Xml->Invalid = Invalid;
    hr = CreateXmlReader(&IID_IXmlReader, (PVOID *)&Xml->Reader, NULL);
    if (FAILED(hr))
        return hr;
    hr = IXmlReader_SetProperty(Xml->Reader, XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit);
    if (SUCCEEDED(hr))
        hr = IXmlReader_SetProperty(Xml->Reader, XmlReaderProperty_MaxElementDepth, XML_DEPTH_MAX);
    if (SUCCEEDED(hr))
        hr = IXmlReader_SetInput(Xml->Reader, (IUnknown *)Stream);
    if (FAILED(hr))
        AppxXmlClose(Xml);
    return hr;
}

VOID
AppxXmlClose(
    _Inout_ PAPPX_XML Xml)
{
    if (Xml->Reader)
        IXmlReader_Release(Xml->Reader);
    Xml->Reader = NULL;
}

static
HRESULT
ReadNode(
    _In_ PAPPX_XML Xml,
    _Out_ XmlNodeType *Type)
{
    HRESULT hr = IXmlReader_Read(Xml->Reader, Type);

    return FAILED(hr) && HRESULT_FACILITY(hr) == HRESULT_FACILITY(WC_E_SYNTAX) ? Xml->Invalid : hr;
}

HRESULT
AppxXmlNext(
    _Inout_ PAPPX_XML Xml)
{
    XmlNodeType Type;
    HRESULT hr;

    for (;;)
    {
        hr = ReadNode(Xml, &Type);
        if (hr != S_OK)
            return hr;
        if (Type != XmlNodeType_Element)
            continue;
        hr = IXmlReader_GetDepth(Xml->Reader, &Xml->Depth);
        if (SUCCEEDED(hr))
            hr = IXmlReader_GetLocalName(Xml->Reader, &Xml->Name, NULL);
        if (SUCCEEDED(hr))
            hr = IXmlReader_GetNamespaceUri(Xml->Reader, &Xml->Namespace, NULL);
        Xml->Empty = IXmlReader_IsEmptyElement(Xml->Reader);
        return SUCCEEDED(hr) ? S_OK : hr;
    }
}

HRESULT
AppxXmlValue(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Name,
    _In_ BOOL Required,
    _Outptr_result_maybenull_ PCWSTR *Text,
    _Out_ PUINT Length)
{
    HRESULT hr;

    *Text = NULL;
    *Length = 0;
    hr = IXmlReader_MoveToAttributeByName(Xml->Reader, Name, NULL);
    if (hr == S_FALSE)
        return Required ? Xml->Invalid : S_FALSE;
    if (SUCCEEDED(hr))
        hr = IXmlReader_GetValue(Xml->Reader, Text, Length);
    return hr;
}

HRESULT
AppxXmlString(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Name,
    _In_ BOOL Required,
    _Inout_ PAPPX_POOL Pool,
    _Outptr_result_maybenull_ PCWSTR *Value)
{
    PCWSTR Text;
    UINT Length;
    HRESULT hr;

    *Value = NULL;
    hr = AppxXmlValue(Xml, Name, Required, &Text, &Length);
    if (hr == S_OK)
    {
        *Value = AppxPoolString(Pool, Text, Length);
        if (!*Value)
            hr = E_OUTOFMEMORY;
    }
    IXmlReader_MoveToElement(Xml->Reader);
    return hr;
}

HRESULT
AppxXmlNumber(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Name,
    _In_ BOOL Required,
    _In_ ULONGLONG Maximum,
    _Out_ PULONGLONG Value)
{
    PCWSTR Text;
    UINT Length, Index;
    ULONG Digit;
    HRESULT hr;

    *Value = 0;
    hr = AppxXmlValue(Xml, Name, Required, &Text, &Length);
    if (hr == S_OK)
    {
        if (!Length)
            hr = Xml->Invalid;
        for (Index = 0; Index < Length && hr == S_OK; Index++)
        {
            Digit = Text[Index] - L'0';
            if (Digit > 9 || *Value > (Maximum - Digit) / 10)
                hr = Xml->Invalid;
            else
                *Value = *Value * 10 + Digit;
        }
    }
    IXmlReader_MoveToElement(Xml->Reader);
    return hr;
}

BOOL
AppxParseVersionText(
    _In_ PCWSTR Text,
    _In_ ULONG PartsMin,
    _Out_ PULONGLONG Version)
{
    ULONG Part, Digits, Number;

    *Version = 0;
    for (Part = 0; Part < 4; Part++)
    {
        Number = 0;
        for (Digits = 0; Text[Digits] >= L'0' && Text[Digits] <= L'9' && Digits < 5; Digits++)
            Number = Number * 10 + (Text[Digits] - L'0');
        if (!Digits || Number > USHRT_MAX || (Digits > 1 && Text[0] == L'0'))
            return FALSE;
        *Version |= (ULONGLONG)Number << (48 - Part * 16);
        Text += Digits;
        if (!*Text)
            return Part + 1 >= PartsMin;
        if (*Text++ != L'.')
            return FALSE;
    }
    return FALSE;
}

HRESULT
AppxXmlVersion(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Name,
    _In_ BOOL Required,
    _Out_ PULONGLONG Value)
{
    PCWSTR Text;
    UINT Length;
    HRESULT hr;

    *Value = 0;
    hr = AppxXmlValue(Xml, Name, Required, &Text, &Length);
    if (hr == S_OK && !AppxParseVersionText(Text, 4, Value))
        hr = Xml->Invalid;
    IXmlReader_MoveToElement(Xml->Reader);
    return hr;
}

HRESULT
AppxXmlText(
    _Inout_ PAPPX_XML Xml,
    _Inout_ PAPPX_POOL Pool,
    _Outptr_ PCWSTR *Value)
{
    PWSTR Text;
    XmlNodeType Type;
    PCWSTR Piece;
    SIZE_T Size = 0;
    UINT Length;
    HRESULT hr = S_OK;

    *Value = NULL;
    Text = AppxAllocate(TEXT_MAX * sizeof(WCHAR));
    if (!Text)
        return E_OUTOFMEMORY;
    while (!Xml->Empty)
    {
        hr = ReadNode(Xml, &Type);
        if (hr == S_FALSE || (SUCCEEDED(hr) && Type == XmlNodeType_Element))
            hr = Xml->Invalid;
        if (FAILED(hr) || Type == XmlNodeType_EndElement)
            break;
        if (Type != XmlNodeType_Text && Type != XmlNodeType_CDATA && Type != XmlNodeType_Whitespace)
            continue;
        hr = IXmlReader_GetValue(Xml->Reader, &Piece, &Length);
        if (SUCCEEDED(hr) && Length > TEXT_MAX - Size)
            hr = Xml->Invalid;
        if (FAILED(hr))
            break;
        CopyMemory(Text + Size, Piece, Length * sizeof(WCHAR));
        Size += Length;
    }
    if (SUCCEEDED(hr))
    {
        *Value = AppxPoolString(Pool, Text, Size);
        hr = *Value ? S_OK : E_OUTOFMEMORY;
    }
    AppxFree(Text);
    return hr;
}

HRESULT
AppxXmlIdentity(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Architecture,
    _Inout_ PAPPX_POOL Pool,
    _Inout_ PAPPX_IDENTITY Identity,
    _Out_opt_ PULONG Index)
{
    static const PCWSTR Architectures[] = { L"x86", L"x64", L"arm", L"arm64", L"x86a64", L"neutral" };
    ULONG Item;
    HRESULT hr;

    hr = AppxXmlVersion(Xml, L"Version", TRUE, &Identity->Version);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"ResourceId", FALSE, Pool, &Identity->ResourceId);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, Architecture, FALSE, Pool, &Identity->Architecture);
    if (FAILED(hr))
        return hr;
    if (Identity->ResourceId && !AppxIsIdentifier(Identity->ResourceId, 1, APPX_RESOURCE_LENGTH_MAX))
        return Xml->Invalid;
    if (!Identity->Architecture)
        Identity->Architecture = L"neutral";
    for (Item = 0; Item < ARRAYSIZE(Architectures) && wcscmp(Identity->Architecture, Architectures[Item]); Item++)
        ;
    if (Item == ARRAYSIZE(Architectures))
        return Xml->Invalid;
    if (Index)
        *Index = Item;
    return S_OK;
}

int
__cdecl
AppxCompareTypes(
    const void *First,
    const void *Second)
{
    const APPX_CONTENT_TYPE *Left = First, *Right = Second;

    if (!Left->Override != !Right->Override)
        return Left->Override ? 1 : -1;
    return CompareStringOrdinal(Left->Name, -1, Right->Name, -1, TRUE) - CSTR_EQUAL;
}

HRESULT
AppxContentTypesParse(
    _In_ IStream *Stream,
    _Inout_ PAPPX_POOL Pool,
    _Out_ PAPPX_ARRAY Types)
{
    static const WCHAR Namespace[] = L"http://schemas.openxmlformats.org/package/2006/content-types";
    PAPPX_CONTENT_TYPE Type;
    APPX_XML Xml;
    PCWSTR Name;
    ULONG Index;
    HRESULT hr;
    BOOL Root = FALSE;

    ZeroMemory(Types, sizeof(*Types));
    hr = AppxXmlOpen(&Xml, Stream, APPX_E_CORRUPT_CONTENT);
    if (FAILED(hr))
        return hr;
    while ((hr = AppxXmlNext(&Xml)) == S_OK)
    {
        if (wcscmp(Xml.Namespace, Namespace) || (Xml.Depth == 0) != !wcscmp(Xml.Name, L"Types") || Xml.Depth > 1)
        {
            hr = Xml.Invalid;
            break;
        }
        if (Xml.Depth == 0)
        {
            Root = TRUE;
            continue;
        }
        Type = AppxArrayAdd(Types, sizeof(*Type));
        if (!Type)
        {
            hr = E_OUTOFMEMORY;
            break;
        }
        Type->Override = !wcscmp(Xml.Name, L"Override");
        if (!Type->Override && wcscmp(Xml.Name, L"Default"))
            hr = Xml.Invalid;
        if (SUCCEEDED(hr))
            hr = AppxXmlString(&Xml, Type->Override ? L"PartName" : L"Extension", TRUE, Pool, &Type->Name);
        if (SUCCEEDED(hr) && Type->Override)
        {
            Name = NULL;
            hr = Type->Name[0] == L'/' ? AppxNameFromPart(Type->Name + 1, Pool, &Name) : S_FALSE;
            if (hr == S_FALSE)
                hr = Xml.Invalid;
            else if (hr == APPX_E_INVALID_BLOCKMAP)
                hr = S_OK;
            Type->Name = Name;
        }
        else if (SUCCEEDED(hr) && !Type->Name[0])
        {
            hr = Xml.Invalid;
        }
        if (SUCCEEDED(hr))
            hr = AppxXmlString(&Xml, L"ContentType", TRUE, Pool, &Type->Type);
        if (SUCCEEDED(hr) && !wcschr(Type->Type, L'/'))
            hr = Xml.Invalid;
        if (FAILED(hr))
            break;
        if (!Type->Name)
            Types->Count--;
    }
    AppxXmlClose(&Xml);
    if (SUCCEEDED(hr))
        hr = Root ? S_OK : APPX_E_CORRUPT_CONTENT;
    if (SUCCEEDED(hr))
        AppxSort(Types->Data, Types->Count, sizeof(*Type), AppxCompareTypes);
    Type = Types->Data;
    for (Index = 1; SUCCEEDED(hr) && Index < Types->Count; Index++)
    {
        if (!AppxCompareTypes(&Type[Index - 1], &Type[Index]))
            hr = APPX_E_CORRUPT_CONTENT;
    }
    if (FAILED(hr))
        AppxArrayFree(Types);
    return hr;
}
