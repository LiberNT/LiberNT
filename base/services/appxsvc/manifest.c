/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads a package manifest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <xmllite.h>

/* The codes Windows 11 gives for a manifest that does not match its schema */
#define SCHEMA_E_UNEXPECTED_ELEMENT ((HRESULT)0xC00CE014)
#define SCHEMA_E_MISSING_ATTRIBUTE ((HRESULT)0xC00CE020)
#define SCHEMA_E_VALUE ((HRESULT)0xC00CE169)
#define SCHEMA_E_DUPLICATE ((HRESULT)0xC00CE1A1)

#define FOUNDATION_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/foundation/windows10"
#define UAP10_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/uap/windows10/10"
#define RESTRICTED_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
#define MAX_DEPTH 16

enum
{
    HAS_IDENTITY = 0x01,
    HAS_PROPERTIES = 0x02,
    HAS_DEPENDENCIES = 0x04,
    HAS_DISPLAY_NAME = 0x08,
    HAS_PUBLISHER_NAME = 0x10,
    HAS_LOGO = 0x20,
    HAS_TARGET = 0x40,
    HAS_ALL = 0x7F,
    HAS_CAPABILITIES = 0x80,
    HAS_NOT_MAIN = 0x100,
    HAS_FULL_TRUST = 0x200
};

typedef struct _MANIFEST_READER
{
    IXmlReader *Xml;
    PAPPX_MANIFEST Manifest;
    ULONG Found;
    ULONG Depth;
    /* The element open at each depth, empty when it is not from the foundation namespace */
    WCHAR Path[MAX_DEPTH][32];
} MANIFEST_READER, *PMANIFEST_READER;

BOOL
AppxParseVersion(
    _In_ PCWSTR Text,
    _Out_ PULONGLONG Version)
{
    ULONG Part, Digits, Value;

    *Version = 0;
    for (Part = 0; Part < 4; Part++)
    {
        Value = 0;
        for (Digits = 0; Text[Digits] >= L'0' && Text[Digits] <= L'9' && Digits < 5; Digits++)
            Value = Value * 10 + (Text[Digits] - L'0');
        if (!Digits || Value > 0xFFFF || (Digits > 1 && Text[0] == L'0'))
            return FALSE;
        if (Text[Digits] != (Part < 3 ? L'.' : UNICODE_NULL))
            return FALSE;
        *Version = (*Version << 16) | Value;
        Text += Digits + 1;
    }
    return TRUE;
}

static
BOOL
IsNameText(
    _In_ PCWSTR Text,
    _In_ SIZE_T Minimum)
{
    SIZE_T Length;

    for (Length = 0; Text[Length]; Length++)
    {
        if (!(Text[Length] >= L'0' && Text[Length] <= L'9') && !(Text[Length] >= L'a' && Text[Length] <= L'z') &&
            !(Text[Length] >= L'A' && Text[Length] <= L'Z') && Text[Length] != L'.' && Text[Length] != L'-')
        {
            return FALSE;
        }
    }
    return Length >= Minimum;
}

static
HRESULT
GetAttribute(
    _In_ IXmlReader *Xml,
    _In_ PCWSTR Name,
    _In_ BOOL Required,
    _Out_writes_(Size) PWSTR Value,
    _In_ SIZE_T Size)
{
    PCWSTR Text;
    HRESULT hr;

    Value[0] = UNICODE_NULL;
    hr = IXmlReader_MoveToAttributeByName(Xml, Name, NULL);
    if (hr == S_FALSE)
        return Required ? SCHEMA_E_MISSING_ATTRIBUTE : S_FALSE;
    if (SUCCEEDED(hr))
        hr = IXmlReader_GetValue(Xml, &Text, NULL);
    if (SUCCEEDED(hr) && FAILED(StringCchCopyW(Value, Size, Text)))
        hr = SCHEMA_E_VALUE;
    IXmlReader_MoveToElement(Xml);
    return hr;
}

static
VOID
SetUnsupported(
    _Inout_ PAPPX_MANIFEST Manifest,
    _In_ PCWSTR Name)
{
    if (!Manifest->Unsupported[0])
        StringCchCopyW(Manifest->Unsupported, ARRAYSIZE(Manifest->Unsupported), Name);
}

