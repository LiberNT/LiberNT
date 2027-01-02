/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a font selected after another font was deleted is realized for itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HFONT
CreateTestFont(PCWSTR Face, BYTE CharSet)
{
    LOGFONTW Logical;

    ZeroMemory(&Logical, sizeof(Logical));
    Logical.lfHeight = -16;
    Logical.lfWeight = FW_NORMAL;
    Logical.lfCharSet = CharSet;
    lstrcpyW(Logical.lfFaceName, Face);
    return CreateFontIndirectW(&Logical);
}

static VOID
RealizeFont(HDC Dc, HFONT Font)
{
    SIZE Size;

    SelectObject(Dc, Font);
    ok(GetTextExtentPoint32W(Dc, L"r", 1, &Size), "GetTextExtentPoint32W failed\n");
}

static VOID
CheckRealized(HDC Dc, PCWSTR Deleted, PCWSTR Face, BYTE CharSet, PCSTR Path, ULONG Round)
{
    WCHAR Realized[LF_FACESIZE];
    TEXTMETRICW Metrics;
    HFONT Font;
    HGDIOBJ Old;

    Font = CreateTestFont(Face, CharSet);
    ok(Font != NULL, "%s %lu: CreateFontIndirectW failed\n", Path, Round);
    Old = SelectObject(Dc, Font);
    ZeroMemory(Realized, sizeof(Realized));
    ok(GetTextFaceW(Dc, LF_FACESIZE, Realized) != 0, "%s %lu: GetTextFaceW failed\n", Path, Round);
    ok(lstrcmpiW(Realized, Deleted) != 0, "%s %lu: the font for %ls was realized as the deleted %ls\n",
       Path, Round, Face, Realized);
    ok(GetTextMetricsW(Dc, &Metrics), "%s %lu: GetTextMetricsW failed\n", Path, Round);
    ok(Metrics.tmCharSet == CharSet, "%s %lu: the font for %ls has the charset %u\n", Path, Round, Face, Metrics.tmCharSet);
    SelectObject(Dc, Old);
    DeleteObject(Font);
}

static VOID
TestAfterRestoreDC(HDC Dc, PCWSTR Previous, BYTE PreviousCharSet, PCWSTR Face, BYTE CharSet, ULONG Round)
{
    HFONT First;

    First = CreateTestFont(Previous, PreviousCharSet);
    ok(SaveDC(Dc) != 0, "SaveDC failed\n");
    RealizeFont(Dc, First);
    ok(RestoreDC(Dc, -1), "RestoreDC failed\n");
    ok(DeleteObject(First), "DeleteObject failed\n");
    CheckRealized(Dc, Previous, Face, CharSet, "RestoreDC", Round);
}

static VOID
TestAfterReleaseDC(HWND Window, PCWSTR Previous, BYTE PreviousCharSet, PCWSTR Face, BYTE CharSet, ULONG Round)
{
    HFONT First;
    HDC Dc;

    First = CreateTestFont(Previous, PreviousCharSet);
    Dc = GetDC(Window);
    ok(Dc != NULL, "GetDC failed\n");
    RealizeFont(Dc, First);
    ReleaseDC(Window, Dc);
    ok(DeleteObject(First), "DeleteObject failed\n");
    Dc = GetDC(Window);
    ok(Dc != NULL, "GetDC failed\n");
    CheckRealized(Dc, Previous, Face, CharSet, "ReleaseDC", Round);
    ReleaseDC(Window, Dc);
}

START_TEST(FontRealizeAfterDelete)
{
    HWND Window;
    ULONG Round;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Dc || !Window)
        return;

    for (Round = 0; Round < 4; Round++)
    {
        TestAfterRestoreDC(Dc, L"Marlett", SYMBOL_CHARSET, L"Tahoma", ANSI_CHARSET, Round * 2);
        TestAfterRestoreDC(Dc, L"Tahoma", ANSI_CHARSET, L"Marlett", SYMBOL_CHARSET, Round * 2 + 1);
        TestAfterReleaseDC(Window, L"Marlett", SYMBOL_CHARSET, L"Tahoma", ANSI_CHARSET, Round * 2);
        TestAfterReleaseDC(Window, L"Tahoma", ANSI_CHARSET, L"Marlett", SYMBOL_CHARSET, Round * 2 + 1);
    }

    DestroyWindow(Window);
    DeleteDC(Dc);
}
