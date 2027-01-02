/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window in which a menu pops up: what it asks of its client and its parent, and where it opens
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuparts.h"

namespace
{

const LONG Raised = 3, Thin = 1, None = 0;

HWND MakeWindow(HWND Parent)
{
    return CreateWindowExW(0, L"STATIC", NULL, Parent ? WS_CHILD | WS_VISIBLE : WS_POPUP, 0, 0, 10, 10, Parent, NULL, NULL, NULL);
}

IUnknown *Of(CMenuPart &Part)
{
    return static_cast<IDeskBarClient *>(&Part);
}

/* A menu with a client A and the band K in it; S is the site and the parent menu at once */
struct CTestMenu
{
    CComPtr<IMenuPopup> Menu;
    CComPtr<IObjectWithSite> Site;
    CComPtr<IOleCommandTarget> Commands;
    CComPtr<IBanneredBar> Banner;
    CMenuPart Client, Band, Parent;
    HWND Window = NULL;

    CTestMenu() : Client('A'), Band('K'), Parent('S')
    {
        ok_hex(CoCreateInstance(CLSID_MenuDeskBar, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IMenuPopup, &Menu)), S_OK);
        ok_hex(Menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &Site)), S_OK);
        ok_hex(Menu->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Commands)), S_OK);
        ok_hex(Menu->QueryInterface(IID_PPV_ARG(IBanneredBar, &Banner)), S_OK);
        Client.m_Service = static_cast<IMenuPopup *>(&Band);
        Client.m_Window = MakeWindow(NULL);
        Parent.m_Window = MakeWindow(NULL);
        g_Log[0] = 0;
    }

    void Connect()
    {
        ok_hex(Menu->SetClient(Of(Client)), S_OK);
        ok_hex(Menu->GetWindow(&Window), S_OK);
        g_BarWindow = Window;
        SetParent(Client.m_Window, Window);
        ok_hex(Site->SetSite(Of(Parent)), S_OK);
        g_Log[0] = 0;
    }

    void Disconnect()
    {
        ok_hex(Site->SetSite(NULL), S_OK);
        ok_int(Client.m_References, 1);
        ok_int(Band.m_References, 1);
        ok_int(Parent.m_References, 1);
        DestroyWindow(Client.m_Window);
        DestroyWindow(Parent.m_Window);
    }

    RECT Open(LONG x, LONG y, const RECTL *Area, DWORD Flags)
    {
        POINTL Point = { x, y };
        RECTL Exclude = {};
        RECT Place;

        if (Area)
            Exclude = *Area;
        ok_hex(Menu->Popup(&Point, Area ? &Exclude : NULL, Flags), S_OK);
        GetWindowRect(Window, &Place);
        return Place;
    }
};

void TestInterfaces()
{
    static const struct { const IID *Interface; PCSTR Name; BOOL There; } Rows[] =
    {
        { &IID_IDeskBar, "IDeskBar", TRUE }, { &IID_IOleWindow, "IOleWindow", TRUE }, { &IID_IMenuPopup, "IMenuPopup", TRUE },
        { &IID_IObjectWithSite, "IObjectWithSite", TRUE }, { &IID_IServiceProvider, "IServiceProvider", TRUE },
        { &IID_IOleCommandTarget, "IOleCommandTarget", TRUE }, { &IID_IInputObject, "IInputObject", TRUE },
        { &IID_IInputObjectSite, "IInputObjectSite", TRUE }, { &IID_IInitializeObject, "IInitializeObject", TRUE },
        { &IID_IBanneredBar, "IBanneredBar", TRUE }, { &IID_IDockingWindow, "IDockingWindow", FALSE },
        { &IID_IWinEventHandler, "IWinEventHandler", FALSE }, { &IID_IBandSite, "IBandSite", FALSE },
        { &IID_IDeskBarClient, "IDeskBarClient", FALSE }, { &IID_IPersistStream, "IPersistStream", FALSE }
    };
    CTestMenu Test;

    for (const auto &Row : Rows)
    {
        CComPtr<IUnknown> Object;

        ok(Test.Menu->QueryInterface(*Row.Interface, reinterpret_cast<void **>(&Object)) == (Row.There ? S_OK : E_NOINTERFACE), "%s\n",
           Row.Name);
    }
}