static
HRESULT
ReadIdentity(
    _Inout_ PMANIFEST_READER Reader)
{
    static const PCWSTR Architectures[] = { L"x86", L"x64", L"arm", L"arm64", L"x86a64", L"neutral" };
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    ULONGLONG Version;
    ULONG Index;
    HRESULT hr;

    hr = GetAttribute(Reader->Xml, L"Name", TRUE, Manifest->Name, ARRAYSIZE(Manifest->Name));
    if (SUCCEEDED(hr))
        hr = GetAttribute(Reader->Xml, L"Publisher", TRUE, Manifest->Publisher, ARRAYSIZE(Manifest->Publisher));
    if (SUCCEEDED(hr))
        hr = GetAttribute(Reader->Xml, L"Version", TRUE, Manifest->Version, ARRAYSIZE(Manifest->Version));
    if (SUCCEEDED(hr))
        hr = GetAttribute(Reader->Xml, L"ResourceId", FALSE, Manifest->ResourceId, ARRAYSIZE(Manifest->ResourceId));
    if (SUCCEEDED(hr))
    {
        hr = GetAttribute(Reader->Xml, L"ProcessorArchitecture", FALSE, Manifest->Architecture,
                          ARRAYSIZE(Manifest->Architecture));
    }
    if (FAILED(hr))
        return hr;
    if (hr == S_FALSE)
        StringCchCopyW(Manifest->Architecture, ARRAYSIZE(Manifest->Architecture), L"neutral");

    for (Index = 0; Index < ARRAYSIZE(Architectures) && wcscmp(Manifest->Architecture, Architectures[Index]); Index++)
        ;
    if (Index == ARRAYSIZE(Architectures) || !IsNameText(Manifest->Name, 3) || !Manifest->Publisher[0] ||
        !IsNameText(Manifest->ResourceId, 0) || !AppxParseVersion(Manifest->Version, &Version))
    {
        return SCHEMA_E_VALUE;
    }
    return S_OK;
}

static
HRESULT
ReadTarget(
    _Inout_ PMANIFEST_READER Reader)
{
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    WCHAR Name[128], Text[24];
    ULONGLONG Minimum, Tested;
    HRESULT hr;

    hr = GetAttribute(Reader->Xml, L"Name", TRUE, Name, ARRAYSIZE(Name));
    if (FAILED(hr))
        return hr;
    hr = GetAttribute(Reader->Xml, L"MinVersion", TRUE, Text, ARRAYSIZE(Text));
    if (FAILED(hr))
        return hr;
    if (!AppxParseVersion(Text, &Minimum))
        return SCHEMA_E_VALUE;
    hr = GetAttribute(Reader->Xml, L"MaxVersionTested", TRUE, Text, ARRAYSIZE(Text));
    if (FAILED(hr))
        return hr;
    if (!AppxParseVersion(Text, &Tested))
        return SCHEMA_E_VALUE;
    if (Tested < Minimum)
        return APPX_E_INVALID_MANIFEST;

    if (!wcscmp(Name, L"Windows.Desktop") || !wcscmp(Name, L"Windows.Universal"))
    {
        if (!Manifest->HasDesktopFamily || Minimum < Manifest->MinVersion)
            Manifest->MinVersion = Minimum;
        Manifest->HasDesktopFamily = TRUE;
    }
    return S_OK;
}

static
BOOL
IsApplicationId(
    _In_ PCWSTR Text)
{
    BOOL First = TRUE;

    for (; *Text; Text++)
    {
        const BOOL Letter = (*Text >= L'a' && *Text <= L'z') || (*Text >= L'A' && *Text <= L'Z');

        if (First ? !Letter : !Letter && *Text != L'.' && !(*Text >= L'0' && *Text <= L'9'))
            return FALSE;
        First = *Text == L'.';
    }
    return !First;
}

static
BOOL
HasReservedName(
    _In_ PCWSTR Id)
{
    static const PCWSTR Names[] = { L"CON", L"PRN", L"AUX", L"NUL", L"COM", L"LPT" };
    SIZE_T Length;
    ULONG Index;

    for (;; Id += Length + 1)
    {
        Length = wcscspn(Id, L".");
        for (Index = 0; Index < ARRAYSIZE(Names); Index++)
        {
            if (!_wcsnicmp(Id, Names[Index], 3) && (Index < 4 ? Length == 3 : Length == 4 && Id[3] >= L'1' && Id[3] <= L'9'))
                return TRUE;
        }
        if (!Id[Length])
            return FALSE;
    }
}

