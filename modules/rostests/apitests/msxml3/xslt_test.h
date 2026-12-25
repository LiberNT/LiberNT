/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load documents and apply stylesheets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <apitest.h>
#include <stdio.h>
#include <ole2.h>
#include <objsafe.h>
#include <ocidl.h>
#include <initguid.h>
#include <msxml2.h>

#define XSL_BEGIN "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform' " \
                  "xmlns:msxsl='urn:schemas-microsoft-com:xslt' xmlns:u='urn:u'><xsl:output method='text'/>"
#define XSL_ROOT "<xsl:template match='/'>["
#define XSL_END "]</xsl:template></xsl:stylesheet>"

static const CLSID *DocumentClasses[] = { &CLSID_DOMDocument30, &CLSID_DOMDocument60 };

static inline BSTR
AllocString(PCSTR Text)
{
    int Length = MultiByteToWideChar(CP_ACP, 0, Text, -1, NULL, 0);
    BSTR String = SysAllocStringLen(NULL, Length - 1);

    MultiByteToWideChar(CP_ACP, 0, Text, -1, String, Length);
    return String;
}

static inline IXMLDOMDocument2 *
CreateDocument(UINT Version)
{
    IXMLDOMDocument2 *Document = NULL;
    HRESULT hr;

    hr = CoCreateInstance(DocumentClasses[Version], NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2,
                          (void **)&Document);
    ok(hr == S_OK, "Creating document %u returned %#lx\n", Version, hr);
    if (FAILED(hr))
        ExitProcess(1);
    IXMLDOMDocument2_put_async(Document, VARIANT_FALSE);
    return Document;
}

static inline void
LoadText(IXMLDOMDocument2 *Document, PCSTR Text)
{
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    BSTR String = AllocString(Text);
    HRESULT hr = IXMLDOMDocument2_loadXML(Document, String, &Loaded);

    ok(hr == S_OK && Loaded == VARIANT_TRUE, "Loading returned %#lx, %d for %s\n", hr, Loaded, Text);
    SysFreeString(String);
}

static inline void
SetSafety(void *Object, DWORD Options)
{
    static const DWORD All = INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA |
                             INTERFACE_USES_SECURITY_MANAGER;
    IObjectSafety *Safety;
    HRESULT hr;

    hr = IUnknown_QueryInterface((IUnknown *)Object, &IID_IObjectSafety, (void **)&Safety);
    ok(hr == S_OK, "IObjectSafety returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IObjectSafety_SetInterfaceSafetyOptions(Safety, &IID_IDispatch, All, Options);
    ok(hr == S_OK, "Setting options %#lx returned %#lx\n", Options, hr);
    IObjectSafety_Release(Safety);
}

static inline DWORD
GetSafety(void *Object)
{
    DWORD Supported = 0, Enabled = ~0;
    IObjectSafety *Safety;
    HRESULT hr;

    hr = IUnknown_QueryInterface((IUnknown *)Object, &IID_IObjectSafety, (void **)&Safety);
    ok(hr == S_OK, "IObjectSafety returned %#lx\n", hr);
    if (FAILED(hr))
        return Enabled;
    hr = IObjectSafety_GetInterfaceSafetyOptions(Safety, &IID_IDispatch, &Supported, &Enabled);
    ok(hr == S_OK, "Reading the options returned %#lx\n", hr);
    IObjectSafety_Release(Safety);
    return Enabled;
}

static inline HRESULT
SetFlag(IXMLDOMDocument2 *Document, PCWSTR Name, BOOL Value)
{
    BSTR Property = SysAllocString(Name);
    VARIANT Flag;
    HRESULT hr;

    V_VT(&Flag) = VT_BOOL;
    V_BOOL(&Flag) = Value ? VARIANT_TRUE : VARIANT_FALSE;
    hr = IXMLDOMDocument2_setProperty(Document, Property, Flag);
    SysFreeString(Property);
    return hr;
}

static inline void
CheckTransform(IXMLDOMDocument2 *Source, void *Style, HRESULT Expected, PCWSTR Text)
{
    BSTR Result = (BSTR)1;
    HRESULT hr = IXMLDOMDocument2_transformNode(Source, (IXMLDOMNode *)Style, &Result);

    ok(hr == Expected, "transformNode returned %#lx, expected %#lx\n", hr, Expected);
    if (Text)
        ok(Result && !wcscmp(Result, Text), "Got %ls, expected %ls\n", Result ? Result : L"(null)", Text);
    else
        ok(Result == NULL, "Got %ls\n", Result);
    SysFreeString(Result);
}

static inline void
SetSite(void *Object, void *Site)
{
    IObjectWithSite *WithSite;
    HRESULT hr;

    hr = IUnknown_QueryInterface((IUnknown *)Object, &IID_IObjectWithSite, (void **)&WithSite);
    ok(hr == S_OK, "IObjectWithSite returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IObjectWithSite_SetSite(WithSite, (IUnknown *)Site);
    ok(hr == S_OK, "SetSite returned %#lx\n", hr);
    IObjectWithSite_Release(WithSite);
}

static inline BOOL
FileExists(PCSTR Name)
{
    return GetFileAttributesA(Name) != INVALID_FILE_ATTRIBUTES;
}

static inline void
TempNames(PCSTR Name, char *Path, char *Url)
{
    char Short[MAX_PATH];
    char *Current;

    GetTempPathA(sizeof(Short), Short);
    GetLongPathNameA(Short, Path, MAX_PATH);
    strcat(Path, Name);
    sprintf(Url, "file:///%s", Path);
    for (Current = Url; *Current; ++Current)
    {
        if (*Current == '\\')
            *Current = '/';
    }
}

static inline void
WriteTempFile(PCSTR Name, PCSTR Text, char *Path, char *Url)
{
    FILE *File;

    TempNames(Name, Path, Url);
    File = fopen(Path, "wb");
    ok(File != NULL, "Could not create %s\n", Path);
    if (!File)
        return;
    fputs(Text, File);
    fclose(File);
}
