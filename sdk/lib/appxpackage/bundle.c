/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Manifest of a bundle: the packages it holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

/* TODO: the optional bundles and the package references that later schemas add */
#define BUNDLE_NAMESPACE L"http://schemas.microsoft.com/appx/2013/bundle"

typedef struct _BUNDLE_MANIFEST
{
    APPX_BUNDLE_MANIFEST Manifest;
    APPX_POOL Pool;
    ULONG Architectures;
} BUNDLE_MANIFEST, *PBUNDLE_MANIFEST;

static
HRESULT
ReadPackage(
    _In_ PAPPX_XML Xml,
    _Inout_ PBUNDLE_MANIFEST Manifest,
    _Inout_ PAPPX_ARRAY Packages)
{
    PAPPX_BUNDLE_PACKAGE Package;
    PCWSTR Type;
    ULONG Index;
    HRESULT hr;

    Package = AppxArrayAdd(Packages, sizeof(*Package));
    if (!Package)
        return E_OUTOFMEMORY;
    hr = AppxXmlString(Xml, L"Type", FALSE, &Manifest->Pool, &Type);
    if (SUCCEEDED(hr))
    {
        Package->Resource = !Type || !wcscmp(Type, L"resource");
        if (!Package->Resource && wcscmp(Type, L"application"))
            hr = Xml->Invalid;
    }
    if (SUCCEEDED(hr))
        hr = AppxXmlIdentity(Xml, L"Architecture", &Manifest->Pool, &Package->Identity, &Index);
    if (SUCCEEDED(hr) && !Package->Resource)
    {
        if (Manifest->Architectures & 1 << Index)
            hr = Xml->Invalid;
        Manifest->Architectures |= 1 << Index;
    }
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"FileName", TRUE, &Manifest->Pool, &Package->FileName);
    if (SUCCEEDED(hr))
        hr = AppxXmlNumber(Xml, L"Offset", TRUE, MAXLONGLONG, &Package->Offset);
    if (SUCCEEDED(hr))
        hr = AppxXmlNumber(Xml, L"Size", TRUE, MAXLONGLONG, &Package->Size);
    return FAILED(hr) ? hr : S_OK;
}

static
HRESULT
FinishPackage(
    _Inout_ PBUNDLE_MANIFEST Manifest,
    _Inout_ PAPPX_ARRAY Packages,
    _Inout_ PAPPX_ARRAY Resources)
{
    PAPPX_BUNDLE_PACKAGE Package;

    if (!Packages->Count)
        return S_OK;
    Package = (PAPPX_BUNDLE_PACKAGE)Packages->Data + Packages->Count - 1;
    Package->ResourceCount = Resources->Count;
    Package->Resources = AppxPoolCopy(&Manifest->Pool, Resources->Data, Resources->Count * sizeof(APPX_BUNDLE_RESOURCE));
    Resources->Count = 0;
    return Package->Resources ? S_OK : E_OUTOFMEMORY;
}

static
HRESULT
ReadResource(
    _In_ PAPPX_XML Xml,
    _Inout_ PBUNDLE_MANIFEST Manifest,
    _Inout_ PAPPX_ARRAY Resources)
{
    PAPPX_BUNDLE_RESOURCE Resource;
    ULONGLONG Scale = 0;
    PCWSTR Level = NULL;
    HRESULT hr;

    Resource = AppxArrayAdd(Resources, sizeof(*Resource));
    if (!Resource)
        return E_OUTOFMEMORY;
    hr = AppxXmlString(Xml, L"Language", FALSE, &Manifest->Pool, &Resource->Language);
    if (SUCCEEDED(hr))
        hr = AppxXmlNumber(Xml, L"Scale", FALSE, ULONG_MAX, &Scale);
    if (SUCCEEDED(hr))
        hr = AppxXmlString(Xml, L"DXFeatureLevel", FALSE, &Manifest->Pool, &Level);
    Resource->Scale = (ULONG)Scale;
    if (Level)
        Resource->FeatureLevel = !wcscmp(Level, L"dx9") ? 1 : !wcscmp(Level, L"dx10") ? 2 : !wcscmp(Level, L"dx11") ? 3 : 0;
    return hr;
}

