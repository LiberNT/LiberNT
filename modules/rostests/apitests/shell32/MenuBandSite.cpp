/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the site of a menu band asks of its band and of its bar
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shellutils.h>

namespace
{

const GUID TestGroup = { 0x3d1b6c52, 0x7f0e, 0x4a8b, { 0x91, 0x24, 0x5e, 0x6a, 0x0c, 0x77, 0x21, 0xd4 } };
const GUID TestService = { 0x3d1b6c53, 0x7f0e, 0x4a8b, { 0x91, 0x24, 0x5e, 0x6a, 0x0c, 0x77, 0x21, 0xd4 } };

/* Everything a band can be asked for by its site. Each interface can be refused */
class CTestBand : public IDeskBand, public IWinEventHandler, public IObjectWithSite, public IInputObject,
                  public IServiceProvider, public IMenuPopup, public IOleCommandTarget
{
public:
    LONG References = 1;
    HWND Window = NULL;
    HWND Child = NULL;
    const IID *Refused = NULL;
    HRESULT SiteAnswer = S_OK;
    HRESULT EventAnswer = S_OK;
    HRESULT InfoAnswer = S_OK;
    BOOL OwnsAll = FALSE;
    CComPtr<IUnknown> Site;
    UINT SiteCalls = 0, Shows = 0, Closes = 0, Infos = 0, Activations = 0, Events = 0, Services = 0, Rects = 0, Owners = 0;
    UINT FocusCalls = 0, KeyCalls = 0, Commands = 0;
    BOOL LastShow = -1, LastActivate = -1;
    DWORD InfoMask = 0, InfoBand = 77, InfoMode = 77;
    UINT LastEvent = 0;
    GUID LastService = {};
    RECT LastRect = {};

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (Refused && IsEqualIID(Interface, *Refused))
            return E_NOINTERFACE;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleWindow) ||
            IsEqualIID(Interface, IID_IDockingWindow) || IsEqualIID(Interface, IID_IDeskBand))
            *Object = static_cast<IDeskBand *>(this);
        else if (IsEqualIID(Interface, IID_IWinEventHandler))
            *Object = static_cast<IWinEventHandler *>(this);
        else if (IsEqualIID(Interface, IID_IObjectWithSite))
            *Object = static_cast<IObjectWithSite *>(this);
        else if (IsEqualIID(Interface, IID_IInputObject))
            *Object = static_cast<IInputObject *>(this);
        else if (IsEqualIID(Interface, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        else if (IsEqualIID(Interface, IID_IMenuPopup) || IsEqualIID(Interface, IID_IDeskBar))
            *Object = static_cast<IMenuPopup *>(this);
        else if (IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override { return --References; }

    STDMETHODIMP GetWindow(HWND *Result) override { *Result = Window; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP ShowDW(BOOL Show) override { Shows++; LastShow = Show; return S_FALSE; }
    STDMETHODIMP CloseDW(DWORD) override { Closes++; return S_OK; }
    STDMETHODIMP ResizeBorderDW(LPCRECT, IUnknown *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetBandInfo(DWORD Band, DWORD Mode, DESKBANDINFO *Info) override
    {
        Infos++;
        InfoBand = Band;
        InfoMode = Mode;
        InfoMask = Info->dwMask;
        Info->ptMinSize = { 11, 12 };
        Info->ptMaxSize = { 210, 120 };
        Info->ptActual = { 31, 32 };
        return InfoAnswer;
    }

    STDMETHODIMP OnWinEvent(HWND, UINT Message, WPARAM, LPARAM, LRESULT *Result) override
    {
        Events++;
        LastEvent = Message;
        *Result = 55;
        return EventAnswer;
    }
    STDMETHODIMP IsWindowOwner(HWND Asked) override 
    {
        Owners++;
        return OwnsAll || (Asked && (Asked == Window || Asked == Child)) ? S_OK : S_FALSE;
    }

    STDMETHODIMP SetSite(IUnknown *New) override { SiteCalls++; Site = New; return SiteAnswer; }
    STDMETHODIMP GetSite(REFIID Interface, void **Result) override { *Result = NULL; return Site ? Site->QueryInterface(Interface, Result) : E_FAIL; }

    STDMETHODIMP UIActivateIO(BOOL Activate, LPMSG) override { Activations++; LastActivate = Activate; return S_FALSE; }
    STDMETHODIMP HasFocusIO() override { FocusCalls++; return S_OK; }
    STDMETHODIMP TranslateAcceleratorIO(LPMSG) override { KeyCalls++; return S_OK; }

    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Result) override
    {
        Services++;
        LastService = Service;
        return QueryInterface(Interface, Result);
    }

    STDMETHODIMP SetClient(IUnknown *) override { return E_NOTIMPL; }
    STDMETHODIMP GetClient(IUnknown **Result) override { *Result = NULL; return E_NOTIMPL; }
    STDMETHODIMP OnPosRectChangeDB(RECT *Rect) override { Rects++; LastRect = *Rect; return S_OK; }
    STDMETHODIMP Popup(POINTL *, RECTL *, MP_POPUPFLAGS) override { return E_NOTIMPL; }
    STDMETHODIMP OnSelect(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP SetSubMenu(IMenuPopup *, BOOL) override { return E_NOTIMPL; }

    STDMETHODIMP QueryStatus(const GUID *, ULONG, OLECMD *, OLECMDTEXT *) override { Commands++; return S_OK; }
    STDMETHODIMP Exec(const GUID *, DWORD, DWORD, VARIANT *, VARIANT *) override { Commands++; return S_OK; }
};

class CTestBar : public IOleWindow, public IOleCommandTarget, public IServiceProvider, public IInputObjectSite
{
public:
    LONG References = 1;
    HWND Window = NULL;
    HRESULT WindowAnswer = S_OK;
    UINT Execs = 0, Queries = 0, Services = 0, FocusChanges = 0;
    DWORD LastCommand = 0, LastOption = 0;
    GUID LastGroup = {}, LastService = {};

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleWindow))
            *Object = static_cast<IOleWindow *>(this);
        else if (IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else if (IsEqualIID(Interface, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        else if (IsEqualIID(Interface, IID_IInputObjectSite))
            *Object = static_cast<IInputObjectSite *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override { return --References; }
    STDMETHODIMP GetWindow(HWND *Result) override { *Result = Window; return WindowAnswer; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP QueryStatus(const GUID *Group, ULONG, OLECMD *, OLECMDTEXT *) override
    {
        Queries++;
        LastGroup = *Group;
        return OLECMDERR_E_DISABLED;
    }
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *, VARIANT *) override
    {
        Execs++;
        LastGroup = *Group;
        LastCommand = Command;
        LastOption = Option;
        return OLECMDERR_E_CANCELED;
    }
    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Result) override
    {
        Services++;
        LastService = Service;
        return QueryInterface(Interface, Result);
    }
    STDMETHODIMP OnFocusChangeIS(IUnknown *, BOOL) override { FocusChanges++; return S_FALSE; }
};

struct CSiteParts
{
    CComPtr<IBandSite> Bands;
    CComPtr<IDeskBarClient> Client;
    CComPtr<IOleCommandTarget> Commands;
    CComPtr<IInputObject> Input;
    CComPtr<IInputObjectSite> InputSite;
    CComPtr<IWinEventHandler> Events;
    CComPtr<IServiceProvider> Services;

    BOOL Create()
    {
        HRESULT Result = CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IBandSite, &Bands));

        ok_hex(Result, S_OK);
        if (FAILED(Result))
            return FALSE;
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IDeskBarClient, &Client)), S_OK);
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Commands)), S_OK);
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IInputObject, &Input)), S_OK);
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IInputObjectSite, &InputSite)), S_OK);
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IWinEventHandler, &Events)), S_OK);
        ok_hex(Bands->QueryInterface(IID_PPV_ARG(IServiceProvider, &Services)), S_OK);
        return Client && Commands && Input && InputSite && Events && Services;
    }
};

}

