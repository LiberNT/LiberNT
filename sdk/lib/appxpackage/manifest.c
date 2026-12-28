/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Manifest of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define MANIFEST_NAMESPACE L"http://schemas.microsoft.com/appx/manifest/foundation/windows10"
#define MANIFEST_NAMESPACE_8 L"http://schemas.microsoft.com/appx/2010/manifest"
#define VERSION_10 0x000A000000000000ULL

typedef struct _MANIFEST
{
    APPX_MANIFEST Manifest;
    APPX_POOL Pool;
    PCWSTR Namespace;
    WCHAR Section[32];
    ULONG Properties;
    APPX_ARRAY Languages;
    APPX_ARRAY Dependencies;
    APPX_ARRAY DeviceCapabilities;
    APPX_ARRAY Applications;
} MANIFEST, *PMANIFEST;

static
HRESULT
AddString(
    _In_ PAPPX_XML Xml,
    _In_ PCWSTR Attribute,
    _Inout_ PMANIFEST Manifest,
    _Inout_ PAPPX_ARRAY Array)
{
    PCWSTR Value, *Item;
    HRESULT hr;

    hr = AppxXmlString(Xml, Attribute, FALSE, &Manifest->Pool, &Value);
    if (hr != S_OK)
        return hr;
    Item = AppxArrayAdd(Array, sizeof(*Item));
    if (!Item)
        return E_OUTOFMEMORY;
    *Item = Value;
    return S_OK;
}

static
HRESULT
ReadIdentity(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    PAPPX_IDENTITY Identity = &Manifest->Manifest.Identity;
    HRESULT hr;

    if (Identity->Name)
        return Xml->Invalid;
    hr = AppxXmlIdentity(Xml, L"ProcessorArchitecture", &Manifest->Pool, Identity, NULL);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"Name", TRUE, &Manifest->Pool, &Identity->Name);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"Publisher", TRUE, &Manifest->Pool, &Identity->Publisher);
    if (SUCCEEDED(hr) && (!AppxIsIdentifier(Identity->Name, APPX_NAME_LENGTH_MIN, APPX_NAME_LENGTH_MAX) || !Identity->Publisher[0]))
        hr = Xml->Invalid;
    return hr;
}

static
HRESULT
ReadProperty(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    PAPPX_MANIFEST Result = &Manifest->Manifest;
    const struct
    {
        PCWSTR Name;
        PCWSTR *Text;
        PBOOL Flag;
    } Properties[] =
    {
        { L"DisplayName", &Result->DisplayName },
        { L"PublisherDisplayName", &Result->PublisherDisplayName },
        { L"Logo", &Result->Logo },
        { L"Description", &Result->Description },
        { L"Framework", NULL, &Result->Framework },
        { L"ResourcePackage", NULL, &Result->ResourcePackage },
    };
    PCWSTR Text;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Properties) && wcscmp(Xml->Name, Properties[Index].Name); Index++)
        ;
    if (Index == ARRAYSIZE(Properties))
        return S_OK;
    if (Manifest->Properties & 1 << Index)
        return Xml->Invalid;
    Manifest->Properties |= 1 << Index;
    hr = AppxXmlText(Xml, &Manifest->Pool, &Text);
    if (FAILED(hr))
        return hr;
    if (Properties[Index].Text)
        *Properties[Index].Text = Text;
    else
        *Properties[Index].Flag = !wcscmp(Text, L"true") || !wcscmp(Text, L"1");
    return S_OK;
}

static
HRESULT
ReadDependency(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    PAPPX_DEPENDENCY Dependency;
    HRESULT hr;

    Dependency = AppxArrayAdd(&Manifest->Dependencies, sizeof(*Dependency));
    if (!Dependency)
        return E_OUTOFMEMORY;
    hr = AppxXmlString(Xml, L"Name", TRUE, &Manifest->Pool, &Dependency->Name);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"Publisher", FALSE, &Manifest->Pool, &Dependency->Publisher);
    if (SUCCEEDED(hr))
        hr = AppxXmlVersion(Xml, L"MinVersion", FALSE, &Dependency->MinVersion);
    return hr;
}

static
HRESULT
ReadCapability(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    static const PCWSTR Capabilities[] =
    {
        L"internetClient", L"internetClientServer", L"privateNetworkClientServer", L"documentsLibrary", L"picturesLibrary",
        L"videosLibrary", L"musicLibrary", L"enterpriseAuthentication", L"sharedUserCertificates", L"removableStorage",
        L"appointments", L"contacts"
    };
    PCWSTR Name;
    ULONG Index;
    HRESULT hr;

    hr = AppxXmlString(Xml, L"Name", TRUE, &Manifest->Pool, &Name);
    if (FAILED(hr))
        return hr;
    for (Index = 0; Index < ARRAYSIZE(Capabilities); Index++)
    {
        if (!wcscmp(Name, Capabilities[Index]))
            Manifest->Manifest.Capabilities |= 1 << Index;
    }
    return S_OK;
}

