/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The commands of the internet toolbar, from its host, its browser and its buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

static void TestStatus()
{
    HOST_TOOLBAR Bar;
    OLECMD Command = { ITID_TOOLBARLOCKED, 0xDEAD };

    HOST_CHECK(Bar.Object->QueryStatus(NULL, 1, &Command, NULL) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Bar.Object->QueryStatus(&CGID_Explorer, 1, &Command, NULL) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Bar.Object->QueryStatus(&CGID_PrivCITCommands, 1, NULL, NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->Exec(NULL, ITID_TOOLBARLOCKED, 0, NULL, NULL) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(Bar.Object->Exec(&CGID_Explorer, ITID_TOOLBARLOCKED, 0, NULL, NULL) == OLECMDERR_E_UNKNOWNGROUP);
    HOST_CHECK(HostLocked == -1);

    HOST_CHECK(Bar.Status(ITID_TOOLBARBANDSHOWN) == (OLECMDF_SUPPORTED | OLECMDF_ENABLED | OLECMDF_LATCHED));
    HOST_CHECK(Bar.Status(ITID_ADDRESSBANDSHOWN) == (OLECMDF_SUPPORTED | OLECMDF_ENABLED | OLECMDF_LATCHED));
    HOST_CHECK(Bar.Status(ITID_MENUBANDSHOWN) == (OLECMDF_SUPPORTED | OLECMDF_LATCHED));
    HOST_CHECK(Bar.Status(ITID_TEXTLABELS) == OLECMDF_SUPPORTED && Bar.Status(ITID_CUSTOMIZEENABLED) == OLECMDF_SUPPORTED);
    HOST_CHECK(!Bar.Status(ITID_LINKSBANDSHOWN) && !Bar.Status(ITID_AUTOHIDEENABLED) && !Bar.Status(999));

    HOST_CHECK(Bar.Status(ITID_TOOLBARLOCKED) == OLECMDF_ENABLED);
    HOST_CHECK(Bar.Command(ITID_TOOLBARLOCKED) == S_OK && !HostLocked && !Bar.Status(ITID_TOOLBARLOCKED));
    HOST_CHECK(Bar.Command(ITID_TOOLBARLOCKED) == S_OK && HostLocked == 1);
    HOST_CHECK(Bar.Command(999) == S_OK);
}

static void TestShowBands()
{
    HOST_TOOLBAR Bar;
    CComPtr<IDeskBand> Band;

    HOST_CHECK(Bar.Command(ITID_TOOLBARBANDSHOWN) == S_OK && !HostTools->Shown);
    HOST_CHECK(Bar.Status(ITID_TOOLBARBANDSHOWN) == (OLECMDF_SUPPORTED | OLECMDF_ENABLED));
    HOST_CHECK(HostFindBand(ITBBID_TOOLSBAND)->Info.fStyle & RBBS_HIDDEN);

    /* The toolbar comes back with the bands the user wants */
    HOST_CHECK(Bar.Object->ShowDW(FALSE) == S_OK && Bar.Object->ShowDW(TRUE) == S_OK);
    HOST_CHECK(!HostTools->Shown && HostAddress->Shown);
    HOST_CHECK(Bar.Command(ITID_TOOLBARBANDSHOWN) == S_OK && HostTools->Shown);
    HOST_CHECK(Bar.Command(ITID_MENUBANDSHOWN) == S_OK && !HostMenuBand->Shown);
    HOST_CHECK(Bar.Status(ITID_MENUBANDSHOWN) == OLECMDF_SUPPORTED);

    /* The bands of programs have commands of their own */
    HOST_CHECK(!Bar.Status(0x1E));
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, TRUE, TRUE, IID_PPV_ARG(IDeskBand, &Band)) == S_OK);
    HOST_CHECK(Bar.Status(0x1E) == (OLECMDF_SUPPORTED | OLECMDF_ENABLED));
    HOST_CHECK(Bar.Command(0x1E) == S_OK && !HostExternal->Shown);
    HOST_CHECK(Bar.Status(0x1E) == OLECMDF_SUPPORTED);
    HOST_CHECK(Bar.Object->SetBandAvailability(HostProgram, FALSE) == S_OK && !Bar.Status(0x1E));
    HOST_CHECK(Bar.Object->SetBandAvailability(HostProgram, TRUE) == S_OK && Bar.Status(0x1E) == OLECMDF_SUPPORTED);
    HOST_CHECK(Bar.Command(0x1E) == S_OK && Bar.Status(0x1E) == (OLECMDF_SUPPORTED | OLECMDF_ENABLED));
}