static
BOOL
IsProgramPath(
    _In_ PCWSTR Path)
{
    const WCHAR Separators[] = { Path[wcscspn(Path, L"\\/")], UNICODE_NULL };
    SIZE_T Length = wcslen(Path);

    if (Length <= 4 || _wcsicmp(Path + Length - 4, L".exe"))
        return FALSE;
    if (wcscspn(Path, L"<>\":%|?*") < Length)
        return FALSE;
    for (;; Path += Length + 1)
    {
        Length = wcscspn(Path, L"\\/");
        /* Win32 drops dots and spaces at the end of a part, so ".. " would name the parent too */
        if (!Length || Path[Length - 1] == L'.' || Path[Length - 1] == L' ')
            return FALSE;
        if (!Path[Length])
            return TRUE;
        if (Path[Length] != Separators[0])
            return FALSE;
    }
}

static
BOOL
HasAttribute(
    _In_ IXmlReader *Xml,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Namespace)
{
    const BOOL Found = IXmlReader_MoveToAttributeByName(Xml, Name, Namespace) == S_OK;

    IXmlReader_MoveToElement(Xml);
    return Found;
}

static
HRESULT
ReadApplication(
    _Inout_ PMANIFEST_READER Reader)
{
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    PAPPX_APPLICATION Application;
    BOOL HasProgram;
    HRESULT hr;
    ULONG Index;

    if (Manifest->ApplicationCount == APPX_MAX_APPLICATIONS)
        return SCHEMA_E_UNEXPECTED_ELEMENT;
    if (!Manifest->Applications)
    {
        Manifest->Applications = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                           APPX_MAX_APPLICATIONS * sizeof(*Manifest->Applications));
        if (!Manifest->Applications)
            return E_OUTOFMEMORY;
    }
    Application = &Manifest->Applications[Manifest->ApplicationCount];

    hr = GetAttribute(Reader->Xml, L"Id", TRUE, Application->Id, ARRAYSIZE(Application->Id));
    if (SUCCEEDED(hr))
        hr = GetAttribute(Reader->Xml, L"Executable", FALSE, Application->Executable, ARRAYSIZE(Application->Executable));
    HasProgram = hr == S_OK;
    if (SUCCEEDED(hr))
        hr = GetAttribute(Reader->Xml, L"EntryPoint", FALSE, Application->EntryPoint, ARRAYSIZE(Application->EntryPoint));
    if (FAILED(hr))
        return hr;
    if (!IsApplicationId(Application->Id) || (HasProgram && !IsProgramPath(Application->Executable)) ||
        (hr == S_OK && !Application->EntryPoint[0]))
    {
        return SCHEMA_E_VALUE;
    }
    if (HasReservedName(Application->Id))
        return APPX_E_INVALID_MANIFEST;
    if ((!HasProgram || hr == S_FALSE) && !HasAttribute(Reader->Xml, L"StartPage", NULL) &&
        !HasAttribute(Reader->Xml, L"RuntimeBehavior", UAP10_NAMESPACE) &&
        !HasAttribute(Reader->Xml, L"HostId", UAP10_NAMESPACE))
    {
        return APPX_E_INVALID_MANIFEST;
    }
    /* TODO: Windows 11 lets two applications have names that differ in case only, which the index cannot */
    for (Index = 0; Index < Manifest->ApplicationCount; Index++)
    {
        if (!_wcsicmp(Manifest->Applications[Index].Id, Application->Id))
            return SCHEMA_E_DUPLICATE;
    }

    Manifest->ApplicationCount++;
    return S_OK;
}

static
BOOL
IsAt(
    _In_ const MANIFEST_READER *Reader,
    _In_ ULONG Depth,
    _In_ PCWSTR Parent)
{
    return Reader->Depth == Depth && !wcscmp(Reader->Path[Depth - 1], Parent);
}

