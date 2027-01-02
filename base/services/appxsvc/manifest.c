/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads a package manifest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <xmllite.h>

/* The codes Windows 11 gives for a manifest that does not match its schema */
#define SCHEMA_E_INCOMPLETE ((HRESULT)0xC00CE011)
#define SCHEMA_E_MISSING_ELEMENT ((HRESULT)0xC00CE012)
#define SCHEMA_E_UNEXPECTED_ELEMENT ((HRESULT)0xC00CE014)
#define SCHEMA_E_MISSING_ATTRIBUTE ((HRESULT)0xC00CE020)
#define SCHEMA_E_VALUE ((HRESULT)0xC00CE169)
#define SCHEMA_E_DUPLICATE ((HRESULT)0xC00CE1A1)

#define FOUNDATION_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/foundation/windows10"
#define UAP10_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/uap/windows10/10"
#define RESTRICTED_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
#define MAX_DEPTH 16

/* Package\Applications\Application\Extensions\Extension */
#define EXTENSION_DEPTH 4

typedef enum _EXTENSION_KIND
{
    ExtensionOther,
    ExtensionFileType,
    ExtensionProtocol,
    ExtensionAlias,
    ExtensionStartupTask
} EXTENSION_KIND;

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
    /* The element open at each depth, empty when it is not from the foundation namespace nor inside an extension */
    WCHAR Path[MAX_DEPTH][32];
    EXTENSION_KIND Extension;
    APPX_ASSOCIATION Association;
    BOOL NeedsElement;
    BOOL NeedsFileTypes;
    BOOL NeedsFileType;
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
IsMadeOf(
    _In_ PCWSTR Text,
    _In_ PCWSTR Others)
{
    for (; *Text; Text++)
    {
        if (!(*Text >= L'a' && *Text <= L'z') && !(*Text >= L'0' && *Text <= L'9') && !wcschr(Others, *Text))
            return FALSE;
    }
    return TRUE;
}

static
HRESULT
AddAssociation(
    _Inout_ PMANIFEST_READER Reader)
{
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    PAPPX_ASSOCIATION New = &Reader->Association, *Link;

    for (Link = &Manifest->Associations; *Link; Link = &(*Link)->Next)
    {
        /* The same protocol can come twice, and the last one counts */
        if (!New->IsProtocol && !(*Link)->IsProtocol && !_wcsicmp((*Link)->Name, New->Name))
            return APPX_E_INVALID_MANIFEST;
    }
    if (Manifest->AssociationCount == APPX_MAX_ASSOCIATIONS)
        return SCHEMA_E_UNEXPECTED_ELEMENT;
    *Link = HeapAlloc(GetProcessHeap(), 0, sizeof(**Link));
    if (!*Link)
        return E_OUTOFMEMORY;
    **Link = *New;
    (*Link)->Next = NULL;
    Manifest->AssociationCount++;
    return S_OK;
}

static
BOOL
IsAliasName(
    _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);

    return Length > 4 && !_wcsicmp(Name + Length - 4, L".exe") && !Name[wcscspn(Name, L"\\/<>\":%|?*")];
}

static
HRESULT
AddAlias(
    _Inout_ PMANIFEST_READER Reader)
{
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    WCHAR Name[APPX_ALIAS_SIZE];
    PAPPX_ALIAS *Link;
    HRESULT hr;

    hr = GetAttribute(Reader->Xml, L"Alias", TRUE, Name, ARRAYSIZE(Name));
    if (FAILED(hr))
        return hr;
    if (!IsAliasName(Name))
        return SCHEMA_E_VALUE;
    for (Link = &Manifest->Aliases; *Link; Link = &(*Link)->Next)
    {
        if (!_wcsicmp((*Link)->Name, Name))
            return SCHEMA_E_DUPLICATE;
    }
    if (Manifest->AliasCount == APPX_MAX_ALIASES)
        return SCHEMA_E_UNEXPECTED_ELEMENT;
    *Link = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(**Link));
    if (!*Link)
        return E_OUTOFMEMORY;
    (*Link)->Application = Manifest->ApplicationCount - 1;
    StringCchCopyW((*Link)->Name, ARRAYSIZE((*Link)->Name), Name);
    Manifest->AliasCount++;
    return S_OK;
}

static
HRESULT
ReadParameters(
    _Inout_ PMANIFEST_READER Reader)
{
    HRESULT hr = GetAttribute(Reader->Xml, L"Parameters", FALSE, Reader->Association.Parameters, APPX_PARAMETERS_SIZE);

    return hr == S_OK && !Reader->Association.Parameters[0] ? SCHEMA_E_VALUE : hr;
}

