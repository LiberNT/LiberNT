/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     __proto__ in object literals per document mode, and the layout of noscript while scripts run
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <stdio.h>

static const CHAR PageFormat[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"x-ua-compatible\" content=\"ie=%s\"><title>t</title>"
    "<noscript>no scripts<br>in the head</noscript></head>"
    "<body style=\"margin:0\"><noscript>no scripts<br>here</noscript><div id=after style=\"height:10px\"></div></body></html>";

static BOOL IsComplete(IHTMLDocument2 *Document)
{
    BSTR State = NULL;
    BOOL Complete;

    if (FAILED(IHTMLDocument2_get_readyState(Document, &State)) || !State)
        return FALSE;
    Complete = !wcscmp(State, L"complete");
    SysFreeString(State);
    return Complete;
}

static BOOL LoadPage(IHTMLDocument2 *Document, LPCSTR Mode)
{
    IPersistStreamInit *Persist = NULL;
    LARGE_INTEGER Zero = {{0}};
    IStream *Stream = NULL;
    CHAR Page[512];
    MSG Message;
    HRESULT hr;

    sprintf(Page, PageFormat, Mode);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        IPersistStreamInit_Release(Persist);
    }
    IStream_Release(Stream);
    if (FAILED(hr))
        return FALSE;
    while (!IsComplete(Document) && GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    return TRUE;
}

static VOID Check(IHTMLDocument2 *Document, LPCSTR Mode, LPCWSTR Expression, LPCWSTR Expected)
{
    IHTMLWindow2 *Window = NULL;
    BSTR Code, Language, Title = NULL;
    WCHAR Text[512];
    VARIANT Result;
    HRESULT hr;

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK, "get_parentWindow returned %08lx\n", hr);
    if (!Window)
        return;
    swprintf(Text, ARRAYSIZE(Text), L"document.title = 'r' + (%ls);", Expression);
    Code = SysAllocString(Text);
    Language = SysAllocString(L"javascript");
    VariantInit(&Result);
    hr = IHTMLWindow2_execScript(Window, Code, Language, &Result);
    ok(hr == S_OK, "mode %s: %ls failed: %08lx\n", Mode, Expression, hr);
    VariantClear(&Result);
    SysFreeString(Language);
    SysFreeString(Code);
    IHTMLWindow2_Release(Window);
    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK, "get_title returned %08lx\n", hr);
    ok(Title && Title[0] == L'r' && !wcscmp(Title + 1, Expected), "mode %s: %ls is %ls, expected %ls\n", Mode, Expression,
       Title ? Title : L"(null)", Expected);
    SysFreeString(Title);
}

START_TEST(DocumentModeLiteral)
{
    static const struct
    {
        LPCSTR Mode;
        LPCWSTR DocumentMode, IsArray, Own, Setter;
    } Modes[] = {
        { "9", L"9", L"false", L"true", L"false" },
        { "10", L"10", L"false", L"true", L"false" },
        { "edge", L"11", L"true", L"false", L"true" },
    };
    IHTMLDocument2 *Document;
    HRESULT hr;
    ULONG i;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    for (i = 0; i < ARRAYSIZE(Modes); i++)
    {
        Document = NULL;
        hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
        ok(hr == S_OK, "CoCreateInstance(HTMLDocument) returned %08lx\n", hr);
        if (!Document)
            continue;
        if (LoadPage(Document, Modes[i].Mode))
        {
            Check(Document, Modes[i].Mode, L"document.documentMode", Modes[i].DocumentMode);
            Check(Document, Modes[i].Mode, L"({__proto__: []}) instanceof Array", Modes[i].IsArray);
            Check(Document, Modes[i].Mode, L"({__proto__: []}).hasOwnProperty('__proto__')", Modes[i].Own);
            Check(Document, Modes[i].Mode, L"({'__proto__': []}).hasOwnProperty('__proto__')", Modes[i].Own);
            Check(Document, Modes[i].Mode, L"(function(a) { a.__proto__ = []; return a instanceof Array; })({})", Modes[i].Setter);
            Check(Document, Modes[i].Mode, L"document.getElementById('after').offsetTop", L"0");
        }
        IHTMLDocument2_Release(Document);
    }
    CoUninitialize();
}
