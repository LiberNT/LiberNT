/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explorer address, command, tab and ribbon geometry
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../dll/win32/explorerframe/cabinet/cabinetlayout.h"

START_TEST(CabinetLayout)
{
    static const UINT Dpis[] = {96, 120, 144, 192};
    static const INT Widths[] = {0, 100, 320, 420, 640, 800, 1024, 1920, 3840};
    static const SHELL_DESKTOP_STYLE Styles[] = {DesktopDefault, DesktopVista, DesktopSeven, DesktopMetro};
    CABINET_BANDS Default = CabinetMeasureBands(DesktopDefault, 1, FALSE, 96);
    CABINET_BANDS Vista = CabinetMeasureBands(DesktopVista, 1, FALSE, 96);
    CABINET_BANDS Seven = CabinetMeasureBands(DesktopSeven, 1, FALSE, 96);
    CABINET_BANDS Metro = CabinetMeasureBands(DesktopMetro, 1, FALSE, 96);
    CABINET_BANDS Expanded = CabinetMeasureBands(DesktopMetro, 1, TRUE, 96);
    const COLORREF Key = RGB(120, 122, 124), Basic = RGB(185, 209, 234), Band = RGB(153, 180, 209);
    UINT i, j, k;

    ok_eq_int(CabinetAddressColor(DesktopVista, FALSE, Key, Band), Key);
    ok_eq_int(CabinetAddressColor(DesktopVista, TRUE, Key, Band), RGB(13, 32, 51));
    ok_eq_int(CabinetAddressColor(DesktopSeven, TRUE, Key, Band), Key);
    ok_eq_int(CabinetAddressColor(DesktopVista, TRUE, CLR_INVALID, Basic), Basic);
    ok_eq_int(CabinetAddressColor(DesktopMetro, FALSE, CLR_INVALID, Band), Band);
    ok_eq_int(CabinetTabBackground(DesktopDefault, Basic), CLR_INVALID);
    ok_eq_int(CabinetTabBackground(DesktopMetro, Basic), Basic);
    {
        const COLORREF Dark = RGB(32, 32, 32), Text = RGB(24, 35, 47), White = RGB(255, 255, 255);
        ok_eq_int(ShellFrameTint(Basic, Dark, Text, 0, FALSE), Basic);
        ok_eq_int(ShellFrameTint(Basic, Dark, Text, 13, FALSE), RGB(176, 200, 224));
        ok_eq_int(ShellFrameTint(Basic, Dark, Text, 26, FALSE), RGB(168, 191, 214));
        ok_eq_int(ShellFrameTint(Basic, Dark, Text, 255, FALSE), Text);
        ok_eq_int(ShellFrameTint(Basic, Dark, White, 26, TRUE), RGB(54, 54, 54));
        ok_eq_int(ShellFrameTint(CLR_INVALID, Dark, White, 26, FALSE), RGB(54, 54, 54));
    }
    ok_eq_int(CabinetTabBackground(DesktopSeven, Band), Band);

    {
        CABINET_PLACES Links = CabinetMeasurePlaces(DesktopVista, TRUE, TRUE, TRUE, 428, 96);
        CABINET_PLACES Folded = CabinetMeasurePlaces(DesktopVista, TRUE, TRUE, FALSE, 428, 96);
        CABINET_PLACES SevenPlaces = CabinetMeasurePlaces(DesktopSeven, TRUE, TRUE, TRUE, 332, 96);
        CABINET_PLACES Small = CabinetMeasurePlaces(DesktopMetro, TRUE, TRUE, TRUE, 130, 96);
        ok_eq_int(Links.Top[CAB_FIRST], 31);
        ok_eq_int(Links.Height[CAB_FIRST], 22);
        ok_eq_int(Links.Top[CAB_MORE], 97);
        ok_eq_int(Links.Top[CAB_FOLDERS], 121);
        ok_eq_int(Links.TreeTop, 145);
        ok_eq_int(Folded.TreeHeight, 0);
        ok_eq_int(Folded.Top[CAB_FOLDERS], 404);
        ok_eq_int(SevenPlaces.Top[CAB_FAVORITES], 8);
        ok_eq_int(SevenPlaces.Top[CAB_FOLDERS], 113);
        ok_eq_int(SevenPlaces.Top[CAB_VIDEOS], 197);
        ok_eq_int(SevenPlaces.TreeTop, 239);
        ok(Small.Compact && Small.TreeHeight > 0, "Compact navigation unavailable\n");
    }

    ok_eq_int(Default.TabHeight, 40);
    ok_eq_int(Default.AddressTop, 40);
    ok_eq_int(Default.CommandTop, 88);
    ok_eq_int(Default.ViewTop, 143);
    ok_eq_int(Vista.TabHeight, 0);
    ok_eq_int(Vista.AddressTop, 0);
    ok_eq_int(Vista.CommandTop, 36);
    ok_eq_int(Vista.ViewTop, 68);
    ok_eq_int(Seven.TabHeight, 0);
    ok_eq_int(Vista.BoxHeight, 22);
    ok_eq_int(Seven.BoxHeight, 22);
    ok_eq_int(Metro.BoxHeight, 22);
    ok_eq_int(Expanded.CommandHeight, 92);
    ok_eq_int(CabinetMeasureFields(DesktopVista, 785, 71, 96).SearchWidth, 238);
    ok_eq_int(CabinetMeasureFields(DesktopSeven, 674, 71, 96).SearchWidth, 241);
    ok_eq_int(CabinetMeasureFields(DesktopMetro, 876, 107, 96).SearchWidth, 208);
    ok_eq_int(CabinetFooter(DesktopVista, 96), 70);
    ok_eq_int(CabinetFooter(DesktopSeven, 96), 53);
    ok_eq_int(CabinetFooter(DesktopMetro, 96), 0);
    ok_eq_int(CabinetFooter(DesktopDefault, 96), 0);
    ok_eq_int(Metro.RibbonHeight, 25);
    ok_eq_int(Metro.AddressTop, Metro.RibbonHeight);
    ok_eq_int(Metro.CommandHeight, 0);
    ok_eq_int(Expanded.CommandTop, Metro.RibbonHeight);
    ok_eq_int(Expanded.AddressTop, Expanded.CommandTop + Expanded.CommandHeight);
    ok(Expanded.ViewTop > Metro.ViewTop, "Ribbon overlaps the folder\n");
    ok(CabinetAero(DesktopVista) && CabinetAero(DesktopSeven), "Missing Aero navigation\n");
    ok(!CabinetAero(DesktopDefault) && !CabinetAero(DesktopMetro), "Unexpected Aero navigation\n");

    for (i = 0; i < ARRAYSIZE(Styles); i++)
    for (j = 0; j < ARRAYSIZE(Dpis); j++)
    {
        SHELL_DESKTOP_STYLE Style = Styles[i];
        UINT Dpi = Dpis[j];
        CABINET_BANDS Single = CabinetMeasureBands(Style, 1, TRUE, Dpi);
        CABINET_BANDS Multi = CabinetMeasureBands(Style, 2, TRUE, Dpi);

        static const RECT Work[] = { {0, 0, 800, 570}, {-1366, -40, 0, 728}, {0, 48, 1920, 1080},
                                     {40, 0, 640, 480}, {1280, -180, 3200, 900} };
        for (k = 0; k < ARRAYSIZE(Work); ++k)
        {
            RECT Saved = { Work[k].left + 20, Work[k].top + 40, Work[k].left + 520, Work[k].top + 410 };
            RECT Outside = { Work[k].left + 138, Work[k].top + 120, Work[k].left + 1138, Work[k].top + 800 };
            RECT Window = CabinetFitWindow(Style, &Outside, &Work[k], Dpi, FALSE);
            ok(Window.left >= Work[k].left && Window.top >= Work[k].top &&
               Window.right <= Work[k].right && Window.bottom <= Work[k].bottom,
               "Window leaves work area %u, style %u, DPI %u\n", k, Style, Dpi);
            ok(Window.right > Window.left && Window.bottom > Window.top, "Empty cabinet\n");
            Window = CabinetFitWindow(Style, &Saved, &Work[k], Dpi, TRUE);
            ok(EqualRect(&Window, &Saved), "Valid saved placement changed\n");
            OffsetRect(&Saved, -3000, 1200);
            Window = CabinetFitWindow(Style, &Saved, &Work[k], Dpi, TRUE);
            ok_eq_int(Window.left, Work[k].left);
            ok_eq_int(Window.bottom, Work[k].bottom);
            ok_eq_int(Window.right - Window.left, 500);
            ok_eq_int(Window.bottom - Window.top, 370);
        }

        ok(Multi.TabHeight > 0, "Inaccessible second tab\n");
        ok_eq_int(Multi.ViewTop - Single.ViewTop, Multi.TabHeight - Single.TabHeight);
        ok(Multi.BoxHeight <= Multi.AddressHeight, "Edit clipped at %u dpi\n", Dpi);
        ok(Single.AddressTop + Single.AddressHeight <= Single.ViewTop, "Address overlaps view\n");
        ok(Single.CommandTop + Single.CommandHeight <= Single.ViewTop, "Commands overlap view\n");
        for (k = 0; k < ARRAYSIZE(Widths); k++)
        {
            INT Width = Widths[k], Left = MulDiv(100, Dpi, 96);
            CABINET_FIELDS Fields = CabinetMeasureFields(Style, Width, Left, Dpi);
            CABINET_RIBBON Row = CabinetMeasureRibbon(&Single, Width, Left, Dpi);
            ok(Row.Tabs >= 0 && Row.Tabs + Row.Toggle <= Width, "Ribbon overlaps the toggle\n");
            ok(Row.Toggle == (Style == DesktopMetro ? min(Width, MulDiv(26, Dpi, 96)) : 0),
               "Unreachable ribbon toggle at width %d\n", Width);
            if (Style == DesktopMetro)
            {
                CABINET_BANDS Full = CabinetMeasureBands(Style, 2, TRUE, Dpi);
                Row = CabinetMeasureRibbon(&Full, Width, Width, Dpi);
                ok_eq_int(Row.Tabs + Row.Toggle, Width);
                ok(Row.Legend >= Full.CommandTop + MulDiv(69, Dpi, 96) &&
                   Row.Legend + MulDiv(17, Dpi, 96) <= Full.AddressTop, "Ribbon legend overlaps buttons or address\n");
            }
            for (UINT flags = 0; flags < 8; ++flags)
            {
                CABINET_PLACES Places = CabinetMeasurePlaces(Style, flags & 1, flags & 2, flags & 4, Width, Dpi);
                INT bottom = 0;
                for (UINT p = 0; p < CAB_PLACE_COUNT; ++p)
                {
                    if (!Places.Height[p])
                        continue;
                    ok(Places.Top[p] >= bottom, "Overlapping shortcuts %u\n", p);
                    bottom = Places.Top[p] + Places.Height[p];
                }
                ok(Places.TreeTop >= bottom && Places.TreeTop + Places.TreeHeight == Width, "Overlapping tree\n");
                if (!(flags & 1) || Style == DesktopDefault)
                    ok_eq_int(Places.TreeTop, 0);
            }

            ok(Fields.AddressWidth >= 0 && Fields.SearchWidth >= 0, "Negative field width\n");
            ok(!Fields.SearchWidth || Fields.SearchLeft >= Left + Fields.AddressWidth,
               "Overlapping fields, width %d, DPI %u\n", Width, Dpi);
            ok(!Fields.SearchWidth || Fields.SearchLeft + Fields.SearchWidth <= Width,
               "Search outside the window\n");
            ok(!Fields.AddressWidth || Left + Fields.AddressWidth <= Width, "Address outside the window\n");
            if (Width >= MulDiv(400, Dpi, 96))
                ok(Fields.SearchWidth > 0 && Fields.AddressWidth > 0, "Missing input at width %d\n", Width);
        }
    }
}
