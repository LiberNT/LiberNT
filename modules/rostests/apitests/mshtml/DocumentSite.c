/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument activation through a container's IOleDocumentSite
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <docobj.h>
#include <mshtml.h>

typedef struct
{
    IOleClientSite IOleClientSite;
    IOleDocumentSite IOleDocumentSite;
    IOleContainer IOleContainer;
    LONG GetContainer;
    LONG Locks;
    LONG Unlocks;
    LONG ActivateMe;
    BOOL ViewGiven;
    HRESULT DocumentQuery;
    HRESULT CreateView;
    BOOL CreatedView;
} DOC_SITE;

static DOC_SITE g_DocSite;

static HRESULT WINAPI DocSiteQueryInterface(REFIID Interface, VOID **Object)
{
    if (IsEqualIID(Interface, &IID_IUnknown) || IsEqualIID(Interface, &IID_IOleClientSite))
        *Object = &g_DocSite.IOleClientSite;
    else if (IsEqualIID(Interface, &IID_IOleDocumentSite))
        *Object = &g_DocSite.IOleDocumentSite;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    return S_OK;
}

static HRESULT WINAPI ClientQueryInterface(IOleClientSite *iface, REFIID Interface, VOID **Object) { return DocSiteQueryInterface(Interface, Object); }
static ULONG WINAPI ClientAddRef(IOleClientSite *iface) { return 2; }
static ULONG WINAPI ClientRelease(IOleClientSite *iface) { return 1; }
static HRESULT WINAPI ClientSaveObject(IOleClientSite *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ClientGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI ClientGetContainer(IOleClientSite *iface, IOleContainer **Container)
{
    g_DocSite.GetContainer++;
    if (!g_DocSite.IOleContainer.lpVtbl)
    {
        *Container = NULL;
        return E_NOINTERFACE;
    }
    *Container = &g_DocSite.IOleContainer;
    return S_OK;
}
static HRESULT WINAPI ClientShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI ClientOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI ClientRequestNewObjectLayout(IOleClientSite *iface) { return E_NOTIMPL; }

static const IOleClientSiteVtbl ClientVtbl =
{
    ClientQueryInterface, ClientAddRef, ClientRelease, ClientSaveObject, ClientGetMoniker,
    ClientGetContainer, ClientShowObject, ClientOnShowWindow, ClientRequestNewObjectLayout
};

static HRESULT WINAPI DocumentSiteQueryInterface(IOleDocumentSite *iface, REFIID Interface, VOID **Object) { return DocSiteQueryInterface(Interface, Object); }
static ULONG WINAPI DocumentSiteAddRef(IOleDocumentSite *iface) { return 2; }
static ULONG WINAPI DocumentSiteRelease(IOleDocumentSite *iface) { return 1; }

static HRESULT WINAPI DocumentSiteActivateMe(IOleDocumentSite *iface, IOleDocumentView *View)
{
    IOleDocument *Document = NULL;
    IOleDocumentView *Created = NULL;

    g_DocSite.ActivateMe++;
    g_DocSite.ViewGiven = View != NULL;
    if (!View)
        return S_OK;
    g_DocSite.DocumentQuery = IOleDocumentView_QueryInterface(View, &IID_IOleDocument, (VOID **)&Document);
    if (FAILED(g_DocSite.DocumentQuery))
        return S_OK;
    g_DocSite.CreateView = IOleDocument_CreateView(Document, NULL, NULL, 0, &Created);
    g_DocSite.CreatedView = Created != NULL;
    if (Created)
        IOleDocumentView_Release(Created);
    IOleDocument_Release(Document);
    return S_OK;
}

static const IOleDocumentSiteVtbl DocumentSiteVtbl =
{
    DocumentSiteQueryInterface, DocumentSiteAddRef, DocumentSiteRelease, DocumentSiteActivateMe
};

static HRESULT WINAPI ContainerQueryInterface(IOleContainer *iface, REFIID Interface, VOID **Object)
{
    if (IsEqualIID(Interface, &IID_IUnknown) || IsEqualIID(Interface, &IID_IParseDisplayName) || IsEqualIID(Interface, &IID_IOleContainer))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ContainerAddRef(IOleContainer *iface) { return 2; }
static ULONG WINAPI ContainerRelease(IOleContainer *iface) { return 1; }
static HRESULT WINAPI ContainerParseDisplayName(IOleContainer *iface, IBindCtx *Context, LPOLESTR Name, ULONG *Eaten, IMoniker **Moniker) { return E_NOTIMPL; }
static HRESULT WINAPI ContainerEnumObjects(IOleContainer *iface, DWORD Flags, IEnumUnknown **Enum) { return E_NOTIMPL; }

static HRESULT WINAPI ContainerLockContainer(IOleContainer *iface, BOOL Lock)
{
    if (Lock)
        g_DocSite.Locks++;
    else
        g_DocSite.Unlocks++;
    return S_OK;
}

static const IOleContainerVtbl ContainerVtbl =
{
    ContainerQueryInterface, ContainerAddRef, ContainerRelease, ContainerParseDisplayName,
    ContainerEnumObjects, ContainerLockContainer
};

START_TEST(DocumentActivateMe)
{
    IOleObject *Object = NULL;
    IPersistStreamInit *Persist = NULL;
    RECT Rect = {0, 0, 400, 500};
    HRESULT hr;

    g_DocSite.IOleClientSite.lpVtbl = &ClientVtbl;
    g_DocSite.IOleDocumentSite.lpVtbl = &DocumentSiteVtbl;
    g_DocSite.DocumentQuery = E_UNEXPECTED;
    g_DocSite.CreateView = E_UNEXPECTED;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;

    hr = IOleObject_QueryInterface(Object, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist)
    {
        hr = IPersistStreamInit_InitNew(Persist);
        ok(hr == S_OK, "InitNew returned %08lx\n", hr);
    }
    hr = IOleObject_SetClientSite(Object, &g_DocSite.IOleClientSite);
    ok(hr == S_OK, "SetClientSite returned %08lx\n", hr);

    hr = IOleObject_DoVerb(Object, OLEIVERB_SHOW, NULL, &g_DocSite.IOleClientSite, -1, NULL, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW) returned %08lx\n", hr);
    ok(g_DocSite.ActivateMe == 1, "ActivateMe called %ld times\n", g_DocSite.ActivateMe);
    ok(g_DocSite.ViewGiven, "ActivateMe was given no view\n");
    ok(g_DocSite.DocumentQuery == S_OK, "view QueryInterface(IOleDocument) returned %08lx\n", g_DocSite.DocumentQuery);
    ok(g_DocSite.CreateView == S_OK, "IOleDocument::CreateView returned %08lx\n", g_DocSite.CreateView);
    ok(g_DocSite.CreatedView, "IOleDocument::CreateView gave no view\n");

    hr = IOleObject_Close(Object, OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close returned %08lx\n", hr);
    hr = IOleObject_SetClientSite(Object, NULL);
    ok(hr == S_OK, "SetClientSite(NULL) returned %08lx\n", hr);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    IOleObject_Release(Object);
Uninit:
    OleUninitialize();
}

START_TEST(DocumentContainerLock)
{
    IOleObject *Object = NULL;
    IPersistStreamInit *Persist = NULL;
    RECT Rect = {0, 0, 400, 500};
    HRESULT hr;

    ZeroMemory(&g_DocSite, sizeof(g_DocSite));
    g_DocSite.IOleClientSite.lpVtbl = &ClientVtbl;
    g_DocSite.IOleDocumentSite.lpVtbl = &DocumentSiteVtbl;
    g_DocSite.IOleContainer.lpVtbl = &ContainerVtbl;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    hr = IOleObject_QueryInterface(Object, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Release;

    hr = IOleObject_SetClientSite(Object, &g_DocSite.IOleClientSite);
    ok(hr == S_OK, "SetClientSite returned %08lx\n", hr);
    ok(g_DocSite.Locks == 0 && g_DocSite.Unlocks == 0, "SetClientSite locked %ld and unlocked %ld times\n", g_DocSite.Locks, g_DocSite.Unlocks);

    hr = IPersistStreamInit_InitNew(Persist);
    ok(hr == S_OK, "InitNew returned %08lx\n", hr);
    ok(g_DocSite.GetContainer >= 1, "InitNew did not ask the site for its container\n");
    ok(g_DocSite.Locks == 1, "InitNew locked the container %ld times\n", g_DocSite.Locks);

    hr = IOleObject_DoVerb(Object, OLEIVERB_SHOW, NULL, &g_DocSite.IOleClientSite, -1, NULL, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW) returned %08lx\n", hr);
    ok(g_DocSite.ActivateMe == 1, "ActivateMe called %ld times\n", g_DocSite.ActivateMe);
    ok(g_DocSite.Locks == 1, "DoVerb on a locked container locked it again: %ld locks\n", g_DocSite.Locks);
    ok(g_DocSite.Unlocks == 0, "the container was unlocked %ld times before Close\n", g_DocSite.Unlocks);

    hr = IOleObject_Close(Object, OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close returned %08lx\n", hr);
    ok(g_DocSite.Unlocks == 1, "Close unlocked the container %ld times\n", g_DocSite.Unlocks);

    hr = IOleObject_DoVerb(Object, OLEIVERB_SHOW, NULL, &g_DocSite.IOleClientSite, -1, NULL, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW) after Close returned %08lx\n", hr);
    ok(g_DocSite.Locks == 2, "DoVerb after Close locked the container %ld times in all\n", g_DocSite.Locks);

    hr = IOleObject_Close(Object, OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close returned %08lx\n", hr);
    ok(g_DocSite.Unlocks == 2, "the second Close left %ld unlocks\n", g_DocSite.Unlocks);
    hr = IOleObject_SetClientSite(Object, NULL);
    ok(hr == S_OK, "SetClientSite(NULL) returned %08lx\n", hr);
    ok(g_DocSite.Locks == 2 && g_DocSite.Unlocks == 2, "after SetClientSite(NULL): %ld locks, %ld unlocks\n", g_DocSite.Locks, g_DocSite.Unlocks);
    IPersistStreamInit_Release(Persist);
Release:
    IOleObject_Release(Object);
Uninit:
    OleUninitialize();
}
