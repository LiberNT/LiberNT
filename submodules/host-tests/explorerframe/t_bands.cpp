/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bands of the internet toolbar: what they tell the rebar, and the bands of programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

static HRESULT Refresh(HostBand *Band, const VARIANT *Id, const GUID *Group = &CGID_DeskBand)
{
    CComPtr<IOleCommandTarget> Site;

    HOST_CHECK(Band->Site->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Site)) == S_OK);
    return Site->Exec(Group, DBID_BANDINFOCHANGED, 0, const_cast<VARIANT *>(Id), NULL);
}

static VARIANT Number(LONG Value)
{
    VARIANT Variant;

    V_VT(&Variant) = VT_I4;
    V_I4(&Variant) = Value;
    return Variant;
}

/* A band speaks up again after the user hid it, moved it to a new row and gave it a height */
static void TestRefresh()
{
    HOST_TOOLBAR Bar;
    HOST_BAND *Band = HostFindBand(ITBBID_ADDRESSBAND);
    VARIANT Id = Number(ITBBID_ADDRESSBAND), Other = Number(ITBBID_TOOLSBAND), Unknown = Number(9999);
    UINT Infos;

    HOST_CHECK(!wcscmp(Band->Text, L"Address") && !(Band->Info.fStyle & RBBS_HIDETITLE));
    HOST_CHECK(HostFindBand(ITBBID_MENUBAND)->Info.fStyle & RBBS_HIDETITLE);
    HOST_CHECK(Band->Info.cxMinChild == 60 && Band->Info.cxIdeal == 90 && Band->Info.cyChild == HostRowHeight);
    HOST_CHECK(Band->Info.fStyle & RBBS_NOGRIPPER);

    HOST_CHECK(Bar.Command(ITID_ADDRESSBANDSHOWN) == S_OK && (Band->Info.fStyle & RBBS_HIDDEN) && !HostAddress->Shown);
    Band->Info.fStyle |= RBBS_BREAK;
    Band->Info.cyChild = 33;
    lstrcpynW(HostAddress->Info.wszTitle, L"New", 10);
    HostAddress->Info.ptActual.x = -1;
    HOST_CHECK(Refresh(HostAddress, &Id) == S_OK && !wcscmp(Band->Text, L"New"));
    HOST_CHECK((Band->Info.fStyle & (RBBS_HIDDEN | RBBS_BREAK)) == (RBBS_HIDDEN | RBBS_BREAK));
    HOST_CHECK(Band->Info.cyChild == 33 && !Band->Info.cxIdeal);

    /* No number stands for every band, a number nobody has for none */
    Infos = HostTools->Infos;
    HOST_CHECK(Refresh(HostAddress, NULL) == S_OK && HostTools->Infos == Infos + 1);
    HOST_CHECK(Refresh(HostAddress, &Other) == S_OK && HostTools->Infos == Infos + 2);
    HOST_CHECK(Refresh(HostAddress, &Unknown) == S_OK && HostTools->Infos == Infos + 2);
    HOST_CHECK(Refresh(HostAddress, &Id, NULL) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Refresh(HostAddress, &Id, &CGID_Explorer) == OLECMDERR_E_UNKNOWNGROUP);
}

/* The title of a band can be longer than the rebar shows */
static void TestLongTitle()
{
    static const WCHAR Long[] = L"0123456789012345678901234567890123456789012345678901234567890";
    HOST_TOOLBAR Bar;
    CComPtr<IDeskBand> Band;

    HostExternalTitle = Long;
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_PPV_ARG(IDeskBand, &Band)) == S_OK && HostBandCount == 4);
    HOST_CHECK(wcslen(HostBands[3].Text) == 39 && !wcsncmp(HostBands[3].Text, Long, 39));
}

static void TestLock()
{
    HOST_TOOLBAR Bar;

    for (UINT i = 0; i < 3; i++)
        HOST_CHECK((HostBands[i].Info.fStyle & (RBBS_NOGRIPPER | RBBS_GRIPPERALWAYS)) == RBBS_NOGRIPPER);
    Bar.Command(ITID_ADDRESSBANDSHOWN);
    Bar.Command(ITID_TOOLBARLOCKED);
    for (UINT i = 0; i < 3; i++)
        HOST_CHECK((HostBands[i].Info.fStyle & (RBBS_NOGRIPPER | RBBS_GRIPPERALWAYS)) == RBBS_GRIPPERALWAYS);
    HOST_CHECK(HostFindBand(ITBBID_ADDRESSBAND)->Info.fStyle & RBBS_HIDDEN);
}