static
BOOL
IsInApplication(
    _In_ const MANIFEST_READER *Reader)
{
    return Reader->Depth > 2 && !wcscmp(Reader->Path[1], L"Applications") && !wcscmp(Reader->Path[2], L"Application");
}

static
HRESULT
ReadExtension(
    _Inout_ PMANIFEST_READER Reader)
{
    /* TODO: links to web sites open in the browser, Simple MAPI does not reach the package, old shortcuts stay */
    static const PCWSTR Ignored[] = { L"windows.appUriHandler", L"windows.mailProvider", L"windows.desktopAppMigration" };
    PAPPX_MANIFEST Manifest = Reader->Manifest;
    const APPX_APPLICATION *Application;
    WCHAR Category[64], Executable[APPX_EXECUTABLE_SIZE];
    ULONG Index;
    HRESULT hr;

    Reader->Extension = ExtensionOther;
    ZeroMemory(&Reader->Association, sizeof(Reader->Association));
    hr = GetAttribute(Reader->Xml, L"Category", TRUE, Category, ARRAYSIZE(Category));
    if (FAILED(hr))
        return hr;
    /* A class of the package's own needs nothing outside the package */
    if (!wcsncmp(Category, L"windows.activatableClass.", 25))
        return S_OK;
    if (Reader->Depth != EXTENSION_DEPTH || !IsInApplication(Reader) || wcscmp(Reader->Path[3], L"Extensions"))
    {
        SetUnsupported(Manifest, Category);
        return S_OK;
    }
    assert(Manifest->ApplicationCount);

    for (Index = 0; Index < ARRAYSIZE(Ignored); Index++)
    {
        if (!wcscmp(Category, Ignored[Index]))
            return S_OK;
    }
    if (!wcscmp(Category, L"windows.startupTask"))
        Reader->Extension = ExtensionStartupTask;
    else if (!wcscmp(Category, L"windows.fileTypeAssociation"))
        Reader->Extension = ExtensionFileType;
    else if (!wcscmp(Category, L"windows.appExecutionAlias"))
        Reader->Extension = ExtensionAlias;
    else if (!wcscmp(Category, L"windows.protocol"))
        Reader->Extension = ExtensionProtocol;
    else
    {
        SetUnsupported(Manifest, Category);
        return S_OK;
    }
    Reader->NeedsElement = TRUE;
    Application = &Manifest->Applications[Manifest->ApplicationCount - 1];
    /* TODO: applications of the UWP model, which cannot be started yet */
    if (Reader->Extension != ExtensionStartupTask &&
        (_wcsicmp(Application->EntryPoint, APPX_FULL_TRUST_ENTRY_POINT) || !Application->Executable[0]))
    {
        SetUnsupported(Manifest, Category);
    }

    hr = GetAttribute(Reader->Xml, L"Executable", FALSE, Executable, ARRAYSIZE(Executable));
    if (hr != S_OK)
        return hr;
    if (!IsProgramPath(Executable))
        return SCHEMA_E_VALUE;
    /* TODO: an extension that starts another program than its application */
    if (Reader->Extension != ExtensionStartupTask &&
        _wcsicmp(Executable, Application->Executable))
        SetUnsupported(Manifest, Category);
    return S_OK;
}