void TestEmpty()
{
    CTestMenu Test;
    CComPtr<IInputObject> Input;
    CComPtr<IInputObjectSite> Focus;
    CComPtr<IServiceProvider> Services;
    CComPtr<IInitializeObject> Start;
    CComPtr<IUnknown> Object;
    HWND Window = reinterpret_cast<HWND>(1);
    HBITMAP Bitmap = reinterpret_cast<HBITMAP>(1);
    POINTL Point = {};
    RECT Place = {};
    DWORD Size = 77;
    MSG Message = {};

    ok_hex(Test.Menu->QueryInterface(IID_PPV_ARG(IInputObject, &Input)), S_OK);
    ok_hex(Test.Menu->QueryInterface(IID_PPV_ARG(IInputObjectSite, &Focus)), S_OK);
    ok_hex(Test.Menu->QueryInterface(IID_PPV_ARG(IServiceProvider, &Services)), S_OK);
    ok_hex(Test.Menu->QueryInterface(IID_PPV_ARG(IInitializeObject, &Start)), S_OK);
    ok_hex(Start->Initialize(), S_OK);
    ok_hex(Test.Menu->GetWindow(&Window), E_FAIL);
    ok(!Window, "A menu without a client has the window %p\n", Window);
    ok_hex(Test.Menu->GetClient(&Object), E_FAIL);
    ok_hex(Test.Menu->SetClient(NULL), S_OK);
    ok_hex(Test.Menu->Popup(&Point, NULL, 0), E_UNEXPECTED);
    ok_hex(Test.Menu->OnSelect(MPOS_FULLCANCEL), S_OK);
    ok_hex(Test.Menu->OnPosRectChangeDB(&Place), S_OK);
    ok_hex(Test.Menu->ContextSensitiveHelp(TRUE), E_NOTIMPL);
    ok_hex(Test.Site->GetSite(IID_PPV_ARG(IUnknown, &Object)), E_FAIL);
    ok_hex(Services->QueryService(SID_STopLevelBrowser, IID_PPV_ARG(IUnknown, &Object)), E_NOTIMPL);
    ok_hex(Services->QueryService(SID_SMenuBandChild, IID_PPV_ARG(IUnknown, &Object)), E_NOTIMPL);
    ok_hex(Input->UIActivateIO(TRUE, NULL), E_FAIL);
    ok_hex(Input->HasFocusIO(), E_FAIL);
    ok_hex(Input->TranslateAcceleratorIO(&Message), E_FAIL);
    ok_hex(Focus->OnFocusChangeIS(NULL, TRUE), S_OK);
    ok_hex(Test.Banner->GetIconSize(&Size), S_OK);
    ok_int(Size, BMICON_SMALL);
    ok_hex(Test.Banner->GetBitmap(&Bitmap), S_OK);
    ok(!Bitmap, "There is a picture already\n");
    ok_hex(Test.Banner->SetIconSize(BMICON_LARGE), E_NOTIMPL);
    DestroyWindow(Test.Client.m_Window);
    DestroyWindow(Test.Parent.m_Window);
}

void TestClient()
{
    CTestMenu Test;
    CMenuPart Next('N');
    CComPtr<IUnknown> Object;
    WCHAR Name[32] = L"";
    ULONG_PTR Background;
    HWND Window;
    RECT Place;

    ok_hex(Test.Menu->SetClient(Of(Test.Client)), S_OK);
    CheckLog("first client", "A.Bar(1) ");
    ok_hex(Test.Menu->GetWindow(&Window), S_OK);
    GetClassNameW(Window, Name, _countof(Name));
    ok(!wcscmp(Name, L"BaseBar"), "The class is %S\n", Name);
    ok_hex(GetWindowLongW(Window, GWL_STYLE), WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_DLGFRAME);
    ok_hex(GetWindowLongW(Window, GWL_EXSTYLE), WS_EX_PALETTEWINDOW);
    Background = GetClassLongPtrW(Window, GCLP_HBRBACKGROUND);
    ok(Background == COLOR_3DFACE + 1 || Background == reinterpret_cast<ULONG_PTR>(GetSysColorBrush(COLOR_3DFACE)), "The background is %Ix\n", Background);
    ok_hex(GetClassLongW(Window, GCL_STYLE), CS_SAVEBITS | CS_DROPSHADOW);
    ok(GetParent(Window) == NULL, "The window has the owner %p\n", GetParent(Window));
    GetWindowRect(Window, &Place);
    ok(Place.left == 0 && Place.top == 0 && Place.right == 100 && Place.bottom == 100, "%s\n", wine_dbgstr_rect(&Place));

    ok_hex(Test.Menu->SetClient(Of(Test.Client)), S_OK);
    CheckLog("same client", "A.Bar(0) A.Bar(1) ");
    Next.m_SiteAnswer = E_ACCESSDENIED;
    ok_hex(Test.Menu->SetClient(Of(Next)), E_ACCESSDENIED);
    CheckLog("next client", "A.Bar(0) N.Bar(1) ");
    ok_hex(Test.Menu->GetClient(&Object), S_OK);
    ok(Object == Of(Next), "The client is %p\n", Object.p);
    Object.Release();
    Next.m_Refused[0] = &IID_IDeskBarClient;
    ok_hex(Test.Menu->SetClient(Of(Next)), E_NOINTERFACE);
    ok_hex(Test.Menu->GetClient(&Object), S_OK);
    Object.Release();
    g_Log[0] = 0;
    ok_hex(Test.Menu->SetClient(NULL), S_OK);
    ok(IsWindow(Window), "The window went with the client\n");
    ok_int(Next.m_References, 1);

    ok_hex(Test.Menu->SetClient(Of(Test.Client)), S_OK);
    g_Log[0] = 0;
    ok_hex(Test.Site->SetSite(Of(Test.Parent)), S_OK);
    CheckLog("site", "S.Service(Popup) ");
    ok_hex(Test.Site->SetSite(NULL), S_OK);
    CheckLog("no site", "A.Bar(0) ");
    ok(!IsWindow(Window), "The window stays without a site\n");
    Test.Disconnect();
}