static void TestInterfaces(void)
{
    static const struct { const IID *Interface; PCSTR Name; BOOL Offered; } Cases[] =
    {
        { &IID_IUnknown, "IUnknown", TRUE }, { &IID_IBandSite, "IBandSite", TRUE }, { &IID_IDeskBarClient, "IDeskBarClient", TRUE },
        { &IID_IOleWindow, "IOleWindow", TRUE }, { &IID_IOleCommandTarget, "IOleCommandTarget", TRUE },
        { &IID_IInputObject, "IInputObject", TRUE }, { &IID_IInputObjectSite, "IInputObjectSite", TRUE },
        { &IID_IWinEventHandler, "IWinEventHandler", TRUE }, { &IID_IServiceProvider, "IServiceProvider", TRUE },
        { &IID_IObjectWithSite, "IObjectWithSite", FALSE }, { &IID_IDeskBar, "IDeskBar", FALSE }, { &IID_IMenuPopup, "IMenuPopup", FALSE },
        { &IID_IDeskBand, "IDeskBand", FALSE }, { &IID_IDockingWindow, "IDockingWindow", FALSE }, { &IID_IPersistStream, "IPersistStream", FALSE },
        { &IID_IPersist, "IPersist", FALSE }, { &IID_IDropTarget, "IDropTarget", FALSE }, { &IID_IBandSiteHelper, "IBandSiteHelper", FALSE }
    };
    CComPtr<IBandSite> Site;
    UINT i;

    ok_hex(CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IBandSite, &Site)), S_OK);
    if (!Site)
        return;
    for (i = 0; i < _countof(Cases); i++)
    {
        CComPtr<IUnknown> Part;
        HRESULT Result = Site->QueryInterface(*Cases[i].Interface, reinterpret_cast<void **>(&Part));

        ok(Result == (Cases[i].Offered ? S_OK : E_NOINTERFACE), "%s: 0x%lx\n", Cases[i].Name, Result);
    }
}