static
HRESULT
ReadInsideExtension(
    _Inout_ PMANIFEST_READER Reader,
    _In_ PCWSTR Name)
{
    PAPPX_ASSOCIATION Association = &Reader->Association;
    WCHAR Text[256];
    HRESULT hr;

    if (Reader->Extension == ExtensionStartupTask && Reader->Depth == EXTENSION_DEPTH + 1 && !wcscmp(Name, L"StartupTask"))
    {
        Reader->NeedsElement = FALSE;
        hr = GetAttribute(Reader->Xml, L"TaskId", TRUE, Text, ARRAYSIZE(Text));
        if (SUCCEEDED(hr))
            hr = GetAttribute(Reader->Xml, L"Enabled", FALSE, Text, ARRAYSIZE(Text));
        /* TODO: start the task at logon; one that is off waits for the user or the program to turn it on */
        if (hr == S_FALSE || (hr == S_OK && wcscmp(Text, L"false") && wcscmp(Text, L"0")))
            SetUnsupported(Reader->Manifest, L"windows.startupTask");
        return hr;
    }
    if (Reader->Extension == ExtensionProtocol && Reader->Depth == EXTENSION_DEPTH + 1 && !wcscmp(Name, L"Protocol"))
    {
        ZeroMemory(Association, sizeof(*Association));
        Association->Application = Reader->Manifest->ApplicationCount - 1;
        Association->IsProtocol = TRUE;
        Reader->NeedsElement = FALSE;
        hr = GetAttribute(Reader->Xml, L"Name", TRUE, Association->Name, 40);
        if (SUCCEEDED(hr))
            hr = ReadParameters(Reader);
        if (FAILED(hr))
            return hr;
        if (!Association->Name[0] || !Association->Name[1] || Association->Name[0] < L'a' || Association->Name[0] > L'z' ||
            !IsMadeOf(Association->Name, L"-.+"))
        {
            return SCHEMA_E_VALUE;
        }
        return AddAssociation(Reader);
    }
    if (Reader->Extension == ExtensionAlias && Reader->Depth == EXTENSION_DEPTH + 1 && !wcscmp(Name, L"AppExecutionAlias"))
        Reader->NeedsElement = FALSE;
    if (Reader->Extension == ExtensionAlias && Reader->Depth == EXTENSION_DEPTH + 2 && !wcscmp(Name, L"ExecutionAlias") &&
        !wcscmp(Reader->Path[EXTENSION_DEPTH + 1], L"AppExecutionAlias"))
    {
        return AddAlias(Reader);
    }
    if (Reader->Extension != ExtensionFileType)
        return S_OK;

    if (Reader->Depth == EXTENSION_DEPTH + 1 && !wcscmp(Name, L"FileTypeAssociation"))
    {
        ZeroMemory(Association, sizeof(*Association));
        Association->Application = Reader->Manifest->ApplicationCount - 1;
        Reader->NeedsElement = FALSE;
        Reader->NeedsFileTypes = TRUE;
        hr = GetAttribute(Reader->Xml, L"Name", TRUE, Association->Group, ARRAYSIZE(Association->Group));
        if (SUCCEEDED(hr))
            hr = ReadParameters(Reader);
        if (FAILED(hr))
            return hr;
        return Association->Group[0] && IsMadeOf(Association->Group, L"-_.") ? S_OK : SCHEMA_E_VALUE;
    }
    if (wcscmp(Reader->Path[EXTENSION_DEPTH + 1], L"FileTypeAssociation"))
        return S_OK;
    if (Reader->Depth == EXTENSION_DEPTH + 2 && !wcscmp(Name, L"SupportedFileTypes"))
    {
        Reader->NeedsFileTypes = FALSE;
        Reader->NeedsFileType = TRUE;
    }
    /* TODO: SupportsAnyFileType and SupportedVerbs */
    if (Reader->Depth == EXTENSION_DEPTH + 3 && !wcscmp(Reader->Path[EXTENSION_DEPTH + 2], L"SupportedFileTypes"))
    {
        Reader->NeedsFileType = FALSE;
        Association->Name[0] = UNICODE_NULL;
    }
    return S_OK;
}

static
BOOL
IsInFileType(
    _In_ const MANIFEST_READER *Reader)
{
    return Reader->Extension == ExtensionFileType && Reader->Depth == EXTENSION_DEPTH + 4 &&
           !wcscmp(Reader->Path[EXTENSION_DEPTH + 1], L"FileTypeAssociation") &&
           !wcscmp(Reader->Path[EXTENSION_DEPTH + 2], L"SupportedFileTypes") &&
           !wcscmp(Reader->Path[EXTENSION_DEPTH + 3], L"FileType");
}