void TestServices()
{
    static const struct { const GUID *Service; PCSTR Expected; } Rows[] =
    {
        { &SID_SMenuPopup, "" }, { &SID_SMenuBandChild, "A.Service(Child) " }, { &SID_SMenuBandBottom, "A.Service(Bottom) " },
        { &SID_SMenuBandBottomSelected, "A.Service(BottomSelected) " }, { &SID_SMenuBandParent, "S.Service(Parent) " },
        { &SID_STopLevelBrowser, "S.Service(TopLevelBrowser) " }
    };
    CTestMenu Test;
    CComPtr<IServiceProvider> Services;

    Test.Connect();
    ok_hex(Test.Menu->QueryInterface(IID_PPV_ARG(IServiceProvider, &Services)), S_OK);
    for (const auto &Row : Rows)
    {
        CComPtr<IUnknown> Object;

        ok_hex(Services->QueryService(*Row.Service, IID_PPV_ARG(IUnknown, &Object)), S_OK);
        CheckLog("service", Row.Expected);
    }
    Services.Release();
    Test.Disconnect();
}

void TestOpening()
{
#define START "S.SubMenu(1) A.Service(Child) A.Mode(1) "
#define REST "S.Exec(MenuDeskBar,1,0) A.Size(0) A.Service(Child) K.Exec(MenuBand,19,0) A.Activate(1) "
    static const struct { DWORD Flags; PCSTR Expected; } Rows[] =
    {
        { MPPF_BOTTOM, START "A.Show(1) " REST },
        { MPPF_BOTTOM | MPPF_INITIALSELECT, START "A.Show(1) " REST "K.Exec(MenuBand,5,0) " },
        { MPPF_BOTTOM | MPPF_FINALSELECT, START "A.Show(1) " REST "K.Exec(MenuBand,5,-2) " },
        { MPPF_BOTTOM | MPPF_INITIALSELECT | MPPF_FINALSELECT, START "A.Show(1) " REST "K.Exec(MenuBand,5,0) " },
        { MPPF_BOTTOM | MPPF_KEYBOARD, "S.SubMenu(1) A.Service(Child) K.Exec(MenuBand,21,0) A.Mode(1) A.Show(1) " REST },
        { MPPF_BOTTOM | MPPF_FORCEZORDER, START "A.Show(1) S.Exec(MenuDeskBar,1,0) A.Size(0) A.Activate(1) " }
    };
    CTestMenu Test;
    POINTL Point = { 200, 200 };
    RECT Place, Inside;

    Test.Connect();
    for (const auto &Row : Rows)
    {
        Place = Test.Open(200, 200, NULL, Row.Flags);
        CheckLog("open", Row.Expected);
        ok(IsWindowVisible(Test.Window), "%lx: not visible\n", Row.Flags);
        ok(Place.right - Place.left == 106 && Place.bottom - Place.top == 56, "%lx: %s\n", Row.Flags, wine_dbgstr_rect(&Place));
        GetClientRect(Test.Client.m_Window, &Inside);
        ok(Inside.right == 100 && Inside.bottom == 50, "%lx: the client has %s\n", Row.Flags, wine_dbgstr_rect(&Inside));
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
        g_Log[0] = 0;
    }

    Test.Open(200, 200, NULL, MPPF_BOTTOM);
    g_Log[0] = 0;
    Test.Open(200, 200, NULL, MPPF_BOTTOM);
    CheckLog("open twice", START REST);
    Test.Open(200, 200, NULL, MPPF_BOTTOM | MPPF_REPOSITION);
    CheckLog("reposition", "A.Size(0) A.Service(Child) K.Exec(MenuBand,19,0) ");
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    g_Log[0] = 0;

    /* The caller gets the answer of the client, but only when the menu was closed */
    Test.Client.m_ShowAnswer = S_FALSE;
    Test.Client.m_ActivateAnswer = E_ACCESSDENIED;
    ok_hex(Test.Menu->Popup(&Point, NULL, MPPF_BOTTOM), S_FALSE);
    ok_hex(Test.Menu->Popup(&Point, NULL, MPPF_BOTTOM), S_OK);
    ok_hex(Test.Menu->Popup(&Point, NULL, MPPF_BOTTOM | MPPF_REPOSITION), S_OK);
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    Test.Client.m_ActivateAnswer = S_OK;
    g_Log[0] = 0;

    Test.Client.m_ShowAnswer = E_ACCESSDENIED;
    ok_hex(Test.Menu->Popup(&Point, NULL, MPPF_BOTTOM), E_ACCESSDENIED);
    CheckLog("refused", START "A.Show(1) ");
    ok(!IsWindowVisible(Test.Window), "A refused menu is visible\n");
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    CheckLog("closed after a refusal", "A.Show(0) S.SubMenu(0) A.Activate(0) ");
    Test.Client.m_ShowAnswer = S_OK;
    Test.Client.m_ServiceAnswer = E_ACCESSDENIED;
    Test.Open(200, 200, NULL, MPPF_BOTTOM | MPPF_INITIALSELECT);
    CheckLog("no band", START "A.Show(1) S.Exec(MenuDeskBar,1,0) A.Size(0) A.Service(Child) A.Activate(1) ");
    Test.Client.m_ServiceAnswer = S_OK;
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    Test.Disconnect();
}

