/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the parts the visual style defines for the combo box and edit classes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

#define SURFACE_WIDTH 40
#define SURFACE_HEIGHT 24
#define SENTINEL 0x00ff00ff

static const BOOL ComboBoxParts[] = { TRUE, FALSE, FALSE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE };
static const BOOL EditParts[] = { TRUE, FALSE, TRUE, TRUE, FALSE, TRUE, TRUE, TRUE, TRUE };

static const struct
{
    PCWSTR Class;
    const BOOL *Parts;
} PartTables[] =
{
    { L"COMBOBOX", ComboBoxParts },
    { L"DarkMode_CFD::COMBOBOX", ComboBoxParts },
    { L"EDIT", EditParts },
    { L"DarkMode_CFD::EDIT", EditParts },
};

static const struct
{
    PCWSTR Class;
    int Part;
    int FirstState;
    int LastState;
} LightFaces[] =
{
    { L"COMBOBOX", CP_BORDER, CBB_NORMAL, CBB_DISABLED },
    { L"COMBOBOX", CP_READONLY, CBRO_NORMAL, CBRO_DISABLED },
    { L"EDIT", EP_BACKGROUND, EBS_NORMAL, EBS_ASSIST },
    { L"EDIT", EP_EDITBORDER_NOSCROLL, EPSN_NORMAL, EPSN_DISABLED },
    { L"EDIT", EP_EDITBORDER_HSCROLL, EPSH_NORMAL, EPSH_DISABLED },
    { L"EDIT", EP_EDITBORDER_VSCROLL, EPSV_NORMAL, EPSV_DISABLED },
    { L"EDIT", EP_EDITBORDER_HVSCROLL, EPSHV_NORMAL, EPSHV_DISABLED },
};

static void TestPartTable(PCWSTR Class, const BOOL *Parts)
{
    HTHEME Theme;
    int Part;

    Theme = OpenThemeData(NULL, Class);
    ok(Theme != NULL, "%ls: OpenThemeData failed with %lu\n", Class, GetLastError());
    if (!Theme)
        return;

    for (Part = 1; Part <= 9; Part++)
    {
        ok(IsThemePartDefined(Theme, Part, 0) == Parts[Part - 1],
           "%ls: part %d defined %d, expected %d\n", Class, Part,
           IsThemePartDefined(Theme, Part, 0), Parts[Part - 1]);
    }
    CloseThemeData(Theme);
}

static BOOL IsLight(DWORD Pixel)
{
    return ((Pixel >> 16) & 0xff) >= 0xb0 && ((Pixel >> 8) & 0xff) >= 0xb0 && (Pixel & 0xff) >= 0xb0;
}

static void TestLightFace(HDC Dc, DWORD *Bits, PCWSTR Class, int Part, int FirstState, int LastState)
{
    RECT Rect = { 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT };
    HTHEME Theme;
    HRESULT Hr;
    DWORD Edge;
    DWORD Face;
    int State;
    int Index;

    Theme = OpenThemeData(NULL, Class);
    ok(Theme != NULL, "%ls: OpenThemeData failed with %lu\n", Class, GetLastError());
    if (!Theme)
        return;

    for (State = FirstState; State <= LastState; State++)
    {
        for (Index = 0; Index < SURFACE_WIDTH * SURFACE_HEIGHT; Index++)
            Bits[Index] = SENTINEL;
        Hr = DrawThemeBackground(Theme, Dc, Part, State, &Rect, NULL);
        ok_hr(Hr, S_OK);
        GdiFlush();
        Edge = Bits[(SURFACE_HEIGHT / 2) * SURFACE_WIDTH] & 0xffffff;
        Face = Bits[(SURFACE_HEIGHT / 2) * SURFACE_WIDTH + 10] & 0xffffff;
        ok(Edge != SENTINEL, "%ls part %d state %d: the edge is not painted\n", Class, Part, State);
        ok(Face != SENTINEL, "%ls part %d state %d: the face is not painted\n", Class, Part, State);
        ok(IsLight(Face), "%ls part %d state %d: face 0x%06lx is not light\n", Class, Part, State, Face);
    }
    CloseThemeData(Theme);
}

