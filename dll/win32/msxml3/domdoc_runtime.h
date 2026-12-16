/*
 * PROJECT:     LiberNT MSXML 3.0
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private interface that gives a DOM document the Windows Runtime value rules
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static const IID IID_IXMLDOMDocumentRuntime =
    { 0xcdb6d4c9, 0xdc20, 0x4993, { 0xaa, 0xa5, 0xcb, 0x97, 0x2a, 0x33, 0x37, 0xaf } };

typedef struct IXMLDOMDocumentRuntime IXMLDOMDocumentRuntime;

typedef struct IXMLDOMDocumentRuntimeVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IXMLDOMDocumentRuntime *This, REFIID riid, void **obj);
    ULONG (STDMETHODCALLTYPE *AddRef)(IXMLDOMDocumentRuntime *This);
    ULONG (STDMETHODCALLTYPE *Release)(IXMLDOMDocumentRuntime *This);
    HRESULT (STDMETHODCALLTYPE *EnableRuntimeValues)(IXMLDOMDocumentRuntime *This);
} IXMLDOMDocumentRuntimeVtbl;

struct IXMLDOMDocumentRuntime
{
    const IXMLDOMDocumentRuntimeVtbl *lpVtbl;
};