/* The window is gone before anybody hears of it */
WNDPROC g_WindowProcedure;

LRESULT CALLBACK WatchPlace(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_WINDOWPOSCHANGING)
        Log("Move(%x) ", reinterpret_cast<const WINDOWPOS *>(lParam)->flags);
    if (Message == WM_SHOWWINDOW)
        Log("Window(%d) ", static_cast<int>(wParam));
    return CallWindowProcW(g_WindowProcedure, Window, Message, wParam, lParam);
}

void TestHiding()
{
    CTestMenu Test;

    Test.Connect();
    Test.Open(200, 200, NULL, MPPF_BOTTOM);
    g_Log[0] = 0;
    g_WindowProcedure = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(Test.Window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WatchPlace)));
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    CheckLog("hide", "Move(96) A.Show(0) S.SubMenu(0) A.Activate(0) ");
    SetWindowLongPtrW(Test.Window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_WindowProcedure));
    Test.Disconnect();
}

/* A flat frame hides what else was set, and a thin one hides the end of a flat one */
void TestFramePairs()
{
    enum { Raised = WS_DLGFRAME | WS_CLIPCHILDREN, Thin = WS_BORDER | WS_CLIPCHILDREN, Flat = WS_BORDER };
    static const struct { DWORD Command; LONG Option, Style; } Rows[] =
    {
        { 2, 0, Raised }, { 3, 0, Raised }, { 3, 1, Thin }, { 4, 0, Thin }, { 3, 0, Raised }, { 4, 1, Flat }, { 3, 0, Flat }, { 3, 1, Flat },
        { 4, 0, Raised }, { 3, 2, Raised }, { 3, 3, Thin }, { 3, -2, Raised }, { 3, 1, Thin }, { 4, 2, Flat },
        { 4, 1, Flat }, { 3, 0, Flat }, { 4, 0, Flat }, { 4, 1, Flat }, { 5, 1, Flat }, { 5, 0, Flat }
    };
    CTestMenu Test;

    Test.Connect();
    for (UINT i = 0; i < _countof(Rows); i++)
    {
        Test.Commands->Exec(&CGID_MenuDeskBar, Rows[i].Command, Rows[i].Option, NULL, NULL);
        ok((GetWindowLongW(Test.Window, GWL_STYLE) & (WS_CAPTION | WS_CLIPCHILDREN)) == Rows[i].Style, "step %u: style %lx\n", i, GetWindowLongW(Test.Window, GWL_STYLE));
        ok((GetWindowLongW(Test.Window, GWL_EXSTYLE) & WS_EX_WINDOWEDGE) == (Rows[i].Style == Raised ? WS_EX_WINDOWEDGE : 0), "step %u: edge\n", i);
    }
    Test.Disconnect();
}

void TestSelecting()
{
#define CLOSED "A.Show(0) S.SubMenu(0) A.Activate(0) "
    static const struct { DWORD Type; BOOL Open; PCSTR Shown, Hidden; } Rows[] =
    {
        { MPOS_EXECUTE, FALSE, CLOSED "S.Select(0) ", "S.SubMenu(0) A.Activate(0) S.Select(0) " },
        { MPOS_FULLCANCEL, FALSE, CLOSED "S.Select(1) ", "S.SubMenu(0) A.Activate(0) S.Select(1) " },
        { MPOS_CANCELLEVEL, FALSE, CLOSED, "S.SubMenu(0) A.Activate(0) " },
        { MPOS_SELECTLEFT, TRUE, "S.Select(3) ", "S.Select(3) " },
        { MPOS_SELECTRIGHT, TRUE, "S.Select(4) ", "S.Select(4) " },
        { MPOS_CHILDTRACKING, TRUE, "S.Select(5) ", "S.Select(5) " },
        { 6, TRUE, "", "" },
        { 77, TRUE, "", "" }
    };
    CTestMenu Test;
    CMenuPart Child('C'), Other('O');
    RECT Place;

    Test.Connect();
    for (const auto &Row : Rows)
    {
        Test.Open(200, 200, NULL, MPPF_BOTTOM);
        g_Log[0] = 0;
        ok_hex(Test.Menu->OnSelect(Row.Type), S_OK);
        CheckLog("shown", Row.Shown);
        ok(IsWindowVisible(Test.Window) == Row.Open, "%lu: wrong state\n", Row.Type);
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
        GetWindowRect(Test.Window, &Place);
        ok(IsRectEmpty(&Place), "%lu: closed at %s\n", Row.Type, wine_dbgstr_rect(&Place));
        g_Log[0] = 0;
        ok_hex(Test.Menu->OnSelect(Row.Type), S_OK);
        CheckLog("hidden", Row.Hidden);
    }

    Test.Open(200, 200, NULL, MPPF_BOTTOM);
    ok_hex(Test.Menu->SetSubMenu(&Child, TRUE), S_OK);
    ok_hex(Test.Menu->SetSubMenu(&Other, FALSE), S_OK);
    g_Log[0] = 0;
    ok_hex(Test.Menu->OnSelect(MPOS_EXECUTE), S_OK);
    CheckLog("with a submenu", "C.Select(2) " CLOSED "S.Select(0) ");
    ok_hex(Test.Menu->SetSubMenu(&Child, FALSE), S_OK);
    ok_int(Child.m_References, 1);
    ok_int(Other.m_References, 1);
    Test.Disconnect();
}

