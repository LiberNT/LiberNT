/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that every installed font family can be created from its own name
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>

static void CheckFamily(HDC Dc, GpFontFamily *Installed)
{
    WCHAR Name[LF_FACESIZE], Found[LF_FACESIZE] = L"";
    GpFontFamily *Family = NULL;
    GpFont *Font = NULL;
    LOGFONTW LogFont = { 0 };
    GpStatus Status = GdipGetFamilyName(Installed, Name, LANG_NEUTRAL);

    ok(Status == Ok, "An installed family has no name: %d\n", Status);
    if (Status != Ok)
        return;

    Status = GdipCreateFontFamilyFromName(Name, NULL, &Family);
    ok(Status == Ok, "The family %ls was not found by its name: %d\n", Name, Status);
    if (Status == Ok)
    {
        GdipGetFamilyName(Family, Found, LANG_NEUTRAL);
        ok(!lstrcmpiW(Name, Found), "The name %ls gave the family %ls\n", Name, Found);
        GdipDeleteFontFamily(Family);
    }

    LogFont.lfHeight = -16;
    LogFont.lfWeight = FW_NORMAL;
    LogFont.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(LogFont.lfFaceName, Name, ARRAYSIZE(LogFont.lfFaceName));
    Status = GdipCreateFontFromLogfontW(Dc, &LogFont, &Font);
    ok(Status == Ok, "The family %ls gave no font: %d\n", Name, Status);
    if (Status == Ok)
        GdipDeleteFont(Font);
}

START_TEST(FontFamilyName)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    GpFontCollection *Collection = NULL;
    GpFontFamily **Families;
    ULONG_PTR Token;
    INT Count = 0, Filled = 0, i;
    HDC Dc;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("GDI+ did not start\n");
        return;
    }
    Dc = CreateCompatibleDC(NULL);
    ok(GdipNewInstalledFontCollection(&Collection) == Ok, "There is no installed font collection\n");
    ok(GdipGetFontCollectionFamilyCount(Collection, &Count) == Ok && Count > 0, "%d families are installed\n", Count);
    Families = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(*Families));
    if (Families && GdipGetFontCollectionFamilyList(Collection, Count, Families, &Filled) == Ok)
    {
        ok(Filled == Count, "%d of %d families were listed\n", Filled, Count);
        for (i = 0; i < Filled; i++)
            CheckFamily(Dc, Families[i]);
    }
    HeapFree(GetProcessHeap(), 0, Families);
    DeleteDC(Dc);
    GdiplusShutdown(Token);
}