static
HRESULT
EndElement(
    _Inout_ PMANIFEST_READER Reader)
{
    PCWSTR Type = Reader->Association.Name;
    HRESULT hr = S_OK;

    assert(Reader->Depth > 0);
    if (IsInFileType(Reader))
    {
        if (Type[0] != L'.' || !Type[1] || Type[1 + wcscspn(Type + 1, L".\\")])
            return SCHEMA_E_VALUE;
        hr = AddAssociation(Reader);
    }
    else if (Reader->Extension == ExtensionFileType && Reader->Depth == EXTENSION_DEPTH + 3 && Reader->NeedsFileType)
        return SCHEMA_E_INCOMPLETE;
    else if (Reader->Extension == ExtensionFileType && Reader->Depth == EXTENSION_DEPTH + 2 && Reader->NeedsFileTypes)
        return SCHEMA_E_MISSING_ELEMENT;
    else if (Reader->Depth == EXTENSION_DEPTH + 1)
    {
        if (Reader->Extension != ExtensionOther && Reader->NeedsElement)
            return APPX_E_INVALID_MANIFEST;
        Reader->Extension = ExtensionOther;
    }
    Reader->Depth--;
    return hr;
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
    ULONG Index;
    HRESULT hr;

    if (Reader->Depth == 0)
        return Foundation && !wcscmp(Name, L"Package") ? S_OK : SCHEMA_E_UNEXPECTED_ELEMENT;

    if (!wcscmp(Name, L"Extension"))
        return ReadExtension(Reader);
    if (Reader->Depth > EXTENSION_DEPTH)
        return ReadInsideExtension(Reader, Name);
    if (Reader->Depth == 3 && IsInApplication(Reader) && !wcscmp(Name, L"VisualElements"))
    {
        PAPPX_APPLICATION Application;

        assert(Manifest->ApplicationCount);
        Application = &Manifest->Applications[Manifest->ApplicationCount - 1];
        return GetAttribute(Reader->Xml, L"DisplayName", TRUE, Application->DisplayName, ARRAYSIZE(Application->DisplayName));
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

    if (IsInFileType(Reader))
        return AppendText(Reader->Association.Name, ARRAYSIZE(Reader->Association.Name), Text);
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
            StringCchCopyW(Reader->Path[Reader->Depth], ARRAYSIZE(Reader->Path[0]),
                           Foundation || Reader->Depth > EXTENSION_DEPTH ? Name : L"");
            Empty = IXmlReader_IsEmptyElement(Reader->Xml);
            hr = ReadElement(Reader, Name, Foundation, !wcscmp(Namespace, RESTRICTED_NAMESPACE));
            if (FAILED(hr))
                return hr;
            Reader->Depth++;
            if (Empty)
                hr = EndElement(Reader);
        }
        else if (Type == XmlNodeType_EndElement)
            hr = EndElement(Reader);
        else if (Type == XmlNodeType_Text || Type == XmlNodeType_CDATA)
        {
            hr = IXmlReader_GetValue(Reader->Xml, &Text, NULL);
            if (SUCCEEDED(hr))
                hr = ReadText(Reader, Text);
        }
        if (FAILED(hr))
            return hr;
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

/* The names Windows 11 keeps for itself, of those that were tried on it */
PCWSTR
AppxFindReserved(
    _In_ const APPX_MANIFEST *Manifest)
{
    static const PCWSTR Types[] =
    {
        L".accountpicture-ms", L".application", L".appref-ms", L".bat", L".cer", L".chm", L".cmd", L".com", L".cpl", L".crt",
        L".dll", L".drv", L".exe", L".gadget", L".hlp", L".hta", L".lnk", L".ocx", L".pif", L".reg", L".scr", L".shb", L".sys",
        L".ttf", L".url", L".ws", L".wsf", L".wsh"
    };
    static const PCWSTR Protocols[] =
    {
        L"application.manifest", L"blob", L"file", L"ms-accountpictureprovider", L"ms-appdata", L"ms-appx", L"ms-appx-web",
        L"ms-autoplay", L"windows.tile.immersive"
    };
    const APPX_ASSOCIATION *Association;
    ULONG Index;

    for (Association = Manifest->Associations; Association; Association = Association->Next)
    {
        const PCWSTR *Names = Association->IsProtocol ? Protocols : Types;
        const ULONG Count = Association->IsProtocol ? ARRAYSIZE(Protocols) : ARRAYSIZE(Types);

        for (Index = 0; Index < Count; Index++)
        {
            if (!_wcsicmp(Association->Name, Names[Index]))
                return Association->Name;
        }
    }
    return NULL;
}

VOID
AppxFreeManifest(
    _Inout_ PAPPX_MANIFEST Manifest)
{
    AppxIndexFree(Manifest->Applications);
    Manifest->Applications = NULL;
    Manifest->ApplicationCount = 0;
    while (Manifest->Associations)
    {
        PAPPX_ASSOCIATION Next = Manifest->Associations->Next;

        AppxIndexFree(Manifest->Associations);
        Manifest->Associations = Next;
    }
    Manifest->AssociationCount = 0;
    while (Manifest->Aliases)
    {
        PAPPX_ALIAS Next = Manifest->Aliases->Next;

        AppxIndexFree(Manifest->Aliases);
        Manifest->Aliases = Next;
    }
    Manifest->AliasCount = 0;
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
