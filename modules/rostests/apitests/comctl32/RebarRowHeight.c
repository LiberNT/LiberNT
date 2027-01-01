/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that RB_GETROWHEIGHT takes a band and gives the height of the row it is in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

typedef struct _BAND
{
    UINT Style;
    UINT Height;
    INT RowHeight;
    INT CommonHeight;
} BAND;

/* Two bands in the first row, then one in each row, with a hidden one between them */
static const BAND HiddenBetween[] =
{
    { 0, 20, 30, 60 },
    { 0, 30, 30, 60 },
    { RBBS_BREAK, 40, 40, 60 },
    { RBBS_BREAK | RBBS_HIDDEN, 50, 40, 60 },
    { RBBS_BREAK, 60, 60, 60 },
};

static const BAND HiddenFirst[] =
{
    { RBBS_HIDDEN, 20, 0, 40 },
    { RBBS_BREAK | RBBS_HIDDEN, 25, 0, 40 },
    { 0, 30, 30, 40 },
    { RBBS_BREAK, 40, 40, 40 },
    { RBBS_BREAK | RBBS_HIDDEN, 50, 40, 40 },
};

static const BAND AllHidden[] =
{
    { RBBS_HIDDEN, 20, 0, 0 },
    { RBBS_BREAK | RBBS_HIDDEN, 30, 0, 0 },
};

static VOID
AddBand(HWND Rebar, const BAND *Description)
{
    REBARBANDINFOW Band = { sizeof(Band) };

    Band.fMask = RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE | RBBIM_STYLE;
    Band.fStyle = Description->Style;
    Band.hwndChild = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD, 0, 0, 50, Description->Height, Rebar, NULL, GetModuleHandleW(NULL),
                                     NULL);
    Band.cxMinChild = 50;
    Band.cyMinChild = Description->Height;
    Band.cx = 100;
    ok(SendMessageW(Rebar, RB_INSERTBANDW, (WPARAM)-1, (LPARAM)&Band) != 0, "No band was added\n");
}

static VOID
CheckRows(HWND Parent, DWORD Style, PCSTR Name, const BAND *Bands, UINT BandCount, UINT RowCount)
{
    HWND Rebar = CreateWindowExW(0, REBARCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | CCS_NORESIZE | CCS_NODIVIDER | Style, 0, 0,
                                 300, 200, Parent, NULL, GetModuleHandleW(NULL), NULL);
    INT Expected;
    INT Height;
    UINT Rows;
    UINT i;

    SetWindowTheme(Rebar, L"", L"");
    ok(SendMessageW(Rebar, RB_GETROWHEIGHT, 0, 0) == -1, "%s: a rebar without bands has a row\n", Name);
    for (i = 0; i < BandCount; i++)
        AddBand(Rebar, &Bands[i]);

    Rows = (UINT)SendMessageW(Rebar, RB_GETROWCOUNT, 0, 0);
    ok(Rows == RowCount, "%s: %u rows, expected %u\n", Name, Rows, RowCount);
    for (i = 0; i < BandCount; i++)
    {
        Expected = Style & RBS_VARHEIGHT ? Bands[i].RowHeight : Bands[i].CommonHeight;
        Height = (INT)SendMessageW(Rebar, RB_GETROWHEIGHT, i, 0);
        ok(Height == Expected, "%s: height %d for band %u, expected %d\n", Name, Height, i, Expected);
    }
    Height = (INT)SendMessageW(Rebar, RB_GETROWHEIGHT, BandCount, 0);
    ok(Height == -1, "%s: height %d behind the last band\n", Name, Height);
    Height = (INT)SendMessageW(Rebar, RB_GETROWHEIGHT, (WPARAM)-1, 0);
    ok(Height == -1, "%s: height %d for band -1\n", Name, Height);
    DestroyWindow(Rebar);
}

START_TEST(RebarRowHeight)
{
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_COOL_CLASSES | ICC_STANDARD_CLASSES };
    HWND Parent;

    InitCommonControlsEx(&Classes);
    Parent = CreateWindowExW(0, WC_STATICW, NULL, WS_POPUP, 0, 0, 300, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "No parent window\n");
    CheckRows(Parent, 0, "same height", HiddenBetween, _countof(HiddenBetween), 3);
    CheckRows(Parent, RBS_VARHEIGHT, "own height", HiddenBetween, _countof(HiddenBetween), 3);
    CheckRows(Parent, RBS_VARHEIGHT | RBS_BANDBORDERS, "borders", HiddenBetween, _countof(HiddenBetween), 3);
    CheckRows(Parent, 0, "hidden first, same height", HiddenFirst, _countof(HiddenFirst), 2);
    CheckRows(Parent, RBS_VARHEIGHT, "hidden first, own height", HiddenFirst, _countof(HiddenFirst), 2);
    CheckRows(Parent, 0, "all hidden, same height", AllHidden, _countof(AllHidden), 0);
    CheckRows(Parent, RBS_VARHEIGHT, "all hidden, own height", AllHidden, _countof(AllHidden), 0);
    DestroyWindow(Parent);
}
