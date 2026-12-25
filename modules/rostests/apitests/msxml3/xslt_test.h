/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load documents and apply stylesheets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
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

static BSTR
AllocString(PCSTR Text)
{
    int Length = MultiByteToWideChar(CP_ACP, 0, Text, -1, NULL, 0);
    BSTR String = SysAllocStringLen(NULL, Length - 1);

    MultiByteToWideChar(CP_ACP, 0, Text, -1, String, Length);
    return String;
}

static IXMLDOMDocument2 *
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

static void
LoadText(IXMLDOMDocument2 *Document, PCSTR Text)
{
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    BSTR String = AllocString(Text);
    HRESULT hr = IXMLDOMDocument2_loadXML(Document, String, &Loaded);

    ok(hr == S_OK && Loaded == VARIANT_TRUE, "Loading returned %#lx, %d for %s\n", hr, Loaded, Text);
    SysFreeString(String);
}

static BOOL
FileExists(PCSTR Name)
{
    return GetFileAttributesA(Name) != INVALID_FILE_ATTRIBUTES;
}

static void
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