static
HRESULT
FinishManifest(
    _Inout_ PBUNDLE_MANIFEST Manifest,
    _In_ const APPX_ARRAY *Packages)
{
    PAPPX_BUNDLE_PACKAGE Copy;
    ULONG Index;

    if (!Manifest->Manifest.Identity.Name || !Packages->Count)
        return APPX_E_INVALID_MANIFEST;
    Copy = AppxPoolCopy(&Manifest->Pool, Packages->Data, Packages->Count * sizeof(*Copy));
    if (!Copy)
        return E_OUTOFMEMORY;
    for (Index = 0; Index < Packages->Count; Index++)
    {
        Copy[Index].Identity.Name = Manifest->Manifest.Identity.Name;
        Copy[Index].Identity.Publisher = Manifest->Manifest.Identity.Publisher;
    }
    Manifest->Manifest.PackageCount = Packages->Count;
    Manifest->Manifest.Packages = Copy;
    return S_OK;
}

HRESULT
AppxBundleManifestParse(
    _In_ IStream *Stream,
    _Outptr_ PAPPX_BUNDLE_MANIFEST *Manifest)
{
    APPX_ARRAY Packages = { 0 }, Resources = { 0 };
    PBUNDLE_MANIFEST New;
    PAPPX_IDENTITY Identity;
    APPX_XML Xml;
    HRESULT hr;

    *Manifest = NULL;
    New = AppxAllocate(sizeof(*New));
    if (!New)
        return E_OUTOFMEMORY;
    ZeroMemory(New, sizeof(*New));
    Identity = &New->Manifest.Identity;
    Identity->Architecture = L"neutral";
    Identity->ResourceId = L"~";
    hr = AppxXmlOpen(&Xml, Stream, APPX_E_INVALID_MANIFEST);
    if (FAILED(hr))
    {
        AppxFree(New);
        return hr;
    }
    while ((hr = AppxXmlNext(&Xml)) == S_OK)
    {
        if (Xml.Depth == 0)
        {
            if (wcscmp(Xml.Name, L"Bundle") || wcscmp(Xml.Namespace, BUNDLE_NAMESPACE))
                hr = Xml.Invalid;
        }
        else if (wcscmp(Xml.Namespace, BUNDLE_NAMESPACE))
        {
            continue;
        }
        else if (Xml.Depth == 1 && !wcscmp(Xml.Name, L"Identity"))
        {
            hr = Identity->Name ? Xml.Invalid : AppxXmlString(&Xml, L"Name", TRUE, &New->Pool, &Identity->Name);
            if (SUCCEEDED(hr))
                hr = AppxXmlString(&Xml, L"Publisher", TRUE, &New->Pool, &Identity->Publisher);
            if (SUCCEEDED(hr))
                hr = AppxXmlVersion(&Xml, L"Version", TRUE, &Identity->Version);
            if (SUCCEEDED(hr) && !AppxIsIdentifier(Identity->Name, APPX_NAME_LENGTH_MIN, APPX_NAME_LENGTH_MAX))
                hr = Xml.Invalid;
        }
        else if (Xml.Depth == 2 && !wcscmp(Xml.Name, L"Package"))
        {
            hr = FinishPackage(New, &Packages, &Resources);
            if (SUCCEEDED(hr))
                hr = ReadPackage(&Xml, New, &Packages);
        }
        else if (Xml.Depth == 4 && Packages.Count && !wcscmp(Xml.Name, L"Resource"))
        {
            hr = ReadResource(&Xml, New, &Resources);
        }
        if (FAILED(hr))
            break;
    }
    AppxXmlClose(&Xml);
    if (SUCCEEDED(hr))
        hr = FinishPackage(New, &Packages, &Resources);
    if (SUCCEEDED(hr))
        hr = FinishManifest(New, &Packages);
    AppxArrayFree(&Packages);
    AppxArrayFree(&Resources);
    if (FAILED(hr))
        AppxBundleManifestFree(&New->Manifest);
    else
        *Manifest = &New->Manifest;
    return hr;
}

VOID
AppxBundleManifestFree(
    _In_opt_ PAPPX_BUNDLE_MANIFEST Manifest)
{
    PBUNDLE_MANIFEST Full;

    if (!Manifest)
        return;
    Full = CONTAINING_RECORD(Manifest, BUNDLE_MANIFEST, Manifest);
    AppxPoolFree(&Full->Pool);
    AppxFree(Full);
}