static void TestEmpty(void)
{
    CSiteParts Site;
    CComPtr<IUnknown> Object;
    CComPtr<IDeskBand> Band;
    DWORD Number = 99, State = 99;
    WCHAR Name[8] = L"before";
    RECT Size = { 1, 2, 3, 4 };
    HWND Window = reinterpret_cast<HWND>(5);
    BANDSITEINFO Info = { BSIM_STATE | BSIM_STYLE, 7, 7 };
    LRESULT Answer = 9;
    OLECMD Command = {};

    if (!Site.Create())
        return;
    ok_hex(Site.Bands->EnumBands(UINT(-1), &Number), E_FAIL);
    ok_int(Number, 99);
    ok_hex(Site.Bands->EnumBands(0, &Number), S_OK);
    ok_int(Number, 0);
    Number = 99;
    ok_hex(Site.Bands->EnumBands(1, &Number), E_FAIL);
    ok_int(Number, 99);
    ok_hex(Site.Bands->GetBandObject(0, IID_PPV_ARG(IUnknown, &Object)), E_NOINTERFACE);
    ok(!Object, "No band gave the object %p\n", static_cast<IUnknown *>(Object));
    ok_hex(Site.Bands->QueryBand(0, &Band, &State, Name, _countof(Name)), E_NOINTERFACE);
    ok(!Band, "No band gave the band %p\n", static_cast<IDeskBand *>(Band));
    ok_int(State, 99);
    ok_wstr(Name, L"before");
    ok_hex(Site.Bands->RemoveBand(0), E_NOTIMPL);
    ok_hex(Site.Bands->SetBandState(0, BSSF_VISIBLE, BSSF_VISIBLE), E_NOTIMPL);
    ok_hex(Site.Bands->GetBandSiteInfo(&Info), E_NOTIMPL);
    ok_int(Info.dwState, 7);
    ok_int(Info.dwStyle, 7);
    ok_hex(Site.Bands->SetBandSiteInfo(&Info), E_NOTIMPL);

    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(!Window, "A site without a bar has the window %p\n", Window);
    ok_hex(Site.Client->ContextSensitiveHelp(TRUE), E_NOTIMPL);
    ok_hex(Site.Client->SetModeDBC(1), E_NOTIMPL);
    ok_hex(Site.Client->UIActivateDBC(1), S_OK);
    ok_hex(Site.Client->GetSize(0, &Size), S_OK);
    ok(Size.left == 1 && Size.top == 2 && Size.right == 3 && Size.bottom == 4, "An empty site set the size %s\n", wine_dbgstr_rect(&Size));
    ok_hex(Site.Input->HasFocusIO(), S_FALSE);
    ok_hex(Site.Input->TranslateAcceleratorIO(NULL), S_FALSE);
    ok_hex(Site.Input->UIActivateIO(TRUE, NULL), E_FAIL);
    ok_hex(Site.InputSite->OnFocusChangeIS(NULL, TRUE), S_OK);
    ok_hex(Site.Events->IsWindowOwner(NULL), S_OK);
    ok_hex(Site.Events->IsWindowOwner(GetDesktopWindow()), S_FALSE);
    ok_hex(Site.Events->OnWinEvent(NULL, WM_NULL, 0, 0, &Answer), S_OK);
    ok_int(Answer, 9);
    ok_hex(Site.Commands->Exec(&TestGroup, 1, 2, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ok_hex(Site.Commands->Exec(&CGID_Explorer, 1, 2, NULL, NULL), OLECMDERR_E_NOTSUPPORTED);
    ok_hex(Site.Commands->QueryStatus(&TestGroup, 1, &Command, NULL), E_FAIL);
    ok_hex(Site.Services->QueryService(SID_SMenuBandChild, IID_PPV_ARG(IUnknown, &Object)), E_FAIL);
    ok_hex(Site.Services->QueryService(TestService, IID_PPV_ARG(IUnknown, &Object)), E_NOTIMPL);
    ok_hex(Site.Bands->AddBand(NULL), S_OK);
    ok_hex(Site.Client->SetDeskBarSite(NULL), E_FAIL);
}

static void TestBand(void)
{
    CSiteParts Site;
    CTestBand Band, Second;
    CComPtr<IUnknown> Object, Identity;
    CComPtr<IDeskBand> Returned;
    DWORD Number = 99, State = 99;
    WCHAR Name[8] = L"before";
    RECT Size = { 1, 2, 3, 4 };
    LRESULT Answer = 9;
    MSG Message = {};

    Band.Window = CreateWindowExW(0, L"STATIC", L"Band", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Second.Window = Band.Window;
    if (!Site.Create())
        return;
    ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Band)), S_OK);
    ok_int(Band.SiteCalls, 1);
    ok(Band.Site != NULL, "The band has no site\n");
    if (Band.Site)
    {
        ok_hex(Band.Site->QueryInterface(IID_PPV_ARG(IUnknown, &Object)), S_OK);
        ok_hex(Site.Bands->QueryInterface(IID_PPV_ARG(IUnknown, &Identity)), S_OK);
        ok(Object == Identity, "The site of the band is %p, not %p\n", static_cast<IUnknown *>(Object), static_cast<IUnknown *>(Identity));
        Object.Release();
        Identity.Release();
    }
    ok_int(Band.Shows, 0);
    ok_int(Band.Infos, 0);
    ok_hex(Site.Bands->AddBand(static_cast<IWinEventHandler *>(&Band)), S_OK);
    ok_int(Band.SiteCalls, 1);
    ok_hex(Site.Bands->EnumBands(UINT(-1), &Number), E_FAIL);
    ok_int(Number, 99);
    ok_hex(Site.Bands->EnumBands(0, &Number), S_OK);
    ok_int(Number, 0);
    ok_hex(Site.Bands->EnumBands(1, &Number), E_FAIL);

    ok_hex(Site.Bands->GetBandObject(0, IID_PPV_ARG(IUnknown, &Object)), S_OK);
    ok(Object == static_cast<IDeskBand *>(&Band), "The band object is %p\n", static_cast<IUnknown *>(Object));
    Object.Release();
    ok_hex(Site.Bands->GetBandObject(1, IID_PPV_ARG(IUnknown, &Object)), E_NOINTERFACE);
    ok(!Object, "Band 1 gave the object %p\n", static_cast<IUnknown *>(Object));
    Object.Release();
    ok_hex(Site.Bands->GetBandObject(0, IID_IPersistStream, reinterpret_cast<void **>(&Object)), E_NOINTERFACE);

    ok_hex(Site.Bands->QueryBand(0, &Returned, &State, Name, _countof(Name)), S_OK);
    ok(Returned == static_cast<IDeskBand *>(&Band), "The band is %p\n", static_cast<IDeskBand *>(Returned));
    Returned.Release();
    ok_int(State, 1);
    ok_wstr(Name, L"");
    State = 99;
    wcscpy(Name, L"before");
    ok_hex(Site.Bands->QueryBand(1, &Returned, &State, Name, _countof(Name)), E_NOINTERFACE);
    ok(!Returned, "Band 1 is %p\n", static_cast<IDeskBand *>(Returned));
    ok_int(State, 99);
    ok_wstr(Name, L"before");
    ok_hex(Site.Bands->QueryBand(0, &Returned, &State, Name, 0), S_OK);
    ok_wstr(Name, L"before");
    Returned.Release();

    ok_hex(Site.Client->GetSize(0, &Size), S_OK);
    ok(Size.left == 1 && Size.top == 2 && Size.right == 210 && Size.bottom == 120, "The size is %s\n", wine_dbgstr_rect(&Size));
    ok_int(Band.Infos, 1);
    ok_hex(Band.InfoMask, 0);
    ok_int(Band.InfoBand, 0);
    ok_int(Band.InfoMode, 0);
    Size = { 1, 2, 3, 4 };
    ok_hex(Site.Client->GetSize(1, &Size), S_OK);
    ok(Size.left == 1 && Size.top == 2 && Size.right == 3 && Size.bottom == 4, "Size 1 is %s\n", wine_dbgstr_rect(&Size));
    ok_int(Band.Infos, 1);
    Band.InfoAnswer = E_ACCESSDENIED;
    ok_hex(Site.Client->GetSize(0, &Size), S_OK);
    ok(Size.right == 210 && Size.bottom == 120, "A refused size is %s\n", wine_dbgstr_rect(&Size));

    ok_hex(Site.Client->UIActivateDBC(7), S_FALSE);
    ok_int(Band.LastShow, TRUE);
    ok_hex(Site.Client->UIActivateDBC(0), S_FALSE);
    ok_int(Band.LastShow, FALSE);
    ok_int(Band.Shows, 2);
    ok_hex(Site.Input->UIActivateIO(TRUE, NULL), S_FALSE);
    ok_int(Band.LastActivate, TRUE);
    ok_int(Band.Activations, 1);
    ok_hex(Site.Input->UIActivateIO(TRUE, &Message), S_FALSE);
    ok_int(Band.Activations, 2);
    ok_hex(Site.Input->HasFocusIO(), S_FALSE);
    ok_int(Band.FocusCalls, 0);
    ok_hex(Site.Input->TranslateAcceleratorIO(&Message), S_FALSE);
    ok_int(Band.KeyCalls, 0);

    ok_hex(Site.Events->IsWindowOwner(Band.Window), S_OK);
    ok_hex(Site.Events->IsWindowOwner(GetDesktopWindow()), S_FALSE);
    ok_hex(Site.Events->OnWinEvent(NULL, WM_COMMAND, 0, 0, &Answer), S_OK);
    ok_int(Answer, 55);
    ok_hex(Band.LastEvent, WM_COMMAND);
    Band.EventAnswer = E_ACCESSDENIED;
    ok_hex(Site.Events->OnWinEvent(NULL, WM_COMMAND, 0, 0, &Answer), E_ACCESSDENIED);
    Band.EventAnswer = S_OK;

    ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Second)), S_OK);
    ok(!Band.Site, "A replaced band still has the site %p\n", static_cast<IUnknown *>(Band.Site));
    ok_int(Band.Closes, 0);
    ok_int(Band.References, 1);
    ok(Second.Site != NULL, "The second band has no site\n");
    ok_hex(Site.Client->SetDeskBarSite(NULL), E_FAIL);
    ok_int(Second.Closes, 1);
    ok(!Second.Site, "The band still has the site %p\n", static_cast<IUnknown *>(Second.Site));
    ok_int(Second.References, 1);
    ok_hex(Site.Bands->GetBandObject(0, IID_PPV_ARG(IUnknown, &Object)), E_NOINTERFACE);

    Band.SiteAnswer = E_ACCESSDENIED;
    ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Band)), S_OK);
    ok_hex(Site.Bands->GetBandObject(0, IID_PPV_ARG(IUnknown, &Object)), S_OK);
    Object.Release();
    ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Second)), S_OK);
    ok(Second.Site != NULL, "A band that does not let its site go kept the next one out\n");
    ok_int(Band.References, 1);
    ok_hex(Site.Bands->AddBand(NULL), S_OK);
    ok(!Second.Site, "Removing the band left it the site %p\n", static_cast<IUnknown *>(Second.Site));
    ok_int(Second.Closes, 1);
    ok_int(Second.References, 1);
    DestroyWindow(Band.Window);
}