/* The browser tells what can be done now */
static void TestBrowserState()
{
    HOST_TOOLBAR Bar;
    HostBrowser *Browser = Bar.Site->Browser;

    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 1, TRUE) == S_OK);
    HOST_CHECK(HostButtonState[IDM_GOTO_FORWARD] == TBSTATE_ENABLED && !HostButtonState[IDM_GOTO_BACK]);
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 2, TRUE) == S_OK && HostButtonState[IDM_GOTO_BACK] == TBSTATE_ENABLED);
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 1, FALSE) == S_OK && !HostButtonState[IDM_GOTO_FORWARD]);
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 3, TRUE) == S_OK && HostButtonState[IDM_GOTO_UPONELEVEL]);
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, 3, TRUE, 1) == E_INVALIDARG);
    HOST_CHECK(Browser->Fire(DISPID_DOWNLOADBEGIN, 1, TRUE) == S_OK);

    HostSiteStatus = OLECMDF_SUPPORTED | OLECMDF_ENABLED | OLECMDF_LATCHED;
    HOST_CHECK(Browser->Fire(DISPID_COMMANDSTATECHANGE, -1, TRUE) == S_OK);
    HOST_CHECK(HostButtonState[gSearchCommandID] == (TBSTATE_ENABLED | TBSTATE_CHECKED));
    HOST_CHECK(HostButtonState[gFoldersCommandID] == (TBSTATE_ENABLED | TBSTATE_CHECKED));
}

/* A browser that knows none of the commands leaves the buttons as they are */
static void TestBrowserSilent()
{
    HOST_TOOLBAR Bar;

    HostSiteStatusResult = E_FAIL;
    HostButtonState[gSearchCommandID] = HostButtonState[gFoldersCommandID] = TBSTATE_ENABLED | TBSTATE_WRAP;
    HOST_CHECK(Bar.Site->Browser->Fire(DISPID_COMMANDSTATECHANGE, -1, TRUE) == S_OK);
    HOST_CHECK(HostButtonState[gSearchCommandID] == (TBSTATE_ENABLED | TBSTATE_WRAP));
    HOST_CHECK(HostButtonState[gFoldersCommandID] == (TBSTATE_ENABLED | TBSTATE_WRAP));
}

static void TestNoArguments()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(Bar.Object->Invoke(DISPID_COMMANDSTATECHANGE, IID_NULL, 0, 0, NULL, NULL, NULL, NULL) == E_INVALIDARG);
}

static void TestCommandTarget()
{
    HOST_TOOLBAR Bar;
    CComPtr<HostTarget> Target;
    GUID Group = CGID_DeskBand;

    /* Nobody took the commands of the view yet */
    SendMessageW(Bar.Window, WM_COMMAND, FCIDM_SHVIEW_COPY, 0);
    HOST_CHECK(!HostTargetCommands.Count);
    HOST_CHECK(Bar.Object->SetCommandTarget(NULL, &Group, 0) == E_INVALIDARG);
    Target.Attach(new HostTarget);
    HOST_CHECK(Bar.Object->SetCommandTarget(Target, NULL, 0) == E_INVALIDARG);
    HOST_CHECK(Bar.Object->SetCommandTarget(Target, &Group, 0) == S_OK);
    HOST_CHECK(SendMessageW(Bar.Window, WM_COMMAND, FCIDM_SHVIEW_COPY, 0) == 0);
    HOST_CHECK(HostTargetCommands.Count == 1 && HostTargetCommands.Find(CGID_DeskBand, FCIDM_SHVIEW_COPY) == 1);
    HOST_CHECK(HostWindow(Bar.Site->Window)->Last != WM_COMMAND);

    /* A command the view does not take goes to the window of the browser */
    Target->Result = E_FAIL;
    SendMessageW(Bar.Window, WM_COMMAND, FCIDM_SHVIEW_COPY, 0);
    HOST_CHECK(HostWindow(Bar.Site->Window)->Last == WM_COMMAND);
    HOST_CHECK(HostWindow(Bar.Site->Window)->LastParameter == FCIDM_SHVIEW_COPY);
}

