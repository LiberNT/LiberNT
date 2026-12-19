/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Script members of the dom.js tests of the script suite on an IE11 page: an HTML document has no
 *              documentURI, and a text input has a selection
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

static const CHAR Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\"></head><body></body></html>";

/* Source: Wine's dom.js, url and input_selection */
static const WCHAR Script[] =
    L"(function () {"
    L"  var r = [], input = document.createElement('input');"
    L"  input.type = 'text'; input.value = 'test'; document.body.appendChild(input);"
    L"  function range() { r.push(input.selectionStart + ',' + input.selectionEnd); }"
    L"  try {"
    L"    range();"
    L"    input.selectionStart = 2; range();"
    L"    input.selectionStart = -1; range();"
    L"    input.selectionStart = 10; range();"
    L"    input.selectionEnd = 2; range();"
    L"    input.selectionEnd = -1; range();"
    L"    input.selectionEnd = 10; range();"
    L"    input.setSelectionRange(2, 3); range();"
    L"    input.setSelectionRange(-1, 10); range();"
    L"    input.setSelectionRange(3, 3); range();"
    L"  } catch (e) { r.push('x'); }"
    L"  document.title = ('documentURI' in document) + '|' + r.join(';');"
    L"})();";

static const WCHAR Expected[] =
    L"false|0,0;2,2;0,2;4,4;2,2;0,0;0,4;2,3;0,4;3,3";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static LONG ReadyState(IUnknown *Document)
{
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    VARIANT Value;
    LONG State = -1;

    if (FAILED(IUnknown_QueryInterface(Document, &IID_IDispatch, (VOID **)&Dispatch)))
        return -1;
    VariantInit(&Value);
    if (SUCCEEDED(IDispatch_Invoke(Dispatch, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                                   &NoArgs, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4)
        State = V_I4(&Value);
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
    return State;
}

static VOID WaitComplete(IUnknown *Document)
{
    for (;;)
    {
        Pump();
        if (ReadyState(Document) == READYSTATE_COMPLETE)
            return;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static VOID CheckMembers(VOID)
{
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IHTMLWindow2 *Window = NULL;
    IStream *Stream = NULL;
    BSTR Code, Language, Title = NULL;
    WCHAR *Bar;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    WaitComplete((IUnknown *)Document);

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (!Window)
        goto Done;
    Code = SysAllocString(Script);
    Language = SysAllocString(L"javascript");
    hr = IHTMLWindow2_execScript(Window, Code, Language, NULL);
    ok(hr == S_OK, "execScript returned %08lx\n", hr);
    SysFreeString(Code);
    SysFreeString(Language);
    IHTMLWindow2_Release(Window);

    hr = IHTMLDocument2_get_title(Document, &Title);
    ok(hr == S_OK, "get_title returned %08lx\n", hr);
    ok(Title && !wcscmp(Title, Expected), "members of the dom.js tests: %s, expected %s\n",
       wine_dbgstr_w(Title), wine_dbgstr_w(Expected));
    if (Title)
    {
        /* one line per group, so a failure says which group it is */
        Bar = wcschr(Title, L'|');
        ok(!wcsncmp(Title, L"false|", 6), "documentURI in document: %s\n", wine_dbgstr_w(Title));
        ok(Bar && !wcscmp(Bar + 1, Expected + wcslen(L"false|")), "selection of a text input: %s\n",
           Bar ? wine_dbgstr_w(Bar + 1) : wine_dbgstr_w(L""));
    }
    SysFreeString(Title);

Done:
    if (Document)
        IHTMLDocument2_Release(Document);
}

/* The limit, in ticks of the engine, is below what the set-up of the page alone takes */
START_TEST(ScriptMembers)
{
    CoInitialize(NULL);
    CheckMembers();
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", "20");
    CheckMembers();
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", NULL);
    CoUninitialize();
}
