/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The document node of a window whose document is gone answers as an empty document: getElementById
 *              gives S_OK and no element (events.c:7324-7326), and the location of that window does not navigate
 *              and answers E_UNEXPECTED (events.c:7358-7360)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>

START_TEST(DetachedDocument)
{
    IHTMLDocument2 *Document = NULL, *Node = NULL, *Left = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLLocation *Location = NULL;
    IHTMLElement *Element = NULL;
    BSTR Id = SysAllocString(L"inputid"), Href = SysAllocString(L"about:blank");
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (!Window)
        goto Done;
    hr = IHTMLWindow2_get_document(Window, &Node);
    ok(hr == S_OK && Node, "get_document returned %08lx %p\n", hr, Node);
    if (Node)
        IHTMLDocument2_Release(Node);

    /* the host lets its document go: the window keeps a document node of its own (events.c:7336-7345) */
    IHTMLDocument2_Release(Document);
    Document = NULL;
    hr = IHTMLWindow2_get_document(Window, &Left);
    ok(hr == S_OK && Left, "get_document after the document was released returned %08lx %p\n", hr, Left);

    /* the node of a document that is gone is an empty document (events.c:7324-7326) */
    if (Left)
    {
        hr = IHTMLDocument2_QueryInterface(Left, &IID_IHTMLDocument3, (VOID **)&Document3);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
        if (Document3)
        {
            Element = (IHTMLElement *)(UINT_PTR)1;
            hr = IHTMLDocument3_getElementById(Document3, Id, &Element);
            ok(hr == S_OK, "getElementById returned: %08lx\n", hr);
            ok(Element == NULL, "elem != NULL\n");
            IHTMLDocument3_Release(Document3);
        }
        IHTMLDocument2_Release(Left);
    }

    /* and the location of that window does not navigate (events.c:7358-7360) */
    hr = IHTMLWindow2_get_location(Window, &Location);
    ok(hr == S_OK && Location, "get_location returned %08lx %p\n", hr, Location);
    if (Location)
    {
        hr = IHTMLLocation_put_href(Location, Href);
        ok(hr == E_UNEXPECTED, "put_href returned: %08lx\n", hr);
        IHTMLLocation_Release(Location);
    }

Done:
    SysFreeString(Id);
    SysFreeString(Href);
    if (Window)
        IHTMLWindow2_Release(Window);
    CoUninitialize();
}
