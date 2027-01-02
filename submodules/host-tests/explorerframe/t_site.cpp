/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The life of the internet toolbar in its host: the site, the windows, the services and the focus
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

/* A toolbar nobody gave a site has nothing to show and nothing to take away */
static void TestNoSite()
{
    HOST_TOOLBAR Bar(FALSE);
    HWND Window = (HWND)1;
    IUnknown *Object = (IUnknown *)1;

    HOST_CHECK(Bar.Object->GetWindow(NULL) == E_POINTER);
    HOST_CHECK(FAILED(Bar.Object->GetWindow(&Window)) && !Window);
    HOST_CHECK(Bar.Object->GetSite(IID_IUnknown, NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->GetSite(IID_IUnknown, (void **)&Object) == E_NOTIMPL && !Object);
    HOST_CHECK(Bar.Object->ShowDW(TRUE) == S_OK);
    HOST_CHECK(Bar.Object->ResizeBorderDW(NULL, NULL, FALSE) == S_OK);
    HOST_CHECK(Bar.Object->OnPosRectChangeDB(NULL) == S_OK);
    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK);
    HOST_CHECK(Bar.Object->CloseDW(0) == S_OK);
    HOST_CHECK(Bar.Object->HasFocusIO() == S_FALSE);
    Object = (IUnknown *)1;
    HOST_CHECK(FAILED(Bar.Object->QueryService(SID_SShellBrowser, IID_IUnknown, (void **)&Object)) && !Object);
}

static void TestServices()
{
    HOST_TOOLBAR Bar;
    CComPtr<IUnknown> Object;
    CComPtr<IBandSite> Bands;
    CComPtr<IExplorerToolbar> Toolbar;
    CComPtr<IBrowserService> Browser;

    HOST_CHECK(Bar.Object->QueryService(SID_SShellBrowser, IID_IBrowserService, NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->QueryService(IID_IBandSite, IID_PPV_ARG(IBandSite, &Bands)) == S_OK && Bands);
    HOST_CHECK(Bar.Object->QueryService(SID_IExplorerToolbar, IID_PPV_ARG(IExplorerToolbar, &Toolbar)) == S_OK && Toolbar);
    HOST_CHECK(Bar.Object->QueryService(IID_IBandSite, IID_PPV_ARG(IUnknown, &Object)) == S_OK && Object);
    HOST_CHECK(Bar.Object->QueryService(SID_SShellBrowser, IID_PPV_ARG(IBrowserService, &Browser)) == S_OK && Browser);
    HOST_CHECK(Bar.Object->GetClient(NULL) == E_POINTER);
    Object.Release();
    HOST_CHECK(Bar.Object->GetClient(&Object) == S_OK && Object == static_cast<IUnknown *>(Bands.p));
}

/* A proxy that did not take the site is not the toolbar's proxy */
static void TestBandProxy()
{
    HOST_TOOLBAR Bar;
    CComPtr<IBandProxy> Proxy, Again;

    HostProxyResult = E_FAIL;
    HOST_CHECK(Bar.Object->QueryService(SID_IBandProxy, IID_PPV_ARG(IBandProxy, &Proxy)) == E_FAIL && !Proxy);
    HostProxyResult = S_OK;
    HOST_CHECK(Bar.Object->QueryService(SID_IBandProxy, IID_PPV_ARG(IBandProxy, &Proxy)) == S_OK && Proxy);
    HOST_CHECK(Proxy && Proxy->IsConnected() == S_OK);
    HOST_CHECK(Bar.Object->QueryService(SID_IBandProxy, IID_PPV_ARG(IBandProxy, &Again)) == S_OK && Proxy == Again);
    HOST_CHECK(HostProxies == 1);
    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK && Proxy && Proxy->IsConnected() == S_FALSE);
}

/* A band leaves its browser while it closes, so the toolbar must still have its site then */
static void TestClose()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(Bar.Site->Browser->Sink);
    HOST_CHECK(Bar.Object->CloseDW(0) == S_OK);
    HOST_CHECK(!HostWindow(Bar.Window) && !HostAliveWindows(HostRebar) && !HostAliveWindows(HostButtons));
    HOST_CHECK(HostMenuBand->Closes == 1 && HostTools->Closes == 1 && HostAddress->Closes == 1);
    HOST_CHECK(!HostMenuBand->SitelessCloses && !HostTools->SitelessCloses && !HostAddress->SitelessCloses);
    HOST_CHECK(!HostMenuBand->Site && !HostTools->Site && !HostAddress->Site);
    HOST_CHECK(Bar.Object->CloseDW(0) == S_OK && HostTools->Closes == 1);
    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK && !Bar.Site->Browser->Sink);
    Bar.Drop();
    HOST_CHECK(!HostBandObjects);
    Bar.Site.Release();
    HOST_CHECK(!HostSites && !HostBrowsers);
}