/* One band that cannot start leaves the others in place, and nothing of it */
static void TestBrokenBand()
{
    HOST_TOOLBAR Bar(FALSE);

    HostToolsResult = E_FAIL;
    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
    HOST_CHECK(Bar.Object->InitNew() == S_OK && Bar.Object->ShowDW(TRUE) == S_OK);
    HOST_CHECK(HostBandCount == 2 && HostFindBand(ITBBID_MENUBAND) && HostFindBand(ITBBID_ADDRESSBAND));
    HOST_CHECK(!HostTools->Closes && !HostTools->Site);
    Bar.Drop();
    HOST_CHECK(!HostBandObjects);
}

static void TestNoMenu()
{
    HOST_TOOLBAR Bar(FALSE);

    HostNoMenu = TRUE;
    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
    HOST_CHECK(Bar.Object->InitNew() == S_OK && Bar.Object->ShowDW(TRUE) == S_OK && HostBandCount == 2);
}

/* A program makes its band, hides it for a while and takes it away */
static void TestProgramBand()
{
    HOST_TOOLBAR Bar;
    CComPtr<IDeskBand> Band, Again;

    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_PPV_ARG(IDeskBand, &Band)) == S_OK);
    HOST_CHECK(Band && HostBandCount == 4 && HostBands[3].Info.wID >= 6 && HostExternal->Shown);
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_PPV_ARG(IDeskBand, &Again)) == S_OK);
    HOST_CHECK(Again == Band && HostBandCount == 4);

    HOST_CHECK(Bar.Object->SetBandAvailability(HostProgram, FALSE) == S_OK);
    HOST_CHECK((HostBands[3].Info.fStyle & RBBS_HIDDEN) && !HostExternal->Shown);
    HOST_CHECK(Bar.Object->SetBandAvailability(HostProgram, TRUE) == S_OK);
    HOST_CHECK(!(HostBands[3].Info.fStyle & RBBS_HIDDEN) && HostExternal->Shown);
    HOST_CHECK(Bar.Object->SetBandAvailability(HostOther, TRUE) == E_INVALIDARG);

    Again.Release();
    HOST_CHECK(Bar.Object->DestroyBand(HostProgram) == S_OK && HostBandCount == 3);
    HOST_CHECK(HostExternal->Closes == 1 && !HostExternal->SitelessCloses && !HostExternal->Site);
    HOST_CHECK(Bar.Object->DestroyBand(HostProgram) == S_OK);
    HOST_CHECK(FAILED(Bar.Object->CreateBand(CLSID_NULL, TRUE, TRUE, IID_PPV_ARG(IDeskBand, &Again))) && HostBandCount == 3);
    HOST_CHECK(Bar.Object->CreateBand(HostOther, TRUE, TRUE, CLSID_InternetToolbar, (void **)&Again) == E_NOINTERFACE);
    HOST_CHECK(HostBandCount == 3 && !Again);

    HOST_CHECK(Bar.Object->CreateBand(HostOther, FALSE, TRUE, IID_IUnknown, NULL) == S_OK);
    HOST_CHECK(HostBandCount == 4 && (HostBands[3].Info.fStyle & RBBS_HIDDEN));
}

/* The band is gone while somebody still holds the site it had */
static void TestOldSite()
{
    HOST_TOOLBAR Bar;
    CComPtr<IServiceProvider> Provider;
    CComPtr<IInputObjectSite> Input;
    CComPtr<IUnknown> Object, Parent;
    CComPtr<IOleCommandTarget> Target;

    HOST_CHECK(HostTools->Site->QueryInterface(IID_PPV_ARG(IServiceProvider, &Provider)) == S_OK);
    HOST_CHECK(HostTools->Site->QueryInterface(IID_PPV_ARG(IInputObjectSite, &Input)) == S_OK);
    HOST_CHECK(HostTools->Site->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Target)) == S_OK);
    HOST_CHECK(Provider->QueryService(SID_SShellBrowser, IID_PPV_ARG(IUnknown, &Object)) == S_OK);
    HOST_CHECK(Provider->QueryService(SID_SMenuBandParent, IID_PPV_ARG(IUnknown, &Parent)) == S_OK && Parent);
    Object.Release();
    Bar.Drop();
    HOST_CHECK(FAILED(Provider->QueryService(SID_SShellBrowser, IID_PPV_ARG(IUnknown, &Object))) && !Object);
    HOST_CHECK(FAILED(Input->OnFocusChangeIS(NULL, TRUE)));
    HOST_CHECK(Target->Exec(&CGID_DeskBand, DBID_BANDINFOCHANGED, 0, NULL, NULL) == S_OK);
}

