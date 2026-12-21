/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the parts the visual style defines for the combo box, edit and button classes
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

static void TestPushButton(void)
{
    HTHEME Theme;
    MARGINS Margins;
    LOGFONTW Font;
    HRESULT Hr;
    int State;

    Theme = OpenThemeData(NULL, L"BUTTON");
    ok(Theme != NULL, "OpenThemeData(BUTTON) failed with %lu\n", GetLastError());
    if (!Theme)
        return;
    for (State = PBS_NORMAL; State <= PBS_DEFAULTED_ANIMATING; State++)
    {
        ZeroMemory(&Margins, sizeof(Margins));
        Hr = GetThemeMargins(Theme, NULL, BP_PUSHBUTTON, State, TMT_CONTENTMARGINS, NULL, &Margins);
        ok(Hr == S_OK && Margins.cxLeftWidth == 3 && Margins.cxRightWidth == 3 && Margins.cyTopHeight == 3 &&
               Margins.cyBottomHeight == 3,
           "push button state %d content margins 0x%lx %d,%d,%d,%d\n", State, Hr, Margins.cxLeftWidth,
           Margins.cxRightWidth, Margins.cyTopHeight, Margins.cyBottomHeight);
        ZeroMemory(&Font, sizeof(Font));
        Hr = GetThemeFont(Theme, NULL, BP_PUSHBUTTON, State, TMT_FONT, &Font);
        ok(Hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "push button state %d theme font 0x%lx '%ls' %ld\n", State, Hr,
           Font.lfFaceName, Font.lfHeight);
    }
    CloseThemeData(Theme);
}

static void TestNullDcFont(void)
{
    static const struct
    {
        PCWSTR Class;
        int Part;
        int State;
    } Fonts[] =
    {
        { L"TEXTSTYLE", TEXT_MAININSTRUCTION, 0 },
        { L"TEXTSTYLE", TEXT_INSTRUCTION, 0 },
        { L"TEXTSTYLE", TEXT_BODYTEXT, 0 },
        { L"TAB", TABP_TABITEM, TIS_NORMAL },
        { L"CLOCK", CLP_TIME, 0 },
    };
    HDC Screen = GetDC(NULL);
    UINT Index, Compared = 0;

    for (Index = 0; Index < ARRAYSIZE(Fonts); Index++)
    {
        HTHEME Theme = OpenThemeData(NULL, Fonts[Index].Class);
        LOGFONTW WithDc, WithoutDc;
        HRESULT Hr;

        if (!Theme)
            continue;
        ZeroMemory(&WithDc, sizeof(WithDc));
        ZeroMemory(&WithoutDc, sizeof(WithoutDc));
        if (GetThemeFont(Theme, Screen, Fonts[Index].Part, Fonts[Index].State, TMT_FONT, &WithDc) == S_OK)
        {
            Compared++;
            Hr = GetThemeFont(Theme, NULL, Fonts[Index].Part, Fonts[Index].State, TMT_FONT, &WithoutDc);
            ok(Hr == S_OK && !memcmp(&WithDc, &WithoutDc, sizeof(WithDc)),
               "%ls part %d: without a DC the font is 0x%lx '%ls' %ld instead of the screen's '%ls' %ld\n",
               Fonts[Index].Class, Fonts[Index].Part, Hr, WithoutDc.lfFaceName, WithoutDc.lfHeight, WithDc.lfFaceName,
               WithDc.lfHeight);
        }
        CloseThemeData(Theme);
    }
    ReleaseDC(NULL, Screen);
    ok(Compared > 0, "No theme font could be read to compare\n");
}

