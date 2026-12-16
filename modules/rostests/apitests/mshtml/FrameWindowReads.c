/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page reads a member of the window of its iframe a few times (length, four times): each read lends
 *              the parent window to the same-origin check of the engine and must not release it, so the page goes on
 *              and names the sum in its title.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

/* A script error names itself in the title, so that a failure says which it is */
static const CHAR Page[] =
    "<html><head><title>start</title></head><body><iframe id=\"f\"></iframe><script>\n"
    "window.onerror = function (message) { document.title = 'error ' + message; return true; };\n"
    "var frame = document.getElementById('f').contentWindow, sum = 0;\n"
    "for (var i = 0; i < 4; i++)\n"
    "    sum += frame.length;\n"
    "document.title = 'done ' + sum;\n"
    "</script></body></html>";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

START_TEST(FrameWindowReads)
{
    static const WCHAR Expected[] = L"done 0";
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero;
    BSTR Title = NULL;
    BOOL Same = FALSE;
    INT i;
    HRESULT hr;

    CoInitialize(NULL);
    /* The script limit counts ticks, so that the clock of a slow guest does not decide the test */
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", "2000000");
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Persist && Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        Zero.QuadPart = 0;
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }

    /* Each step ends with a message; the bound is well above the number of reads */
    for (i = 0; i < 100 && !Same; i++)
    {
        Pump();
        SysFreeString(Title);
        Title = NULL;
        if (SUCCEEDED(IHTMLDocument2_get_title(Document, &Title)) && Title)
            Same = !wcscmp(Title, Expected);
        if (!Same)
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    ok(Same, "the title is %s after the reads, expected %s: the page did not go on\n", wine_dbgstr_w(Title),
       wine_dbgstr_w(Expected));

Done:
    SysFreeString(Title);
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Document)
        IHTMLDocument2_Release(Document);
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", NULL);
    CoUninitialize();
}
