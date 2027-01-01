/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the internet toolbar keeps between two runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "toolbarworld.h"

/* The parts of the stored state, by their place in it */
static DWORD Part(const HostStream &Stream, UINT Offset)
{
    DWORD Value;

    memcpy(&Value, Stream.Data + Offset, sizeof(Value));
    return Value;
}

static void SetPart(HostStream &Stream, UINT Offset, DWORD Value)
{
    memcpy(Stream.Data + Offset, &Value, sizeof(Value));
}

enum { SavedSize = 0x238, SavedVisible = 0x10, SavedBands = 0x18, SavedClasses = 0x114, SavedUnavailable = 0x234 };

static void TestSave()
{
    HOST_TOOLBAR Bar;
    CComPtr<IDeskBand> Band;
    HostStream Stream;
    CLSID Class;

    HOST_CHECK(Bar.Object->IsDirty() == S_FALSE && !HostSiteCommands.Find(CGID_ShellBrowser, 0xA090));
    HOST_CHECK(Bar.Object->Save(&Stream, TRUE) == S_OK && !Stream.Writes);

    HOST_CHECK(Bar.Command(ITID_TOOLBARBANDSHOWN) == S_OK);
    HOST_CHECK(Bar.Object->IsDirty() == S_OK && HostSiteCommands.Find(CGID_ShellBrowser, 0xA090) == 1);
    HOST_CHECK(Bar.Object->CreateBand(HostProgram, FALSE, TRUE, IID_PPV_ARG(IDeskBand, &Band)) == S_OK);
    HostBands[2].Info.cx = 123;
    HOST_CHECK(Bar.Object->Save(&Stream, FALSE) == S_OK && Stream.Size == SavedSize && Bar.Object->IsDirty() == S_OK);

    HOST_CHECK(Part(Stream, 0) == 0x13 && Part(Stream, 12) == 0x20);
    /* The menu and the address are wanted, and so is the band of the program, which is not there now */
    HOST_CHECK(Part(Stream, SavedVisible) == (1 | 1 << (ITBBID_ADDRESSBAND - 1) | 1 << 16));
    HOST_CHECK(Part(Stream, SavedUnavailable) == 1 << 16);
    HOST_CHECK(Part(Stream, SavedBands) == ITBBID_MENUBAND && Part(Stream, SavedBands + 12) == ITBBID_TOOLSBAND);
    HOST_CHECK(Part(Stream, SavedBands + 24) == ITBBID_ADDRESSBAND && Part(Stream, SavedBands + 32) == 123);
    HOST_CHECK(Part(Stream, SavedBands + 36) == 6 && Part(Stream, SavedBands + 48) == ~0U);
    memcpy(&Class, Stream.Data + SavedClasses, sizeof(Class));
    HOST_CHECK(IsEqualCLSID(Class, HostProgram));

    Stream.Full = TRUE;
    HOST_CHECK(Bar.Object->Save(&Stream, TRUE) == STG_E_MEDIUMFULL && Bar.Object->IsDirty() == S_OK);
    Stream.Full = FALSE;
    Stream.Position = 0;
    HOST_CHECK(Bar.Object->Save(&Stream, TRUE) == S_OK && Bar.Object->IsDirty() == S_FALSE);
}