/* A host that only takes its site back closes the toolbar with it */
static void TestSiteTaken()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK && !Bar.Site->Browser->Sink);
    HOST_CHECK(!HostWindow(Bar.Window) && !HostAliveWindows(HostRebar));
    HOST_CHECK(HostTools->Closes == 1 && !HostTools->SitelessCloses && !HostTools->Site);
    Bar.Drop();
    HOST_CHECK(!HostBandObjects);
    Bar.Site.Release();
    HOST_CHECK(!HostSites && !HostBrowsers);
}

/* The last reference goes while the windows are there: no window may keep the object */
static void TestDropped()
{
    HOST_TOOLBAR Bar;

    Bar.Drop();
    HOST_CHECK(!HostAliveWindows(HostRebar) && !HostWindow(Bar.Window));
    SendMessageW(Bar.Window, WM_MOUSEMOVE, 0, 0);
    HOST_CHECK(!HostBandObjects && !Bar.Site->Browser->Sink);
    Bar.Site.Release();
    HOST_CHECK(!HostSites && !HostBrowsers);
}

/* The toolbar listens to the browser of its present site */
static void TestNewSite()
{
    HOST_TOOLBAR Bar;
    CComPtr<HostSite> Second;

    Second.Attach(new HostSite);
    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Second)) == S_OK);
    HOST_CHECK(!Bar.Site->Browser->Sink && Second->Browser->Sink);
    HOST_CHECK(HostAliveWindows(HostRebar) == 1);
    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK && !Second->Browser->Sink);
    Bar.Drop();
    Bar.Site.Release();
    Second.Release();
    HOST_CHECK(!HostSites && !HostBrowsers && !HostAliveWindows(HostRebar));
}

/* The browser may keep the sink longer than the toolbar lives */
static void TestLateEvent()
{
    HOST_TOOLBAR Bar;
    CComPtr<HostBrowser> Browser = Bar.Site->Browser;
    CComPtr<IUnknown> Sink = Browser->Sink;

    Bar.Drop();
    Browser->Sink = Sink;
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 1, TRUE) == S_OK);
}

static void TestNoBrowser()
{
    HOST_TOOLBAR Bar(FALSE);

    Bar.Site->NoBrowser = TRUE;
    Bar.Open();
    HOST_CHECK(Bar.Object->SetSite(NULL) == S_OK);
    Bar.Drop();
    Bar.Site.Release();
    HOST_CHECK(!HostSites && !HostBandObjects);
}

static void TestFocus()
{
    HOST_TOOLBAR Bar;
    CComPtr<IInputObject> Input;
    CComPtr<IInputObjectSite> Site;
    MSG Message = {};

    Bar.Object->QueryInterface(IID_PPV_ARG(IInputObject, &Input));
    HOST_CHECK(Input->HasFocusIO() == S_FALSE && Input->TranslateAcceleratorIO(&Message) == S_FALSE);
    HostAddress->Focused = TRUE;
    HOST_CHECK(Input->HasFocusIO() == S_OK && Input->TranslateAcceleratorIO(&Message) == S_OK);
    HOST_CHECK(HostAddress->Site->QueryInterface(IID_PPV_ARG(IInputObjectSite, &Site)) == S_OK);
    HOST_CHECK(Site->OnFocusChangeIS(static_cast<IDeskBand *>(HostAddress), TRUE) == S_OK);
    HOST_CHECK(Bar.Site->Focus == 1 && Bar.Site->FocusObject == static_cast<IUnknown *>(Input.p));
    HOST_CHECK(Bar.Object->IsWindowOwner(HostAddress->Window) == S_OK && Bar.Object->IsWindowOwner(Bar.Window) == S_OK);
    HOST_CHECK(Bar.Object->IsWindowOwner(Bar.Site->Window) == S_FALSE && Bar.Object->IsWindowOwner(NULL) == S_FALSE);
}

int main()
{
    HOST_RUN(TestNoSite);
    HOST_RUN(TestServices);
    HOST_RUN(TestBandProxy);
    HOST_RUN(TestClose);
    HOST_RUN(TestSiteTaken);
    HOST_RUN(TestDropped);
    HOST_RUN(TestNewSite);
    HOST_RUN(TestLateEvent);
    HOST_RUN(TestNoBrowser);
    HOST_RUN(TestFocus);
    return HOST_CHECK_DONE();
}