/* The sides and the areas are chosen so that they hold on every screen of 1024x768 or more */
void TestPlaces()
{
    const LONG Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    const RECTL Middle = { 470, 290, 500, 312 }, AtRight = { Width - 50, 290, Width - 20, 312 }, AtLeft = { 10, 290, 40, 312 };
    const RECTL AtBottom = { 470, Height - 30, 500, Height - 10 }, AtTop = { 470, 20, 500, 40 }, Corner = { Width - 60, Height - 20, Width - 30, Height + 2 };
    const struct { PCSTR Name; DWORD Flags; const RECTL *Area; LONG x, y, Side; } Rows[] =
    {
        { "right", MPPF_RIGHT, &Middle, 497, 287, 2 },
        { "left", MPPF_LEFT, &Middle, 363, 287, 0 },
        { "below", MPPF_BOTTOM | MPPF_ALIGN_LEFT, &Middle, 470, 312, 3 },
        { "above", MPPF_TOP, &Middle, 470, 234, 1 },
        { "below to the right edge", MPPF_BOTTOM | MPPF_ALIGN_RIGHT, &Middle, 397, 312, 3 },
        { "edge as before", MPPF_TOP, &Middle, 397, 234, 1 },
        { "all as before", 0, &Middle, 397, 234, 1 },
        { "no such side", 0xa0000000, &Middle, 397, 234, 1 },
        { "no room right", MPPF_RIGHT, &AtRight, Width - 157, 287, 0 },
        { "no room left", MPPF_LEFT, &AtLeft, 37, 287, 2 },
        { "no room below", MPPF_BOTTOM | MPPF_ALIGN_LEFT, &AtBottom, 470, Height - 86, 1 },
        { "no room above", MPPF_TOP, &AtTop, 470, 40, 3 },
        { "last item beside", MPPF_RIGHT, &AtBottom, 497, Height - 63, 2 },
        { "over the bottom", MPPF_RIGHT, &Corner, Width - 167, Height - 58, 0 },
        { "pushed back", MPPF_TOP, &AtRight, Width - 107, 234, 1 },
        { "no area, right", MPPF_RIGHT, NULL, 0, 0, 2 },
        { "no area, below", MPPF_BOTTOM | MPPF_ALIGN_RIGHT, NULL, 500, 0, 3 }
    };
    CTestMenu Test;
    VARIANT Side;
    RECT Place;

    Test.Connect();
    for (const auto &Row : Rows)
    {
        Place = Test.Open(500, 300, Row.Area, Row.Flags);
        ok(Place.left == Row.x && Place.top == Row.y && Place.right == Row.x + 106 && Place.bottom == Row.y + 56, "%s: %s instead of %ld,%ld\n",
           Row.Name, wine_dbgstr_rect(&Place), Row.x, Row.y);
        VariantInit(&Side);
        ok_hex(Test.Commands->Exec(&CGID_MenuDeskBar, 1, 0, NULL, &Side), S_OK);
        ok(V_VT(&Side) == VT_I4 && V_I4(&Side) == Row.Side, "%s: side %d/%ld\n", Row.Name, V_VT(&Side), V_I4(&Side));
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    }

    for (LONG Answer = 0; Answer < 5; Answer++)
    {
        static const POINT Expected[] = { { 363, 287 }, { 397, 234 }, { 497, 287 }, { 397, 312 }, { 500, 300 } };

        Test.Parent.m_AnswerType = VT_I4;
        Test.Parent.m_Answer = Answer;
        Place = Test.Open(500, 300, &Middle, 0);
        ok(Place.left == Expected[Answer].x && Place.top == Expected[Answer].y, "parent at %ld: %s\n", Answer, wine_dbgstr_rect(&Place));
        Place = Test.Open(500, 300, &Middle, MPPF_LEFT);
        ok(Place.left == 363 && Place.top == 287, "parent at %ld, but left: %s\n", Answer, wine_dbgstr_rect(&Place));
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    }
    Test.Disconnect();
}