static void TestComboBoxProperties(void)
{
    HTHEME Theme;
    COLORREF Color;
    MARGINS Margins;
    HRESULT Hr;

    Theme = OpenThemeData(NULL, L"COMBOBOX");
    ok(Theme != NULL, "OpenThemeData(COMBOBOX) failed with %lu\n", GetLastError());
    if (!Theme)
        return;

    Hr = GetThemeColor(Theme, CP_READONLY, CBRO_DISABLED, TMT_TEXTCOLOR, &Color);
    ok_hr(Hr, S_OK);
    Hr = GetThemeColor(Theme, CP_CUEBANNER, CBCB_NORMAL, TMT_TEXTCOLOR, &Color);
    ok_hr(Hr, S_OK);
    Hr = GetThemeColor(Theme, CP_DROPDOWNITEM, CBDI_HIGHLIGHTED, TMT_FILLCOLOR, &Color);
    ok_hr(Hr, S_OK);
    Hr = GetThemeColor(Theme, CP_DROPDOWNITEM, CBDI_HIGHLIGHTED, TMT_TEXTCOLOR, &Color);
    ok_hr(Hr, S_OK);

    ZeroMemory(&Margins, sizeof(Margins));
    Hr = GetThemeMargins(Theme, NULL, CP_READONLY, CBRO_NORMAL, TMT_CONTENTMARGINS, NULL, &Margins);
    ok_hr(Hr, S_OK);
    ok(Margins.cxLeftWidth == 3 && Margins.cxRightWidth == 3 && Margins.cyTopHeight == 3 && Margins.cyBottomHeight == 3,
       "read-only content margins %d,%d,%d,%d\n",
       Margins.cxLeftWidth, Margins.cxRightWidth, Margins.cyTopHeight, Margins.cyBottomHeight);

    ZeroMemory(&Margins, sizeof(Margins));
    Hr = GetThemeMargins(Theme, NULL, CP_DROPDOWNBUTTONRIGHT, CBXSR_NORMAL, TMT_CONTENTMARGINS, NULL, &Margins);
    ok_hr(Hr, S_OK);
    ok(Margins.cxLeftWidth == 0 && Margins.cxRightWidth == 0 && Margins.cyTopHeight == 1 && Margins.cyBottomHeight == 0,
       "right button content margins %d,%d,%d,%d\n",
       Margins.cxLeftWidth, Margins.cxRightWidth, Margins.cyTopHeight, Margins.cyBottomHeight);
    CloseThemeData(Theme);
}

static void TestPassword(void)
{
    HTHEME Theme;
    LOGFONTW Font;
    HRESULT Hr;
    int Value;

    Theme = OpenThemeData(NULL, L"EDIT");
    ok(Theme != NULL, "OpenThemeData(EDIT) failed with %lu\n", GetLastError());
    if (!Theme)
        return;

    Value = -1;
    Hr = GetThemeEnumValue(Theme, EP_PASSWORD, 0, TMT_GLYPHTYPE, &Value);
    ok_hr(Hr, S_OK);
    ok(Value == GT_FONTGLYPH, "glyph type %d\n", Value);
    Value = -1;
    Hr = GetThemeInt(Theme, EP_PASSWORD, 0, TMT_GLYPHINDEX, &Value);
    ok_hr(Hr, S_OK);
    ok(Value == 0x25cf, "glyph index %d\n", Value);
    Hr = GetThemeFont(Theme, NULL, EP_PASSWORD, 0, TMT_GLYPHFONT, &Font);
    ok_hr(Hr, S_OK);
    CloseThemeData(Theme);
}

START_TEST(ThemeParts)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SURFACE_WIDTH, -SURFACE_HEIGHT, 1, 32, BI_RGB } };
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits = NULL;
    HDC Dc;
    ULONG Index;

    if (!IsThemeActive())
    {
        skip("No active visual style\n");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(PartTables); Index++)
        TestPartTable(PartTables[Index].Class, PartTables[Index].Parts);

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (Dc && Bitmap && Bits)
    {
        Old = SelectObject(Dc, Bitmap);
        for (Index = 0; Index < ARRAYSIZE(LightFaces); Index++)
        {
            TestLightFace(Dc, Bits, LightFaces[Index].Class, LightFaces[Index].Part,
                          LightFaces[Index].FirstState, LightFaces[Index].LastState);
        }
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);

    TestComboBoxProperties();
    TestPassword();
}