static
HRESULT
ReadApplicationPart(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    static const struct
    {
        PCWSTR Element;
        PCWSTR Attribute;
        APPX_APPLICATION_VALUE Value;
    } Values[] =
    {
        { L"Application", L"Id", AppxApplicationId },
        { L"Application", L"Executable", AppxApplicationExecutable },
        { L"Application", L"EntryPoint", AppxApplicationEntryPoint },
        { L"Application", L"StartPage", AppxApplicationStartPage },
        { L"VisualElements", L"DisplayName", AppxApplicationDisplayName },
        { L"VisualElements", L"Description", AppxApplicationDescription },
        { L"VisualElements", L"BackgroundColor", AppxApplicationBackgroundColor },
        { L"VisualElements", L"ForegroundText", AppxApplicationForegroundText },
        { L"VisualElements", L"AppListEntry", AppxApplicationAppListEntry },
        { L"VisualElements", L"VisualGroup", AppxApplicationVisualGroup },
        { L"VisualElements", L"Logo", AppxApplicationSquare150x150Logo },
        { L"VisualElements", L"Square150x150Logo", AppxApplicationSquare150x150Logo },
        { L"VisualElements", L"SmallLogo", AppxApplicationSquare44x44Logo },
        { L"VisualElements", L"Square44x44Logo", AppxApplicationSquare44x44Logo },
        { L"DefaultTile", L"ShortName", AppxApplicationShortName },
        { L"DefaultTile", L"WideLogo", AppxApplicationWide310x150Logo },
        { L"DefaultTile", L"Wide310x150Logo", AppxApplicationWide310x150Logo },
        { L"DefaultTile", L"Square70x70Logo", AppxApplicationSquare70x70Logo },
        { L"DefaultTile", L"Square71x71Logo", AppxApplicationSquare71x71Logo },
        { L"DefaultTile", L"Square310x310Logo", AppxApplicationSquare310x310Logo },
        { L"DefaultTile", L"DefaultSize", AppxApplicationDefaultSize },
        { L"LockScreen", L"BadgeLogo", AppxApplicationLockScreenLogo },
        { L"LockScreen", L"Notification", AppxApplicationLockScreenNotification },
        { L"ApplicationView", L"MinWidth", AppxApplicationMinWidth },
    };
    PAPPX_APPLICATION Application;
    PCWSTR Value;
    ULONG Index;
    HRESULT hr;

    Application = (PAPPX_APPLICATION)Manifest->Applications.Data + Manifest->Applications.Count - 1;
    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        if (wcscmp(Xml->Name, Values[Index].Element))
            continue;
        hr = AppxXmlString(Xml, Values[Index].Attribute, FALSE, &Manifest->Pool, &Value);
        if (FAILED(hr))
            return hr;
        if (Value)
            Application->Values[Values[Index].Value] = Value;
    }
    return S_OK;
}

static
HRESULT
ReadElement(
    _In_ PAPPX_XML Xml,
    _Inout_ PMANIFEST Manifest)
{
    PCWSTR Section = Manifest->Section;
    PULONGLONG Version;
    PCWSTR Text;
    HRESULT hr;

    if (Xml->Depth == 0)
    {
        Manifest->Namespace = !wcscmp(Xml->Namespace, MANIFEST_NAMESPACE) ? MANIFEST_NAMESPACE : MANIFEST_NAMESPACE_8;
        return wcscmp(Xml->Name, L"Package") || wcscmp(Xml->Namespace, Manifest->Namespace) ? Xml->Invalid : S_OK;
    }
    if (Xml->Depth == 1)
    {
        Manifest->Section[0] = UNICODE_NULL;
        if (!wcscmp(Xml->Namespace, Manifest->Namespace))
            StringCchCopyW(Manifest->Section, ARRAYSIZE(Manifest->Section), Xml->Name);
        return wcscmp(Section, L"Identity") ? S_OK : ReadIdentity(Xml, Manifest);
    }
    if (!wcscmp(Section, L"Applications"))
    {
        if (Xml->Depth == 2 && !wcscmp(Xml->Name, L"Application") && !AppxArrayAdd(&Manifest->Applications, sizeof(APPX_APPLICATION)))
            return E_OUTOFMEMORY;
        return Manifest->Applications.Count && Xml->Depth <= 5 ? ReadApplicationPart(Xml, Manifest) : S_OK;
    }
    if (Xml->Depth != 2)
        return S_OK;
    if (!wcscmp(Section, L"Properties"))
        return ReadProperty(Xml, Manifest);
    if (!wcscmp(Section, L"Resources") && !wcscmp(Xml->Name, L"Resource"))
        return AddString(Xml, L"Language", Manifest, &Manifest->Languages);
    if (!wcscmp(Section, L"Dependencies") && !wcscmp(Xml->Name, L"PackageDependency"))
        return ReadDependency(Xml, Manifest);
    if (!wcscmp(Section, L"Capabilities"))
        return wcscmp(Xml->Name, L"DeviceCapability") ? ReadCapability(Xml, Manifest) : AddString(Xml, L"Name", Manifest, &Manifest->DeviceCapabilities);
    if (!wcscmp(Section, L"Prerequisites") && (!wcscmp(Xml->Name, L"OSMinVersion") || !wcscmp(Xml->Name, L"OSMaxVersionTested")))
    {
        Version = !wcscmp(Xml->Name, L"OSMinVersion") ? &Manifest->Manifest.MinVersion : &Manifest->Manifest.MaxVersionTested;
        hr = AppxXmlText(Xml, &Manifest->Pool, &Text);
        return SUCCEEDED(hr) && !AppxParseVersionText(Text, 2, Version) ? Xml->Invalid : hr;
    }
    return S_OK;
}