void TestLargeMenus()
{
    const LONG Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN), Half = Height / 2;
    const RECTL High = { 470, 200, 500, 220 }, Low = { 470, Height - 220, 500, Height - 200 }, Even = { 470, Half - 10, 500, Half + 10 };
    const struct { PCSTR Name; DWORD Flags; const RECTL *Area; LONG Wide, Tall; RECT Place; } Rows[] =
    {
        { "below, cut", MPPF_TOP | MPPF_ALIGN_LEFT, &High, 100, Height - 100, { 470, 220, 576, Height - 2 } },
        { "above, cut", MPPF_BOTTOM, &Low, 100, Height - 100, { 470, 2, 576, Height - 220 } },
        { "even below", MPPF_BOTTOM, &Even, 100, Height - 100, { 470, Half + 10, 576, Height - 2 } },
        { "even above", MPPF_TOP, &Even, 100, Height - 100, { 470, 2, 576, Half - 10 } },
        { "tall beside", MPPF_RIGHT, &High, 100, Height - 100, { 497, 93, 603, Height - 1 } },
        { "tall beside a low area", MPPF_RIGHT, &Low, 100, Height - 226, { 497, 23, 603, Height - 197 } },
        { "larger than all", MPPF_BOTTOM, &High, Width * 2, Height * 2, { 0, 220, Width, Height - 2 } },
        { "larger than all, left part", MPPF_RIGHT, &High, Width * 2, 50, { 497, 197, Width + 497, 253 } }
    };
    CTestMenu Test;
    RECT Place;

    Test.Connect();
    for (const auto &Row : Rows)
    {
        Test.Client.m_Size = { Row.Wide, Row.Tall };
        Place = Test.Open(500, 300, Row.Area, Row.Flags);
        ok(EqualRect(&Place, &Row.Place), "%s: %s instead of %s\n", Row.Name, wine_dbgstr_rect(&Place), wine_dbgstr_rect(&Row.Place));
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    }
    Test.Disconnect();
}

void TestReposition()
{
    const RECTL First = { 470, 290, 500, 312 }, Second = { 600, 290, 630, 312 };
    CTestMenu Test;
    RECT Place;

    Test.Connect();
    Test.Open(500, 300, &First, MPPF_RIGHT | MPPF_ALIGN_LEFT);
    Test.Client.m_Size = { 160, 90 };
    Place = Test.Open(700, 400, NULL, MPPF_REPOSITION);
    ok(Place.left == 497 && Place.top == 287 && Place.right == 663 && Place.bottom == 383, "same area: %s\n", wine_dbgstr_rect(&Place));
    Place = Test.Open(700, 400, &Second, MPPF_REPOSITION);
    ok(Place.left == 627 && Place.top == 287, "another area: %s\n", wine_dbgstr_rect(&Place));
    ok_hex(Test.Menu->Popup(NULL, NULL, MPPF_REPOSITION | MPPF_BOTTOM), S_OK);
    GetWindowRect(Test.Window, &Place);
    ok(Place.left == 600 && Place.top == 312, "another side: %s\n", wine_dbgstr_rect(&Place));
    ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    Test.Disconnect();
}