static void TestSizeAndClass()
{
    HOST_TOOLBAR Bar(FALSE);
    ULARGE_INTEGER Size = { { 1, 1 } };
    CLSID Class = {};

    HOST_CHECK(Bar.Object->GetSizeMax(NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->GetSizeMax(&Size) == S_OK && Size.QuadPart == SavedSize);
    HOST_CHECK(Bar.Object->GetClassID(NULL) == E_POINTER);
    HOST_CHECK(Bar.Object->GetClassID(&Class) == S_OK && IsEqualCLSID(Class, CLSID_InternetToolbar));
}

/* The next run has the order, the rows, the widths and the bands of the last one */
static void TestLoad()
{
    HOST_TOOLBAR Bar(FALSE);
    HostStream Stream;

    memset(Stream.Data, 0, sizeof(Stream.Data));
    Stream.Size = SavedSize;
    SetPart(Stream, 0, 0x13);
    SetPart(Stream, 12, 0x20);
    SetPart(Stream, SavedVisible, 1 << (ITBBID_ADDRESSBAND - 1) | 1 << (ITBBID_TOOLSBAND - 1) | 1 << 16);
    for (UINT i = 0; i < 21; i++)
        SetPart(Stream, SavedBands + i * 12, ~0U);
    SetPart(Stream, SavedBands, ITBBID_ADDRESSBAND);
    SetPart(Stream, SavedBands + 8, 150);
    SetPart(Stream, SavedBands + 12, 6);
    SetPart(Stream, SavedBands + 16, RBBS_BREAK);
    SetPart(Stream, SavedBands + 24, ITBBID_MENUBAND);
    SetPart(Stream, SavedBands + 36, ITBBID_TOOLSBAND);
    memcpy(Stream.Data + SavedClasses, &HostProgram, sizeof(CLSID));

    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
    HOST_CHECK(Bar.Object->Load(&Stream) == S_OK && Bar.Object->IsDirty() == S_FALSE);
    HOST_CHECK(HostBandCount == 4 && HostBands[0].Info.wID == ITBBID_ADDRESSBAND && HostBands[1].Info.wID == 6);
    HOST_CHECK(HostBands[2].Info.wID == ITBBID_MENUBAND && HostBands[3].Info.wID == ITBBID_TOOLSBAND);
    HOST_CHECK(HostBands[0].Info.cx == 150 && !(HostBands[0].Info.fStyle & RBBS_BREAK));
    HOST_CHECK((HostBands[1].Info.fStyle & (RBBS_BREAK | RBBS_HIDDEN)) == RBBS_BREAK);
    HOST_CHECK(HostBands[2].Info.fStyle & RBBS_HIDDEN);
    HOST_CHECK(!HostTools->Shown);
    HOST_CHECK(Bar.Object->ShowDW(TRUE) == S_OK && HostTools->Shown && HostAddress->Shown && !HostMenuBand->Shown);
    HOST_CHECK(!HostSiteCommands.Find(CGID_ShellBrowser, 0xA090));
}

/* What is no state of a toolbar gives the toolbar everybody starts with */
static void TestBadState()
{
    for (UINT Kind = 0; Kind < 3; Kind++)
    {
        HOST_TOOLBAR Bar(FALSE);
        HostStream Stream;

        memset(Stream.Data, 0xFF, sizeof(Stream.Data));
        Stream.Size = Kind == 1 ? 20 : SavedSize;
        if (Kind == 1)
            SetPart(Stream, 0, 0x13);
        HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
        HOST_CHECK(Bar.Object->Load(Kind == 2 ? NULL : &Stream) == S_OK && Bar.Object->ShowDW(TRUE) == S_OK);
        HOST_CHECK(HostBandCount == 3 && HostMenuBand->Shown && HostTools->Shown && HostAddress->Shown);
        Bar.Drop();
    }
}

/* A state with numbers out of range, the same band twice and a class nobody has */
static void TestDamagedBands()
{
    HOST_TOOLBAR Bar(FALSE);
    HostStream Stream;

    memset(Stream.Data, 0x55, sizeof(Stream.Data));
    Stream.Size = SavedSize;
    SetPart(Stream, 0, 0x13);
    for (UINT i = 0; i < 21; i++)
        SetPart(Stream, SavedBands + i * 12, i & 1 ? ITBBID_TOOLSBAND : 0x7FFFFFFF - i);
    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
    HOST_CHECK(Bar.Object->Load(&Stream) == S_OK && HostBandCount == 3 && HostBands[0].Info.wID == ITBBID_TOOLSBAND);
}

/* A host may start the toolbar again: the bands do not come twice */
static void TestTwice()
{
    HOST_TOOLBAR Bar;
    HostStream Stream;

    HOST_CHECK(Bar.Object->InitNew() == S_OK && HostBandCount == 3);
    HOST_CHECK(Bar.Object->Load(&Stream) == S_OK && HostBandCount == 3);
    HOST_CHECK(Bar.Object->ShowDW(TRUE) == S_OK && HostBandCount == 3 && HostAliveWindows(HostRebar) == 1);
}

/* The windows of the next site show what the user had before */
static void TestReopen()
{
    HOST_TOOLBAR Bar;

    HOST_CHECK(Bar.Command(ITID_ADDRESSBANDSHOWN) == S_OK && Bar.Object->SetSite(NULL) == S_OK);
    HOST_CHECK(Bar.Object->SetSite(static_cast<IDockingWindowSite *>(Bar.Site)) == S_OK);
    HOST_CHECK(Bar.Object->ShowDW(TRUE) == S_OK && HostBandCount == 3);
    HOST_CHECK(HostTools->Shown && !HostAddress->Shown);
}

int main()
{
    HOST_RUN(TestSave);
    HOST_RUN(TestSizeAndClass);
    HOST_RUN(TestLoad);
    HOST_RUN(TestBadState);
    HOST_RUN(TestDamagedBands);
    HOST_RUN(TestTwice);
    HOST_RUN(TestReopen);
    return HOST_CHECK_DONE();
}