static void TestButtons()
{
    HOST_TOOLBAR Bar;

    SendMessageW(Bar.Window, WM_COMMAND, IDM_GOTO_BACK, 0);
    HOST_CHECK(HostBacks == 1 && !HostForwards);
    SendMessageW(Bar.Window, WM_COMMAND, IDM_GOTO_FORWARD, 0);
    HOST_CHECK(HostBacks == 1 && HostForwards == 1);
    SendMessageW(Bar.Window, WM_COMMAND, IDM_GOTO_UPONELEVEL, 0);
    HOST_CHECK(HostSiteCommands.Find(CGID_ShellBrowser, IDM_GOTO_UPONELEVEL) == 1);
    SendMessageW(Bar.Window, WM_COMMAND, gSearchCommandID, 0);
    HOST_CHECK(HostSiteCommands.Find(CGID_Explorer, 0x1C) == 1);
    SendMessageW(Bar.Window, WM_COMMAND, gFoldersCommandID, 0);
    HOST_CHECK(HostSiteCommands.Find(CGID_Explorer, 0x23) == 1);
    Bar.Site->NoBrowser = TRUE;
    SendMessageW(Bar.Window, WM_COMMAND, IDM_GOTO_BACK, 0);
    HOST_CHECK(HostBacks == 1);
}

/* The band that owns the window of a message answers it */
static void TestRelay()
{
    HOST_TOOLBAR Bar;
    NMHDR Header = { HostAddress->Window, 3, 4711 };
    LRESULT Result = 99;

    HOST_CHECK(SendMessageW(Bar.Window, WM_COMMAND, 5, (LPARAM)HostAddress->Window) == 55 && HostAddress->Events == 1);
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 3, (LPARAM)&Header) == 55 && HostAddress->Events == 2);
    Header.hwndFrom = HostTools->Window;
    HOST_CHECK(SendMessageW(Bar.Window, WM_NOTIFY, 3, (LPARAM)&Header) == 55 && HostTools->Events == 1);
    HOST_CHECK(SendMessageW(Bar.Window, WM_COMMAND, 5, (LPARAM)Bar.Site->Window) == 0);
    HOST_CHECK(Bar.Object->OnWinEvent(Bar.Site->Window, WM_COMMAND, 0, 0, &Result) == S_FALSE && !Result);
    HOST_CHECK(Bar.Object->OnWinEvent(HostAddress->Window, WM_COMMAND, 0, 0, NULL) == S_OK);
}

static void TestToolbarInterface()
{
    HOST_TOOLBAR Bar;
    long State = 0;
    INT Index = 0;
    LRESULT Result = 0;

    HOST_CHECK(Bar.Object->SetState(NULL, 40, TBSTATE_ENABLED) == S_OK && HostButtonState[40] == TBSTATE_ENABLED);
    HOST_CHECK(Bar.Object->GetState(NULL, 40, NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->GetState(NULL, 40, (INT *)&State) == S_OK && (INT)State == TBSTATE_ENABLED);
    HOST_CHECK(Bar.Object->AddString(NULL, NULL, L"a", &Index) == S_OK && Index == 7);
    HOST_CHECK(Bar.Object->AddString(NULL, NULL, L"a", NULL) == S_OK);
    HOST_CHECK(Bar.Object->SendToolbarMsg(NULL, TB_GETSTATE, 40, 0, &Result) == S_OK && Result == TBSTATE_ENABLED);
    HOST_CHECK(Bar.Object->GetBitmapSize(NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->GetBitmapSize(&Index) == S_OK && Index == MAKELONG(24, 24));
    HOST_CHECK(Bar.Object->CloseDW(0) == S_OK);
    HOST_CHECK(FAILED(Bar.Object->SetState(NULL, 40, 0)) && FAILED(Bar.Object->GetState(NULL, 40, &Index)) && !Index);
}

int main()
{
    HOST_RUN(TestStatus);
    HOST_RUN(TestShowBands);
    HOST_RUN(TestBrowserState);
    HOST_RUN(TestBrowserSilent);
    HOST_RUN(TestNoArguments);
    HOST_RUN(TestCommandTarget);
    HOST_RUN(TestButtons);
    HOST_RUN(TestRelay);
    HOST_RUN(TestToolbarInterface);
    return HOST_CHECK_DONE();
}