/* A band lacks one interface at a time */
static void TestRefusals(void)
{
    static const struct { const IID *Interface; PCSTR Name; UINT Sites; LONG Width; HRESULT Show; HRESULT Owner; LRESULT Event; UINT Places; UINT Closes; HRESULT Service; } Cases[] =
    {
        { &IID_IDeskBand, "IDeskBand", 1, 3, S_OK, S_OK, 55, 1, 0, S_OK },
        { &IID_IWinEventHandler, "IWinEventHandler", 1, 210, S_FALSE, S_FALSE, 9, 1, 1, S_OK },
        { &IID_IObjectWithSite, "IObjectWithSite", 0, 210, S_FALSE, S_OK, 55, 1, 1, S_OK },
        { &IID_IOleWindow, "IOleWindow", 1, 210, S_FALSE, S_OK, 55, 1, 1, S_OK },
        { &IID_IMenuPopup, "IMenuPopup", 1, 210, S_FALSE, S_OK, 55, 0, 1, S_OK },
        { &IID_IServiceProvider, "IServiceProvider", 1, 210, S_FALSE, S_OK, 55, 1, 1, E_NOTIMPL }
    };
    const HWND Top = CreateWindowExW(0, L"STATIC", L"Bar", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    UINT i;

    for (i = 0; i < _countof(Cases); i++)
    {
        CSiteParts Site;
        CTestBand Band;
        CTestBar Bar;
        CComPtr<IUnknown> Object;
        RECT Size = { 1, 2, 3, 4 };
        LRESULT Answer = 9;
        HWND Window = NULL;

        winetest_push_context("%s", Cases[i].Name);
        Bar.Window = Top;
        Band.Refused = Cases[i].Interface;
        Band.Window = GetDesktopWindow();
        if (Site.Create())
        {
            ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Bar)), S_OK);
            ok_hex(Site.Client->GetWindow(&Window), S_OK);
            ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Band)), S_OK);
            ok_int(Band.SiteCalls, Cases[i].Sites);
            ok_hex(Site.Bands->GetBandObject(0, IID_PPV_ARG(IUnknown, &Object)), S_OK);
            Object.Release();
            ok_hex(Site.Client->GetSize(0, &Size), S_OK);
            ok_int(Size.right, Cases[i].Width);
            ok_hex(Site.Client->UIActivateDBC(1), Cases[i].Show);
            ok_hex(Site.Events->IsWindowOwner(GetDesktopWindow()), Cases[i].Owner);
            ok_hex(Site.Events->OnWinEvent(NULL, WM_COMMAND, 0, 0, &Answer), S_OK);
            ok_int((int)Answer, (int)Cases[i].Event);
            SetWindowPos(Window, NULL, 0, 0, 60, 40, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            ok_int(Band.Rects, Cases[i].Places);
            Answer = Site.Services->QueryService(SID_SMenuBandChild, IID_PPV_ARG(IUnknown, &Object));
            ok(Answer == Cases[i].Service, "child service 0x%lx\n", (LONG)Answer);
            Object.Release();
            ok_int(Bar.Services, 0);
            ok_hex(Site.Client->SetDeskBarSite(NULL), E_FAIL);
            ok_int(Band.Closes, Cases[i].Closes);
            ok_int(Band.References, 1);
            ok_int(Bar.References, 1);
        }
        winetest_pop_context();
    }
    DestroyWindow(Top);
}