static DWORD DibColor(COLORREF Color)
{
    return (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
}

static void TestBorderFillOptions(HDC Dc, DWORD *Bits)
{
    static const PCWSTR Classes[] = { L"LISTBOX", L"EDIT", L"COMBOBOX", L"LISTVIEW" };
    static const DWORD Flags[] = { 0, DTBG_OMITCONTENT, DTBG_OMITBORDER };
    RECT Rect = { 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT };
    COLORREF Border = 0, Fill = 0;
    HTHEME Theme = NULL;
    int Part = -1, State = -1, Size = 0;
    ULONG Class, Index, Pixel;

    for (Class = 0; Class < ARRAYSIZE(Classes) && Part < 0; Class++)
    {
        int TryPart, TryState;

        Theme = OpenThemeData(NULL, Classes[Class]);
        for (TryPart = 1; Theme && TryPart <= 10 && Part < 0; TryPart++)
        {
            for (TryState = 1; TryState <= 6 && Part < 0; TryState++)
            {
                int Type = -1, FillType = FT_SOLID;

                if (SUCCEEDED(GetThemeEnumValue(Theme, TryPart, TryState, TMT_BGTYPE, &Type)) &&
                    Type == BT_BORDERFILL && SUCCEEDED(GetThemeInt(Theme, TryPart, TryState, TMT_BORDERSIZE, &Size)) &&
                    Size >= 1 && Size <= 4 &&
                    (FAILED(GetThemeEnumValue(Theme, TryPart, TryState, TMT_FILLTYPE, &FillType)) ||
                     FillType == FT_SOLID) &&
                    SUCCEEDED(GetThemeColor(Theme, TryPart, TryState, TMT_BORDERCOLOR, &Border)) &&
                    SUCCEEDED(GetThemeColor(Theme, TryPart, TryState, TMT_FILLCOLOR, &Fill)) &&
                    DibColor(Border) != SENTINEL && DibColor(Fill) != SENTINEL && Border != Fill)
                {
                    Part = TryPart;
                    State = TryState;
                }
            }
        }
        if (Part < 0 && Theme)
        {
            CloseThemeData(Theme);
            Theme = NULL;
        }
    }
    if (Part < 0)
    {
        skip("The visual style has no solid border-fill part with a visible border\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Flags); Index++)
    {
        DTBGOPTS Options = { sizeof(Options), Flags[Index], { 0, 0, 0, 0 } };
        DWORD Edge, Center;

        for (Pixel = 0; Pixel < SURFACE_WIDTH * SURFACE_HEIGHT; Pixel++)
            Bits[Pixel] = SENTINEL;
        ok(DrawThemeBackgroundEx(Theme, Dc, Part, State, &Rect, &Options) == S_OK,
           "DrawThemeBackgroundEx with flags 0x%lx failed\n", Flags[Index]);
        GdiFlush();
        Edge = Bits[(SURFACE_HEIGHT / 2) * SURFACE_WIDTH] & 0x00ffffff;
        Center = Bits[(SURFACE_HEIGHT / 2) * SURFACE_WIDTH + SURFACE_WIDTH / 2] & 0x00ffffff;
        if (Flags[Index] & DTBG_OMITBORDER)
            ok(Edge == SENTINEL, "The border was drawn with DTBG_OMITBORDER: 0x%06lx\n", Edge);
        else
            ok(Edge == DibColor(Border), "The border is 0x%06lx instead of 0x%06lx with flags 0x%lx\n", Edge,
               DibColor(Border), Flags[Index]);
        if (Flags[Index] & DTBG_OMITCONTENT)
            ok(Center == SENTINEL, "The content was drawn with DTBG_OMITCONTENT: 0x%06lx\n", Center);
        else
            ok(Center == DibColor(Fill), "The content is 0x%06lx instead of 0x%06lx with flags 0x%lx\n", Center,
               DibColor(Fill), Flags[Index]);
        if (Flags[Index] & DTBG_OMITBORDER)
        {
            DWORD Inside = Bits[(SURFACE_HEIGHT / 2) * SURFACE_WIDTH + Size] & 0x00ffffff;

            ok(Inside == DibColor(Fill), "The content does not start inside the omitted border: 0x%06lx\n",
               Inside);
        }
    }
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
    TestPushButton();
    TestNullDcFont();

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
        TestBorderFillOptions(Dc, Bits);
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);

    TestComboBoxProperties();
    TestPassword();
}