static
HRESULT
FinishManifest(
    _Inout_ PMANIFEST Manifest)
{
    PAPPX_MANIFEST Result = &Manifest->Manifest;

    /* TODO: the rest of what the schema of the manifest asks for */
    if (!Result->Identity.Name || !Result->DisplayName || !Result->PublisherDisplayName || !Result->Logo)
        return APPX_E_INVALID_MANIFEST;
    if (!wcscmp(Manifest->Namespace, MANIFEST_NAMESPACE))
        Result->MinVersion = Result->MaxVersionTested = VERSION_10;
    Result->LanguageCount = Manifest->Languages.Count;
    Result->Languages = AppxPoolCopy(&Manifest->Pool, Manifest->Languages.Data, Manifest->Languages.Count * sizeof(PCWSTR));
    Result->DependencyCount = Manifest->Dependencies.Count;
    Result->Dependencies = AppxPoolCopy(&Manifest->Pool, Manifest->Dependencies.Data, Manifest->Dependencies.Count * sizeof(APPX_DEPENDENCY));
    Result->DeviceCapabilityCount = Manifest->DeviceCapabilities.Count;
    Result->DeviceCapabilities = AppxPoolCopy(&Manifest->Pool, Manifest->DeviceCapabilities.Data,
                                              Manifest->DeviceCapabilities.Count * sizeof(PCWSTR));
    Result->ApplicationCount = Manifest->Applications.Count;
    Result->Applications = AppxPoolCopy(&Manifest->Pool, Manifest->Applications.Data, Manifest->Applications.Count * sizeof(APPX_APPLICATION));
    if (!Result->Languages || !Result->Dependencies || !Result->DeviceCapabilities || !Result->Applications)
        return E_OUTOFMEMORY;
    return S_OK;
}

HRESULT
AppxManifestParse(
    _In_ IStream *Stream,
    _Outptr_ PAPPX_MANIFEST *Manifest)
{
    PMANIFEST New;
    APPX_XML Xml;
    HRESULT hr;

    *Manifest = NULL;
    New = AppxAllocate(sizeof(*New));
    if (!New)
        return E_OUTOFMEMORY;
    ZeroMemory(New, sizeof(*New));
    hr = AppxXmlOpen(&Xml, Stream, APPX_E_INVALID_MANIFEST);
    while (SUCCEEDED(hr) && (hr = AppxXmlNext(&Xml)) == S_OK)
        hr = ReadElement(&Xml, New);
    AppxXmlClose(&Xml);
    if (SUCCEEDED(hr))
        hr = New->Namespace ? FinishManifest(New) : APPX_E_INVALID_MANIFEST;
    AppxArrayFree(&New->Languages);
    AppxArrayFree(&New->Dependencies);
    AppxArrayFree(&New->DeviceCapabilities);
    AppxArrayFree(&New->Applications);
    if (FAILED(hr))
        AppxManifestFree(&New->Manifest);
    else
        *Manifest = &New->Manifest;
    return hr;
}

VOID
AppxManifestFree(
    _In_opt_ PAPPX_MANIFEST Manifest)
{
    PMANIFEST Full;

    if (!Manifest)
        return;
    Full = CONTAINING_RECORD(Manifest, MANIFEST, Manifest);
    AppxPoolFree(&Full->Pool);
    AppxFree(Full);
}