static void TestBar(void)
{
    CSiteParts Site;
    CTestBand Band;
    CTestBar Bar, Second, Empty;
    HWND Window = NULL, Kept;
    WCHAR Class[32] = L"";
    CComPtr<IUnknown> Object;
    OLECMD Command = {};
    WNDCLASSEXW Registered = { sizeof(Registered) };
    RECT Rect = {};
    NMHDR Notice = {};
    UINT Before;

    if (!Site.Create())
        return;
    Bar.Window = CreateWindowExW(0, L"STATIC", L"Bar", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    Second.Window = CreateWindowExW(0, L"STATIC", L"Second", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    Band.Window = CreateWindowExW(0, L"STATIC", L"Band", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Band.Child = CreateWindowExW(0, L"STATIC", L"Child", WS_CHILD, 0, 0, 5, 5, Band.Window, NULL, NULL, NULL);

    ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Empty)), E_FAIL);
    ok_int(Empty.References, 1);
    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(!Window, "A bar without a window made the window %p\n", Window);
    ok_hex(Site.Services->QueryService(TestService, IID_PPV_ARG(IUnknown, &Object)), E_NOTIMPL);
    ok_int(Empty.Services, 0);
    ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Bar)), S_OK);
    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(IsWindow(Window), "%p is no window\n", Window);
    Kept = Window;
    ok(GetParent(Window) == Bar.Window, "The parent is %p, not %p\n", GetParent(Window), Bar.Window);
    GetClassNameW(Window, Class, _countof(Class));
    ok_wstr(Class, L"MenuSite");
    ok_hex(GetWindowLongW(Window, GWL_STYLE), WS_CHILD | WS_VISIBLE);
    ok_hex(GetWindowLongW(Window, GWL_EXSTYLE), 0);
    ok_int(GetWindowTextLengthW(Window), 0);
    ok(GetClassInfoExW(reinterpret_cast<HINSTANCE>(GetClassLongPtrW(Window, GCLP_HMODULE)), Class, &Registered), "No class\n");
    ok_hex(Registered.style, 0);
    ok_int(Registered.cbWndExtra, sizeof(LONG_PTR));
    ok(Registered.hCursor == LoadCursorW(NULL, IDC_ARROW), "The cursor is %p\n", Registered.hCursor);
    GetWindowRect(Window, &Rect);
    ok(IsRectEmpty(&Rect), "A new window has the place %s\n", wine_dbgstr_rect(&Rect));
    ok(Registered.hbrBackground == reinterpret_cast<HBRUSH>(COLOR_MENU + 1), "The background is %p\n", Registered.hbrBackground);
    ok_hex(Site.Events->IsWindowOwner(Window), S_OK);

    ok_hex(Site.Commands->Exec(&TestGroup, 41, 42, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ok_hex(Site.Commands->Exec(&CGID_MenuDeskBar, 4, 1, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ok_hex(Site.Commands->Exec(&CGID_Explorer, 2, 1, NULL, NULL), OLECMDERR_E_NOTSUPPORTED);
    ok_int(Bar.Execs, 0);
    ok_hex(Site.Commands->QueryStatus(&TestGroup, 1, &Command, NULL), OLECMDERR_E_DISABLED);
    ok_int(Bar.Queries, 1);
    ok_hex(Site.InputSite->OnFocusChangeIS(NULL, TRUE), S_OK);
    ok_int(Bar.FocusChanges, 0);

    ok_hex(Site.Services->QueryService(TestService, IID_PPV_ARG(IUnknown, &Object)), S_OK);
    ok(Object == static_cast<IOleWindow *>(&Bar), "The service is %p\n", static_cast<IUnknown *>(Object));
    Object.Release();
    ok_int(Bar.Services, 1);
    ok_hex(Site.Services->QueryService(SID_SMenuBandChild, IID_PPV_ARG(IUnknown, &Object)), E_FAIL);

    ok_hex(Site.Bands->AddBand(static_cast<IDeskBand *>(&Band)), S_OK);
    ok(GetParent(Band.Window) != Window, "The site took the band's window\n");
    {
        const GUID *Child[] = { &SID_SMenuBandBottom, &SID_SMenuBandBottomSelected, &SID_SMenuBandChild };
        const GUID *Parent[] = { &SID_SMenuPopup, &SID_SMenuBandParent, &SID_STopLevelBrowser, &IID_IBandSite, &IID_IDeskBand };
        UINT i;

        for (i = 0; i < _countof(Child); i++)
        {
            Before = Band.Services;
            ok_hex(Site.Services->QueryService(*Child[i], IID_PPV_ARG(IUnknown, &Object)), S_OK);
            ok(Object == static_cast<IDeskBand *>(&Band), "Child service %u is %p\n", i, static_cast<IUnknown *>(Object));
            Object.Release();
            ok_int(Band.Services, Before + 1);
            ok(IsEqualGUID(Band.LastService, *Child[i]), "Child service %u arrived as another one\n", i);
        }
        for (i = 0; i < _countof(Parent); i++)
        {
            Before = Bar.Services;
            ok_hex(Site.Services->QueryService(*Parent[i], IID_PPV_ARG(IUnknown, &Object)), S_OK);
            ok(Object == static_cast<IOleWindow *>(&Bar), "Parent service %u is %p\n", i, static_cast<IUnknown *>(Object));
            Object.Release();
            ok_int(Bar.Services, Before + 1);
        }
    }

    SetWindowPos(Window, NULL, 0, 0, 60, 40, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetClientRect(Window, &Rect);
    ok_int(Band.Rects, 1);
    ok(EqualRect(&Band.LastRect, &Rect), "The band got the place %s\n", wine_dbgstr_rect(&Band.LastRect));
    ok_hex(Band.LastEvent, 0);
    ok_int((int)SendMessageW(Window, WM_SIZE, 0, 0), 1);
    ok_int(Band.Rects, 2);
    {
        const HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
        const HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 8, 8);
        const HGDIOBJ Old = SelectObject(Memory, Bitmap);

        SetPixel(Memory, 2, 2, GetSysColor(COLOR_MENU) ^ RGB(255, 255, 255));
        ok_int((int)SendMessageW(Window, WM_ERASEBKGND, reinterpret_cast<WPARAM>(Memory), 0), 1);
        ok_hex(GetPixel(Memory, 2, 2), GetSysColor(COLOR_MENU) ^ RGB(255, 255, 255));
        Band.OwnsAll = TRUE;
        SetPixel(Memory, 2, 2, GetSysColor(COLOR_MENU) ^ RGB(255, 255, 255));
        ok_int((int)SendMessageW(Window, WM_ERASEBKGND, reinterpret_cast<WPARAM>(Memory), 0), 55);
        ok_hex(Band.LastEvent, WM_ERASEBKGND);
        ok_hex(GetPixel(Memory, 2, 2), GetSysColor(COLOR_MENU) ^ RGB(255, 255, 255));
        ok_int((int)SendMessageW(Window, WM_SIZE, 0, 0), 55);
        ok_hex(Band.LastEvent, WM_SIZE);
        ok_int(Band.Rects, 3);
        Band.OwnsAll = FALSE;
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
    }

    Notice.hwndFrom = Band.Child;
    Notice.code = NM_CLICK;
    ok_int((int)SendMessageW(Window, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&Notice)), 55);
    ok_hex(Band.LastEvent, WM_NOTIFY);
    ok_int((int)SendMessageW(Window, WM_COMMAND, 5, reinterpret_cast<LPARAM>(Band.Child)), 55);
    ok_hex(Band.LastEvent, WM_COMMAND);
    Band.EventAnswer = S_FALSE;
    ok_int((int)SendMessageW(Window, WM_COMMAND, 5, reinterpret_cast<LPARAM>(Band.Child)), 55);
    Band.EventAnswer = E_ACCESSDENIED;
    ok_int((int)SendMessageW(Window, WM_COMMAND, 5, reinterpret_cast<LPARAM>(Band.Child)), 55);
    Band.EventAnswer = S_OK;
    Before = Band.Events;
    Notice.hwndFrom = GetDesktopWindow();
    ok_int((int)SendMessageW(Window, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&Notice)), 0);
    ok_int((int)SendMessageW(Window, WM_COMMAND, 5, 0), 0);
    ok_int(Band.Events, Before);
    SendMessageW(Window, WM_SYSCOLORCHANGE, 0, 0);
    SendMessageW(Window, WM_WININICHANGE, 0, 0);
    SendMessageW(Window, WM_PALETTECHANGED, 0, 0);
    SendMessageW(Window, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(Band.Child), 0);
    SendMessageW(Window, WM_INITMENUPOPUP, 0, 0);
    ok_int(Band.Events, Before);

    ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Second)), S_OK);
    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(Window == Kept, "Another bar made another window\n");
    ok(GetParent(Window) == Bar.Window, "The window moved to %p\n", GetParent(Window));
    ok_int(Bar.References, 1);
    ok_int(Band.Closes, 0);

    ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Empty)), S_OK);
    ok_int(Empty.References, 1);
    ok_int(Second.References, 1);
    ok(Band.Site != NULL, "A bar without a window took the band out\n");
    ok_hex(Site.Services->QueryService(TestService, IID_PPV_ARG(IUnknown, &Object)), E_NOTIMPL);

    ok_hex(Site.Client->SetDeskBarSite(NULL), E_FAIL);
    ok_int(Band.Closes, 1);
    ok(!Band.Site, "The band kept its site\n");
    ok(!IsWindow(Kept), "The window is still there\n");
    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(!Window, "A closed site has the window %p\n", Window);
    ok_int(Band.References, 1);

    ok_hex(Site.Client->SetDeskBarSite(static_cast<IOleWindow *>(&Bar)), S_OK);
    ok_hex(Site.Client->GetWindow(&Window), S_OK);
    ok(IsWindow(Window), "A second life has no window\n");
    ok_hex(Site.Client->SetDeskBarSite(NULL), E_FAIL);
    DestroyWindow(Band.Window);
    DestroyWindow(Second.Window);
    DestroyWindow(Bar.Window);
}

START_TEST(MenuBandSite)
{
    HRESULT Started = CoInitialize(NULL);

    TestInterfaces();
    TestEmpty();
    TestBand();
    TestRefusals();
    TestBar();
    if (SUCCEEDED(Started))
        CoUninitialize();
}