static void TestBandSite()
{
    HOST_TOOLBAR Bar;
    CComPtr<HostBand> Own;
    CComPtr<IDeskBand> Band;
    CComPtr<IUnknown> Object;
    WCHAR Name[20];
    DWORD Id = 0, State = 0;
    HRESULT hr;

    HOST_CHECK(Bar.Object->EnumBands(~0U, NULL) == 3);
    HOST_CHECK(Bar.Object->EnumBands(0, &Id) == S_OK && Id == ITBBID_MENUBAND);
    HOST_CHECK(Bar.Object->EnumBands(0, NULL) == E_POINTER);
    HOST_CHECK(FAILED(Bar.Object->EnumBands(3, &Id)));

    Own.Attach(new HostBand(HostOther, HostPlain, L"Own", DBIMF_UNDELETEABLE));
    HOST_CHECK(Bar.Object->AddBand(NULL) == E_INVALIDARG);
    hr = Bar.Object->AddBand(static_cast<IDeskBand *>(Own));
    HOST_CHECK(SUCCEEDED(hr) && HostBandCount == 4 && Own->Shown);
    Id = HRESULT_CODE(hr);
    HOST_CHECK(Bar.Object->QueryBand(Id, &Band, &State, Name, _countof(Name)) == S_OK);
    HOST_CHECK(Band == static_cast<IDeskBand *>(Own) && !wcscmp(Name, L"Own"));
    HOST_CHECK(State == (BSSF_VISIBLE | BSSF_UNDELETEABLE));
    HOST_CHECK(Bar.Object->QueryBand(ITBBID_TOOLSBAND, NULL, &State, NULL, 0) == S_OK && State == (BSSF_VISIBLE | BSSF_NOTITLE));
    Band.Release();
    HOST_CHECK(Bar.Object->QueryBand(4711, &Band, &State, NULL, 0) == E_FAIL && !Band);
    HOST_CHECK(Bar.Object->GetBandObject(Id, IID_PPV_ARG(IUnknown, &Object)) == S_OK && Object);
    Object.Release();
    HOST_CHECK(Bar.Object->GetBandObject(4711, IID_PPV_ARG(IUnknown, &Object)) == E_FAIL && !Object);
    HOST_CHECK(Bar.Object->RemoveBand(4711) == E_FAIL);
    HOST_CHECK(Bar.Object->RemoveBand(Id) == S_OK && HostBandCount == 3 && Own->Closes == 1 && !Own->Site);
}

/* There is room for sixteen bands of programs */
static void TestFull()
{
    HOST_TOOLBAR Bar;

    for (UINT i = 0; i < 16; i++)
    {
        CComPtr<HostBand> Band;

        Band.Attach(new HostBand({ 0x33330000 + i }, HostPlain, L"", 0));
        HOST_CHECK(SUCCEEDED(Bar.Object->AddBand(static_cast<IDeskBand *>(Band))));
    }
    HOST_CHECK(HostBandCount == 19);
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_IUnknown, NULL) == E_INVALIDARG);
    HOST_CHECK(Bar.Object->RemoveBand(9) == S_OK);
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_IUnknown, NULL) == S_OK && HostFindBand(9));
}

int main()
{
    HOST_RUN(TestRefresh);
    HOST_RUN(TestLongTitle);
    HOST_RUN(TestLock);
    HOST_RUN(TestBrokenBand);
    HOST_RUN(TestNoMenu);
    HOST_RUN(TestProgramBand);
    HOST_RUN(TestOldSite);
    HOST_RUN(TestBandSite);
    HOST_RUN(TestFull);
    return HOST_CHECK_DONE();
}