static
HRESULT
ReadElement(
    _Inout_ PMANIFEST_READER Reader,
    _In_ PCWSTR Name,
    _In_ BOOL Foundation,
    _In_ BOOL Restricted)
{
    static const PCWSTR PackageChildren[] =
        { L"Identity", L"Properties", L"Dependencies", L"Resources", L"Applications", L"Capabilities", L"Extensions" };
    static const PCWSTR PropertiesChildren[] =
        { L"Framework", L"ResourcePackage", L"DisplayName", L"PublisherDisplayName", L"Description", L"Logo" };
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    WCHAR Category[64];
    ULONG Index;
    HRESULT hr;

    if (Reader->Depth == 0)
        return Foundation && !wcscmp(Name, L"Package") ? S_OK : SCHEMA_E_UNEXPECTED_ELEMENT;

    if (!wcscmp(Name, L"Extension"))
    {
        hr = GetAttribute(Reader->Xml, L"Category", TRUE, Category, ARRAYSIZE(Category));
        /* A class of the package's own needs nothing outside the package */
        if (SUCCEEDED(hr) && wcsncmp(Category, L"windows.activatableClass.", 25))
            SetUnsupported(Manifest, Category);
        return hr;
    }
    if (Foundation && IsAt(Reader, 2, L"Dependencies") && !wcscmp(Name, L"PackageDependency"))
    {
        WCHAR Dependency[ARRAYSIZE(Manifest->Dependency)];

        hr = GetAttribute(Reader->Xml, L"Name", TRUE, Dependency, ARRAYSIZE(Dependency));
        if (SUCCEEDED(hr) && !IsNameText(Dependency, 3))
            hr = SCHEMA_E_VALUE;
        if (SUCCEEDED(hr) && !Manifest->Dependency[0])
            StringCchCopyW(Manifest->Dependency, ARRAYSIZE(Manifest->Dependency), Dependency);
        return hr;
    }
    if (IsAt(Reader, 2, L"Dependencies") && wcscmp(Name, L"TargetDeviceFamily"))
    {
        SetUnsupported(Manifest, Name);
        return S_OK;
    }
    if (Restricted && IsAt(Reader, 2, L"Capabilities") && !wcscmp(Name, L"Capability"))
    {
        WCHAR Capability[256];

        hr = GetAttribute(Reader->Xml, L"Name", TRUE, Capability, ARRAYSIZE(Capability));
        if (SUCCEEDED(hr) && !wcscmp(Capability, L"runFullTrust"))
            Reader->Found |= HAS_FULL_TRUST;
        return hr;
    }
    if (!Foundation)
        return S_OK;

    if (Reader->Depth == 1)
    {
        for (Index = 0; Index < ARRAYSIZE(PackageChildren) && wcscmp(Name, PackageChildren[Index]); Index++)
            ;
        if (Index == ARRAYSIZE(PackageChildren))
            return SCHEMA_E_UNEXPECTED_ELEMENT;
        if (Index == 0)
        {
            if (Reader->Found & HAS_IDENTITY)
                return SCHEMA_E_UNEXPECTED_ELEMENT;
            Reader->Found |= HAS_IDENTITY;
            return ReadIdentity(Reader);
        }
        if (Index == 1)
            Reader->Found |= HAS_PROPERTIES;
        if (Index == 2)
            Reader->Found |= HAS_DEPENDENCIES;
        if (Index == 5)
            Reader->Found |= HAS_CAPABILITIES;
        return S_OK;
    }
    if (IsAt(Reader, 2, L"Properties"))
    {
        for (Index = 0; Index < ARRAYSIZE(PropertiesChildren) && wcscmp(Name, PropertiesChildren[Index]); Index++)
            ;
        return Index < ARRAYSIZE(PropertiesChildren) ? S_OK : SCHEMA_E_UNEXPECTED_ELEMENT;
    }
    if (IsAt(Reader, 2, L"Dependencies"))
    {
        Reader->Found |= HAS_TARGET;
        return ReadTarget(Reader);
    }
    if (IsAt(Reader, 2, L"Applications"))
        return wcscmp(Name, L"Application") ? SCHEMA_E_UNEXPECTED_ELEMENT : ReadApplication(Reader);
    return S_OK;
}

static
HRESULT
AppendText(
    _Inout_updates_(Size) PWSTR Value,
    _In_ SIZE_T Size,
    _In_ PCWSTR Text)
{
    return SUCCEEDED(StringCchCatW(Value, Size, Text)) ? S_OK : SCHEMA_E_VALUE;
}

static
HRESULT
ReadText(
    _Inout_ PMANIFEST_READER Reader,
    _In_ PCWSTR Text)
{
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    PCWSTR Name;

    if (Reader->Depth != 3 || wcscmp(Reader->Path[1], L"Properties"))
        return S_OK;
    Name = Reader->Path[2];
    if (!wcscmp(Name, L"DisplayName"))
    {
        Reader->Found |= HAS_DISPLAY_NAME;
        return AppendText(Manifest->DisplayName, ARRAYSIZE(Manifest->DisplayName), Text);
    }
    if (!wcscmp(Name, L"PublisherDisplayName"))
    {
        Reader->Found |= HAS_PUBLISHER_NAME;
        return AppendText(Manifest->PublisherDisplayName, ARRAYSIZE(Manifest->PublisherDisplayName), Text);
    }
    if (!wcscmp(Name, L"Description"))
        return AppendText(Manifest->Description, ARRAYSIZE(Manifest->Description), Text);
    if (!wcscmp(Name, L"Logo"))
    {
        Reader->Found |= HAS_LOGO;
        return AppendText(Manifest->Logo, ARRAYSIZE(Manifest->Logo), Text);
    }
    if (!wcscmp(Name, L"Framework") || !wcscmp(Name, L"ResourcePackage"))
    {
        if (!wcscmp(Text, L"true") || !wcscmp(Text, L"1"))
        {
            Reader->Found |= HAS_NOT_MAIN;
            SetUnsupported(Manifest, Name);
        }
        else if (wcscmp(Text, L"false") && wcscmp(Text, L"0"))
            return SCHEMA_E_VALUE;
    }
    return S_OK;
}

