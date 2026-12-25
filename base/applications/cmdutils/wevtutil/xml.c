/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read XML files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wevtutil.h"
#include <initguid.h>
#include "xml.h"

IXMLDOMNode *
SelectNode(IXMLDOMNode *Node, PCWSTR Path)
{
    IXMLDOMNode *Found = NULL;
    BSTR Name = SysAllocString(Path);

    if (Name != NULL && IXMLDOMNode_selectSingleNode(Node, Name, &Found) != S_OK)
        Found = NULL;
    SysFreeString(Name);
    return Found;
}

IXMLDOMNodeList *
SelectNodes(IXMLDOMNode *Node, PCWSTR Path)
{
    IXMLDOMNodeList *Found = NULL;
    BSTR Name = SysAllocString(Path);

    if (Name != NULL && IXMLDOMNode_selectNodes(Node, Name, &Found) != S_OK)
        Found = NULL;
    SysFreeString(Name);
    return Found;
}

BSTR
SelectText(IXMLDOMNode *Node, PCWSTR Path)
{
    IXMLDOMNode *Found = SelectNode(Node, Path);
    BSTR Text = NULL;

    if (Found == NULL)
        return NULL;
    if (IXMLDOMNode_get_text(Found, &Text) != S_OK)
        Text = NULL;
    IXMLDOMNode_Release(Found);
    return Text;
}

static HRESULT
LoadXml(PCWSTR Path, IXMLDOMDocument2 *Document)
{
    IXMLDOMParseError *Failure;
    WCHAR Place[64];
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    HRESULT Result;
    VARIANT Name;
    BSTR Reason;
    LONG Row = 0;

    IXMLDOMDocument2_put_async(Document, VARIANT_FALSE);
    IXMLDOMDocument2_put_validateOnParse(Document, VARIANT_FALSE);
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(Path);
    if (V_BSTR(&Name) == NULL)
        return E_OUTOFMEMORY;
    Result = IXMLDOMDocument2_load(Document, Name, &Loaded);
    VariantClear(&Name);
    if (Loaded || FAILED(Result))
        return Result;
    Result = E_FAIL;
    if (FAILED(IXMLDOMDocument2_get_parseError(Document, &Failure)))
        return Result;
    IXMLDOMParseError_get_errorCode(Failure, &Result);
    IXMLDOMParseError_get_line(Failure, &Row);
    if (IXMLDOMParseError_get_reason(Failure, &Reason) == S_OK)
    {
        _snwprintf(Place, ARRAYSIZE(Place), L"(%ld): Error 0x%lx: ", Row, Result);
        ReportText(Path);
        ReportText(Place);
        ReportText(Reason);
        ReportText(L"\n");
        SysFreeString(Reason);
    }
    IXMLDOMParseError_Release(Failure);
    return FAILED(Result) ? Result : E_FAIL;
}

DWORD
OpenXml(PCWSTR Path, IXMLDOMDocument2 **Document)
{
    static const PCWSTR Properties[][2] =
    {
        { L"SelectionLanguage", L"XPath" },
        { L"SelectionNamespaces", L"xmlns:c='http://schemas.microsoft.com/win/2004/08/events' "
                                  L"xmlns:a='urn:schemas-microsoft-com:asm.v3'" },
    };
    BSTR Name;
    HRESULT Result;
    VARIANT Value;
    ULONG i;

    *Document = NULL;
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        return Report(GetLastError(), IDS_LOAD_XML, Path);
    Result = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (PVOID *)Document);
    if (SUCCEEDED(Result))
        Result = LoadXml(Path, *Document);
    for (i = 0; SUCCEEDED(Result) && i < ARRAYSIZE(Properties); i++)
    {
        Name = SysAllocString(Properties[i][0]);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(Properties[i][1]);
        Result = Name != NULL && V_BSTR(&Value) != NULL ? IXMLDOMDocument2_setProperty(*Document, Name, Value) : E_OUTOFMEMORY;
        SysFreeString(Name);
        VariantClear(&Value);
    }
    if (SUCCEEDED(Result))
        return ERROR_SUCCESS;
    ReportResource(IDS_LOAD_XML, Path);
    return Result;
}