void TestCommands()
{
    static const GUID Unknown = { 0x3d1b6c54, 0x7f0e, 0x4a8b, { 0x91, 0x24, 0x5e, 0x6a, 0x0c, 0x77, 0x21, 0xd4 } };
    static const struct { const GUID *Group; DWORD Command; HRESULT Result; PCSTR Expected; } Rows[] =
    {
        { &CGID_MenuDeskBar, 0, OLECMDERR_E_NOTSUPPORTED, "" },
        { &CGID_MenuDeskBar, 2, S_OK, "" },
        { &CGID_MenuDeskBar, 6, OLECMDERR_E_NOTSUPPORTED, "" },
        { &CGID_MenuBand, 3, OLECMDERR_E_UNKNOWNGROUP, "" },
        { &CGID_Explorer, 16, OLECMDERR_E_NOTSUPPORTED, "" },
        { &CGID_Explorer, 17, S_OK, "A.Exec(Explorer,17,1) " },
        { &CGID_Explorer, 42, S_OK, "A.Exec(Explorer,42,1) " },
        { &CGID_Explorer, 43, S_OK, "A.Exec(Explorer,43,1) " },
        { &CGID_Explorer, 44, S_OK, "A.Exec(Explorer,44,1) " },
        { &CGID_Explorer, 45, OLECMDERR_E_NOTSUPPORTED, "" },
        { &IID_IDeskBarClient, 0, S_OK, "S.SubMenu(0) A.Activate(0) S.Select(1) " },
        { &IID_IDeskBarClient, 1, OLECMDERR_E_NOTSUPPORTED, "" },
        { &Unknown, 1, OLECMDERR_E_UNKNOWNGROUP, "" }
    };
    static const struct { DWORD Command, Option; HRESULT Result; LONG Style, Extended; LONG Border; } Frames[] =
    {
        { 3, 1, S_OK, WS_BORDER | WS_CLIPCHILDREN, 0, Thin },
        { 3, 0, S_OK, WS_DLGFRAME | WS_CLIPCHILDREN, WS_EX_WINDOWEDGE, Raised },
        { 4, 1, OLECMDERR_E_UNKNOWNGROUP, WS_BORDER, 0, Thin },
        { 4, 0, OLECMDERR_E_UNKNOWNGROUP, WS_DLGFRAME | WS_CLIPCHILDREN, WS_EX_WINDOWEDGE, Raised },
        { 5, 1, OLECMDERR_E_UNKNOWNGROUP, WS_DLGFRAME | WS_CLIPCHILDREN, WS_EX_WINDOWEDGE, None },
        { 3, 1, S_OK, WS_BORDER | WS_CLIPCHILDREN, 0, None },
        { 5, 0, OLECMDERR_E_UNKNOWNGROUP, WS_BORDER | WS_CLIPCHILDREN, 0, Thin },
        { 3, 0, S_OK, WS_DLGFRAME | WS_CLIPCHILDREN, WS_EX_WINDOWEDGE, Raised }
    };
    const RECTL Area = { 470, 290, 500, 312 };
    CTestMenu Test;
    OLECMD Status = {};
    RECT Place, Inside;

    Test.Connect();
    for (const auto &Row : Rows)
    {
        ok(Test.Commands->Exec(Row.Group, Row.Command, 1, NULL, NULL) == Row.Result, "command %lu\n", Row.Command);
        CheckLog("command", Row.Expected);
    }
    for (const auto &Row : Frames)
    {
        ok(Test.Commands->Exec(&CGID_MenuDeskBar, Row.Command, Row.Option, NULL, NULL) == Row.Result, "frame %lu/%lu\n", Row.Command, Row.Option);
        ok_hex(GetWindowLongW(Test.Window, GWL_STYLE), Row.Style | WS_POPUP | WS_CLIPSIBLINGS);
        ok_hex(GetWindowLongW(Test.Window, GWL_EXSTYLE), Row.Extended | WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
        Place = Test.Open(500, 300, &Area, MPPF_RIGHT);
        ok(Place.left == 500 - Row.Border && Place.top == 290 - Row.Border && Place.right - Place.left == 100 + 2 * Row.Border, "%lu/%lu: %s\n",
           Row.Command, Row.Option, wine_dbgstr_rect(&Place));
        GetClientRect(Test.Window, &Inside);
        ok(Inside.right == 100 && Inside.bottom == 50, "%lu/%lu: inside %s\n", Row.Command, Row.Option, wine_dbgstr_rect(&Inside));
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
        g_Log[0] = 0;
    }
    ok_hex(Test.Commands->QueryStatus(&CGID_Explorer, 1, &Status, NULL), OLECMDERR_E_NOTSUPPORTED);
    ok_hex(Test.Commands->QueryStatus(&CGID_MenuDeskBar, 1, &Status, NULL), OLECMDERR_E_UNKNOWNGROUP);
    Test.Disconnect();
}

void TestMessages()
{
    static const UINT ForClient[] =
    {
        WM_SETTINGCHANGE, WM_SYSCOLORCHANGE, WM_PALETTECHANGED, WM_CONTEXTMENU, WM_INITMENUPOPUP, WM_MENUCHAR, WM_DRAWITEM, WM_MEASUREITEM
    };
    CTestMenu Test;
    CMenuPart Child('C');
    const HWND Stranger = MakeWindow(NULL);
    DRAWITEMSTRUCT Item = {};
    NMHDR Notice = { Stranger, 1, NM_CLICK };
    CHAR Expected[64];

    Test.Connect();
    for (UINT Message : ForClient)
    {
        g_Log[0] = 0;
        ok_int(SendMessageW(Test.Window, Message, 0, Message == WM_DRAWITEM || Message == WM_MEASUREITEM ? (LPARAM)&Item : 0), 55);
        StringCchPrintfA(Expected, _countof(Expected), "A.Owner(own) A.Event(bar,%x,0) ", Message);
        CheckLog("message", Expected);
    }
    ok_int(SendMessageW(Test.Window, WM_NOTIFY, 0, (LPARAM)&Notice), 0);
    CheckLog("notice of a stranger", "A.Owner(other) ");
    ok_int(SendMessageW(Test.Window, WM_COMMAND, 0, 0), 0);
    CheckLog("command of a menu", "");
    Notice.hwndFrom = Test.Client.m_Window;
    Test.Client.m_EventAnswer = S_FALSE;
    ok_int(SendMessageW(Test.Window, WM_NOTIFY, 0, (LPARAM)&Notice), 55);
    CheckLog("notice", "A.Owner(own) A.Event(bar,4e,0) ");
    ok_int(SendMessageW(Test.Window, WM_COMMAND, 7, (LPARAM)Test.Client.m_Window), 55);
    CheckLog("command", "A.Owner(own) A.Event(bar,111,7) ");

    Test.Open(200, 200, NULL, MPPF_BOTTOM);
    g_Log[0] = 0;
    SendMessageW(Test.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Test.Parent.m_Window);
    CheckLog("focus to the parent", "");
    ok_hex(Test.Menu->SetSubMenu(&Child, TRUE), S_OK);
    SendMessageW(Test.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Stranger);
    CheckLog("focus away from a submenu", "");
    ok_hex(Test.Menu->SetSubMenu(&Child, FALSE), S_OK);
    SendMessageW(Test.Window, WM_ACTIVATE, WA_ACTIVE, (LPARAM)Stranger);
    CheckLog("focus to the menu", "");
    SendMessageW(Test.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Stranger);
    CheckLog("focus away", CLOSED "S.Select(1) ");
    ok(!IsWindowVisible(Test.Window), "The menu stays open\n");
    Test.Disconnect();
    DestroyWindow(Stranger);
}

void TestChain()
{
    CTestMenu First, Second, Third;

    First.Parent.m_Refused[0] = Second.Parent.m_Refused[0] = Third.Parent.m_Refused[0] = &IID_IMenuPopup;
    First.Connect();
    Second.Connect();
    Third.Connect();
    ok_hex(Second.Site->SetSite(First.Menu), S_OK);
    ok_hex(Third.Site->SetSite(Second.Menu), S_OK);
    First.Open(200, 200, NULL, MPPF_BOTTOM);
    Second.Open(300, 200, NULL, MPPF_BOTTOM);
    Third.Open(400, 200, NULL, MPPF_BOTTOM);

    SendMessageW(Third.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Second.Window);
    SendMessageW(Third.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)First.Window);
    SendMessageW(Second.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)Third.Window);
    ok(IsWindowVisible(First.Window) && IsWindowVisible(Second.Window) && IsWindowVisible(Third.Window), "A menu of the chain closed\n");
    SendMessageW(Third.Window, WM_ACTIVATE, WA_INACTIVE, (LPARAM)First.Parent.m_Window);
    ok(!IsWindowVisible(First.Window) && !IsWindowVisible(Second.Window) && !IsWindowVisible(Third.Window), "A menu of the chain is open\n");

    First.Open(200, 200, NULL, MPPF_BOTTOM);
    Second.Open(300, 200, NULL, MPPF_BOTTOM);
    Third.Open(400, 200, NULL, MPPF_BOTTOM);
    ok_hex(Second.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    ok(IsWindowVisible(First.Window) && !IsWindowVisible(Second.Window) && !IsWindowVisible(Third.Window), "One level closes wrongly\n");
    ok_hex(First.Menu->OnSelect(MPOS_FULLCANCEL), S_OK);
    Third.Disconnect();
    Second.Disconnect();
    First.Disconnect();
}