static
HRESULT
ReadNodes(
    _Inout_ PMANIFEST_READER Reader)
{
    PCWSTR Name, Namespace, Text;
    XmlNodeType Type;
    BOOL Foundation, Empty;
    ULONG Index;
    HRESULT hr;

    for (;;)
    {
        hr = IXmlReader_Read(Reader->Xml, &Type);
        if (hr != S_OK)
            break;
        if (Type == XmlNodeType_Element)
        {
            hr = IXmlReader_GetLocalName(Reader->Xml, &Name, NULL);
            if (SUCCEEDED(hr))
                hr = IXmlReader_GetNamespaceUri(Reader->Xml, &Namespace, NULL);
            if (FAILED(hr))
                return hr;
            if (Reader->Depth == MAX_DEPTH)
                return APPX_E_INVALID_MANIFEST;
            Foundation = !wcscmp(Namespace, FOUNDATION_NAMESPACE);
            /* A name longer than the buffer is none the parser knows, and stays different once cut */
            StringCchCopyW(Reader->Path[Reader->Depth], ARRAYSIZE(Reader->Path[0]), Foundation ? Name : L"");
            Empty = IXmlReader_IsEmptyElement(Reader->Xml);
            hr = ReadElement(Reader, Name, Foundation, !wcscmp(Namespace, RESTRICTED_NAMESPACE));
            if (FAILED(hr))
                return hr;
            if (!Empty)
                Reader->Depth++;
        }
        else if (Type == XmlNodeType_EndElement)
        {
            assert(Reader->Depth > 0);
            Reader->Depth--;
        }
        else if (Type == XmlNodeType_Text || Type == XmlNodeType_CDATA)
        {
            hr = IXmlReader_GetValue(Reader->Xml, &Text, NULL);
            if (SUCCEEDED(hr))
                hr = ReadText(Reader, Text);
            if (FAILED(hr))
                return hr;
        }
    }
    if (FAILED(hr))
        return hr;
    assert(Reader->Depth == 0);
    if ((Reader->Found & (HAS_CAPABILITIES | HAS_NOT_MAIN)) == (HAS_CAPABILITIES | HAS_NOT_MAIN))
        return APPX_E_INVALID_MANIFEST;
    for (Index = 0; Index < Reader->Manifest->ApplicationCount && !(Reader->Found & HAS_FULL_TRUST); Index++)
    {
        if (!_wcsicmp(Reader->Manifest->Applications[Index].EntryPoint, APPX_FULL_TRUST_ENTRY_POINT))
            return APPX_E_INVALID_MANIFEST;
    }
    /* TODO: the schema code Windows 11 gives for a missing element */
    return (Reader->Found & HAS_ALL) == HAS_ALL ? S_OK : APPX_E_INVALID_MANIFEST;
}

VOID
AppxFreeManifest(
    _Inout_ PAPPX_MANIFEST Manifest)
{
    AppxIndexFree(Manifest->Applications);
    Manifest->Applications = NULL;
    Manifest->ApplicationCount = 0;
}

HRESULT
AppxParseManifest(
    _In_ IStream *Stream,
    _Out_ PAPPX_MANIFEST Manifest)
{
    MANIFEST_READER Reader;
    HRESULT hr;

    ZeroMemory(Manifest, sizeof(*Manifest));
    ZeroMemory(&Reader, sizeof(Reader));
    Reader.Manifest = Manifest;
    hr = CreateXmlReader(&IID_IXmlReader, (PVOID *)&Reader.Xml, NULL);
    if (FAILED(hr))
        return hr;
    hr = IXmlReader_SetProperty(Reader.Xml, XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit);
    if (SUCCEEDED(hr))
        hr = IXmlReader_SetInput(Reader.Xml, (IUnknown *)Stream);
    if (SUCCEEDED(hr))
        hr = ReadNodes(&Reader);
    IXmlReader_Release(Reader.Xml);
    if (FAILED(hr))
        AppxFreeManifest(Manifest);
    return hr;
}
