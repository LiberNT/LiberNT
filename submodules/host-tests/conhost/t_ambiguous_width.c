/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console host remembers the width of an ambiguous character only if it could measure it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>

INT _wtoi(PCWSTR Text);

#include "base/system/conhost/window.c"
#include <hostcheck.h>

#define WINDOW_FONT ((HGDIOBJ)(ULONG_PTR)0x100)
#define STOCK_FONT ((HGDIOBJ)(ULONG_PTR)0x200)

static BOOL DcFails, SelectFails, MeasureFails;
static HGDIOBJ Selected = STOCK_FONT;
static unsigned Measured, DcCount;
static INT GlyphWidth;

HDC WINAPI GetDC(HWND Window)
{
    if (DcFails)
        return NULL;
    DcCount++;
    return (HDC)(ULONG_PTR)0x300;
}

INT WINAPI ReleaseDC(HWND Window, HDC Dc)
{
    DcCount--;
    return 1;
}

HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object)
{
    HGDIOBJ Old = Selected;

    if (SelectFails)
        return NULL;
    Selected = Object;
    return Old;
}

BOOL WINAPI GetCharWidth32W(HDC Dc, UINT First, UINT Last, LPINT Width)
{
    Measured++;
    HOST_CHECK_MSG(Selected == WINDOW_FONT, "measured with font %p", Selected);
    if (MeasureFails)
        return FALSE;
    *Width = GlyphWidth;
    return TRUE;
}

INT _wtoi(PCWSTR Text)
{
    return 0;
}

static void CheckWidth(struct console *Console, unsigned Char, unsigned Cells, unsigned Measurements)
{
    unsigned Before = Measured, Result = console_char_width(Console, Char);

    HOST_CHECK_MSG(Result == Cells, "U+%04X takes %u cells, expected %u", Char, Result, Cells);
    HOST_CHECK_MSG(Measured - Before == Measurements, "U+%04X measured %u times, expected %u", Char, Measured - Before,
                   Measurements);
    HOST_CHECK_MSG(Selected == STOCK_FONT, "font %p stays selected", Selected);
    HOST_CHECK_MSG(DcCount == 0, "%u device contexts are left", DcCount);
}

static void TestFailure(BOOL *Failure, unsigned Measurements)
{
    struct console_window Window = { .font = WINDOW_FONT };
    struct screen_buffer Screen = { .font.width = 8 };
    struct console Console = { .win = (HWND)(ULONG_PTR)0x400, .window = &Window, .active = &Screen };

    GlyphWidth = 9;
    *Failure = TRUE;
    CheckWidth(&Console, 0x2460, 1, Measurements);
    *Failure = FALSE;
    CheckWidth(&Console, 0x2460, 2, 1);
    CheckWidth(&Console, 0x2460, 2, 0);
    free(Window.char_widths);
}

static void TestWidths(void)
{
    static const struct { INT Glyph; unsigned Cells; } Widths[] = { { 7, 1 }, { 8, 1 }, { 9, 2 } };
    struct screen_buffer Screen = { .font.width = 8 };

    for (unsigned Index = 0; Index < ARRAY_SIZE(Widths); Index++)
    {
        struct console_window Window = { .font = WINDOW_FONT };
        struct console Console = { .win = (HWND)(ULONG_PTR)0x400, .window = &Window, .active = &Screen };

        GlyphWidth = Widths[Index].Glyph;
        CheckWidth(&Console, 0x2460, Widths[Index].Cells, 1);
        CheckWidth(&Console, 0x2460, Widths[Index].Cells, 0);
        CheckWidth(&Console, 'A', 1, 0);
        CheckWidth(&Console, 0x3042, 2, 0);
        Console.win = NULL;
        CheckWidth(&Console, 0x2460, 1, 0);
        free(Window.char_widths);
    }
}

int main(void)
{
    TestWidths();
    TestFailure(&DcFails, 0);
    TestFailure(&SelectFails, 0);
    TestFailure(&MeasureFails, 1);
    return HOST_CHECK_DONE();
}