void TestBanner()
{
    static const struct { DWORD Size, Option; LONG Width; } Rows[] = { { BMICON_LARGE, 2, 20 }, { BMICON_SMALL, 1, 0 }, { 2, 2, 0 } };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 20, 30, 1, 32, BI_RGB } };
    const UINT Dpi = GetDpiForSystem();
    CTestMenu Test;
    CHAR Expected[64];
    DWORD *Bits, Size;
    HBITMAP Bitmap, Same;
    HDC Target;
    RECT Inside;
    POINT Corner;

    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, reinterpret_cast<void **>(&Bits), NULL, 0);
    for (UINT i = 0; i < 20 * 30; i++)
        Bits[i] = i >= 20 * 29 ? 0xff0000 : 0x0000ff;
    Test.Connect();
    ok_hex(Test.Banner->SetBitmap(Bitmap), S_OK);
    ok_hex(Test.Banner->GetBitmap(&Same), S_OK);
    ok(Same == Bitmap, "The picture is %p\n", Same);
    for (const auto &Row : Rows)
    {
        g_Log[0] = 0;
        ok_hex(Test.Banner->SetIconSize(Row.Size), S_OK);
        StringCchPrintfA(Expected, _countof(Expected), "A.Service(Child) K.Exec(MenuBand,16,%lu) ", Row.Option);
        CheckLog("icon size", Expected);
        ok_hex(Test.Banner->GetIconSize(&Size), S_OK);
        ok_int(Size, Row.Size);
        Test.Open(200, 200, NULL, MPPF_BOTTOM | MPPF_NOANIMATE);
        GetClientRect(Test.Window, &Inside);
        Corner = { 0, 0 };
        MapWindowPoints(Test.Client.m_Window, Test.Window, &Corner, 1);
        ok(Inside.right == 100 + MulDiv(Row.Width, Dpi, 96) && Inside.bottom == 50, "%lu: inside %s\n", Row.Size, wine_dbgstr_rect(&Inside));
        ok(Corner.x == MulDiv(Row.Width, Dpi, 96) && !Corner.y, "%lu: the client starts at %ld,%ld\n", Row.Size, Corner.x, Corner.y);
        if (Row.Width)
        {
            UpdateWindow(Test.Window);
            Target = GetDC(Test.Window);
            ok_hex(GetPixel(Target, 5, 2), RGB(0xff, 0, 0));
            ok_hex(GetPixel(Target, 5, 48), RGB(0, 0, 0xff));
            ReleaseDC(Test.Window, Target);
        }
        ok_hex(Test.Menu->OnSelect(MPOS_CANCELLEVEL), S_OK);
    }
    Test.Client.m_ServiceAnswer = E_ACCESSDENIED;
    ok_hex(Test.Banner->SetIconSize(BMICON_SMALL), E_ACCESSDENIED);
    ok_hex(Test.Banner->GetIconSize(&Size), S_OK);
    ok_int(Size, BMICON_SMALL);
    ok_hex(Test.Banner->SetBitmap(NULL), S_OK);
    Test.Disconnect();
    ok(DeleteObject(Bitmap), "The picture is gone\n");
}

}

START_TEST(MenuPopupBar)
{
    HRESULT Started = CoInitialize(NULL);

    TestInterfaces();
    TestEmpty();
    TestClient();
    TestServices();
    TestOpening();
    TestHiding();
    TestFramePairs();
    TestSelecting();
    TestPlaces();
    TestLargeMenus();
    TestReposition();
    TestCommands();
    TestMessages();
    TestChain();
    TestBanner();
    if (SUCCEEDED(Started))
        CoUninitialize();
}
