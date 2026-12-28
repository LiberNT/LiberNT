/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A script that the host calls has the time limit of the script: an endless loop in the load handler of
 *              a page (run from the host's ready call) is interrupted, the page completes and its timer runs. The
 *              limit is counted in the ticks of the script's tick clock (LNTWEB_SCRIPT_TICK_LIMIT), which the test
 *              sets before the document is made and clears at its end, so that the run does not depend on the clock
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

/* The load handler is the only script of the page and never returns */
static const CHAR Page[] =
    "<html><head><title>ready</title></head><body onload=\""
    "setTimeout(function () { document.title = 'timer ' + document.title; }, 0); "
    "document.title = 'in ' + document.title; while (true) {}\"></body></html>";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID WaitTitle(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    BSTR Title = NULL;
    BOOL Same = FALSE;
    INT i;

    /* each step ends with a message: the completion of the page and the run of the timer each come as one */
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
    ok(Same, "the title is %s, expected %s\n", wine_dbgstr_w(Title), wine_dbgstr_w(Expected));
    SysFreeString(Title);
}

START_TEST(ScriptTimeLimit)
{
    IPersistStreamInit *Persist = NULL;
    IHTMLDocument2 *Document = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    CoInitialize(NULL);
    /* read when the engine of the document is made */
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", "2000");
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK && Document, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx %p\n", hr, Document);
    if (!Document)
        goto Done;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK && Stream, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK && Persist, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    WaitTitle(Document, L"timer in ready");

Done:
    SetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", NULL);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Stream)
        IStream_Release(Stream);
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
